#include <scwx/outlook/bulletins.hpp>
#include <scwx/outlook/geo_shapes.hpp>
#include <scwx/outlook/outlook.hpp>

#include <gtest/gtest.h>

#include <set>

namespace scwx::outlook
{

using namespace std::chrono_literals;
using std::chrono::sys_days;
using std::chrono::year;

static constexpr auto kDay_ = sys_days {year {2024} / 5 / 6};

static std::string MakeSpcFeature(const std::string& label,
                                  const std::string& geometry)
{
   return R"({"type":"Feature","geometry":)" + geometry +
          R"(,"properties":{"VALID_ISO":"2024-05-06T20:00:00+00:00",)"
          R"("EXPIRE_ISO":"2024-05-07T12:00:00+00:00",)"
          R"("ISSUE_ISO":"2024-05-06T19:43:00+00:00","LABEL":")" +
          label + R"("}})";
}

static std::string MakeSquare(int from, int to)
{
   const auto a = std::to_string(from);
   const auto b = std::to_string(to);
   return R"({"type":"Polygon","coordinates":[[[-)" + b + "," + a + "],[-" + a +
          "," + a + "],[-" + a + "," + b + "],[-" + b + "," + b + "],[-" + b +
          "," + a + "]]]}";
}

static std::string MakeCollection(const std::vector<std::string>& features)
{
   std::string text = R"({"type":"FeatureCollection","features":[)";
   for (std::size_t i = 0; i < features.size(); ++i)
   {
      text += (i > 0 ? "," : "") + features[i];
   }
   return text + "]}";
}

TEST(OutlookTest, SpcAreasInOrder)
{
   // Out of order on purpose
   const auto outlook =
      ParseSpcOutlook(MakeCollection({MakeSpcFeature("CIG1", MakeSquare(20, 80)),
                                      MakeSpcFeature("0.30", MakeSquare(40, 60)),
                                      MakeSpcFeature("0.02", MakeSquare(10, 90)),
                                      MakeSpcFeature("0.10", MakeSquare(30, 70))}),
                      Hazard::Tornado);
   ASSERT_TRUE(outlook.has_value());
   ASSERT_EQ(outlook->areas_.size(), 4u);
   EXPECT_EQ(outlook->areas_[0].label_, "2%");
   EXPECT_EQ(outlook->areas_[0].name_, "2% chance of a tornado");
   EXPECT_EQ(outlook->areas_[2].label_, "30%");
   EXPECT_EQ(outlook->areas_[3].label_, "CIG1");
   EXPECT_GT(outlook->areas_[3].hatch_, 0);
   EXPECT_EQ(outlook->issued_, kDay_ + 19h + 43min);
   EXPECT_EQ(outlook->begin_, kDay_ + 20h);
   EXPECT_EQ(outlook->end_, kDay_ + 36h);

   const auto middle = FindAreas(*outlook, {50.0, -50.0});
   ASSERT_NE(middle.area_, nullptr);
   ASSERT_NE(middle.hatched_, nullptr);
   EXPECT_EQ(middle.area_->label_, "30%");
   const auto edge = FindAreas(*outlook, {15.0, -50.0});
   ASSERT_NE(edge.area_, nullptr);
   EXPECT_EQ(edge.area_->label_, "2%");
   EXPECT_EQ(edge.hatched_, nullptr);
   EXPECT_EQ(FindAreas(*outlook, {5.0, -50.0}).area_, nullptr);
}

TEST(OutlookTest, SpcWithoutRisk)
{
   const auto outlook = ParseSpcOutlook(
      MakeCollection({MakeSpcFeature(
         "Less Than 2% All Areas",
         R"({"type":"GeometryCollection","geometries":[]})")}),
      Hazard::Tornado);
   ASSERT_TRUE(outlook.has_value());
   EXPECT_TRUE(outlook->empty());
   EXPECT_EQ(outlook->note_, "Less Than 2% All Areas");
   EXPECT_EQ(outlook->end_, kDay_ + 36h);
}

