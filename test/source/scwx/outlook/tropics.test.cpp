#include <scwx/outlook/geo_shapes.hpp>
#include <scwx/outlook/tropics.hpp>
#include <scwx/zip/zip_stream_writer.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <map>
#include <sstream>

namespace scwx::outlook
{

using namespace std::chrono_literals;
using std::chrono::sys_days;
using std::chrono::year;

namespace
{

using Points = std::vector<std::pair<double, double>>; // Longitude, latitude
using Row    = std::map<std::string, std::string>;

static constexpr int kPoint_   = 1;
static constexpr int kLine_    = 3;
static constexpr int kPolygon_ = 5;

const Points kSquare_ {{-90, 20}, {-90, 30}, {-80, 30}, {-80, 20}, {-90, 20}};

template<typename T>
void Append(std::string& text, T value, bool bigEndian = false)
{
   auto raw = std::bit_cast<std::array<char, sizeof(T)>>(value);
   if (bigEndian)
   {
      std::ranges::reverse(raw);
   }
   text.append(raw.data(), raw.size());
}

std::string MakeShapes(int type, const std::vector<Points>& shapes)
{
   std::string  file(100, '\0');
   std::int32_t number = 0;
   for (const Points& points : shapes)
   {
      std::string record {};
      Append<std::int32_t>(record, type);
      if (type != kPoint_)
      {
         record.append(32, '\0'); // The box around it
         Append<std::int32_t>(record, 1);
         Append<std::int32_t>(record, static_cast<std::int32_t>(points.size()));
         Append<std::int32_t>(record, 0);
      }
      for (const auto& [longitude, latitude] : points)
      {
         Append(record, longitude);
         Append(record, latitude);
      }
      Append<std::int32_t>(file, ++number, true);
      Append<std::int32_t>(
         file, static_cast<std::int32_t>(record.size() / 2), true);
      file += record;
   }
   return file;
}

std::string MakeTable(const std::vector<Row>& rows)
{
   static constexpr std::size_t kWidth_ = 40;

   const Row   fields = rows.empty() ? Row {} : rows.front();
   std::string text(4, '\3');
   Append(text, static_cast<std::uint32_t>(rows.size()));
   Append(text, static_cast<std::uint16_t>(32 + fields.size() * 32 + 1));
   Append(text, static_cast<std::uint16_t>(1 + fields.size() * kWidth_));
   text.append(20, '\0');
   for (const auto& [name, value] : fields)
   {
      std::string field = name;
      field.resize(11, '\0');
      field += 'C';
      field.append(4, '\0');
      field += static_cast<char>(kWidth_);
      field.append(15, '\0');
      text += field;
   }
   text += '\r';
   for (const Row& row : rows)
   {
      text += ' ';
      for (const auto& [name, unused] : fields)
      {
         std::string value = row.at(name);
         value.resize(kWidth_, ' ');
         text += value;
      }
   }
   return text;
}

struct File
{
   std::string         name_ {};
   int                 type_ {};
   std::vector<Points> shapes_ {};
   std::vector<Row>    rows_ {};
};

std::string MakeZip(const std::vector<File>& files)
{
   std::stringstream    stream {};
   zip::ZipStreamWriter writer {stream};
   for (const File& file : files)
   {
      writer.AddFile(file.name_ + ".shp", MakeShapes(file.type_, file.shapes_));
      writer.AddFile(file.name_ + ".dbf", MakeTable(file.rows_));
   }
   writer.Close();
   return stream.str();
}

Row MakePoint(const std::string& hours,
              const std::string& wind,
              const std::string& time,
              const std::string& source = "Tropical Cyclone")
{
   return {{"ADVDATE", "1000 PM CDT Sat Aug 31 2030"},
           {"STORMNAME", "Hurricane Test"},
           {"STORMNUM", "9.0"},
           {"BASIN", "AL"},
           {"TAU", hours},
           {"MAXWIND", wind},
           {"GUST", "120.0"},
           {"MSLP", hours == "0" ? "950.0" : "9999.0"},
           {"TCDIR", hours == "0" ? "350.0" : "9999.0"},
           {"TCSPD", hours == "0" ? "10.0" : "9999.0"},
           {"STORMSRC", source},
           {"VALIDTIME", time}};
}

std::string MakeAdvisory()
{
   return MakeZip(
      {{.name_   = "al092030-001_5day_lin",
        .type_   = kLine_,
        .shapes_ = {{{-86, 22}, {-85, 25}, {-84, 29}}},
        .rows_   = {{{"BASIN", "AL"}}}},
       {.name_   = "al092030-001_5day_pgn",
        .type_   = kPolygon_,
        .shapes_ = {kSquare_},
        .rows_   = {{{"BASIN", "AL"}}}},
       {.name_   = "al092030-001_5day_pts",
        .type_   = kPoint_,
        .shapes_ = {{{-85, 25}}, {{-86, 22}}, {{-84, 29}}},
        .rows_   = {MakePoint("12", "115.0", "01/1200"),
                    MakePoint("0", "100.0", "01/0000"),
                    MakePoint("24", "30.0", "02/0000", "Post-Tropical")}},
       {.name_   = "al092030-001_ww_wwlin",
        .type_   = kLine_,
        .shapes_ = {{{-85, 29}, {-84, 30}}, {{-84, 30}, {-83, 30}}},
        .rows_   = {{{"TCWW", "HWR"}}, {{"TCWW", "TWA"}}}}});
}

const Area* FindArea(const Outlook& outlook, const std::string& label)
{
   const auto it = std::ranges::find(outlook.areas_, label, &Area::label_);
   return it != outlook.areas_.cend() ? &*it : nullptr;
}

} // namespace

TEST(TropicsTest, AdvisoryTime)
{
   const auto day = sys_days {year {2024} / 9 / 26};
   EXPECT_EQ(ParseAdvisoryTime("400 AM CDT Thu Sep 26 2024"), day + 9h);
   EXPECT_EQ(ParseAdvisoryTime("1230 AM EDT Thu Sep 26 2024"), day + 4h + 30min);
   EXPECT_EQ(ParseAdvisoryTime("1200 PM AST Thu Sep 26 2024"), day + 16h);
   EXPECT_EQ(ParseAdvisoryTime("1100 PM HST Wed Sep 25 2024"), day + 9h);
   EXPECT_EQ(ParseAdvisoryTime("080912/0900"),
             sys_days {year {2008} / 9 / 12} + 9h);
   EXPECT_FALSE(ParseAdvisoryTime("400 AM XYZ Thu Sep 26 2024").has_value());
   EXPECT_FALSE(ParseAdvisoryTime("").has_value());
}

TEST(TropicsTest, Categories)
{
   EXPECT_EQ(GetHurricaneCategory(63), 0);
   EXPECT_EQ(GetHurricaneCategory(64), 1);
   EXPECT_EQ(GetHurricaneCategory(82), 1);
   EXPECT_EQ(GetHurricaneCategory(83), 2);
   EXPECT_EQ(GetHurricaneCategory(96), 3);
   EXPECT_EQ(GetHurricaneCategory(113), 4);
   EXPECT_EQ(GetHurricaneCategory(136), 4);
   EXPECT_EQ(GetHurricaneCategory(137), 5);
}

TEST(TropicsTest, Advisory)
{
   const auto storm = ParseStormAdvisory(MakeAdvisory());
   ASSERT_TRUE(storm.has_value());
   EXPECT_EQ(storm->issued_, sys_days {year {2030} / 9 / 1} + 3h);
   EXPECT_EQ(storm->cone_.size(), 1u);
   EXPECT_EQ(storm->track_.size(), 1u);
   EXPECT_EQ(storm->coast_.size(), 2u);
   ASSERT_EQ(storm->positions_.size(), 3u);

   // In order of time, across the end of the month
   const StormPosition& now = storm->positions_.front();
   EXPECT_EQ(now.windKnots_, 100);
   EXPECT_EQ(now.pressure_, 950);
   EXPECT_EQ(now.time_, sys_days {year {2030} / 9 / 1});
   EXPECT_DOUBLE_EQ(now.place_.latitude_, 22.0);
   EXPECT_FALSE(storm->positions_[1].pressure_.has_value());
   EXPECT_EQ(storm->positions_[2].time_, sys_days {year {2030} / 9 / 2});

   const Outlook outlook = MakeStormOutlook({*storm}, Hazard::StormTrack);
   EXPECT_EQ(outlook.issued_, storm->issued_);
   EXPECT_EQ(outlook.textId_, "TCDAT4");
   EXPECT_EQ(outlook.note_,
             "Hurricane Test: 115 mph (100 kt), category 3, 950 mb, N at 12 mph");
   ASSERT_NE(FindArea(outlook, "HWR"), nullptr);
   ASSERT_NE(FindArea(outlook, "TWA"), nullptr);
   EXPECT_EQ(FindArea(outlook, "HWA"), nullptr);
   EXPECT_EQ(FindArea(outlook, "Hurricane Test 0")->symbol_, "3");
   EXPECT_EQ(FindArea(outlook, "Hurricane Test 12")->symbol_, "4");
   EXPECT_EQ(FindArea(outlook, "Hurricane Test 24")->symbol_, "L");

   // Lines and places have no inside
   const auto found = FindAreas(outlook, {25.0, -85.0});
   ASSERT_NE(found.area_, nullptr);
   EXPECT_EQ(found.area_->label_, "Cone");
}

TEST(TropicsTest, OldFilesHaveOnlyTheName)
{
   Row point = MakePoint("0", "95.0", "12/0600");
   point.erase("STORMSRC");
   point["ADVDATE"]   = "080912/0900";
   point["STORMNAME"] = "TEST";

   const auto storm =
      ParseStormAdvisory(MakeZip({{.name_   = "al092008.029_5day_pts",
                                   .type_   = kPoint_,
                                   .shapes_ = {{{-90, 26}}},
                                   .rows_   = {point}}}));
   ASSERT_TRUE(storm.has_value());
   EXPECT_EQ(storm->name_, "Hurricane Test");
   EXPECT_TRUE(storm->positions_.front().tropical_);
}

TEST(TropicsTest, WindFields)
{
   auto storm = ParseStormAdvisory(MakeAdvisory());
   ASSERT_TRUE(storm.has_value());
   const std::vector<File> files {
      {.name_   = "al092030_2030090103_forecastradii",
       .type_   = kPolygon_,
       .shapes_ = {kSquare_, kSquare_, kSquare_},
       .rows_   = {{{"RADII", "34.0"}, {"TAU", "0.0"}},
                   {{"RADII", "64.0"}, {"TAU", "0.0"}},
                   {{"RADII", "34.0"}, {"TAU", "12.0"}}}},
      {.name_   = "al092030_2030090103_initialradii",
       .type_   = kPolygon_,
       .shapes_ = {kSquare_},
       .rows_   = {{{"RADII", "34.0"}, {"TAU", "0.0"}}}}};
   ParseWindFields(MakeZip(files), *storm);
   EXPECT_EQ(storm->winds_.size(), 3u);

   const Outlook outlook = MakeStormOutlook({*storm}, Hazard::StormWind);
   ASSERT_NE(FindArea(outlook, "Now 34"), nullptr);
   EXPECT_EQ(FindArea(outlook, "Now 34")->shapes_.size(), 1u);
   EXPECT_EQ(outlook.note_.find("no wind fields"), std::string::npos);
   EXPECT_NE(FindArea(outlook, "Now 64"), nullptr);
   EXPECT_NE(FindArea(outlook, "Later 34"), nullptr);
   EXPECT_EQ(FindArea(outlook, "Later 64"), nullptr);
   EXPECT_EQ(FindArea(outlook, "Cone"), nullptr);
}

TEST(TropicsTest, NoStorms)
{
   const Outlook outlook = MakeStormOutlook({}, Hazard::StormTrack);
   EXPECT_TRUE(outlook.empty());
   EXPECT_FALSE(outlook.note_.empty());
   EXPECT_TRUE(outlook.textId_.empty());
}

TEST(TropicsTest, DamagedFiles)
{
   EXPECT_FALSE(ParseStormAdvisory("").has_value());
   EXPECT_FALSE(ParseStormAdvisory("not a zip file").has_value());
   EXPECT_FALSE(ParseStormAdvisory(MakeZip({})).has_value());
   EXPECT_FALSE(ParseGenesisOutlook("not a zip file").has_value());

   // More rows than shapes
   EXPECT_FALSE(
      ParseStormAdvisory(MakeZip({{.name_   = "al092030-001_5day_pts",
                                   .type_   = kPoint_,
                                   .shapes_ = {{{-85, 25}}},
                                   .rows_   = {MakePoint("0", "100.0", "01/0000"),
                                               MakePoint(
                                                  "12", "90.0", "01/1200")}}}))
         .has_value());
}

TEST(TropicsTest, Genesis)
{
   const auto getRow = [](const std::string& number, const std::string& week)
   {
      return Row {{"BASIN", "Atlantic"},
                  {"AREA", number},
                  {"PROB2DAY", "10%"},
                  {"PROB7DAY", week}};
   };
   const auto outlook = ParseGenesisOutlook(
      MakeZip({{.name_   = "gtwo_areas_203009010530",
                .type_   = kPolygon_,
                .shapes_ = {kSquare_, kSquare_},
                .rows_   = {getRow("1", "80%"), getRow("2", "40%")}},
               {.name_   = "gtwo_points_203009010530",
                .type_   = kPoint_,
                .shapes_ = {{{-85, 25}}},
                .rows_   = {getRow("1", "80%")}}}));
   ASSERT_TRUE(outlook.has_value());
   EXPECT_EQ(outlook->issued_, sys_days {year {2030} / 9 / 1} + 5h + 30min);
   ASSERT_EQ(outlook->areas_.size(), 3u);
   // The highest chance on top, the places above all
   EXPECT_EQ(outlook->areas_[0].name_,
             "Atlantic 2: 40% chance of a storm in 7 days, 10% in 2 days");
   EXPECT_NE(outlook->areas_[0].fill_, outlook->areas_[1].fill_);
   EXPECT_EQ(outlook->areas_[2].symbol_, "X");
   EXPECT_FALSE(outlook->areas_[2].legend_);

   const auto none = ParseGenesisOutlook(MakeZip(
      {{.name_ = "gtwo_areas_203009010530", .type_ = kPolygon_}}));
   ASSERT_TRUE(none.has_value());
   EXPECT_TRUE(none->empty());
   EXPECT_FALSE(none->note_.empty());
}

TEST(TropicsTest, ActiveStorms)
{
   const auto none = ParseActiveStorms(R"({"activeStorms": []})");
   ASSERT_TRUE(none.has_value());
   EXPECT_TRUE(none->empty());

   const std::string url    = "https://www.nhc.noaa.gov/gis/forecast/archive/";
   const auto        storms = ParseActiveStorms(
      R"({"activeStorms": [
         {"id": "al092030",
          "trackCone": {"zipFile": ")" +
      url + R"(al092030_5day_011.zip"},
          "forecastWindRadiiGIS": {"zipFile": ")" +
      url + R"(al092030_fcst_011.zip"}},
         {"id": "ep032030",
          "trackCone": {"zipFile": ")" +
      url + R"(ep032030_5day_002.zip"},
          "forecastWindRadiiGIS": null},
         {"id": "ep042030", "trackCone": null},
         {"id": "ep052030",
          "trackCone": {"zipFile": "https://example.com/a.zip"}}]})");
   ASSERT_TRUE(storms.has_value());
   ASSERT_EQ(storms->size(), 2u);
   EXPECT_EQ((*storms)[0].coneUrl_, url + "al092030_5day_011.zip");
   EXPECT_EQ((*storms)[0].windUrl_, url + "al092030_fcst_011.zip");
   EXPECT_TRUE((*storms)[1].windUrl_.empty());

   EXPECT_FALSE(ParseActiveStorms("not json").has_value());
   EXPECT_FALSE(ParseActiveStorms("{}").has_value());
}

