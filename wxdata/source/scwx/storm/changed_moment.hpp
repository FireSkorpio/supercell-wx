#pragma once

#include <scwx/wsr88d/rda/generic_radar_data.hpp>

#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace scwx::storm
{

using wsr88d::rda::GenericRadarData;

/** The gates of the original with other levels, in 16 bits. */
class ChangedBlock : public GenericRadarData::MomentDataBlock
{
public:
   explicit ChangedBlock(
      std::shared_ptr<GenericRadarData::MomentDataBlock> original,
      std::vector<std::uint16_t>                         levels,
      float                                              scale,
      float                                              offset) :
       original_ {std::move(original)},
       levels_ {std::move(levels)},
       scale_ {scale},
       offset_ {offset}
   {
   }

   [[nodiscard]] std::uint16_t number_of_data_moment_gates() const override
   {
      return static_cast<std::uint16_t>(levels_.size());
   }
   [[nodiscard]] units::kilometers<float> data_moment_range() const override
   {
      return original_->data_moment_range();
   }
   [[nodiscard]] std::int16_t data_moment_range_raw() const override
   {
      return original_->data_moment_range_raw();
   }
   [[nodiscard]] units::kilometers<float>
   data_moment_range_sample_interval() const override
   {
      return original_->data_moment_range_sample_interval();
   }
   [[nodiscard]] std::uint16_t
   data_moment_range_sample_interval_raw() const override
   {
      return original_->data_moment_range_sample_interval_raw();
   }
   // Views hide levels below this. It is meant for the original levels.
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
   std::shared_ptr<GenericRadarData::MomentDataBlock> original_;
   std::vector<std::uint16_t>                         levels_;
   float                                              scale_;
   float                                              offset_;
};

/** A radial with one kind of data exchanged. */
class ChangedRadial : public GenericRadarData
{
public:
   explicit ChangedRadial(std::shared_ptr<GenericRadarData> original,
                          wsr88d::rda::DataBlockType        type,
                          std::shared_ptr<MomentDataBlock>  block) :
       original_ {std::move(original)}, type_ {type}, block_ {std::move(block)}
   {
   }

   [[nodiscard]] std::uint32_t collection_time() const override
   {
      return original_->collection_time();
   }
   [[nodiscard]] std::uint16_t modified_julian_date() const override
   {
      return original_->modified_julian_date();
   }
   [[nodiscard]] units::degrees<float> azimuth_angle() const override
   {
      return original_->azimuth_angle();
   }
   [[nodiscard]] std::uint16_t azimuth_number() const override
   {
      return original_->azimuth_number();
   }
   [[nodiscard]] std::uint16_t elevation_number() const override
   {
      return original_->elevation_number();
   }
   [[nodiscard]] std::uint16_t volume_coverage_pattern_number() const override
   {
      return original_->volume_coverage_pattern_number();
   }
   [[nodiscard]] std::shared_ptr<MomentDataBlock>
   moment_data_block(wsr88d::rda::DataBlockType type) const override
   {
      using wsr88d::rda::DataBlockType;

      // Clutter power goes with the 8 bits of the original reflectivity
      if (type == DataBlockType::MomentCfp &&
          type_ == DataBlockType::MomentRef)
      {
         return nullptr;
      }
      return type == type_ ? block_ : original_->moment_data_block(type);
   }

   // Made from a message that was already read
   bool Parse(std::istream& /*is*/) override { return false; }

private:
   std::shared_ptr<GenericRadarData> original_;
   wsr88d::rda::DataBlockType        type_;
   std::shared_ptr<MomentDataBlock>  block_;
};

} // namespace scwx::storm
