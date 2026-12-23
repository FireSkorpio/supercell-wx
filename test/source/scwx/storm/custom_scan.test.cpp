#include <scwx/storm/custom_scan.hpp>
#include <scwx/storm/moment_sweep.hpp>

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace scwx::storm
{

using wsr88d::rda::DataBlockType;
using wsr88d::rda::ElevationScan;
using wsr88d::rda::GenericRadarData;

static constexpr float       kScale_  = 100.0f;
static constexpr float       kOffset_ = 4000.0f;
static constexpr std::size_t kGates_  = 1000;

// Private to this file, as other tests have classes of the same name
namespace
{

class FakeBlock : public GenericRadarData::MomentDataBlock
{
public:
   explicit FakeBlock(const std::vector<float>& values)
   {
      for (const float value : values)
      {
         levels_.push_back(
            std::isnan(value) ?
               std::uint16_t {0} :
               static_cast<std::uint16_t>(value * kScale_ + kOffset_));
      }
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
   std::uint8_t data_word_size() const override { return 16; }
   float        scale() const override { return kScale_; }
   float        offset() const override { return kOffset_; }
   const void*  data_moments() const override { return levels_.data(); }

private:
   std::vector<std::uint16_t> levels_ {};
};

using Moments = std::map<DataBlockType, std::vector<float>>;

class FakeRadial : public GenericRadarData
{
public:
   explicit FakeRadial(float azimuth, const Moments& moments) :
       azimuth_ {azimuth}
   {
      for (const auto& [type, values] : moments)
      {
         blocks_.emplace(type, std::make_shared<FakeBlock>(values));
      }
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
      const auto it = blocks_.find(type);
      return it != blocks_.cend() ? it->second : nullptr;
   }
   bool Parse(std::istream& /*is*/) override { return false; }

private:
   float                                                     azimuth_;
   std::map<DataBlockType, std::shared_ptr<MomentDataBlock>> blocks_ {};
};

} // namespace

/** The same in every direction. */
static std::shared_ptr<ElevationScan> MakeScan(const Moments& moments)
{
   static constexpr std::uint16_t kRadials_ = 360;

   auto scan = std::make_shared<ElevationScan>();
   for (std::uint16_t i = 0; i < kRadials_; ++i)
   {
      scan->emplace(i,
                    std::make_shared<FakeRadial>(
                       static_cast<float>(i) + 0.5f, moments));
   }
   return scan;
}

static std::vector<float> MakeGates(float value)
{
   return std::vector<float>(kGates_, value);
}

static std::shared_ptr<const CustomProduct> MakeProduct(const std::string& text)
{
   const auto [product, error] = CustomProduct::Parse(
      "Product { Name = \"T\" Category { Missing = 0 Minimum = -100 Maximum = "
      "100 Units = \"\" ColorTable { Color[0] = rgb(1, 2, 3) } } } Program { " +
      text + " }");
   EXPECT_EQ(error, "");
   return product;
}

static std::optional<float> GetValue(const ElevationScan& scan,
                                     std::uint16_t        radial,
                                     std::size_t          gate)
{
   const auto moment =
      scan.at(radial)->moment_data_block(DataBlockType::MomentRef);
   const auto* levels =
      static_cast<const std::uint16_t*>(moment->data_moments());
   return levels[gate] < 2 ? std::nullopt :
                             std::make_optional((static_cast<float>(levels[gate]) -
                                                 moment->offset()) /
                                                moment->scale());
}

TEST(CustomScan, HighestOfAllTilts)
{
   const auto low  = MakeScan({{DataBlockType::MomentRef, MakeGates(20.0f)}});
   const auto high = MakeScan({{DataBlockType::MomentRef, MakeGates(45.0f)}});
   CustomInputs inputs {};
   inputs.volumes_[0] = {{0.5f, low}, {1.5f, high}};

   const auto product = MakeProduct("return MaxBRaboveHGT(0);");
   const auto scan    = GetCustomScan(product, inputs);
   ASSERT_NE(scan, nullptr);
   EXPECT_EQ(scan->size(), 720u);
   EXPECT_NEAR(GetValue(*scan, 100, 400).value_or(0.0f), 45.0f, 0.1f);
   // The first gate of the radar is 2 km out
   EXPECT_FALSE(GetValue(*scan, 100, 3).has_value());

   // The same again, and something new with another tilt or product
   EXPECT_EQ(GetCustomScan(product, inputs), scan);
   inputs.volumes_[0].pop_back();
   const auto lower = GetCustomScan(product, inputs);
   ASSERT_NE(lower, nullptr);
   EXPECT_NEAR(GetValue(*lower, 100, 400).value_or(0.0f), 20.0f, 0.1f);
}

TEST(CustomScan, NeedsWhatTheProductUses)
{
   CustomInputs inputs {};
   inputs.volumes_[0] = {
      {0.5f, MakeScan({{DataBlockType::MomentRef, MakeGates(20.0f)}})}};

   const auto cold = MakeProduct("return constants.hgt_0c / 1000;");
   EXPECT_EQ(GetCustomScan(cold, inputs), nullptr);
   inputs.radarMeters_   = 500.0;
   inputs.freezingLevel_ = {.zeroMeters_ = 3500.0, .minus20Meters_ = 6500.0};
   const auto scan       = GetCustomScan(cold, inputs);
   ASSERT_NE(scan, nullptr);
   EXPECT_NEAR(GetValue(*scan, 0, 400).value_or(0.0f), 3.0f, 0.1f);

   // No velocity here
   EXPECT_EQ(GetCustomScan(MakeProduct("return BVfromHGT(1);"), inputs),
             nullptr);
}

TEST(CustomScan, LeastReflectivity)
{
   const auto [product, error] = CustomProduct::Parse(
      "Product { Name = \"T\" Category = \"BR\" min_br_required = 40 } Program "
      "{ return 60; }");
   ASSERT_EQ(error, "");
   auto gates = MakeGates(30.0f);
   gates[500] = 41.0f; // 127.125 km
   CustomInputs inputs {};
   inputs.volumes_[0] = {{0.5f, MakeScan({{DataBlockType::MomentRef, gates}})}};

   const auto scan = GetCustomScan(product, inputs);
   ASSERT_NE(scan, nullptr);
   EXPECT_TRUE(GetValue(*scan, 0, 508).has_value());
   EXPECT_FALSE(GetValue(*scan, 0, 480).has_value());
}

TEST(CustomScan, PhaseFromTheRadar)
{
   // 2 degrees per kilometer there and back, through a fold at 360
   std::vector<float> phase {};
   for (std::size_t i = 0; i < kGates_; ++i)
   {
      phase.push_back(
         std::fmod(300.0f + static_cast<float>(i) * 0.25f * 2.0f, 360.0f));
   }
   auto correlation = MakeGates(0.98f);
   correlation[700] = 0.5f;

   for (const float dbz : {30.0f, 50.0f})
   {
      const auto scan = MakeScan({{DataBlockType::MomentRef, MakeGates(dbz)},
                                  {DataBlockType::MomentPhi, phase},
                                  {DataBlockType::MomentRho, correlation}});
      const auto sweep =
         GetSpecificPhase(*GetMomentSweep(*scan, DataBlockType::MomentPhi),
                          *GetMomentSweep(*scan, DataBlockType::MomentRho),
                          *GetMomentSweep(*scan, DataBlockType::MomentRef));
      EXPECT_NEAR(sweep.at(10, 50), 1.0f, 0.02f);
      EXPECT_NEAR(sweep.at(10, 120), 1.0f, 0.02f); // At the fold
      EXPECT_NEAR(sweep.at(10, 600), 1.0f, 0.02f);
      EXPECT_TRUE(std::isnan(sweep.at(10, 700)));
      EXPECT_NEAR(sweep.at(10, 703), 1.0f, 0.1f);

      CustomInputs inputs {};
      inputs.volumes_[0] = {{0.5f, scan}};
      inputs.volumes_[static_cast<std::size_t>(CustomMoment::SpecificPhase)] =
         {{0.5f, scan}};
      const auto product = MakeProduct("return MaxKDPaboveHGT(0);");
      const auto result  = GetCustomScan(product, inputs);
      ASSERT_NE(result, nullptr);
      EXPECT_NEAR(GetValue(*result, 9, 300).value_or(0.0f), 1.0f, 0.2f);
   }
}

} // namespace scwx::storm
