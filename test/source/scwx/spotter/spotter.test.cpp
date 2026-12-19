#include <scwx/spotter/spotter_network_provider.hpp>
#include <scwx/spotter/spotter_tracker.hpp>

#include <gtest/gtest.h>

namespace scwx::spotter
{

using namespace std::chrono_literals;

// Every person here is made up

TEST(SpotterNetworkProviderTest, ParsePositions)
{
   const auto positions = SpotterNetworkProvider::ParsePositions(R"({
      "positions": [
         {"lat": "35.3395000", "lon": "-97.4867000", "dir": "270", "gps": "1",
          "unix": "1797452832", "first": "Jane", "last": "Spotter ",
          "marker": "10001", "phone": null},
         {"lat": 30.5, "lon": -84.25, "dir": -1, "gps": 0,
          "unix": 1797452833, "first": "Sam", "last": null, "marker": 10002},
         {"lat": "30.6", "lon": "-84.3", "dir": "0", "gps": "1",
          "unix": "1797452834", "first": "Pat", "last": "Parked",
          "marker": "10003"}
      ]})");

   ASSERT_TRUE(positions.has_value());
   ASSERT_EQ(positions->size(), 3u);

   EXPECT_EQ(positions->at(0).marker_, "10001");
   EXPECT_EQ(positions->at(0).name_, "Jane Spotter");
   EXPECT_DOUBLE_EQ(positions->at(0).latitude_, 35.3395);
   EXPECT_DOUBLE_EQ(positions->at(0).longitude_, -97.4867);
   EXPECT_EQ(positions->at(0).time_, TimePoint {1797452832s});
   EXPECT_EQ(positions->at(0).heading_, 270.0);
   EXPECT_TRUE(positions->at(0).gps_);

   EXPECT_EQ(positions->at(1).marker_, "10002");
   EXPECT_EQ(positions->at(1).name_, "Sam");
   EXPECT_FALSE(positions->at(1).heading_.has_value());
   EXPECT_FALSE(positions->at(1).gps_);

   EXPECT_FALSE(positions->at(2).heading_.has_value());
}

TEST(SpotterNetworkProviderTest, SkipsUnusablePositions)
{
   const auto positions = SpotterNetworkProvider::ParsePositions(R"({
      "positions": [
         {"lat": "", "lon": "-97.4", "unix": "1797452832", "marker": "1"},
         {"lat": "91", "lon": "-97.4", "unix": "1797452832", "marker": "2"},
         {"lat": "0.0", "lon": "0.0", "unix": "1797452832", "marker": "3"},
         {"lat": "35", "lon": "-97.4", "unix": null, "marker": "4"},
         {"lat": "35", "lon": "-97.4", "unix": "1797452832"},
         {"lat": "35x", "lon": "-97.4", "unix": "1797452832", "marker": "6"},
         null,
         {"lat": "35", "lon": "-97.4", "unix": "1797452832", "marker": "8"}
      ]})");

   ASSERT_TRUE(positions.has_value());
   ASSERT_EQ(positions->size(), 1u);
   EXPECT_EQ(positions->at(0).marker_, "8");
}

TEST(SpotterNetworkProviderTest, RejectsOtherAnswers)
{
   // A failure must not look like an empty map
   EXPECT_FALSE(SpotterNetworkProvider::ParsePositions("").has_value());
   EXPECT_FALSE(
      SpotterNetworkProvider::ParsePositions("<html></html>").has_value());
   EXPECT_FALSE(SpotterNetworkProvider::ParsePositions("[]").has_value());
   EXPECT_FALSE(SpotterNetworkProvider::ParseReports("{}").has_value());

   const auto none = SpotterNetworkProvider::ParseReports(R"({"reports":[]})");
   ASSERT_TRUE(none.has_value());
   EXPECT_TRUE(none->empty());
}

TEST(SpotterNetworkProviderTest, ParseReports)
{
   const auto reports = SpotterNetworkProvider::ParseReports(R"({
      "reports": [
         {"report": "72700", "first": "Jane", "last": "Spotter",
          "marker": "10001", "unix": "1797452834", "lat": "35.3395",
          "lon": "-97.4867", "city1": "0 miles ENE of EXAMPLE, OK",
          "tornado": "0", "hail": "1", "hailsize": "1.75", "windspeed": "0",
          "narrative": "Golf ball hail."},
         {"report": "72701", "marker": "10001", "unix": "1797452835",
          "lat": "35.3", "lon": "-97.4", "wind": "1", "windspeed": "62",
          "windmeasure": "1", "damage": "1"},
         {"report": "72702", "marker": "10001", "unix": "1797452836",
          "lat": "35.3", "lon": "-97.4", "hail": "1", "hailsize": "-1"},
         {"report": "72703", "marker": "10001", "unix": "1797452837",
          "lat": "35.3", "lon": "-97.4", "tornado": "1", "hail": "1"},
         {"report": "72704", "marker": "10001", "unix": "1797452838",
          "lat": "35.3", "lon": "-97.4", "other": "1"}
      ]})");

   ASSERT_TRUE(reports.has_value());
   ASSERT_EQ(reports->size(), 5u);

   EXPECT_EQ(reports->at(0).name_, "Jane Spotter");
   EXPECT_EQ(reports->at(0).place_, "0 miles ENE of EXAMPLE, OK");
   EXPECT_EQ(reports->at(0).narrative_, "Golf ball hail.");
   EXPECT_FALSE(reports->at(0).windMph_.has_value());
   EXPECT_EQ(GetReportSummary(reports->at(0)), "Hail 1.75 in");
   EXPECT_EQ(GetReportSummary(reports->at(1)), "Wind 62 mph measured");
   EXPECT_TRUE(reports->at(1).damage_);
   EXPECT_EQ(GetReportSummary(reports->at(2)), "Hail over 4.5 in");
   EXPECT_EQ(reports->at(3).type_, ReportType::Tornado);
   EXPECT_EQ(GetReportSummary(reports->at(4)), "Damage");
}

