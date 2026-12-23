#include <scwx/storm/column_scan.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <list>
#include <mutex>

namespace scwx::storm
{

using wsr88d::rda::DataBlockType;
using wsr88d::rda::ElevationScan;
using wsr88d::rda::GenericRadarData;

static constexpr float kNone_ = std::numeric_limits<float>::quiet_NaN();

static constexpr double kMetersPerKilometer_ = 1000.0;

// Levels 0 and 1 mean no data and range folded
static constexpr float         kOffset_       = 2.0f;
static constexpr float         kLastLevel_    = 1023.0f;
static constexpr float         kHundredths_   = 100.0f;
static constexpr float         kTenths_       = 10.0f;
static constexpr float         kFortieths_    = 40.0f;
static constexpr float         kFifths_       = 5.0f;
static constexpr std::uint16_t kFirstOfData_  = 2;

// Panels of one volume share one. The others help when stepping back and forth.
static constexpr std::size_t kSavedVolumes_ = 3;

namespace
{

class ColumnBlock : public GenericRadarData::MomentDataBlock
{
public:
   explicit ColumnBlock(std::vector<std::uint16_t> levels, float scale) :
       levels_ {std::move(levels)}, scale_ {scale}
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
   [[nodiscard]] float       offset() const override { return kOffset_; }
   [[nodiscard]] const void* data_moments() const override
   {
      return levels_.data();
   }

private:
   std::vector<std::uint16_t> levels_;
   float                      scale_;
};

class ColumnRadial : public GenericRadarData
{
public:
   explicit ColumnRadial(const GenericRadarData&          first,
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
   moment_data_block(DataBlockType type) const override
   {
      return type == DataBlockType::MomentRef ? block_ : nullptr;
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

using WeakVolume =
   std::vector<std::pair<float, std::weak_ptr<ElevationScan>>>;

struct SavedColumns
{
   WeakVolume                   volume_ {};
   double                       radarMeters_ {};
   std::optional<FreezingLevel> freezingLevel_ {};
   ColumnGrid                   columns_ {};

   std::array<std::weak_ptr<ElevationScan>, 5> results_ {}; // By product
};

} // namespace

static bool IsSame(const WeakVolume& saved, const VolumeScan& volume)
{
   return std::ranges::equal(saved,
                             volume,
                             [](const auto& a, const auto& b)
                             {
                                return a.first == b.first &&
                                       a.second.lock() == b.second;
                             });
}

// Gives the cells in one direction the gates of the radial closest to it
template<typename Level>
static void FillRadial(const GenericRadarData::MomentDataBlock& moment,
                       const std::vector<float>&                values,
                       const std::vector<float>&                powers,
                       const std::vector<double>&               ranges,
                       std::size_t                              radial,
                       TiltGrid&                                grid)
{
   const auto*  levels   = static_cast<const Level*>(moment.data_moments());
   const auto   gates    = moment.number_of_data_moment_gates();
   const double interval = moment.data_moment_range_sample_interval_raw();
   const double first    = moment.data_moment_range_raw(); // Of its middle

   if (gates == 0 || interval <= 0.0)
   {
      return;
   }

   // Three gates of 250 meters. Old radar data has gates of a kilometer.
   static constexpr double kShortGate_ = 500.0;
   const bool              average     = interval <= kShortGate_;

   const auto getLevel = [&](std::size_t gate) -> std::size_t
   {
      // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic)
      return gate < gates ? levels[gate] : 0;
   };
   const auto getPower = [&](std::size_t gate)
   { return powers[std::min(getLevel(gate), powers.size() - 1)]; };

   for (std::size_t cell = 0; cell < TiltGrid::kGates_; ++cell)
   {
      const double position = std::round((ranges[cell] - first) / interval);
      if (position < 0.0)
      {
         continue;
      }
      const auto gate = static_cast<std::size_t>(position);
      if (gate >= gates)
      {
         break;
      }

      const std::size_t level = getLevel(gate);
      if (level < kFirstOfData_)
      {
         continue;
      }

      const std::size_t index = TiltGrid::index(radial, cell);
      grid.dbz_[index]        = values[std::min(level, values.size() - 1)];

      if (average)
      {
         static constexpr float kGates_ = 3.0f;
         grid.hailDbz_[index] = (getPower(gate) + getPower(gate + 1) +
                                 (gate > 0 ? getPower(gate - 1) : 0.0f)) /
                                kGates_;
      }
      else
      {
         grid.hailDbz_[index] = getPower(gate);
      }
   }
}

TiltGrid GetTiltGrid(const ElevationScan& scan, float elevationDegrees)
{
   static constexpr std::size_t kCells_ =
      TiltGrid::kRadials_ * TiltGrid::kGates_;
   static constexpr double kHalf_ = 0.5;

   TiltGrid grid {};
   grid.elevationDegrees_ = elevationDegrees;
   grid.dbz_.assign(kCells_, kNone_);
   grid.hailDbz_.assign(kCells_, kNone_);

   // Along the beam, to the middle of each cell
   std::vector<double> ranges(TiltGrid::kGates_);
   for (std::size_t i = 0; i < ranges.size(); ++i)
   {
      ranges[i] = GetSlantRange(
         (static_cast<double>(i) + kHalf_) * TiltGrid::kGateMeters_,
         elevationDegrees);
   }

   static constexpr float kCircle_ = 360.0f;

   // Around the circle, with the last one also in front and the first one also
   // at the end
   std::vector<std::pair<float, const GenericRadarData*>> radials {};
   for (const auto& [index, radial] : scan)
   {
      if (radial != nullptr)
      {
         radials.emplace_back(
            std::fmod(radial->azimuth_angle().value() + kCircle_, kCircle_),
            radial.get());
      }
   }
   if (radials.empty())
   {
      return grid;
   }
   std::ranges::sort(radials);
   const auto front = radials.front();
   const auto back  = radials.back();
   radials.insert(radials.begin(), {back.first - kCircle_, back.second});
   radials.emplace_back(front.first + kCircle_, front.second);

   static constexpr float kTen_ = 10.0f;

   std::vector<float> values {}; // By level
   std::vector<float> powers {};
   float              scale  = 0.0f;
   float              offset = 0.0f;

   auto next = radials.cbegin() + 1;
   for (std::size_t cell = 0; cell < TiltGrid::kRadials_; ++cell)
   {
      const auto azimuth =
         static_cast<float>((static_cast<double>(cell) + kHalf_) /
                            static_cast<double>(TiltGrid::kRadialsDegree_));
      while (next + 1 != radials.cend() && next->first < azimuth)
      {
         ++next;
      }
      const auto& closest =
         (next->first - azimuth < azimuth - (next - 1)->first) ? *next :
                                                                 *(next - 1);

      // Radials are up to one degree wide. Farther away, some are missing.
      static constexpr float kFarthest_ = 0.8f;
      if (std::abs(closest.first - azimuth) > kFarthest_)
      {
         continue;
      }

      const auto moment =
         closest.second->moment_data_block(DataBlockType::MomentRef);
      if (moment == nullptr || moment->scale() == 0.0f)
      {
         continue;
      }

      if (values.empty() || moment->scale() != scale ||
          moment->offset() != offset)
      {
         static constexpr std::size_t kMostLevels_ = 4096;

         scale  = moment->scale();
         offset = moment->offset();
         values.resize(kMostLevels_);
         powers.assign(kMostLevels_, 0.0f);
         for (std::size_t level = 0; level < values.size(); ++level)
         {
            values[level] = (static_cast<float>(level) - offset) / scale;
            if (level >= kFirstOfData_)
            {
               powers[level] = std::pow(kTen_, values[level] / kTen_);
            }
         }
      }

      static constexpr std::uint8_t kWordSize_ = 8;
      if (moment->data_word_size() == kWordSize_)
      {
         FillRadial<std::uint8_t>(*moment, values, powers, ranges, cell, grid);
      }
      else
      {
         FillRadial<std::uint16_t>(*moment, values, powers, ranges, cell, grid);
      }
   }

   for (float& value : grid.hailDbz_)
   {
      if (!std::isnan(value))
      {
         value = kTen_ * std::log10(value);
      }
   }
   return grid;
}

bool NeedsFreezingLevel(ColumnProduct product)
{
   return product == ColumnProduct::SevereHailPercent ||
          product == ColumnProduct::HailInches;
}

static std::shared_ptr<ElevationScan> MakeScan(const GenericRadarData& first,
                                               const SavedColumns&     saved,
                                               ColumnProduct           product)
{
   const ColumnGrid& columns = saved.columns_;

   // As fine as fits in the levels
   float scale = kHundredths_;
   if (product == ColumnProduct::SevereHailPercent)
   {
      scale = kTenths_;
   }
   else if (product == ColumnProduct::Vil)
   {
      scale = kFifths_;
   }
   else if (product == ColumnProduct::EchoTop)
   {
      scale = kFortieths_;
   }

   const auto getValue = [&](std::size_t i)
   {
      switch (product)
      {
      case ColumnProduct::EchoTop:
         return static_cast<float>(
            (columns.echoTop_[i] + saved.radarMeters_) / kMetersPerKilometer_);
      case ColumnProduct::Vil:
         // Drizzle, which the radar does not show either
         static constexpr float kLeastVil_ = 0.1f;
         return columns.vil_[i] >= kLeastVil_ ? columns.vil_[i] : kNone_;
      case ColumnProduct::VilDensity:
         return GetVilDensity(columns.vil_[i], columns.echoTop_[i]);
      case ColumnProduct::SevereHailPercent:
         return GetSevereHailPercent(columns.hailIndex_[i],
                                     *saved.freezingLevel_);
      case ColumnProduct::HailInches:
      default:
         return GetHailInches(columns.hailIndex_[i]);
      }
   };

   auto result = std::make_shared<ElevationScan>();
   for (std::size_t radial = 0; radial < TiltGrid::kRadials_; ++radial)
   {
      std::vector<std::uint16_t> levels(TiltGrid::kGates_, 0);
      for (std::size_t gate = 0; gate < TiltGrid::kGates_; ++gate)
      {
         const float value = getValue(TiltGrid::index(radial, gate));
         if (!std::isnan(value))
         {
            levels[gate] = static_cast<std::uint16_t>(
               std::clamp(std::round(value * scale + kOffset_),
                          kOffset_,
                          kLastLevel_));
         }
      }

      const auto number = static_cast<std::uint16_t>(radial);
      result->emplace(
         number,
         std::make_shared<ColumnRadial>(
            first,
            number,
            std::make_shared<ColumnBlock>(std::move(levels), scale)));
   }
   return result;
}

std::shared_ptr<ElevationScan>
GetColumnScan(const VolumeScan&                   volume,
              ColumnProduct                       product,
              double                              radarMeters,
              const std::optional<FreezingLevel>& freezingLevel)
{
   static std::mutex              mutex {};
   static std::list<SavedColumns> volumes {}; // Last used first

   const bool needsFreezing = NeedsFreezingLevel(product);
   if (volume.empty() || (needsFreezing && !freezingLevel.has_value()))
   {
      return nullptr;
   }
   for (const auto& [elevation, scan] : volume)
   {
      if (scan == nullptr || scan->empty() || scan->cbegin()->second == nullptr)
      {
         return nullptr;
      }
   }

   // Panels that ask at the same time wait here, and then share the result
   const std::scoped_lock lock {mutex};

   std::erase_if(volumes,
                 [](const SavedColumns& saved)
                 {
                    return std::ranges::any_of(
                       saved.volume_,
                       [](const auto& tilt) { return tilt.second.expired(); });
                 });

   auto saved = std::ranges::find_if(
      volumes,
      [&](const SavedColumns& candidate)
      {
         return candidate.radarMeters_ == radarMeters &&
                (!needsFreezing || candidate.freezingLevel_ == freezingLevel) &&
                IsSame(candidate.volume_, volume);
      });

   if (saved == volumes.end())
   {
      std::vector<TiltGrid> tilts {};
      WeakVolume            weak {};
      for (const auto& [elevation, scan] : volume)
      {
         tilts.push_back(GetTiltGrid(*scan, elevation));
         weak.emplace_back(elevation, scan);
      }
      volumes.push_front(
         {.volume_        = std::move(weak),
          .radarMeters_   = radarMeters,
          .freezingLevel_ = freezingLevel,
          .columns_       = GetColumns(tilts, radarMeters, freezingLevel)});
      if (volumes.size() > kSavedVolumes_)
      {
         volumes.pop_back();
      }
   }
   else
   {
      volumes.splice(volumes.begin(), volumes, saved);
   }

   SavedColumns& columns = volumes.front();
   auto& weakResult = columns.results_.at(static_cast<std::size_t>(product));
   auto  result     = weakResult.lock();
   if (result == nullptr)
   {
      result =
         MakeScan(*volume.front().second->cbegin()->second, columns, product);
      weakResult = result;
   }
   return result;
}

} // namespace scwx::storm
