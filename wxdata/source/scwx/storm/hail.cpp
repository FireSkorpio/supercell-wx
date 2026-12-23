#include <scwx/storm/hail.hpp>
#include <scwx/common/geographic.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace scwx::storm
{

static constexpr float kNone_ = std::numeric_limits<float>::quiet_NaN();

static constexpr double kMetersPerKilometer_ = 1000.0;

// The beam bends down a bit, as if the Earth was this much larger
static constexpr double kEarthRadius_ = 6371000.0 * 4.0 / 3.0;

// VIL: Greene and Clark 1972. The first VIL product stopped at 56 dBZ. The one
// radars send now does not: on 2024-05-07 (KINX) and 2024-04-28 (KTLX) this is
// 5 to 8% above it in columns of 57 to 60 dBZ and 11 to 17% in stronger ones. With
// the limit it was up to a quarter too low.
static constexpr double kWaterFactor_ = 3.44e-6;
static constexpr double kWaterPower_  = 4.0 / 7.0;

static constexpr float kEchoTopDbz_ = 18.3f;

// Hail: Witt et al. 1998, "An Enhanced Hail Detection Algorithm for the
// WSR-88D". The numbers are the ones radars list in their own hail product.
static constexpr double kEnergyFactor_    = 5.0e-6;
static constexpr double kEnergyPower_     = 0.084;
static constexpr double kNoHailDbz_       = 40.0;
static constexpr double kAllHailDbz_      = 50.0;
static constexpr double kIndexFactor_     = 0.1;
static constexpr double kSizeFactor_      = 0.1; // Inches
static constexpr double kPercentFactor_   = 29.0;
static constexpr double kPercentOffset_   = 50.0;
static constexpr double kThresholdFactor_ = 57.5; // Per kilometer
static constexpr double kThresholdOffset_ = -121.0;
static constexpr double kLeastThreshold_  = 20.0;
static constexpr double kMostPercent_     = 100.0;

namespace
{

struct Beam
{
   double height_ {};
   float  dbz_ {kNone_};
   float  hailDbz_ {kNone_};
};

} // namespace

static double GetReflectivity(double dbz)
{
   static constexpr double kTen_ = 10.0;
   return std::pow(kTen_, dbz / kTen_);
}

double GetSlantRange(double groundMeters, double elevationDegrees)
{
   const double elevation = elevationDegrees * common::kDegreesToRadians;
   const double angle     = groundMeters / kEarthRadius_;
   return kEarthRadius_ * std::sin(angle) / std::cos(elevation + angle);
}

double GetBeamHeight(double groundMeters, double elevationDegrees)
{
   const double elevation = elevationDegrees * common::kDegreesToRadians;
   const double angle     = groundMeters / kEarthRadius_;
   return kEarthRadius_ * (std::cos(elevation) / std::cos(elevation + angle) -
                           1.0);
}

static bool MayHaveHail(const Beam& beam)
{
   return !std::isnan(beam.hailDbz_) && beam.hailDbz_ > kNoHailDbz_;
}

// Each beam stands for the air halfway to its neighbors
static double GetLayerTop(const std::vector<Beam>& beams, std::size_t i)
{
   if (i + 1 < beams.size())
   {
      return (beams[i].height_ + beams[i + 1].height_) / 2.0;
   }
   return i > 0 ? beams[i].height_ +
                     (beams[i].height_ - beams[i - 1].height_) / 2.0 :
                  beams[i].height_;
}

static double GetLayerBottom(const std::vector<Beam>& beams, std::size_t i)
{
   return i > 0 ? (beams[i].height_ + beams[i - 1].height_) / 2.0 : 0.0;
}

static float GetVil(const std::vector<Beam>& beams)
{
   double vil = 0.0;
   for (std::size_t i = 0; i < beams.size(); ++i)
   {
      if (!std::isnan(beams[i].dbz_))
      {
         vil += kWaterFactor_ *
                std::pow(GetReflectivity(beams[i].dbz_), kWaterPower_) *
                (GetLayerTop(beams, i) - GetLayerBottom(beams, i));
      }
   }
   return vil > 0.0 ? static_cast<float>(vil) : kNone_;
}

static float GetEchoTop(const std::vector<Beam>& beams)
{
   for (std::size_t i = beams.size(); i-- > 0;)
   {
      if (std::isnan(beams[i].dbz_) || beams[i].dbz_ < kEchoTopDbz_)
      {
         continue;
      }
      if (i + 1 == beams.size())
      {
         return static_cast<float>(beams[i].height_);
      }

      // The echo ends somewhere on the way to the next beam. One without an
      // echo counts as 0 dBZ.
      const Beam&  next = beams[i + 1];
      const double above =
         std::isnan(next.dbz_) ? 0.0 : std::max(next.dbz_, 0.0f);
      return static_cast<float>(beams[i].height_ +
                                (next.height_ - beams[i].height_) *
                                   (beams[i].dbz_ - kEchoTopDbz_) /
                                   (beams[i].dbz_ - above));
   }
   return kNone_;
}

static float GetHailIndex(const std::vector<Beam>& beams,
                          double                   zeroMeters,
                          double                   minus20Meters)
{
   double index = 0.0;
   for (std::size_t i = 0; i < beams.size(); ++i)
   {
      const Beam&  beam = beams[i];
      const double top  = GetLayerTop(beams, i);
      if (!MayHaveHail(beam) || top <= zeroMeters)
      {
         continue;
      }
      // A beam in the warm air only counts when the storm goes on above it
      if (beam.height_ < zeroMeters &&
          (i + 1 == beams.size() || !MayHaveHail(beams[i + 1])))
      {
         continue;
      }

      const double bottom = std::max(GetLayerBottom(beams, i), zeroMeters);
      const double middle = (top + bottom) / 2.0;

      const double hail = std::min(
         (beam.hailDbz_ - kNoHailDbz_) / (kAllHailDbz_ - kNoHailDbz_), 1.0);
      const double cold = std::min(
         (middle - zeroMeters) / (minus20Meters - zeroMeters), 1.0);
      static constexpr double kTen_ = 10.0;
      const double            energy =
         kEnergyFactor_ * std::pow(kTen_, kEnergyPower_ * beam.hailDbz_) * hail;

      index += kIndexFactor_ * energy * cold * (top - bottom);
   }
   return index > 0.0 ? static_cast<float>(index) : kNone_;
}

ColumnGrid GetColumns(const std::vector<TiltGrid>&        tilts,
                      double                              radarMeters,
                      const std::optional<FreezingLevel>& freezingLevel)
{
   static constexpr std::size_t kCells_ =
      TiltGrid::kRadials_ * TiltGrid::kGates_;

   ColumnGrid columns {};
   columns.vil_.assign(kCells_, kNone_);
   columns.echoTop_.assign(kCells_, kNone_);
   columns.hailIndex_.assign(kCells_, kNone_);

   const bool hail =
      freezingLevel.has_value() &&
      freezingLevel->minus20Meters_ > freezingLevel->zeroMeters_;
   const double zero = hail ? freezingLevel->zeroMeters_ - radarMeters : 0.0;
   const double minus20 =
      hail ? freezingLevel->minus20Meters_ - radarMeters : 0.0;

   std::vector<Beam> beams(tilts.size());
   for (std::size_t gate = 0; gate < TiltGrid::kGates_; ++gate)
   {
      static constexpr double kHalf_ = 0.5;
      const double            ground =
         (static_cast<double>(gate) + kHalf_) * TiltGrid::kGateMeters_;
      for (std::size_t i = 0; i < tilts.size(); ++i)
      {
         beams[i].height_ = GetBeamHeight(ground, tilts[i].elevationDegrees_);
      }

      for (std::size_t radial = 0; radial < TiltGrid::kRadials_; ++radial)
      {
         const std::size_t cell = TiltGrid::index(radial, gate);
         bool              echo = false;
         for (std::size_t i = 0; i < tilts.size(); ++i)
         {
            beams[i].dbz_     = tilts[i].dbz_[cell];
            beams[i].hailDbz_ = tilts[i].hailDbz_[cell];
            echo              = echo || !std::isnan(beams[i].dbz_);
         }
         if (!echo)
         {
            continue;
         }

         columns.vil_[cell]     = GetVil(beams);
         columns.echoTop_[cell] = GetEchoTop(beams);
         if (hail)
         {
            columns.hailIndex_[cell] = GetHailIndex(beams, zero, minus20);
         }
      }
   }

   return columns;
}

float GetVilDensity(float vil, float echoTopMeters)
{
   static constexpr float kGramsPerKilogram_ = 1000.0f;
   return echoTopMeters > 0.0f ? vil * kGramsPerKilogram_ / echoTopMeters :
                                 kNone_;
}

float GetHailInches(float hailIndex)
{
   return static_cast<float>(kSizeFactor_ * std::sqrt(hailIndex));
}

float GetSevereHailPercent(float hailIndex, const FreezingLevel& freezingLevel)
{
   if (std::isnan(hailIndex))
   {
      return kNone_;
   }
   if (hailIndex <= 0.0f)
   {
      return 0.0f;
   }

   // Height above the radar in the paper. Radars have since changed the offset
   // to make it the height above the sea.
   const double threshold = std::max(
      kThresholdFactor_ * freezingLevel.zeroMeters_ / kMetersPerKilometer_ +
         kThresholdOffset_,
      kLeastThreshold_);
   return static_cast<float>(
      std::clamp(kPercentFactor_ * std::log(hailIndex / threshold) +
                    kPercentOffset_,
                 0.0,
                 kMostPercent_));
}

} // namespace scwx::storm