static Position
MakePosition(const std::string& marker, double latitude, TimePoint time)
{
   return {.marker_    = marker,
           .name_      = "Test",
           .latitude_  = latitude,
           .longitude_ = -97.0,
           .time_      = time,
           .heading_   = std::nullopt,
           .gps_       = true};
}

// One degree of latitude on the sphere used for distances
static constexpr double kMilesPerDegree_ = 69.0934;

TEST(SpotterTrackerTest, WorksOutMotion)
{
   const TimePoint start {1797452832s};
   SpotterTracker  tracker {};

   tracker.Update({MakePosition("1", 35.0, start)}, start);
   ASSERT_NE(tracker.Find("1"), nullptr);
   EXPECT_FALSE(tracker.Find("1")->speedMph_.has_value());

   // North at 60 mph for one minute
   const double oneMile = 1.0 / kMilesPerDegree_;
   tracker.Update({MakePosition("1", 35.0 + oneMile, start + 1min)},
                  start + 1min);

   const Chaser* chaser = tracker.Find("1");
   ASSERT_EQ(chaser->track_.size(), 2u);
   ASSERT_TRUE(chaser->speedMph_.has_value());
   EXPECT_NEAR(*chaser->speedMph_, 60.0, 0.1);
   ASSERT_TRUE(chaser->heading_.has_value());
   EXPECT_NEAR(*chaser->heading_, 0.0, 0.01);

   // The same position again changes nothing
   tracker.Update({MakePosition("1", 35.0 + oneMile, start + 1min)},
                  start + 2min);
   EXPECT_EQ(tracker.Find("1")->track_.size(), 2u);
   EXPECT_TRUE(tracker.Find("1")->speedMph_.has_value());

   // Parked
   tracker.Update({MakePosition("1", 35.0 + oneMile, start + 3min)},
                  start + 3min);
   ASSERT_TRUE(tracker.Find("1")->speedMph_.has_value());
   EXPECT_NEAR(*tracker.Find("1")->speedMph_, 0.0, 0.01);
   EXPECT_FALSE(tracker.Find("1")->heading_.has_value());
}

TEST(SpotterTrackerTest, NoSpeedFromPoorData)
{
   const TimePoint start {1797452832s};
   SpotterTracker  tracker {};

   tracker.Update({MakePosition("gap", 35.0, start),
                   MakePosition("quick", 35.0, start),
                   MakePosition("jump", 35.0, start)},
                  start);
   tracker.Update({MakePosition("gap", 35.5, start + 1h),
                   MakePosition("quick", 35.001, start + 10s),
                   MakePosition("jump", 45.0, start + 1min)},
                  start + 1h);

   EXPECT_FALSE(tracker.Find("gap")->speedMph_.has_value());
   EXPECT_FALSE(tracker.Find("quick")->speedMph_.has_value());
   EXPECT_FALSE(tracker.Find("jump")->speedMph_.has_value());
}

TEST(SpotterTrackerTest, DropsOldData)
{
   const TimePoint start {1797452832s};
   SpotterTracker  tracker {};

   tracker.Update({MakePosition("team", 35.0, start),
                   MakePosition("other", 35.0, start),
                   MakePosition("active", 35.0, start)},
                  start);
   tracker.Update(
      {MakePosition("active", 35.1, start + 4h)}, start + 4h, {"team"});

   // A team member who lost signal stays on the map
   ASSERT_NE(tracker.Find("team"), nullptr);
   EXPECT_EQ(tracker.Find("team")->track_.size(), 1u);
   EXPECT_EQ(tracker.Find("other"), nullptr);
   ASSERT_NE(tracker.Find("active"), nullptr);
   EXPECT_EQ(tracker.Find("active")->track_.size(), 1u);
}

TEST(SpotterTrackerTest, DistanceAndDirection)
{
   EXPECT_NEAR(
      GetDistanceMiles(35.0, -97.0, 36.0, -97.0), kMilesPerDegree_, 0.01);
   EXPECT_NEAR(GetBearingDegrees(0.0, -97.0, 0.0, -96.0), 90.0, 0.01);
   EXPECT_NEAR(GetBearingDegrees(36.0, -97.0, 35.0, -97.0), 180.0, 0.01);
   EXPECT_EQ(GetCompassPoint(0.0), "N");
   EXPECT_EQ(GetCompassPoint(359.0), "N");
   EXPECT_EQ(GetCompassPoint(225.0), "SW");
}

} // namespace scwx::spotter
