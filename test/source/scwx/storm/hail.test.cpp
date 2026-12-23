#include <scwx/storm/column_scan.hpp>
#include <scwx/storm/freezing_level.hpp>
#include <scwx/storm/hail.hpp>
#include <scwx/wsr88d/level3_file.hpp>
#include <scwx/wsr88d/rpg/graphic_product_message.hpp>

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace scwx::storm
{

using wsr88d::rda::DataBlockType;
using wsr88d::rda::ElevationScan;
using wsr88d::rda::GenericRadarData;

static constexpr float kNone_ = std::numeric_limits<float>::quiet_NaN();

static const FreezingLevel kSpring_ {.zeroMeters_    = 4000.0,
                                     .minus20Meters_ = 7000.0};

static std::size_t GetCell(std::size_t degree, std::size_t kilometer)
{
   return TiltGrid::index(
      degree * TiltGrid::kRadialsDegree_,
      kilometer * static_cast<std::size_t>(1000.0 / TiltGrid::kGateMeters_));
}

// One storm over every place, the same on each tilt
static std::vector<TiltGrid> MakeTilts(const std::vector<double>& elevations,
                                       const std::vector<float>&  dbz)
{
   std::vector<TiltGrid> tilts {};
   for (std::size_t i = 0; i < elevations.size(); ++i)
   {
      TiltGrid tilt {};
      tilt.elevationDegrees_ = elevations[i];
      tilt.dbz_.assign(TiltGrid::kRadials_ * TiltGrid::kGates_, dbz[i]);
      tilt.hailDbz_ = tilt.dbz_;
      tilts.push_back(std::move(tilt));
   }
   return tilts;
}

TEST(Hail, BeamHeight)
{
   // Tables for a standard atmosphere give 1.5 km at 100 km for 0.5 degrees
   EXPECT_NEAR(GetBeamHeight(100000.0, 0.5), 1460.0, 20.0);
   EXPECT_NEAR(GetBeamHeight(0.0, 19.5), 0.0, 0.01);
   // Near enough to forget that the Earth is round
   EXPECT_NEAR(GetBeamHeight(10000.0, 45.0), 10000.0, 30.0);
   EXPECT_NEAR(GetSlantRange(10000.0, 45.0), 14142.0, 30.0);
}

TEST(Hail, SizeAndChance)
{
   // By hand from the paper: 100 J/m/s is one inch
   EXPECT_NEAR(GetHailInches(100.0f), 1.0f, 0.001f);
   EXPECT_NEAR(GetHailInches(400.0f), 2.0f, 0.001f);

   // The threshold is 57.5 * 4 - 121 = 109, where the chance is even
   EXPECT_NEAR(GetSevereHailPercent(109.0f, kSpring_), 50.0f, 0.01f);
   EXPECT_NEAR(GetSevereHailPercent(218.0f, kSpring_), 70.1f, 0.1f);
   EXPECT_EQ(GetSevereHailPercent(1.0f, kSpring_), 0.0f);
   EXPECT_EQ(GetSevereHailPercent(5000.0f, kSpring_), 100.0f);
   EXPECT_TRUE(std::isnan(GetSevereHailPercent(kNone_, kSpring_)));

   // In cold air the threshold stops at 20
   EXPECT_NEAR(GetSevereHailPercent(
                  20.0f, {.zeroMeters_ = 500.0, .minus20Meters_ = 3500.0}),
               50.0f,
               0.01f);
}

TEST(Hail, ColumnOfHail)
{
   const std::vector<double> elevations {0.5, 1.5, 2.5, 3.5, 4.5, 6.0, 8.0, 10.0};
   const std::size_t         cell = GetCell(90, 80); // 80.125 km out

   const auto columns = GetColumns(
      MakeTilts(elevations, std::vector<float>(elevations.size(), 60.0f)),
      0.0,
      kSpring_);

   // 60 dBZ gives 5e-6 * 10^5.04 = 0.548 J/m2/s. The top beam is 14.6 km up and
   // stands for 1.4 km more. From 4 to 7 km the weight goes from 0 to 1.
   const double top =
      GetBeamHeight(80125.0, 10.0) +
      (GetBeamHeight(80125.0, 10.0) - GetBeamHeight(80125.0, 8.0)) / 2.0;
   const double expected = 0.1 * 0.5482 * (1500.0 + (top - 7000.0));
   EXPECT_NEAR(columns.hailIndex_[cell], expected, expected * 0.03);
   EXPECT_NEAR(columns.echoTop_[cell], GetBeamHeight(80125.0, 10.0), 1.0);

   // 3.44e-6 * (10^6)^(4/7) is 9.23 g/m3
   EXPECT_NEAR(columns.vil_[cell], 0.00923 * top, 1.0);
}

TEST(Hail, OnlyColdAirCounts)
{
   const std::vector<double> elevations {0.5, 1.5, 2.5, 3.5, 4.5};
   const std::size_t         cell = GetCell(0, 50); // 4.5: 4.1 km up

   const auto low = GetColumns(
      MakeTilts(elevations, {65.0f, 65.0f, 65.0f, 20.0f, 20.0f}), 0.0, kSpring_);
   EXPECT_TRUE(std::isnan(low.hailIndex_[cell]));
   EXPECT_GT(low.vil_[cell], 0.0f);

   // Rain that is not heavy, however high
   const auto weak = GetColumns(
      MakeTilts({5.0, 8.0, 12.0}, {39.0f, 39.0f, 39.0f}), 0.0, kSpring_);
   EXPECT_TRUE(std::isnan(weak.hailIndex_[cell]));

   // Without the freezing level there is no answer, but still VIL
   const auto unknown = GetColumns(
      MakeTilts({5.0, 8.0, 12.0}, {60.0f, 60.0f, 60.0f}), 0.0, std::nullopt);
   EXPECT_TRUE(std::isnan(unknown.hailIndex_[cell]));
   EXPECT_GT(unknown.vil_[cell], 0.0f);
}

TEST(Hail, HigherRadarIsCloserToTheColdAir)
{
   const auto        tilts = MakeTilts({3.0, 5.0, 8.0}, {55.0f, 55.0f, 55.0f});
   const std::size_t cell  = GetCell(0, 60);
   EXPECT_GT(GetColumns(tilts, 2000.0, kSpring_).hailIndex_[cell],
             GetColumns(tilts, 0.0, kSpring_).hailIndex_[cell]);
}

TEST(Hail, EchoTopBetweenBeams)
{
   const std::size_t cell = GetCell(0, 60);
   const double      low  = GetBeamHeight(60125.0, 3.0);
   const double      high = GetBeamHeight(60125.0, 5.0);

   const auto columns =
      GetColumns(MakeTilts({3.0, 5.0}, {28.3f, 8.3f}), 0.0, std::nullopt);
   EXPECT_NEAR(columns.echoTop_[cell], (low + high) / 2.0, 1.0);

   const auto weak =
      GetColumns(MakeTilts({3.0, 5.0}, {15.0f, 8.3f}), 0.0, std::nullopt);
   EXPECT_TRUE(std::isnan(weak.echoTop_[cell]));
}

TEST(Hail, VilDensity)
{
   EXPECT_NEAR(GetVilDensity(42.0f, 12000.0f), 3.5f, 0.001f);
   EXPECT_TRUE(std::isnan(GetVilDensity(kNone_, 12000.0f)));
   EXPECT_TRUE(std::isnan(GetVilDensity(42.0f, kNone_)));
}

// Names of its own, because another test has radials too
namespace
{

// Private to this file, as other tests have classes of the same name
namespace
{

class FakeReflectivity : public GenericRadarData::MomentDataBlock
{
public:
   explicit FakeReflectivity(std::vector<std::uint8_t> levels) :
       levels_ {std::move(levels)}
   {
   }
   std::uint16_t number_of_data_moment_gates() const override
   {
      return static_cast<std::uint16_t>(levels_.size());
   }
   units::kilometers<float> data_moment_range() const override
   {
      return units::kilometers<float> {2.125f};
   }
   std::int16_t             data_moment_range_raw() const override { return 2125; }
   units::kilometers<float> data_moment_range_sample_interval() const override
   {
      return units::kilometers<float> {0.25f};
   }
   std::uint16_t data_moment_range_sample_interval_raw() const override
   {
      return 250;
   }
   std::int16_t snr_threshold_raw() const override { return 0; }
   std::uint8_t data_word_size() const override { return 8; }
   float        scale() const override { return 2.0f; }
   float        offset() const override { return 66.0f; }
   const void*  data_moments() const override { return levels_.data(); }

private:
   std::vector<std::uint8_t> levels_;
};

class HailRadial : public GenericRadarData
{
public:
   explicit HailRadial(float azimuth, std::vector<std::uint8_t> levels) :
       azimuth_ {azimuth},
       block_ {std::make_shared<FakeReflectivity>(std::move(levels))}
   {
   }
   std::uint32_t         collection_time() const override { return 1234; }
   std::uint16_t         modified_julian_date() const override { return 19850; }
   units::degrees<float> azimuth_angle() const override
   {
      return units::degrees<float> {azimuth_};
   }
   std::uint16_t azimuth_number() const override { return 1; }
   std::uint16_t elevation_number() const override { return 1; }
   std::uint16_t volume_coverage_pattern_number() const override { return 212; }
   std::shared_ptr<MomentDataBlock>
   moment_data_block(DataBlockType type) const override
   {
      return type == DataBlockType::MomentRef ? block_ : nullptr;
   }
   bool Parse(std::istream& /*is*/) override { return false; }

private:
   float                            azimuth_;
   std::shared_ptr<MomentDataBlock> block_;
};

} // namespace

} // namespace

static std::shared_ptr<ElevationScan>
MakeSweep(std::uint16_t radials, float firstAzimuth, float dbz)
{
   const auto level =
      static_cast<std::uint8_t>(std::lround(dbz * 2.0f + 66.0f));
   auto scan = std::make_shared<ElevationScan>();
   for (std::uint16_t i = 0; i < radials; ++i)
   {
      const float azimuth =
         std::fmod(firstAzimuth + static_cast<float>(i) * 360.0f /
                                     static_cast<float>(radials),
                   360.0f);
      // To 102 km, with nothing in the first half
      std::vector<std::uint8_t> levels(400, level);
      std::fill(levels.begin(), levels.begin() + 200, std::uint8_t {0});
      scan->emplace(i, std::make_shared<HailRadial>(azimuth, levels));
   }
   return scan;
}

TEST(Hail, TiltGrid)
{
   for (const std::uint16_t radials : {720, 360})
   {
      const auto grid = GetTiltGrid(*MakeSweep(radials, 123.9f, 50.0f), 0.5f);
      for (std::size_t radial = 0; radial < 360; ++radial)
      {
         EXPECT_TRUE(std::isnan(grid.dbz_[GetCell(radial, 20)]));
         EXPECT_NEAR(grid.dbz_[GetCell(radial, 80)], 50.0f, 0.01f);
         EXPECT_NEAR(grid.hailDbz_[GetCell(radial, 80)], 50.0f, 0.01f);
         EXPECT_TRUE(std::isnan(grid.dbz_[GetCell(radial, 120)]));
      }
   }
}

TEST(Hail, OneOddGateIsNotHail)
{
   auto                      scan = MakeSweep(360, 0.5f, 30.0f);
   std::vector<std::uint8_t> levels(400, 126); // 30 dBZ
   levels[350] = 186;                          // 60 dBZ
   scan->at(10) = std::make_shared<HailRadial>(10.5f, levels);

   const auto        grid = GetTiltGrid(*scan, 0.5f);
   const std::size_t cell = TiltGrid::index(20, 358); // 2.125 + 87.5 km
   EXPECT_NEAR(grid.dbz_[cell], 60.0f, 0.01f);
   EXPECT_NEAR(grid.hailDbz_[cell], 55.2f, 0.1f); // A third of the power
}

TEST(Hail, ColumnScan)
{
   const VolumeScan volume {{3.0f, MakeSweep(720, 0.25f, 60.0f)},
                            {5.0f, MakeSweep(360, 0.7f, 60.0f)},
                            {8.0f, MakeSweep(360, 0.2f, 60.0f)}};

   const auto size =
      GetColumnScan(volume, ColumnProduct::HailInches, 300.0, kSpring_);
   ASSERT_NE(size, nullptr);
   ASSERT_EQ(size->size(), 720u);
   EXPECT_EQ(size->at(0)->collection_time(), 1234u);

   const auto moment = size->at(10)->moment_data_block(DataBlockType::MomentRef);
   ASSERT_NE(moment, nullptr);
   const auto* levels =
      static_cast<const std::uint16_t*>(moment->data_moments());
   EXPECT_EQ(levels[80], 0); // 20 km
   const float inches =
      (static_cast<float>(levels[320]) - moment->offset()) / moment->scale();
   EXPECT_GT(inches, 0.8f);
   EXPECT_LT(inches, 3.0f);

   // The same again, until something changes
   EXPECT_EQ(GetColumnScan(volume, ColumnProduct::HailInches, 300.0, kSpring_),
             size);
   FreezingLevel warmer = kSpring_;
   warmer.zeroMeters_ += 500.0;
   EXPECT_NE(GetColumnScan(volume, ColumnProduct::HailInches, 300.0, warmer),
             size);
   EXPECT_NE(GetColumnScan(
                volume, ColumnProduct::SevereHailPercent, 300.0, kSpring_),
             size);

   // 3.44e-6 * (10^6)^(4/7) is 9.23 g/m3, up to the last beam at 11.6 km and
   // half the way from the one before it. The echo top is above the sea.
   const auto getValue = [&volume](ColumnProduct product)
   {
      const auto scan = GetColumnScan(volume, product, 300.0, std::nullopt);
      const auto block =
         scan->at(10)->moment_data_block(DataBlockType::MomentRef);
      return (static_cast<float>(static_cast<const std::uint16_t*>(
                 block->data_moments())[320]) -
              block->offset()) /
             block->scale();
   };
   const double last   = GetBeamHeight(80125.0, 8.0);
   const double before = GetBeamHeight(80125.0, 5.0);
   EXPECT_NEAR(getValue(ColumnProduct::EchoTop), (last + 300.0) / 1000.0, 0.02);
   EXPECT_NEAR(getValue(ColumnProduct::Vil),
               0.00923 * (last + (last - before) / 2.0),
               0.5);

   EXPECT_EQ(
      GetColumnScan(volume, ColumnProduct::HailInches, 300.0, std::nullopt),
      nullptr);
   EXPECT_NE(
      GetColumnScan(volume, ColumnProduct::VilDensity, 300.0, std::nullopt),
      nullptr);
   EXPECT_EQ(GetColumnScan({}, ColumnProduct::VilDensity, 300.0, kSpring_),
             nullptr);
}

TEST(FreezingLevel, FromTheHailTable)
{
   wsr88d::Level3File file {};
   ASSERT_TRUE(file.LoadFile(std::string(SCWX_TEST_DATA_DIR) +
                             "/nexrad/level3/KLSX_SDUS63_NHILSX_202112110152"));
   const auto message =
      std::dynamic_pointer_cast<wsr88d::rpg::GraphicProductMessage>(
         file.message());
   ASSERT_NE(message, nullptr);

   const auto level = GetFreezingLevel(*message);
   ASSERT_TRUE(level.has_value());
   EXPECT_NEAR(level->zeroMeters_, 11000.0 * 0.3048, 0.1);
   EXPECT_NEAR(level->minus20Meters_, 21200.0 * 0.3048, 0.1);
}

TEST(FreezingLevel, FromBalloons)
{
   const auto stations = ParseStations(R"({"features": [
      {"id": "KAAA", "geometry": {"coordinates": [-97.0, 35.0]}},
      {"id": "KBBB", "geometry": {"coordinates": [-97.0, 37.0]}},
      {"id": "KFAR", "geometry": {"coordinates": [-70.0, 43.0]}},
      {"id": "KBAD", "geometry": null}]})");
   ASSERT_TRUE(stations.has_value());
   EXPECT_EQ(stations->size(), 3u);

   // The first has warm air above cold, a gap, and a level without temperature
   const auto soundings = ParseSoundings(R"({"profiles": [
      {"station": "KAAA", "profile": [
         {"hght": 300, "tmpc": 1.0}, {"hght": 800, "tmpc": -2.0},
         {"hght": 1500, "tmpc": 6.0}, {"hght": null, "tmpc": 3.0},
         {"hght": 3000, "tmpc": null}, {"hght": 4500, "tmpc": -4.0},
         {"hght": 7500, "tmpc": -24.0}]},
      {"station": "KBBB", "profile": [
         {"hght": 300, "tmpc": 10.0}, {"hght": 2300, "tmpc": -10.0},
         {"hght": 4300, "tmpc": -30.0}]},
      {"station": "KLOW", "profile": [
         {"hght": 300, "tmpc": 10.0}, {"hght": 2300, "tmpc": -10.0}]},
      {"station": "KNIL", "profile": []}]})");
   ASSERT_TRUE(soundings.has_value());
   ASSERT_EQ(soundings->size(), 2u);
   EXPECT_NEAR(soundings->at(0).level_.zeroMeters_, 3300.0, 0.1);
   EXPECT_NEAR(soundings->at(0).level_.minus20Meters_, 6900.0, 0.1);
   EXPECT_NEAR(soundings->at(1).level_.zeroMeters_, 1300.0, 0.1);

   const auto next = GetFreezingLevel(*soundings, *stations, {35.0, -97.0});
   ASSERT_TRUE(next.has_value());
   EXPECT_NEAR(next->zeroMeters_, 3300.0, 50.0);
   const auto middle = GetFreezingLevel(*soundings, *stations, {36.0, -97.0});
   ASSERT_TRUE(middle.has_value());
   EXPECT_NEAR(middle->zeroMeters_, 2300.0, 20.0);
   EXPECT_FALSE(
      GetFreezingLevel(*soundings, *stations, {43.0, -70.0}).has_value());

   EXPECT_FALSE(ParseSoundings("no").has_value());
   EXPECT_FALSE(ParseStations("{}").has_value());

   const FreezingLevel before {.zeroMeters_ = 1000, .minus20Meters_ = 4000};
   const FreezingLevel after {.zeroMeters_ = 2000, .minus20Meters_ = 6000};
   EXPECT_NEAR(GetBetween(before, after, 0.25).zeroMeters_, 1250.0, 0.01);
   EXPECT_NEAR(GetBetween(before, after, 2.0).minus20Meters_, 6000.0, 0.01);
}

} // namespace scwx::storm
