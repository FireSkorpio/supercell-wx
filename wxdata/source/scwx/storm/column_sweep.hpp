#pragma once

#include <scwx/storm/hail.hpp>
#include <scwx/wsr88d/rda/generic_radar_data.hpp>

#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace scwx::storm
{

/** Values of one radial of a sweep that stands for the whole column. */
class ColumnBlock : public wsr88d::rda::GenericRadarData::MomentDataBlock
{
public:
   explicit ColumnBlock(std::vector<std::uint16_t> levels,
                        float                      scale,
                        float                      offset) :
       levels_ {std::move(levels)}, scale_ {scale}, offset_ {offset}
   {
   }

   [[nodiscard]] std::uint16_t number_of_data_moment_gates() const override
   {
      return static_cast<std::uint16_t>(levels_.size());
   }
   [[nodiscard]] units::kilometers<float> data_moment_range() const override
   {
      // Of the middle of the first gate
      static constexpr float kFirst_ = 0.125f;
      return units::kilometers<float> {kFirst_};
   }
   [[nodiscard]] std::int16_t data_moment_range_raw() const override
   {
      return static_cast<std::int16_t>(TiltGrid::kGateMeters_ / 2.0);
   }
   [[nodiscard]] units::kilometers<float>
   data_moment_range_sample_interval() const override
   {
      static constexpr float kInterval_ = 0.25f;
      return units::kilometers<float> {kInterval_};
   }
   [[nodiscard]] std::uint16_t
   data_moment_range_sample_interval_raw() const override
   {
      return static_cast<std::uint16_t>(TiltGrid::kGateMeters_);
   }
   [[nodiscard]] std::int16_t snr_threshold_raw() const override { return 0; }
   [[nodiscard]] std::uint8_t data_word_size() const override
   {
      static constexpr std::uint8_t kWordSize_ = 16;
      return kWordSize_;
   }
   [[nodiscard]] float       scale() const override { return scale_; }
   [[nodiscard]] float       offset() const override { return offset_; }
   [[nodiscard]] const void* data_moments() const override
   {
      return levels_.data();
   }

private:
   std::vector<std::uint16_t> levels_;
   float                      scale_;
   float                      offset_;
};

/** One of 720 radials, with the time of the sweep it was made from. */
class ColumnRadial : public wsr88d::rda::GenericRadarData
{
public:
   explicit ColumnRadial(const wsr88d::rda::GenericRadarData&          first,
                         std::uint16_t                    number,
                         std::shared_ptr<MomentDataBlock> block) :
       time_ {first.collection_time()},
       date_ {first.modified_julian_date()},
       pattern_ {first.volume_coverage_pattern_number()},
       number_ {number},
       block_ {std::move(block)}
   {
   }

   [[nodiscard]] std::uint32_t collection_time() const override
   {
      return time_;
   }
   [[nodiscard]] std::uint16_t modified_julian_date() const override
   {
      return date_;
   }
   [[nodiscard]] units::degrees<float> azimuth_angle() const override
   {
      static constexpr float kMiddle_ = 0.5f;
      return units::degrees<float> {
         (static_cast<float>(number_) + kMiddle_) /
         static_cast<float>(TiltGrid::kRadialsDegree_)};
   }
   [[nodiscard]] std::uint16_t azimuth_number() const override
   {
      return static_cast<std::uint16_t>(number_ + 1u);
   }
   [[nodiscard]] std::uint16_t elevation_number() const override { return 1; }
   [[nodiscard]] std::uint16_t volume_coverage_pattern_number() const override
   {
      return pattern_;
   }
   [[nodiscard]] std::shared_ptr<MomentDataBlock>
   moment_data_block(wsr88d::rda::DataBlockType type) const override
   {
      return type == wsr88d::rda::DataBlockType::MomentRef ? block_ : nullptr;
   }

   // Made from messages that were already read
   bool Parse(std::istream& /*is*/) override { return false; }

private:
   std::uint32_t                    time_;
   std::uint16_t                    date_;
   std::uint16_t                    pattern_;
   std::uint16_t                    number_;
   std::shared_ptr<MomentDataBlock> block_;
};

} // namespace scwx::storm