TEST(OutlookTest, NewKindOfRiskIsNotLeftOut)
{
   const auto outlook = ParseSpcOutlook(
      MakeCollection({MakeSpcFeature("EXTREME", MakeSquare(20, 40)),
                      MakeSpcFeature("HIGH", MakeSquare(20, 40))}),
      Hazard::Category);
   ASSERT_TRUE(outlook.has_value());
   ASSERT_EQ(outlook->areas_.size(), 2u);
   EXPECT_EQ(outlook->areas_[1].label_, "EXTREME");
   EXPECT_FALSE(outlook->areas_[1].fill_.empty());
}

TEST(OutlookTest, BadText)
{
   EXPECT_FALSE(ParseSpcOutlook("", Hazard::Category).has_value());
   EXPECT_FALSE(ParseSpcOutlook("<html>", Hazard::Category).has_value());
   EXPECT_FALSE(ParseSpcOutlook("[1, 2]", Hazard::Category).has_value());
   // No time at all
   EXPECT_FALSE(
      ParseSpcOutlook(MakeCollection({}), Hazard::Category).has_value());
   EXPECT_FALSE(ParseWatches("{}").has_value());
   // Broken shapes are left out
   const auto features = ParseFeatures(MakeCollection(
      {R"({"properties":{},"geometry":{"type":"Polygon","coordinates":[[[1]]]}})",
       R"({"properties":{},"geometry":{"type":"Polygon","coordinates":7}})",
       R"({"properties":{},"geometry":{"type":"Point","coordinates":[1,200]}})",
       R"({"properties":{},"geometry":null})",
       R"({"properties":7})"}));
   ASSERT_TRUE(features.has_value());
   ASSERT_EQ(features->size(), 4u);
   for (const Feature& feature : *features)
   {
      EXPECT_TRUE(feature.shapes_.empty());
   }
}

TEST(OutlookTest, HolesAreOutside)
{
   const auto features = ParseFeatures(MakeCollection(
      {R"({"properties":{},"geometry":{"type":"MultiPolygon","coordinates":[[)"
       R"([[0,0],[10,0],[10,10],[0,10],[0,0]],)"
       R"([[4,4],[6,4],[6,6],[4,6],[4,4]]]]}})"}));
   ASSERT_TRUE(features.has_value());
   ASSERT_EQ(features->front().shapes_.size(), 1u);
   const Shape& shape = features->front().shapes_.front();
   EXPECT_TRUE(IsInside(shape, {2.0, 2.0}));
   EXPECT_FALSE(IsInside(shape, {5.0, 5.0}));
   EXPECT_FALSE(IsInside(shape, {12.0, 5.0}));
}

TEST(OutlookTest, ArchiveFileHasEveryHazard)
{
   const auto make = [](const std::string& category, const std::string& level)
   {
      return R"({"type":"Feature","geometry":)" + MakeSquare(20, 40) +
             R"(,"properties":{"issue":"2024-05-06T20:00:00Z",)"
             R"("product_issue":"2024-05-06T19:43:00Z",)"
             R"("expire":"2024-05-07T12:00:00Z","threshold":")" +
             level + R"(","category":")" + category + R"("}})";
   };
   const std::string text = MakeCollection({make("CATEGORICAL", "HIGH"),
                                            make("TORNADO", "SIGN"),
                                            make("TORNADO", "0.30"),
                                            make("HAIL", "0.45")});

   const auto tornado = ParseIemOutlook(text, Hazard::Tornado);
   ASSERT_TRUE(tornado.has_value());
   ASSERT_EQ(tornado->areas_.size(), 2u);
   EXPECT_EQ(tornado->areas_[0].label_, "30%");
   EXPECT_EQ(tornado->areas_[1].hatch_, 1);
   EXPECT_EQ(tornado->issued_, kDay_ + 19h + 43min);

   const auto wind = ParseIemOutlook(text, Hazard::Wind);
   ASSERT_TRUE(wind.has_value());
   EXPECT_TRUE(wind->empty());
   EXPECT_EQ(wind->end_, kDay_ + 36h);
}

