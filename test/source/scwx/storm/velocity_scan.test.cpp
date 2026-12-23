#include <scwx/storm/velocity_scan.hpp>

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

namespace scwx::storm
{

using wsr88d::rda::DataBlockType;
using wsr88d::rda::ElevationScan;
using wsr88d::rda::GenericRadarData;

static constexpr float kOriginalScale_  = 2.0f;
static constexpr float kOriginalOffset_ = 129.0f;

// Private to this file, as other tests have classes of the same name
namespace
{

class FakeBlock : public GenericRadarData::MomentDataBlock
{
public:
   explicit FakeBlock(std::vector<std::uint8_t> levels) :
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
   std::int16_t snr_threshold_raw() const override { return 28; }
   std::uint8_t data_word_size() const override { return 8; }
   float        scale() const override { return kOriginalScale_; }
   float        offset() const override { return kOriginalOffset_; }
   const void*  data_moments() const override { return levels_.data(); }

private:
   std::vector<std::uint8_t> levels_;
};

class FakeRadial : public GenericRadarData
{
public:
   explicit FakeRadial(float azimuth, std::vector<std::uint8_t> levels) :
       azimuth_ {azimuth},
       velocity_ {std::make_shared<FakeBlock>(std::move(levels))}
   {
   }
   std::uint32_t         collection_time() const override { return 1234; }
   std::uint16_t         modified_julian_date() const override { return 20000; }
   units::degrees<float> azimuth_angle() const override
   {
      return units::degrees<float> {azimuth_};
   }
   std::uint16_t azimuth_number() const override { return 1; }
   std::uint16_t elevation_number() const override { return 2; }
   std::uint16_t volume_coverage_pattern_number() const override { return 212; }
   std::shared_ptr<MomentDataBlock>
   moment_data_block(DataBlockType type) const override
   {
      return type == DataBlockType::MomentVel ? velocity_ : nullptr;
   }
   bool Parse(std::istream& /*is*/) override { return false; }

private:
   float                            azimuth_;
   std::shared_ptr<MomentDataBlock> velocity_;
};

} // namespace

/** Four directions with: nothing, range folded, still air, the fastest. */
static std::shared_ptr<ElevationScan> MakeFakeScan()
{
   auto scan = std::make_shared<ElevationScan>();
   for (std::uint16_t i = 0; i < 4; ++i)
   {
      scan->emplace(i,
                    std::make_shared<FakeRadial>(
                       static_cast<float>(i) * 90.0f,
                       std::vector<std::uint8_t> {0, 1, 129, 255}));
   }
   return scan;
}

static float GetValue(const ElevationScan& scan,
                      std::uint16_t        radial,
                      std::size_t          gate)
{
   const auto  block = scan.at(radial)->moment_data_block(DataBlockType::MomentVel);
   const auto* levels = static_cast<const std::uint16_t*>(block->data_moments());
   return (static_cast<float>(levels[gate]) - block->offset()) / block->scale();
}

TEST(VelocityScanTest, StormRelativeKeepsWhatIsNotVelocity)
{
   const auto   original = MakeFakeScan();
   const Motion east {.headingDegrees_ = 90.0, .speedMph_ = 50.0};
   const auto   scan = GetVelocityScan(original, false, east, 0.0f);

   ASSERT_NE(scan, original);
   ASSERT_EQ(scan->size(), original->size());

   const auto& radial = scan->at(1);
   const auto  block  = radial->moment_data_block(DataBlockType::MomentVel);
   ASSERT_EQ(block->data_word_size(), 16);
   ASSERT_EQ(block->number_of_data_moment_gates(), 4);
   EXPECT_EQ(block->data_moment_range_raw(), 2125);
   EXPECT_EQ(radial->azimuth_angle().value(), 90.0f);
   EXPECT_EQ(radial->collection_time(), 1234u);
   EXPECT_EQ(radial->moment_data_block(DataBlockType::MomentRef), nullptr);

   const auto* levels = static_cast<const std::uint16_t*>(block->data_moments());
   EXPECT_EQ(levels[0], 0);
   EXPECT_EQ(levels[1], 1);

   // Within half a step of the levels
   EXPECT_NEAR(GetValue(*scan, 1, 2), -22.35f, 0.26f);
   EXPECT_NEAR(GetValue(*scan, 3, 2), 22.35f, 0.26f);
   // More than 8 bits can hold
   EXPECT_NEAR(GetValue(*scan, 3, 3), 63.0f + 22.35f, 0.26f);
}

TEST(VelocityScanTest, SameAnswerWhileInUse)
{
   const auto   original = MakeFakeScan();
   const Motion east {.headingDegrees_ = 90.0, .speedMph_ = 50.0};
   const Motion north {.headingDegrees_ = 0.0, .speedMph_ = 50.0};

   const auto first = GetVelocityScan(original, true, east, 0.5f);
   EXPECT_EQ(GetVelocityScan(original, true, east, 0.5f), first);
   EXPECT_NE(GetVelocityScan(original, true, north, 0.5f), first);
   EXPECT_NE(GetVelocityScan(original, false, east, 0.5f), first);
   EXPECT_NE(GetVelocityScan(original, true, std::nullopt, 0.5f), first);
   EXPECT_NE(GetVelocityScan(MakeFakeScan(), true, east, 0.5f), first);

   // Nothing to do
   EXPECT_EQ(GetVelocityScan(original, false, std::nullopt, 0.5f), original);
   EXPECT_EQ(GetVelocityScan(nullptr, true, east, 0.5f), nullptr);
}

} // namespace scwx::storm
