#include <scwx/storm/moment_sweep.hpp>
#include <scwx/storm/hail.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>

namespace scwx::storm
{

static constexpr float kNone_ = std::numeric_limits<float>::quiet_NaN();

static constexpr float kCircle_ = 360.0f;

// KDP, as described by Park et al. 2009, "The Hydrometeor Classification
// Algorithm for the Polarimetric WSR-88D"
static constexpr float       kHeavyDbz_         = 40.0f;
static constexpr std::size_t kHeavyGates_       = 9;
static constexpr std::size_t kLightGates_       = 25;
static constexpr float       kLeastCorrelation_ = 0.9f;

template<typename Level>
static void ReadLevels(
   const wsr88d::rda::GenericRadarData::MomentDataBlock& moment,
   std::span<float>                                      values)
{
   static constexpr std::size_t kFirstValue_ = 2; // After range folded

   const std::span levels {static_cast<const Level*>(moment.data_moments()),
                           moment.number_of_data_moment_gates()};
   for (std::size_t gate = 0; gate < levels.size(); ++gate)
   {
      if (levels[gate] >= kFirstValue_)
      {
         values[gate] = (static_cast<float>(levels[gate]) - moment.offset()) /
                        moment.scale();
      }
   }
}

std::optional<MomentSweep>
GetMomentSweep(const wsr88d::rda::ElevationScan& scan,
               wsr88d::rda::DataBlockType        type)
{
   const auto getMoment = [&](const auto& radial)
   { return radial != nullptr ? radial->moment_data_block(type) : nullptr; };

   MomentSweep sweep {};
   for (const auto& [index, radial] : scan)
   {
      const auto moment = getMoment(radial);
      if (moment != nullptr)
      {
         sweep.gates_ = std::max<std::size_t>(
            sweep.gates_, moment->number_of_data_moment_gates());
      }
   }
   if (sweep.gates_ == 0)
   {
      return std::nullopt;
   }

   sweep.radials_ = static_cast<std::size_t>(scan.crbegin()->first) + 1;
   sweep.values_.assign(sweep.radials_ * sweep.gates_, kNone_);
   sweep.nyquist_.assign(sweep.radials_, 0.0f);
   sweep.azimuths_.assign(sweep.radials_, 0.0f);

   for (const auto& [index, radial] : scan)
   {
      const auto moment = getMoment(radial);
      if (moment == nullptr || moment->scale() == 0.0f)
      {
         continue;
      }
      if (sweep.gateMeters_ == 0.0f)
      {
         sweep.firstGateMeters_ = moment->data_moment_range_raw();
         sweep.gateMeters_ = moment->data_moment_range_sample_interval_raw();
      }
      sweep.azimuths_[index] = radial->azimuth_angle().value();

      const auto values =
         std::span {sweep.values_}.subspan(index * sweep.gates_, sweep.gates_);

      static constexpr std::uint8_t kWordSize_ = 8;
      if (moment->data_word_size() == kWordSize_)
      {
         ReadLevels<std::uint8_t>(*moment, values);
      }
      else
      {
         ReadLevels<std::uint16_t>(*moment, values);
      }
   }
   return sweep;
}

/** Joins phase that went past 360 degrees and started over. */
static void Unfold(std::span<float> phase)
{
   static constexpr float kHalf_ = kCircle_ / 2.0f;

   // Noise jumps around, so compare with the average of what came before
   static constexpr float kPart_ = 0.1f;

   float average = kNone_;
   for (float& value : phase)
   {
      if (std::isnan(value))
      {
         continue;
      }
      if (std::isnan(average))
      {
         average = value;
      }
      while (average - value > kHalf_)
      {
         value += kCircle_;
      }
      average += (value - average) * kPart_;
   }
}

/** Average of the gates around each one, where at least half have a value. */
static std::vector<float> GetSmooth(std::span<const float> values,
                                    std::size_t            window)
{
   const std::size_t  half = window / 2;
   std::vector<float> smooth(values.size(), kNone_);

   double      sum   = 0.0;
   std::size_t count = 0;
   for (std::size_t i = 0; i < values.size() + half; ++i)
   {
      if (i < values.size() && !std::isnan(values[i]))
      {
         sum += values[i];
         ++count;
      }
      if (i >= window && !std::isnan(values[i - window]))
      {
         sum -= values[i - window];
         --count;
      }
      if (i >= half && count > half)
      {
         smooth[i - half] =
            static_cast<float>(sum / static_cast<double>(count));
      }
   }
   return smooth;
}

/** How fast values change per gate, by least squares. */
static float
GetSlope(std::span<const float> values, std::size_t gate, std::size_t window)
{
   const std::size_t half = window / 2;
   if (gate < half || gate + half >= values.size())
   {
      return kNone_;
   }

   double n  = 0.0;
   double x  = 0.0;
   double y  = 0.0;
   double xx = 0.0;
   double xy = 0.0;
   for (std::size_t i = 0; i < window; ++i)
   {
      const double value = values[gate - half + i];
      if (!std::isnan(value))
      {
         const auto place = static_cast<double>(i);
         n += 1.0;
         x += place;
         y += value;
         xx += place * place;
         xy += place * value;
      }
   }
   if (n <= static_cast<double>(half))
   {
      return kNone_;
   }
   return static_cast<float>((n * xy - x * y) / (n * xx - x * x));
}

MomentSweep GetSpecificPhase(const MomentSweep& phase,
                             const MomentSweep& correlation,
                             const MomentSweep& dbz)
{
   MomentSweep result = phase;
   std::ranges::fill(result.values_, kNone_);
   if (phase.gateMeters_ <= 0.0f)
   {
      return result;
   }

   // The other two have the same gates on radars with this data
   const auto getValue =
      [](const MomentSweep& sweep, std::size_t radial, std::size_t gate)
   {
      return radial < sweep.radials_ && gate < sweep.gates_ ?
                sweep.at(radial, gate) :
                kNone_;
   };

   static constexpr float kMetersPerKilometer_ = 1000.0f;
   // The phase grows on the way there and on the way back
   const float factor = kMetersPerKilometer_ / phase.gateMeters_ / 2.0f;

   std::vector<float> values(phase.gates_);
   for (std::size_t radial = 0; radial < phase.radials_; ++radial)
   {
      for (std::size_t gate = 0; gate < phase.gates_; ++gate)
      {
         values[gate] =
            getValue(correlation, radial, gate) >= kLeastCorrelation_ ?
               phase.at(radial, gate) :
               kNone_;
      }
      Unfold(values);

      const auto heavy = GetSmooth(values, kHeavyGates_);
      const auto light = GetSmooth(values, kLightGates_);
      for (std::size_t gate = 0; gate < phase.gates_; ++gate)
      {
         if (std::isnan(values[gate]))
         {
            continue;
         }
         const bool isHeavy = getValue(dbz, radial, gate) >= kHeavyDbz_;
         result.at(radial, gate) =
            GetSlope(isHeavy ? heavy : light,
                     gate,
                     isHeavy ? kHeavyGates_ : kLightGates_) *
            factor;
      }
   }
   return result;
}

std::vector<float> GetGroundGrid(const MomentSweep& sweep,
                                 double             elevationDegrees,
                                 std::size_t        gates)
{
   static constexpr double kHalf_ = 0.5;

   std::vector<float> grid(TiltGrid::kRadials_ * gates, kNone_);
   if (sweep.gateMeters_ <= 0.0f)
   {
      return grid;
   }

   // Around the circle, with the last one also in front and the first one also
   // at the end
   std::vector<std::pair<float, std::size_t>> radials {};
   for (std::size_t radial = 0; radial < sweep.radials_; ++radial)
   {
      const auto values =
         std::span {sweep.values_}.subspan(radial * sweep.gates_, sweep.gates_);
      // Radials that are missing were left at zero degrees
      if (sweep.azimuths_[radial] != 0.0f ||
          !std::ranges::all_of(values,
                               [](float value) { return std::isnan(value); }))
      {
         radials.emplace_back(
            std::fmod(sweep.azimuths_[radial] + kCircle_, kCircle_), radial);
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

   // Along the beam, to the middle of each cell
   std::vector<std::size_t> gateOf(gates, sweep.gates_);
   for (std::size_t i = 0; i < gates; ++i)
   {
      const double range = GetSlantRange(
         (static_cast<double>(i) + kHalf_) * TiltGrid::kGateMeters_,
         elevationDegrees);
      const double position =
         std::round((range - sweep.firstGateMeters_) / sweep.gateMeters_);
      if (position >= 0.0 && position < static_cast<double>(sweep.gates_))
      {
         gateOf[i] = static_cast<std::size_t>(position);
      }
   }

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
      for (std::size_t i = 0; i < gates; ++i)
      {
         if (gateOf[i] < sweep.gates_)
         {
            grid[cell * gates + i] = sweep.at(closest.second, gateOf[i]);
         }
      }
   }
   return grid;
}

} // namespace scwx::storm
