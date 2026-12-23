#include <scwx/storm/velocity_scan.hpp>
#include <scwx/storm/rotation.hpp>
#include <scwx/storm/velocity.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <list>
#include <mutex>
#include <vector>

namespace scwx::storm
{

using wsr88d::rda::DataBlockType;
using wsr88d::rda::ElevationScan;
using wsr88d::rda::GenericRadarData;

// Half a meter per second, up to 255 either way. The 8 bits of the original
// have no room for what was wrapped around.
static constexpr float         kScale_       = 2.0f;
static constexpr float         kOffset_      = 512.0f;
// Normalized rotation in hundredths, up to 5.1 either way
static constexpr float         kRotationScale_ = 100.0f;
static constexpr std::uint16_t kRangeFolded_ = 1;
static constexpr float         kFirstLevel_  = 2.0f;
static constexpr float         kLastLevel_   = 1023.0f;

// Panels of one tilt share one. The others help when stepping back and forth.
static constexpr std::size_t kSavedSweeps_ = 3;

namespace
{

class VelocityBlock : public GenericRadarData::MomentDataBlock
{
public:
   explicit VelocityBlock(
      std::shared_ptr<GenericRadarData::MomentDataBlock> original,
      std::vector<std::uint16_t>                         levels,
      float                                              scale) :
       original_ {std::move(original)},
       levels_ {std::move(levels)},
       scale_ {scale}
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
   [[nodiscard]] float       offset() const override { return kOffset_; }
   [[nodiscard]] const void* data_moments() const override
   {
      return levels_.data();
   }

private:
   std::shared_ptr<GenericRadarData::MomentDataBlock> original_;
   std::vector<std::uint16_t>                         levels_;
   float                                              scale_;
};

class VelocityRadial : public GenericRadarData
{
public:
   explicit VelocityRadial(std::shared_ptr<GenericRadarData> original,
                           std::shared_ptr<MomentDataBlock>  velocity) :
       original_ {std::move(original)}, velocity_ {std::move(velocity)}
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
   moment_data_block(DataBlockType type) const override
   {
      return type == DataBlockType::MomentVel ?
                velocity_ :
                original_->moment_data_block(type);
   }

