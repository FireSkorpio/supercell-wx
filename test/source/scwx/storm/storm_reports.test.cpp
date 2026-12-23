#include <scwx/storm/storm_reports.hpp>
#include <scwx/util/time.hpp>

#include <gtest/gtest.h>

namespace scwx::storm
{

// Made up, in the form the Iowa Environmental Mesonet sends
static const std::string kText_ {R"({"type":"FeatureCollection","features":[
{"type":"Feature","properties":{"wfo":"ABC","type":"H","typetext":"HAIL",
 "valid":"2024-05-07T02:40:00Z","magnitude":"1.75","magf":1.75,"qualifier":"E",
 "unit":"Inch","city":"3 SE Sampleton","county":"Sample","st":"OK",
 "source":"Public","lat":35.85,"lon":-97.39,"remark":"&&"}},
{"type":"Feature","properties":{"wfo":"ABC","type":"T","typetext":"TORNADO",
 "valid":"2024-05-07T02:24:00Z","magnitude":"","magf":null,"qualifier":null,
 "unit":null,"city":"2 E Sampleton","county":"Sample","st":"OK",
 "source":"Trained Spotter","lat":36.41,"lon":-96.36,"remark":" Seen. "}},
{"type":"Feature","properties":{"wfo":"ABC","type":"T","typetext":"TORNADO",
 "valid":"2024-05-07T02:24:00Z","magnitude":"","magf":null,"qualifier":null,
 "unit":null,"city":"2 E Sampleton","county":"Sample","st":"OK",
 "source":"Trained Spotter","lat":36.41,"lon":-96.36,"remark":" Seen. "}},
{"type":"Feature","properties":{"typetext":"TSTM WND GST","magnitude":"59",
 "qualifier":"M","unit":"MPH","valid":"2024-05-07T02:50:00Z","lat":36,"lon":-97}},
{"type":"Feature","properties":{"typetext":"TSTM WND DMG",
 "valid":"2024-05-07T02:51:00Z","lat":36.0,"lon":-97.0}},
{"type":"Feature","properties":{"typetext":"NON-TSTM WND GST",
 "valid":"2024-05-07T02:52:00Z","lat":36.0,"lon":-97.0}},
{"type":"Feature","properties":{"typetext":"FLASH FLOOD",
 "valid":"2024-05-07T02:53:00Z","lat":36.0,"lon":-97.0}},
{"type":"Feature","properties":{"typetext":"LANDSPOUT",
 "valid":"2024-05-07T02:54:00Z","lat":36.0,"lon":-97.0}},
{"type":"Feature","properties":{"typetext":"HAIL","valid":"soon",
 "lat":36.0,"lon":-97.0}},
{"type":"Feature","properties":{"typetext":"HAIL",
 "valid":"2024-05-07T02:55:00Z","lat":null,"lon":-97.0}},
{"type":"Feature"}, 5]})"};

TEST(StormReportsTest, Parse)
{
   const auto reports = ParseStormReports(kText_);
   ASSERT_TRUE(reports.has_value());
   // One was there twice, and four are broken
   ASSERT_EQ(reports->size(), 7u);

   const StormReport& tornado = reports->at(0); // Oldest first
   EXPECT_EQ(tornado.type_, StormReportType::Tornado);
   EXPECT_EQ(tornado.remark_, "Seen.");
   EXPECT_EQ(GetStormReportSummary(tornado), "Tornado");
   EXPECT_EQ(tornado.time_,
             scwx::util::TryParseDateTime<std::chrono::seconds>(
                "%Y-%m-%dT%H:%M:%SZ", "2024-05-07T02:24:00Z"));

   const StormReport& hail = reports->at(1);
   EXPECT_EQ(hail.type_, StormReportType::Hail);
   EXPECT_EQ(hail.place_, "3 SE Sampleton");
   EXPECT_TRUE(hail.remark_.empty());
   EXPECT_DOUBLE_EQ(hail.position_.longitude_, -97.39);
   EXPECT_EQ(GetStormReportSummary(hail), "Hail 1.75 in, estimated");

   EXPECT_EQ(reports->at(2).type_, StormReportType::Wind);
   EXPECT_EQ(GetStormReportSummary(reports->at(2)), "Wind gust 59 mph");
   EXPECT_EQ(reports->at(3).type_, StormReportType::WindDamage);
   EXPECT_EQ(reports->at(4).type_, StormReportType::Other);
   EXPECT_EQ(GetStormReportSummary(reports->at(4)), "Non-tstm wnd gst");
   EXPECT_EQ(reports->at(5).type_, StormReportType::Flood);
   EXPECT_EQ(reports->at(6).type_, StormReportType::Funnel);
}

TEST(StormReportsTest, NotAList)
{
   EXPECT_FALSE(ParseStormReports("").has_value());
   EXPECT_FALSE(ParseStormReports("<html>").has_value());
   EXPECT_FALSE(ParseStormReports("{}").has_value());
   EXPECT_TRUE(ParseStormReports(R"({"features":[]})")->empty());
}

} // namespace scwx::storm
