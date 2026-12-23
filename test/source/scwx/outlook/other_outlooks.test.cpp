#include <scwx/outlook/climate_outlook.hpp>
#include <scwx/outlook/rain_outlook.hpp>
#include <scwx/outlook/shapefile.hpp>
#include <scwx/zip/zip_stream_writer.hpp>

#include <gtest/gtest.h>

#include <bit>
#include <sstream>

namespace scwx::outlook
{

using namespace std::chrono_literals;
using std::chrono::sys_days;
using std::chrono::year;

namespace
{

const std::string kSquare_ {
   R"({"type":"Polygon","coordinates":[[[-90,30],[-80,30],[-80,40],[-90,40],[-90,30]]]})"};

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

using Points = std::vector<std::pair<double, double>>; // Longitude, latitude

std::string MakePolygon(const std::vector<Points>& rings)
{
   std::string text {};
   Append<std::int32_t>(text, 5);
   text.append(32, '\0'); // The box around it
   Append<std::int32_t>(text, static_cast<std::int32_t>(rings.size()));
   std::int32_t count = 0;
   std::string  starts {};
   std::string  points {};
   for (const Points& ring : rings)
   {
      Append<std::int32_t>(starts, count);
      for (const auto& [longitude, latitude] : ring)
      {
         Append(points, longitude);
         Append(points, latitude);
         ++count;
      }
   }
   Append(text, count);
   return text + starts + points;
}

std::string MakeShapeFile(const std::vector<std::string>& records)
{
   std::string  text(100, '\0');
   std::int32_t number = 1;
   for (const std::string& record : records)
   {
      Append<std::int32_t>(text, number++, true);
      Append<std::int32_t>(
         text, static_cast<std::int32_t>(record.size() / 2), true);
      text += record;
   }
   return text;
}

/** Each row is the time of issue and the risk. */
std::string
MakeTable(const std::vector<std::pair<std::string, std::string>>& rows)
{
   const std::vector<std::pair<std::string, char>> fields {
      {"ISSUE", 12}, {"EXPIRE", 12}, {"PRODISS", 12}, {"THRESHOLD", 4}};

   std::string text(4, '\0');
   Append<std::uint32_t>(text, static_cast<std::uint32_t>(rows.size()));
   Append<std::uint16_t>(text,
                         static_cast<std::uint16_t>(33 + 32 * fields.size()));
   Append<std::uint16_t>(text, 41);
   text.append(20, '\0');
   for (const auto& [name, width] : fields)
   {
      std::string field = name;
      field.resize(32, '\0');
      field[11] = 'C';
      field[16] = width;
      text += field;
   }
   text += '\r';
   for (const auto& [issued, risk] : rows)
   {
      std::string padded = risk;
      padded.resize(4, ' ');
      text += " 202409261600202409271200" + issued + padded;
   }
   return text;
}

std::string MakeZip(const std::string& shapes, const std::string& table)
{
   std::stringstream    stream {};
   zip::ZipStreamWriter writer {stream};
   writer.AddFile("a.shp", shapes);
   writer.AddFile("a.dbf", table);
   writer.Close();
   return stream.str();
}

// The outside clockwise, and a hole the other way
const Points kOutside_ {
   {-90, 30}, {-90, 40}, {-80, 40}, {-80, 30}, {-90, 30}};
const Points kHole_ {{-86, 34}, {-84, 34}, {-84, 36}, {-86, 36}, {-86, 34}};

std::string MakeNoShape()
{
   std::string text {};
   Append<std::int32_t>(text, 0);
   return text;
}

} // namespace

TEST(RainOutlookTest, Latest)
{
   const auto make = [](int risk, const std::string& geometry)
   {
      return R"({"type":"Feature","properties":{"dn":)" + std::to_string(risk) +
             R"(,"ISSUE_TIME":"2026-12-23 07:35:00",)"
             R"("START_TIME":"2026-12-23 12:00:00",)"
             R"("END_TIME":"2026-12-24 12:00:00"},"geometry":)" +
             geometry + "}";
   };
   const auto outlook = ParseWpcOutlook(
      R"({"type":"FeatureCollection","features":[)" + make(3, kSquare_) + "," +
      make(1, kSquare_) + "," + make(1, kSquare_) + "]}");
   ASSERT_TRUE(outlook.has_value());
   ASSERT_EQ(outlook->areas_.size(), 2u);
   EXPECT_EQ(outlook->areas_[0].label_, "MRGL");
   EXPECT_EQ(outlook->areas_[0].shapes_.size(), 2u);
   EXPECT_EQ(outlook->areas_[1].label_, "MDT");
   EXPECT_EQ(outlook->issued_, sys_days {year {2026} / 12 / 23} + 7h + 35min);
   EXPECT_EQ(outlook->end_, sys_days {year {2026} / 12 / 24} + 12h);

   const auto nothing =
      ParseWpcOutlook(R"({"type":"FeatureCollection","features":[)" +
                      make(0, R"({"type":"Point","coordinates":[-1,1]})") +
                      "]}");
   ASSERT_TRUE(nothing.has_value());
   EXPECT_TRUE(nothing->empty());
   EXPECT_FALSE(nothing->note_.empty());

   EXPECT_FALSE(ParseWpcOutlook("<html>").has_value());
}

TEST(RainOutlookTest, PastTakesTheLastOneBefore)
{
   const std::string zip = MakeZip(
      MakeShapeFile({MakePolygon({kOutside_}),
                     MakePolygon({kOutside_, kHole_}),
                     MakePolygon({kOutside_}),
                     MakePolygon({kOutside_})}),
      MakeTable({{"202409260800", "MRGL"},
                 {"202409261515", "HIGH"},
                 {"202409261515", "MRGL"},
                 {"202409262100", "SLGT"}}));

   const auto day     = sys_days {year {2024} / 9 / 26};
   const auto outlook = ParsePastWpcOutlook(zip, day + 18h);
   ASSERT_TRUE(outlook.has_value());
   EXPECT_EQ(outlook->issued_, day + 15h + 15min);
   EXPECT_EQ(outlook->begin_, day + 16h);
   ASSERT_EQ(outlook->areas_.size(), 2u);
   EXPECT_EQ(outlook->areas_[1].label_, "HIGH");

   // The hole belongs to the high risk
   EXPECT_EQ(FindAreas(*outlook, {35.0, -85.0}).area_->label_, "MRGL");
   EXPECT_EQ(FindAreas(*outlook, {32.0, -85.0}).area_->label_, "HIGH");

   const auto early = ParsePastWpcOutlook(zip, day + 1h);
   ASSERT_TRUE(early.has_value());
   EXPECT_EQ(early->end_, TimePoint {});
}

TEST(RainOutlookTest, PastWithoutRisk)
{
   const auto outlook =
      ParsePastWpcOutlook(MakeZip(MakeShapeFile({MakeNoShape()}),
                                  MakeTable({{"202409260800", ""}})),
                          sys_days {year {2024} / 9 / 26} + 18h);
   ASSERT_TRUE(outlook.has_value());
   EXPECT_TRUE(outlook->empty());
   EXPECT_FALSE(outlook->note_.empty());
   EXPECT_NE(outlook->end_, TimePoint {});
}

TEST(ShapefileTest, DamagedFiles)
{
   EXPECT_FALSE(ReadZippedShapefile("ERROR: no results").has_value());
   EXPECT_FALSE(ReadZippedShapefile("").has_value());

   const std::string shapes = MakeShapeFile({MakePolygon({kOutside_, kHole_})});
   const std::string table  = MakeTable({{"202409260800", "MRGL"}});
   for (std::size_t size = 0; size < shapes.size(); size += 7)
   {
      const auto features =
         ReadZippedShapefile(MakeZip(shapes.substr(0, size), table));
      EXPECT_TRUE(!features.has_value() || features->size() == 1u);
   }
   for (std::size_t size = 0; size < table.size(); size += 7)
   {
      const auto features =
         ReadZippedShapefile(MakeZip(shapes, table.substr(0, size)));
      EXPECT_FALSE(features.has_value());
   }

   // Counts that are far too high
   std::string wrong = shapes;
   wrong.replace(100 + 8 + 36, 8, "\xFF\xFF\xFF\xFF\xFF\xFF\xFF\xFF");
   const auto features = ReadZippedShapefile(MakeZip(wrong, table));
   ASSERT_TRUE(features.has_value());
   EXPECT_TRUE(features->front().shapes_.empty());
}

TEST(ClimateOutlookTest, Days)
{
   const auto make = [](const std::string& category, int chance)
   {
      return R"({"type":"Feature","properties":{"cat":")" + category +
             R"(","prob":)" + std::to_string(chance) +
             R"(,"fcst_date":1797897600000,"start_date":1798416000000,)"
             R"("end_date":1798761600000},"geometry":)" +
             kSquare_ + "}";
   };
   const std::string text = R"({"type":"FeatureCollection","features":[)" +
                            make("Above", 60) + "," + make("Normal", 36) + "," +
                            make("Below", 33) + "," + make("Above", 90) + "]}";

   const auto outlook = ParseCpcOutlook(text, Hazard::Temperature);
   ASSERT_TRUE(outlook.has_value());
   EXPECT_EQ(outlook->period_, "Dec 28, 2026 to Jan 1, 2027");
   EXPECT_EQ(outlook->issued_, sys_days {year {2026} / 12 / 22});
   EXPECT_EQ(outlook->end_, sys_days {year {2027} / 1 / 2});
   ASSERT_EQ(outlook->areas_.size(), 4u);
   EXPECT_EQ(outlook->areas_[0].name_, "Near normal");
   EXPECT_EQ(outlook->areas_[1].name_, "Colder, 33 to 40% chance");
   EXPECT_EQ(outlook->areas_[2].name_, "Warmer, 60 to 70% chance");
   EXPECT_EQ(outlook->areas_[3].name_, "Warmer, over 90% chance");

   const auto rain = ParseCpcOutlook(text, Hazard::Precipitation);
   ASSERT_TRUE(rain.has_value());
   EXPECT_EQ(rain->areas_[1].name_, "Drier, 33 to 40% chance");
   EXPECT_NE(rain->areas_[1].fill_, outlook->areas_[1].fill_);

   EXPECT_FALSE(ParseCpcOutlook(R"({"error":{"code":500}})", Hazard::Temperature)
                   .has_value());
}

TEST(ClimateOutlookTest, Seasons)
{
   EXPECT_EQ(GetSeasonName("JFM 2027"), "Jan to Mar 2027");
   EXPECT_EQ(GetSeasonName("NDJ 2027-2028"), "Nov to Jan 2027-2028");
   EXPECT_EQ(GetSeasonName("Jan 2027"), "Jan 2027");
   EXPECT_EQ(GetSeasonName(""), "");
}

} // namespace scwx::outlook
