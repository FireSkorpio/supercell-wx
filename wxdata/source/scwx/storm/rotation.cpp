#include <scwx/storm/rotation.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>

namespace scwx::storm
{

static constexpr float kNone_ = std::numeric_limits<float>::quiet_NaN();

static constexpr double kDegreesToRadians_ = std::numbers::pi / 180.0;

// Bins on each side, along the beam and across it at half a degree
static constexpr int    kGates_          = 2;
static constexpr double kRadialDegrees_  = 1.0;
static constexpr int    kLeastBins_      = 12; // Of 25
static constexpr int    kLeastRadials_   = 3;

// Tuned on three tornadoes and the storms around them, see DECISIONS.md
static constexpr float kSignificantShear_   = 0.012f; // 1/s, up to 30 km
static constexpr float kFullStrengthMeters_ = 30000.0f;
// Ground clutter around the radar looks like strong shear
static constexpr float kNearestMeters_ = 10000.0f;

static float GetSpacing(const VelocitySweep& sweep, std::size_t radial)
{
   const std::size_t next = (radial + 1) % sweep.radials_;
   float delta = sweep.azimuths_[next] - sweep.azimuths_[radial];
   delta       = std::fmod(delta + 540.0f, 360.0f) - 180.0f;
   return std::abs(delta);
}

/** Each value is replaced by the middle one of the 3 by 3 bins around it. */
static VelocitySweep GetMedian(const VelocitySweep& sweep)
{
   VelocitySweep result = sweep;
   std::array<float, 9> around {};
   for (std::size_t r = 0; r < sweep.radials_; ++r)
   {
      for (std::size_t g = 0; g < sweep.gates_; ++g)
      {
         if (std::isnan(sweep.at(r, g)))
         {
            continue;
         }
         std::size_t count = 0;
         for (int dr = -1; dr <= 1; ++dr)
         {
            const std::size_t other =
               (r + sweep.radials_ + static_cast<std::size_t>(dr + 1) - 1) %
               sweep.radials_;
            for (int dg = -1; dg <= 1; ++dg)
            {
               const auto gate = static_cast<std::ptrdiff_t>(g) + dg;
               if (gate < 0 || gate >= static_cast<std::ptrdiff_t>(sweep.gates_))
               {
                  continue;
               }
               const float v = sweep.at(other, static_cast<std::size_t>(gate));
               if (!std::isnan(v))
               {
                  around[count++] = v;
               }
            }
         }
         // A lone value is most likely noise
         if (count < 5)
         {
            result.at(r, g) = kNone_;
            continue;
         }
         std::nth_element(around.begin(), around.begin() + count / 2,
                          around.begin() + count);
         result.at(r, g) = around[count / 2];
      }
   }
   return result;
}

std::vector<float> GetAzimuthalShear(const VelocitySweep& original)
{
   const VelocitySweep sweep = GetMedian(original);
   std::vector<float> shear(sweep.values_.size(), kNone_);
   if (sweep.radials_ < 3 || sweep.gates_ == 0 || sweep.gateMeters_ <= 0.0f)
   {
      return shear;
   }

   // Half a degree on newer radars, one degree on the rest
   std::vector<float> spacings(sweep.radials_);
   for (std::size_t r = 0; r < sweep.radials_; ++r)
   {
      spacings[r] = GetSpacing(sweep, r);
   }
   std::vector<float> sorted = spacings;
   std::ranges::nth_element(sorted, sorted.begin() + sorted.size() / 2);
   const float spacing = std::max(0.1f, sorted[sorted.size() / 2]);
   const int   radialsAround = std::max(
      1, static_cast<int>(std::lround(kRadialDegrees_ / spacing)));

   const auto radials = static_cast<int>(sweep.radials_);
   const auto gates   = static_cast<int>(sweep.gates_);

   for (int r = 0; r < radials; ++r)
   {
      const double azimuth = sweep.azimuths_[r];
      for (int g = 0; g < gates; ++g)
      {
         if (std::isnan(sweep.at(r, g)))
         {
            continue;
         }

         const double range = sweep.firstGateMeters_ + g * sweep.gateMeters_;
         if (range <= 0.0)
         {
            continue;
         }

         // Plane v = a + b x + c y, x across the beam and y along it
         double n = 0, sx = 0, sy = 0, sxx = 0, syy = 0, sxy = 0;
         double sv = 0, sxv = 0, syv = 0;
         int    columns = 0;

         for (int dr = -radialsAround; dr <= radialsAround; ++dr)
         {
            const int other = ((r + dr) % radials + radials) % radials;
            double    angle = sweep.azimuths_[other] - azimuth;
            angle           = std::fmod(angle + 540.0, 360.0) - 180.0;
            const double x  = range * angle * kDegreesToRadians_;
            bool         any = false;

            for (int dg = -kGates_; dg <= kGates_; ++dg)
            {
               const int gate = g + dg;
               if (gate < 0 || gate >= gates)
               {
                  continue;
               }
               const float v = sweep.at(other, gate);
               if (std::isnan(v))
               {
                  continue;
               }
               const double y = dg * static_cast<double>(sweep.gateMeters_);
               n += 1;
               sx += x;
               sy += y;
               sxx += x * x;
               syy += y * y;
               sxy += x * y;
               sv += v;
               sxv += x * v;
               syv += y * v;
               any = true;
            }
            columns += any ? 1 : 0;
         }

         if (n < kLeastBins_ || columns < kLeastRadials_)
         {
            continue;
         }

         // Normal equations, by Cramer's rule
         const double det = n * (sxx * syy - sxy * sxy) -
                            sx * (sx * syy - sxy * sy) +
                            sy * (sx * sxy - sxx * sy);
         if (std::abs(det) < 1e-9)
         {
            continue;
         }
         const double b = (n * (sxv * syy - sxy * syv) -
                           sv * (sx * syy - sxy * sy) +
                           sy * (sx * syv - sxv * sy)) /
                          det;

         // Azimuth grows clockwise, so a rise toward it is counterclockwise
         shear[static_cast<std::size_t>(r) * sweep.gates_ + g] =
            static_cast<float>(b);
      }
   }

   return shear;
}

float GetNormalizedRotation(float shear, float meters)
{
   if (meters < kNearestMeters_)
   {
      return kNone_;
   }
   // Halfway between what the noise does (hardly any less with distance) and
   // what a tornado smaller than the beam does (less in step with it)
   return shear / kSignificantShear_ *
          std::sqrt(std::max(1.0f, meters / kFullStrengthMeters_));
}

void MakeNormalizedRotation(VelocitySweep& sweep)
{
   const std::vector<float> shear = GetAzimuthalShear(sweep);
   for (std::size_t r = 0; r < sweep.radials_; ++r)
   {
      for (std::size_t g = 0; g < sweep.gates_; ++g)
      {
         const std::size_t i = r * sweep.gates_ + g;
         sweep.values_[i]    = GetNormalizedRotation(
            shear[i],
            sweep.firstGateMeters_ + static_cast<float>(g) * sweep.gateMeters_);
      }
   }
}

} // namespace scwx::storm