TEST(OutlookTest, ArchiveIssuances)
{
   using I = ArchiveIssuance;
   // The evening of the outbreak: the 20Z one, and older ones as a fallback
   auto day1 = GetArchiveIssuances(1, kDay_ + 23h);
   ASSERT_GE(day1.size(), 4u);
   EXPECT_EQ(day1.front(), (I {"2024-05-06", 20}));
   EXPECT_EQ(day1[1], (I {"2024-05-06", 16}));
   EXPECT_EQ(day1[3], (I {"2024-05-06", 6}));
   // The 01Z one still belongs to the day before
   day1 = GetArchiveIssuances(1, kDay_ + 26h);
   EXPECT_EQ(day1.front(), (I {"2024-05-06", 1}));
   EXPECT_EQ(day1[1], (I {"2024-05-06", 20}));
   // Before the first one of the day
   day1 = GetArchiveIssuances(1, kDay_ + 3h);
   EXPECT_EQ(day1.front(), (I {"2024-05-05", 1}));

   EXPECT_EQ(GetArchiveIssuances(2, kDay_ + 18h).front(),
             (I {"2024-05-07", 17}));
   EXPECT_EQ(GetArchiveIssuances(4, kDay_ + 12h).front(),
             (I {"2024-05-09", 10}));
}

TEST(OutlookTest, Products)
{
   std::set<std::string> ids {};
   for (const Product& product : GetProducts())
   {
      EXPECT_TRUE(ids.insert(product.id_).second) << product.id_;
      EXPECT_FALSE(product.name_.empty());
      EXPECT_FALSE(product.period_.empty());
   }
   EXPECT_EQ(GetProduct("spc2torn").hazard_, Hazard::Tornado);
   EXPECT_EQ(GetProduct("nonsense").id_, GetProducts().front().id_);
}

TEST(BulletinTest, WatchesAndDiscussions)
{
   const std::string square = MakeSquare(20, 40);

   const auto watches = ParseWatches(MakeCollection(
      {R"({"geometry":)" + square +
          R"(,"properties":{"sel":"SEL9","utc_issued":"2024-05-06T19:00:00Z",)"
          R"("utc_expired":"2024-05-07T06:52:00Z","type":"TOR","num":189}})",
       R"({"geometry":)" + square +
          R"(,"properties":{"sel":"SEL8","utc_issued":"2024-05-06T17:15:00Z",)"
          R"("utc_expired":"2024-05-07T01:04:00Z","type":"SVR","num":188}})"}));
   ASSERT_TRUE(watches.has_value());
   ASSERT_EQ(watches->size(), 2u);
   EXPECT_EQ(GetBulletinName(watches->at(0)), "Severe Thunderstorm Watch 188");
   EXPECT_EQ(GetBulletinName(watches->at(1)), "Tornado Watch 189");
   EXPECT_EQ(watches->at(1).begin_, kDay_ + 19h);

   const auto discussions = ParseDiscussions(MakeCollection(
      {R"({"geometry":)" + square +
       R"(,"properties":{"product_id":"202405070036-KWNS-ACUS11-SWOMCD",)"
       R"("num":662,"issue":"2024-05-07T00:36:00Z",)"
       R"("expire":"2024-05-07T02:30:00Z","watch_confidence":95.0,)"
       R"("concerning":"SEVERE POTENTIAL...TORNADO WATCH LIKELY"}})",
       R"({"geometry":)" + square +
          R"(,"properties":{"product_id":"x","num":663,"concerning":null,)"
          R"("watch_confidence":null}})"}));
   ASSERT_TRUE(discussions.has_value());
   ASSERT_EQ(discussions->size(), 2u);
   EXPECT_EQ(discussions->at(0).concerning_,
             "Severe potential, tornado watch likely");
   EXPECT_EQ(discussions->at(0).watchChance_, 95);
   EXPECT_FALSE(discussions->at(1).watchChance_.has_value());
}

} // namespace scwx::outlook
