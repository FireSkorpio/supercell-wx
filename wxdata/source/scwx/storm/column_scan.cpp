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

// Levels 0 and 1 mean no data and range folded
static constexpr float         kOffset_       = 2.0f;
static constexpr float         kLastLevel_    = 1023.0f;
static constexpr float         kHundredths_   = 100.0f;
static constexpr float         kTenths_       = 10.0f;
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
      static constexpr float kMiddle_ = 0.5f;
      return units::kilometers<float> {kMiddle_}; // Of the first gate
   }
   [[nodiscard]] std::int16_t data_moment_range_raw() const override
   {
      return static_cast<std::int16_t>(TiltGrid::kGateMeters_ / 2.0);
   }
   [[nodiscard]] units::kilometers<float>
   data_moment_range_sample_interval() const override
   {
      return units::kilometers<float> {1.0f};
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
      return units::degrees<float> {static_cast<float>(number_) + kMiddle_};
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

   std::array<std::weak_ptr<ElevationScan>, 3> results_ {}; // By product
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

// Adds the gates of one radial to the cells of one degree. The strongest gate
// counts, like in the VIL of the radar. Compared to that, the average comes out
// more than a quarter too low (KINX on 2024-05-07, KTLX on 2024-04-28).
template<typename Level>
static void AddRadial(const GenericRadarData::MomentDataBlock& moment,
                      const std::vector<float>&                values,
                      const std::vector<float>&                powers,
                      const std::vector<double>&               edges,
                      std::size_t                              degree,
                      TiltGrid&                                grid)
{
   const auto*  levels   = static_cast<const Level*>(moment.data_moments());
   const auto   gates    = moment.number_of_data_moment_gates();
   const double interval = moment.data_moment_range_sample_interval_raw();
   double       range    = moment.data_moment_range_raw();

   // Three gates of 250 meters. Old radar data has gates of a kilometer.
   static constexpr double kShortGate_ = 500.0;
   const std::size_t       beside      = interval <= kShortGate_ ? 1 : 0;

   const auto getPower = [&](std::size_t gate)
   {
      // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic)
      const std::size_t level = gate < gates ? levels[gate] : 0;
      return powers[std::min(level, powers.size() - 1)];
   };

   std::size_t cell = 0;
   for (std::size_t gate = 0; gate < gates; ++gate, range += interval)
   {
      while (cell < TiltGrid::kGates_ && range >= edges[cell + 1])
      {
         ++cell;
      }
      if (cell == TiltGrid::kGates_)
      {
         break;
      }
      if (range < edges[cell])
      {
         continue;
      }

      // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic)
      const std::size_t level = levels[gate];
      if (level >= kFirstOfData_)
      {
         const std::size_t index = TiltGrid::index(degree, cell);
         grid.dbz_[index]        = std::fmax(
            grid.dbz_[index], values[std::min(level, values.size() - 1)]);

         // Power for now
         float power = getPower(gate);
         if (beside > 0)
         {
            static constexpr float kGates_ = 3.0f;
            power = (power + getPower(gate + 1) +
                     (gate > 0 ? getPower(gate - 1) : 0.0f)) /
                    kGates_;
         }
         grid.hailDbz_[index] = std::fmax(grid.hailDbz_[index], power);
      }
   }
}

TiltGrid GetTiltGrid(const ElevationScan& scan, float elevationDegrees)
{
   static constexpr std::size_t kCells_ =
      TiltGrid::kRadials_ * TiltGrid::kGates_;

   TiltGrid grid {};
   grid.elevationDegrees_ = elevationDegrees;
   grid.dbz_.assign(kCells_, kNone_);
   grid.hailDbz_.assign(kCells_, kNone_);

   // Where cells begin and end, along the beam
   std::vector<double> edges(TiltGrid::kGates_ + 1);
   for (std::size_t i = 0; i < edges.size(); ++i)
   {
      edges[i] = GetSlantRange(
         static_cast<double>(i) * TiltGrid::kGateMeters_, elevationDegrees);
   }

   static constexpr float kTen_ = 10.0f;

   std::vector<float> values {}; // By level
   std::vector<float> powers {};
   float              scale  = 0.0f;
   float              offset = 0.0f;

   const auto add = [&](const GenericRadarData& radial, std::size_t degree)
   {
      const auto moment = radial.moment_data_block(DataBlockType::MomentRef);
      if (moment == nullptr || moment->scale() == 0.0f)
      {
         return;
      }

      static constexpr std::uint8_t kWordSize_ = 8;
      const bool byte = moment->data_word_size() == kWordSize_;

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

      if (byte)
      {
         AddRadial<std::uint8_t>(*moment, values, powers, edges, degree, grid);
      }
      else
      {
         AddRadial<std::uint16_t>(*moment, values, powers, edges, degree, grid);
      }
   };

   static constexpr float kCircle_ = 360.0f;

   std::vector<bool> found(TiltGrid::kRadials_, false);
   for (const auto& [index, radial] : scan)
   {
      if (radial != nullptr)
      {
         const float azimuth =
            std::fmod(radial->azimuth_angle().value() + kCircle_, kCircle_);
         const auto degree =
            static_cast<std::size_t>(azimuth) % TiltGrid::kRadials_;
         found[degree] = true;
         add(*radial, degree);
      }
   }

   // Radials one degree apart are not lined up with the cells, and can skip one
   for (const auto& [index, radial] : scan)
   {
      if (radial == nullptr)
      {
         continue;
      }
      const float azimuth =
         std::fmod(radial->azimuth_angle().value() + kCircle_, kCircle_);
      const auto  degree = static_cast<std::size_t>(azimuth);
      const float part   = azimuth - static_cast<float>(degree);

      static constexpr float kHalf_ = 0.5f;
      const std::size_t      next =
         (degree + (part < kHalf_ ? TiltGrid::kRadials_ - 1 : 1)) %
         TiltGrid::kRadials_;
      if (!found[next])
      {
         add(*radial, next);
      }
   }

   for (float& value : grid.hailDbz_)
   {
      value = kTen_ * std::log10(value); // NaN stays
   }
   return grid;
}

static std::shared_ptr<ElevationScan> MakeScan(const GenericRadarData& first,
                                               const SavedColumns&     saved,
                                               ColumnProduct           product)
{
   const ColumnGrid& columns = saved.columns_;
   const float       scale =
      product == ColumnProduct::SevereHailPercent ? kTenths_ : kHundredths_;

   const auto getValue = [&](std::size_t i)
   {
      switch (product)
      {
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

   const bool needsFreezing = product != ColumnProduct::VilDensity;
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