TEST(TropicsTest, ListOfStorms)
{
   const std::string list =
      "      ONE, AL, L,  ,  ,  ,  , 09, 2030, HU, O, 2030090100, "
      "2030090800, , , , , , , , AL092030\n"
      "      TWO, EP, E,  ,  ,  ,  , 03, 2030, TS, O, 2030090500, "
      "9999999999, , , , , , , , EP032030\n"
      "   INVEST, AL, L,  ,  ,  ,  , 90, 2030, DB, O, 2030090100, "
      "2030090800, , , , , , , , AL902030\n"
      "    THREE, WP, W,  ,  ,  ,  , 09, 2030, HU, O, 2030090100, "
      "2030090800, , , , , , , , WP092030\n"
      "     FOUR, AL, L,  ,  ,  ,  , 10, 2030, HU, O, 2030100100, "
      "2030090800, , , , , , , , AL102030\n"
      "nonsense\n";
   const auto getIds = [&](TimePoint time)
   {
      std::vector<std::string> ids {};
      for (const auto& storm : FindListedStorms(list, time))
      {
         ids.push_back(storm.id_);
      }
      return ids;
   };
   const auto september = sys_days {year {2030} / 9 / 1};
   using Ids            = std::vector<std::string>;
   EXPECT_EQ(getIds(september - 48h), Ids {});
   EXPECT_EQ(getIds(september + 48h), Ids {"al092030"});
   EXPECT_EQ(getIds(september + 24h * 6), (Ids {"al092030", "ep032030"}));
   EXPECT_EQ(getIds(september + 24h * 9), Ids {"ep032030"});
   // The end cannot be right
   EXPECT_EQ(getIds(september + 24h * 50), Ids {"al102030"});
   EXPECT_EQ(getIds(september + 24h * 90), Ids {});
}

} // namespace scwx::outlook