   // Made from a message that was already read
   bool Parse(std::istream& /*is*/) override { return false; }

private:
   std::shared_ptr<GenericRadarData> original_;
   std::shared_ptr<MomentDataBlock>  velocity_;
};

struct SavedSweep
{
   std::weak_ptr<ElevationScan> scan_ {};
   bool                         dealiased_ {};
   VelocitySweep                sweep_ {};
};

struct SavedScan
{
   std::weak_ptr<ElevationScan> scan_ {};
   bool                         dealiased_ {};
   std::optional<Motion>        motion_ {};
   float                        elevationDegrees_ {};
   bool                         rotation_ {};
   std::weak_ptr<ElevationScan> result_ {};
};

} // namespace

static bool IsSame(const std::optional<Motion>& a,
                   const std::optional<Motion>& b)
{
   return a.has_value() == b.has_value() &&
          (!a.has_value() || (a->headingDegrees_ == b->headingDegrees_ &&
                              a->speedMph_ == b->speedMph_));
}

static std::shared_ptr<ElevationScan> MakeScan(const ElevationScan& scan,
                                               const VelocitySweep& sweep,
                                               float                scale)
{
   auto result = std::make_shared<ElevationScan>();

   for (const auto& [index, radial] : scan)
   {
      const auto moment =
         radial != nullptr ?
            radial->moment_data_block(DataBlockType::MomentVel) :
            nullptr;
      if (moment == nullptr)
      {
         result->emplace(index, radial);
         continue;
      }

      const auto* original =
         static_cast<const std::uint8_t*>(moment->data_moments());
      std::vector<std::uint16_t> levels(moment->number_of_data_moment_gates());

      for (std::size_t gate = 0; gate < levels.size(); ++gate)
      {
         const float value = sweep.at(index, gate);
         if (!std::isnan(value))
         {
            levels[gate] = static_cast<std::uint16_t>(
               std::clamp(std::round(value * scale + kOffset_),
                          kFirstLevel_,
                          kLastLevel_));
         }
         // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic)
         else if (original[gate] == kRangeFolded_)
         {
            levels[gate] = kRangeFolded_;
         }
      }

      result->emplace(index,
                      std::make_shared<VelocityRadial>(
                         radial,
                         std::make_shared<VelocityBlock>(
                            moment, std::move(levels), scale)));
   }

   return result;
}

static std::shared_ptr<ElevationScan>
GetScan(const std::shared_ptr<ElevationScan>& scan,
        bool                                  dealias,
        const std::optional<Motion>&          motion,
        float                                 elevationDegrees,
        bool                                  rotation)
{
   static std::mutex            mutex {};
   static std::list<SavedSweep> sweeps {}; // Last used first
   static std::list<SavedScan>  scans {};

   if (scan == nullptr || scan->empty())
   {
      return scan;
   }

   // Radars send velocity in 8 bits. Leave anything else alone.
   static constexpr std::uint8_t kWordSize_ = 8;
   for (const auto& [index, radial] : *scan)
   {
      const auto moment =
         radial != nullptr ?
            radial->moment_data_block(DataBlockType::MomentVel) :
            nullptr;
      if (moment != nullptr && moment->data_word_size() != kWordSize_)
      {
         return scan;
      }
   }

   // Panels that ask at the same time wait here, and then share the result
   const std::scoped_lock lock {mutex};

   std::erase_if(scans,
                 [](const SavedScan& saved)
                 { return saved.result_.expired() || saved.scan_.expired(); });
   std::erase_if(sweeps,
                 [](const SavedSweep& saved) { return saved.scan_.expired(); });

   for (const SavedScan& saved : scans)
   {
      if (saved.scan_.lock() == scan && saved.dealiased_ == dealias &&
          saved.elevationDegrees_ == elevationDegrees &&
          saved.rotation_ == rotation &&
          IsSame(saved.motion_, motion))
      {
         if (auto result = saved.result_.lock(); result != nullptr)
         {
            return result;
         }
      }
   }

   auto sweep = std::ranges::find_if(sweeps,
                                     [&](const SavedSweep& saved)
                                     {
                                        return saved.scan_.lock() == scan &&
                                               saved.dealiased_ == dealias;
                                     });
   if (sweep == sweeps.end())
   {
      auto velocity = GetVelocitySweep(*scan);
      if (!velocity.has_value())
      {
         return scan;
      }
      if (dealias)
      {
         Dealias(*velocity);
      }
      sweeps.push_front({scan, dealias, std::move(*velocity)});
      if (sweeps.size() > kSavedSweeps_)
      {
         sweeps.pop_back();
      }
   }
   else
   {
      sweeps.splice(sweeps.begin(), sweeps, sweep);
   }

   std::shared_ptr<ElevationScan> result {};
   if (rotation)
   {
      VelocitySweep normalized = sweeps.front().sweep_;
      MakeNormalizedRotation(normalized);
      result = MakeScan(*scan, normalized, kRotationScale_);
   }
   else if (motion.has_value())
   {
      VelocitySweep relative = sweeps.front().sweep_;
      MakeStormRelative(relative, *motion, elevationDegrees);
      result = MakeScan(*scan, relative, kScale_);
   }
   else
   {
      result = MakeScan(*scan, sweeps.front().sweep_, kScale_);
   }

   scans.push_back(
      {scan, dealias, motion, elevationDegrees, rotation, result});
   return result;
}

std::shared_ptr<ElevationScan>
GetVelocityScan(const std::shared_ptr<ElevationScan>& scan,
                bool                                  dealias,
                const std::optional<Motion>&          motion,
                float                                 elevationDegrees)
{
   if (!dealias && !motion.has_value())
   {
      return scan;
   }
   return GetScan(scan, dealias, motion, elevationDegrees, false);
}

std::shared_ptr<ElevationScan>
GetRotationScan(const std::shared_ptr<ElevationScan>& scan)
{
   // Folded velocity would look like the strongest rotation
   return GetScan(scan, true, std::nullopt, 0.0f, true);
}

} // namespace scwx::storm
