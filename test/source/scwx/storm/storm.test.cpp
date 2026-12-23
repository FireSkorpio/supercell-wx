#include <scwx/spotter/spotter_tracker.hpp>
#include <scwx/storm/storm_cells.hpp>
#include <scwx/storm/storm_math.hpp>
#include <scwx/storm/storm_update.hpp>
#include <scwx/storm/town_list.hpp>
#include <scwx/util/time.hpp>
#include <scwx/wsr88d/level3_file.hpp>
#include <scwx/wsr88d/rpg/graphic_product_message.hpp>
#include <scwx/wsr88d/rpg/storm_tracking_information_message.hpp>

#include <algorithm>
#include <chrono>
#include <sstream>

#include <gtest/gtest.h>

namespace scwx::storm
{

using namespace std::chrono_literals;

static const common::Coordinate kRadar_ {38.699, -90.683}; // KLSX
static const common::Coordinate kPlace_ {36.0, -97.0};

static double Miles(const common::Coordinate& a, const common::Coordinate& b)
{
   return spotter::GetDistanceMiles(
      a.latitude_, a.longitude_, b.latitude_, b.longitude_);
}

static double Bearing(const common::Coordinate& a, const common::Coordinate& b)
{
   return spotter::GetBearingDegrees(
      a.latitude_, a.longitude_, b.latitude_, b.longitude_);
}

template<typename Message>
static std::shared_ptr<Message> LoadMessage(const std::string& name)
{
   wsr88d::Level3File file {};
   EXPECT_TRUE(file.LoadFile(std::string(SCWX_TEST_DATA_DIR) +
                             "/nexrad/level3/" + name));
   return std::dynamic_pointer_cast<Message>(file.message());
}

static const StormCell* Find(const std::vector<StormCell>& cells,
                             const std::string&            id)
{
   const auto it = std::ranges::find(cells, id, &StormCell::id_);
   return it != cells.end() ? &*it : nullptr;
}

TEST(StormMathTest, MoveAlong)
{
   for (const double heading : {0.0, 45.0, 90.0, 200.0, 315.0})
   {
      const auto moved = MoveAlong(kPlace_, heading, 50.0);
      EXPECT_NEAR(Miles(kPlace_, moved), 50.0, 0.001);
      EXPECT_NEAR(std::remainder(Bearing(kPlace_, moved) - heading, 360.0),
                  0.0,
                  0.001);
   }
}

TEST(StormMathTest, InterceptAheadOfStorm)
{
   // Storm 30 miles west, moving east at 30 mph. The car is on its path, so
   // both close in on the same line.
   const auto storm  = MoveAlong(kPlace_, 270.0, 30.0);
   const auto result = FindIntercept(kPlace_, storm, {90.0, 30.0}, 60.0, 15.0);

   ASSERT_TRUE(result.has_value());
   // Storm after t+15 min is at 30-(t/2+7.5) miles, the car at t miles
   EXPECT_NEAR(result->driveMinutes_, 15.0, 0.05);
   EXPECT_NEAR(result->stormMinutes_, 30.0, 0.05);
   EXPECT_NEAR(result->miles_, 15.0, 0.1);
   EXPECT_NEAR(result->bearingDegrees_, 270.0, 0.5);
   // The storm is 15 minutes from the point when the car gets there
   EXPECT_NEAR(result->nearestMiles_, 7.5, 0.1);
}

TEST(StormMathTest, InterceptFromTheSide)
{
   // Car 40 miles south of the storm, storm moving east at 35 mph
   const auto   storm = MoveAlong(kPlace_, 0.0, 40.0);
   const Motion motion {90.0, 35.0};
   const auto   result = FindIntercept(kPlace_, storm, motion, 55.0, 10.0);

   ASSERT_TRUE(result.has_value());
   EXPECT_NEAR(result->miles_, 55.0 * result->driveMinutes_ / 60.0, 0.01);
   EXPECT_NEAR(Miles(result->point_,
                     MoveAlong(storm, motion, result->driveMinutes_ + 10.0)),
               0.0,
               0.01);
   // Flat math: sqrt(40^2 + (35(t+1/6))^2) = 55t
   const double hours = result->driveMinutes_ / 60.0;
   EXPECT_NEAR(std::hypot(40.0, 35.0 * (hours + 10.0 / 60.0)),
               55.0 * hours,
               0.2);
}

TEST(StormMathTest, NoInterceptWithFasterStorm)
{
   // Behind a storm that is faster than the car
   const auto storm = MoveAlong(kPlace_, 90.0, 30.0);
   EXPECT_FALSE(
      FindIntercept(kPlace_, storm, {90.0, 60.0}, 50.0, 10.0).has_value());
   EXPECT_FALSE(
      FindIntercept(kPlace_, storm, {90.0, 10.0}, 0.0, 10.0).has_value());
}

TEST(StormMathTest, WarnsWhenTheLineCrossesTheStorm)
{
   // The car has to pass a slow storm to get in front of it
   const auto storm  = MoveAlong(kPlace_, 90.0, 20.0);
   const auto result = FindIntercept(kPlace_, storm, {90.0, 10.0}, 60.0, 30.0);
   ASSERT_TRUE(result.has_value());
   EXPECT_LT(result->nearestMiles_, 0.5);
}

TEST(StormMathTest, ClosestApproach)
{
   // 20 miles west and 5 miles north, moving east at 40 mph
   const auto storm   = MoveAlong(MoveAlong(kPlace_, 0.0, 5.0), 270.0, 20.0);
   const auto closest = FindClosestApproach(kPlace_, storm, {90.0, 40.0});
   EXPECT_NEAR(closest.miles_, 5.0, 0.1);
   EXPECT_NEAR(closest.minutes_, 30.0, 0.6);
   EXPECT_NEAR(std::remainder(closest.bearingDegrees_, 360.0), 0.0, 3.0);

   const auto away = FindClosestApproach(kPlace_, storm, {270.0, 40.0});
   EXPECT_DOUBLE_EQ(away.minutes_, 0.0);
}

TEST(StormCellsTest, RealTrackingProduct)
{
   const auto message =
      LoadMessage<wsr88d::rpg::StormTrackingInformationMessage>(
         "KLSX_SDUS33_NSTLSX_202112110215");
   ASSERT_NE(message, nullptr);

   const auto cells = GetStormCells(*message, kRadar_);
   ASSERT_EQ(cells.size(), message->num_storm_cells().value());

   std::size_t moving = 0;
   for (const StormCell& cell : cells)
   {
      const auto record = message->sti_record(cell.id_);
      ASSERT_NE(record, nullptr);

      // The drawn position has to agree with the table, which is rounded to a
      // degree and a nautical mile
      const double range = record->currentPosition_.range_->value() * 1.15078;
      const auto   table = MoveAlong(
         kRadar_, record->currentPosition_.azimuth_->value(), range);
      EXPECT_LT(Miles(cell.position_, table), 0.9 + range * 0.01) << cell.id_;

      // The radar's own 15 minute forecast shows that the direction is the one
      // the storm heads to
      const auto& forecast = record->forecastPosition_[0];
      if (cell.motion_.has_value() && forecast.azimuth_.has_value() &&
          forecast.range_.has_value())
      {
         const double forecastRange = forecast.range_->value() * 1.15078;
         const auto   expected =
            MoveAlong(kRadar_, forecast.azimuth_->value(), forecastRange);
         EXPECT_LT(Miles(MoveAlong(cell.position_, *cell.motion_, 15.0),
                         expected),
                   1.6 + forecastRange * 0.012)
            << cell.id_;
         ++moving;
      }
   }
   EXPECT_GT(moving, 5u);
}

TEST(StormCellsTest, RealRotationAndHailProducts)
{
   // Both from 01:52:26Z. The positions come from the hail table.
   const auto rotation = LoadMessage<wsr88d::rpg::GraphicProductMessage>(
      "KLSX_SDUS33_NMDLSX_202112110152");
   const auto hail = LoadMessage<wsr88d::rpg::GraphicProductMessage>(
      "KLSX_SDUS63_NHILSX_202112110152");
   ASSERT_NE(rotation, nullptr);
   ASSERT_NE(hail, nullptr);

   const auto at = [](const std::string& id, double azimuth, double range)
   {
      StormCell cell {};
      cell.id_       = id;
      cell.position_ = MoveAlong(kRadar_, azimuth, range * 1.15078);
      return cell;
   };
   std::vector<StormCell> cells {at("U5", 240, 124),
                                 at("H3", 29, 20),
                                 at("Q6", 18, 75),
                                 at("X0", 167, 159),
                                 at("ZZ", 10, 10)};

   AddRotation(cells, *rotation, kRadar_);
   AddHail(cells, *hail);

   const StormCell* u5 = Find(cells, "U5");
   ASSERT_TRUE(u5->rotation_.has_value());
   EXPECT_EQ(u5->rotation_->rankText_, "6");
   EXPECT_EQ(u5->rotation_->lowLevelKnots_, 29);
   EXPECT_EQ(u5->rotation_->maxKnots_, 31);
   EXPECT_FALSE(u5->rotation_->tvs_);
   // Seen late in the scan, not at its start
   const auto start = scwx::util::TimePoint(
      rotation->description_block()->volume_scan_date(),
      rotation->description_block()->volume_scan_start_time() * 1000);
   EXPECT_GT(u5->rotation_->time_, start + std::chrono::minutes {1});
   EXPECT_LT(u5->rotation_->time_, start + std::chrono::minutes {10});
   ASSERT_TRUE(u5->hail_.has_value());
   EXPECT_EQ(u5->hail_->severePercent_, 50);
   EXPECT_EQ(u5->hail_->anyPercent_, 100);
   EXPECT_DOUBLE_EQ(u5->hail_->inches_, 1.25);
   EXPECT_FALSE(u5->hail_->lessThan_);

   // Two circulations, and the stronger one counts
   const StormCell* h3 = Find(cells, "H3");
   ASSERT_TRUE(h3->rotation_.has_value());
   EXPECT_EQ(h3->rotation_->rank_, 6);
   EXPECT_EQ(h3->rotation_->lowLevelKnots_, 18);

   EXPECT_TRUE(Find(cells, "Q6")->hail_->lessThan_);
   EXPECT_FALSE(Find(cells, "Q6")->rotation_.has_value());

   // Too far from the radar for a hail size
   EXPECT_FALSE(Find(cells, "X0")->hail_.has_value());
   EXPECT_EQ(Find(cells, "X0")->rotation_->rankText_, "10L");

   EXPECT_FALSE(Find(cells, "ZZ")->rotation_.has_value());
   EXPECT_FALSE(Find(cells, "ZZ")->hail_.has_value());
}

TEST(StormCellsTest, RealTornadoSignature)
{
   const auto message = LoadMessage<wsr88d::rpg::GraphicProductMessage>(
      "KLSX_SDUS63_NTVLSX_202112110238");
   ASSERT_NE(message, nullptr);

   const auto signatures = GetTornadoSignatures(*message, kRadar_);
   ASSERT_EQ(signatures.size(), 1u);

   const TornadoSignature& tvs = signatures[0];
   EXPECT_EQ(tvs.stormId_, "M9");
   EXPECT_FALSE(tvs.elevated_);
   EXPECT_EQ(tvs.averageKnots_, 38);
   EXPECT_EQ(tvs.lowLevelKnots_, 40);
   EXPECT_EQ(tvs.maxKnots_, 78);

   const common::Coordinate place = MoveAlong(kRadar_, 76, 40 * 1.150779);
   EXPECT_NEAR(tvs.position_.latitude_, place.latitude_, 0.001);
   EXPECT_NEAR(tvs.position_.longitude_, place.longitude_, 0.001);
}

TEST(StormCellsTest, RealRotationWithoutStorms)
{
   const auto message = LoadMessage<wsr88d::rpg::GraphicProductMessage>(
      "KLSX_SDUS33_NMDLSX_202112110152");
   ASSERT_NE(message, nullptr);

   const auto rotations = GetRotations(*message, kRadar_);
   // Storm H3 has two of them
   EXPECT_EQ(std::ranges::count(rotations, "H3", &Rotation::stormId_), 2);
   EXPECT_EQ(std::ranges::count(rotations, true, &Rotation::tvs_), 0);
}

static TownList MakeTowns()
{
   std::istringstream is {"OK,36.0000,-97.0000,5000,Middleton\n"
                          "OK,36.0200,-97.0000,20,Tiny Corner\n"
                          "OK,36.0000,-96.5000,900,Easton\n"
                          "OK,36.2500,-96.5000,90000,Faraway\n"
                          "broken line\n"
                          "FL,24.9400,-80.6100,7000,Islamorada, Village of\n"};
   TownList           towns {};
   towns.Load(is);
   return towns;
}

TEST(TownListTest, Describe)
{
   const TownList towns = MakeTowns();
   EXPECT_EQ(towns.size(), 5u);

   EXPECT_EQ(towns.Describe({36.0, -97.0}), "Middleton, OK");
   EXPECT_EQ(towns.Describe(MoveAlong({36.0, -97.0}, 225.0, 4.0)),
             "4 mi SW of Middleton, OK");
   // Right next to a tiny place, but people know the town
   EXPECT_EQ(towns.Describe({36.03, -97.0}), "2 mi N of Middleton, OK");
   EXPECT_EQ(towns.Describe({24.94, -80.61}), "Islamorada, Village of, FL");
   EXPECT_EQ(towns.Describe({45.0, -120.0}), "");
}

TEST(TownListTest, FindInPath)
{
   const TownList towns = MakeTowns();
   const auto     start = MoveAlong({36.0, -97.0}, 270.0, 10.0);

   const auto path = towns.FindInPath(start, {90.0, 40.0}, 60.0, 5.0, 10);
   ASSERT_EQ(path.size(), 3u);
   EXPECT_EQ(path[0].town_.name_, "Tiny Corner");
   EXPECT_EQ(path[1].town_.name_, "Middleton");
   EXPECT_NEAR(path[1].minutes_, 15.0, 0.1);
   EXPECT_EQ(path[2].town_.name_, "Easton");
   EXPECT_NEAR(path[2].minutes_, (10.0 + 27.95) * 1.5, 0.3);

   // The smallest one goes first when there is no room
   const auto two = towns.FindInPath(start, {90.0, 40.0}, 60.0, 5.0, 2);
   ASSERT_EQ(two.size(), 2u);
   EXPECT_EQ(two[0].town_.name_, "Middleton");

   EXPECT_TRUE(towns.FindInPath(start, {270.0, 40.0}, 60.0, 5.0, 10).empty());
   EXPECT_TRUE(towns.FindInPath(start, {90.0, 0.0}, 60.0, 5.0, 10).empty());
}

TEST(StormUpdateTest, WarningTags)
{
   auto tags = ParseWarningTags({"TORNADO...OBSERVED", "HAIL...2.75IN"});
   EXPECT_DOUBLE_EQ(tags.hailInches_.value(), 2.75);
   EXPECT_FALSE(tags.windMph_.has_value());

   tags = ParseWarningTags({"HAIL THREAT...RADAR INDICATED",
                            "MAX HAIL SIZE...1.00 IN",
                            "WIND THREAT...RADAR INDICATED",
                            "MAX WIND GUST...70 MPH"});
   EXPECT_DOUBLE_EQ(tags.hailInches_.value(), 1.0);
   EXPECT_EQ(tags.windMph_.value(), 70);

   tags = ParseWarningTags({"HAIL...<.75IN", "WIND...>34KTS"});
   EXPECT_FALSE(tags.hailInches_.has_value());
   EXPECT_EQ(tags.windMph_.value(), 39);

   tags = ParseWarningTags({"HAIL...0.00IN"});
   EXPECT_FALSE(tags.hailInches_.has_value());
}

TEST(StormUpdateTest, Text)
{
   const auto clock = util::time::default_clock_format();
   util::time::set_default_clock_format(util::ClockFormat::_12Hour);

   const TownList towns = MakeTowns();
   StormUpdate    update {};
   update.title_    = "KXXX storm T3";
   update.time_     = TimePoint {1715050000s}; // 2024-05-07 02:46:40Z
   update.scanTime_ = update.time_ - 3min;
   update.position_ = MoveAlong({36.0, -97.0}, 270.0, 10.0);
   update.place_    = towns.Describe(update.position_);
   update.motion_   = Motion {90.0, 40.0};
   update.towns_    = towns.FindInPath(
      update.position_, *update.motion_, 60.0, 1.0, 5);
   update.warnings_ = {{"Tornado Warning",
                        "confirmed",
                        update.time_ + 30min,
                        {2.75, std::nullopt}}};
   update.rotationKnown_ = true;
   update.rotation_      = Rotation {14, "14L", 75, 81, true, {}};
   update.hail_          = Hail {80, 100, 2.0, false};
   update.maxDbz_        = 63;

   EXPECT_EQ(GetStormUpdateText(update),
             "STORM UPDATE 2:46 AM UTC, KXXX storm T3\n"
             "Location: 10 mi W of Middleton, OK / 36.000, -97.179\n"
             "Moving: E at 40 mph\n"
             "Passes near: Middleton 3:01 AM, Easton 3:43 AM\n"
             "Warning: Tornado Warning (confirmed) until 3:16 AM\n"
             "Hail: radar up to 2.00 in (80% severe), warned for 2.75 in\n"
             "Rotation: 75 kt low-level, strength rank 14L, TVS\n"
             "Radar scan: 2:43 AM, 63 dBZ max");

   // Says so when it follows the rotation, lost the storm or has no warnings
   update.atRotation_    = true;
   update.lost_          = true;
   update.warningsKnown_ = false;
   update.warnings_.clear();
   const std::string text = GetStormUpdateText(update);
   EXPECT_NE(text.find("\nRotation at: 10 mi W of"), std::string::npos);
   EXPECT_NE(text.find("\nWarnings: not loaded\n"), std::string::npos);
   EXPECT_TRUE(text.ends_with("63 dBZ max, not found since then"));

   StormUpdate empty {};
   empty.title_ = "Picked point";
   empty.time_  = update.time_;
   EXPECT_EQ(GetStormUpdateText(empty),
             "STORM UPDATE 2:46 AM UTC, Picked point\n"
             "Location: 0.000, 0.000\n"
             "Moving: not known yet\n"
             "Warnings: none at this spot");

   util::time::set_default_clock_format(clock);
}

} // namespace scwx::storm
