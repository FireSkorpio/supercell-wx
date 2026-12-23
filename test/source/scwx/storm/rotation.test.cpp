#include <scwx/storm/rotation.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace scwx::storm
{

static constexpr std::size_t kRadials_   = 720; // Half a degree each
static constexpr std::size_t kGates_     = 400;
static constexpr float       kFirstGate_ = 2125.0f;
static constexpr float       kGate_      = 250.0f;

static double Radians(double degrees)
{
   return degrees * std::numbers::pi / 180.0;
}

/**
 * Made-up sweep with a steady wind and a Rankine vortex in it.
 *
 * @param spin Tangential speed at the edge of the core in m/s, positive for
 *             counterclockwise
 */
static VelocitySweep MakeVortex(double spin,
                                double azimuth = 90.0,
                                double meters  = 50000.0,
                                double core    = 1000.0)
{
   VelocitySweep sweep {.radials_         = kRadials_,
                        .gates_           = kGates_,
                        .firstGateMeters_ = kFirstGate_,
                        .gateMeters_      = kGate_};
   sweep.values_.assign(kRadials_ * kGates_, 0.0f);
   sweep.nyquist_.assign(kRadials_, 30.0f);

   const double cx = meters * std::sin(Radians(azimuth));
   const double cy = meters * std::cos(Radians(azimuth));

   for (std::size_t r = 0; r < kRadials_; ++r)
   {
      const float az = static_cast<float>(r) * 0.5f + 0.25f;
      sweep.azimuths_.push_back(az);
      const double ux = std::sin(Radians(az));
      const double uy = std::cos(Radians(az));

      for (std::size_t g = 0; g < kGates_; ++g)
      {
         const double range = kFirstGate_ + static_cast<double>(g) * kGate_;
         const double dx    = range * ux - cx;
         const double dy    = range * uy - cy;
         const double d     = std::hypot(dx, dy);

         double speed = 0.0;
         if (d > 0.0)
         {
            speed = (d < core) ? spin * d / core : spin * core / d;
         }
         // Counterclockwise is (-dy, dx); 10 m/s from the west everywhere
         const double vx = d > 0.0 ? -dy / d * speed : 0.0;
         const double vy = d > 0.0 ? dx / d * speed : 0.0;
         sweep.at(r, g)  = static_cast<float>((vx + 10.0) * ux + vy * uy);
      }
   }
   return sweep;
}

static std::pair<float, float> GetExtremes(const VelocitySweep& sweep,
                                           float minMeters = 0.0f)
{
   float low  = std::numeric_limits<float>::infinity();
   float high = -low;
   for (std::size_t r = 0; r < sweep.radials_; ++r)
   {
      for (std::size_t g = 0; g < sweep.gates_; ++g)
      {
         const float range = kFirstGate_ + static_cast<float>(g) * kGate_;
         const float value = sweep.at(r, g);
         if (range >= minMeters && !std::isnan(value))
         {
            low  = std::min(low, value);
            high = std::max(high, value);
         }
      }
   }
   return {low, high};
}

TEST(Rotation, CounterclockwiseIsPositive)
{
   VelocitySweep sweep = MakeVortex(30.0);
   MakeNormalizedRotation(sweep);
   const auto [low, high] = GetExtremes(sweep);
   EXPECT_GT(high, 1.0f);
   EXPECT_GT(high, -low);
}

TEST(Rotation, ClockwiseIsNegative)
{
   VelocitySweep sweep = MakeVortex(-30.0);
   MakeNormalizedRotation(sweep);
   const auto [low, high] = GetExtremes(sweep);
   EXPECT_LT(low, -1.0f);
   EXPECT_GT(-low, high);
}

TEST(Rotation, SteadyWindIsQuiet)
{
   VelocitySweep sweep = MakeVortex(0.0);
   MakeNormalizedRotation(sweep);
   const auto [low, high] = GetExtremes(sweep);
   EXPECT_LT(high, 0.1f);
   EXPECT_GT(low, -0.1f);
}

TEST(Rotation, WeakSpinIsNotSignificant)
{
   VelocitySweep sweep = MakeVortex(3.0, 90.0, 50000.0, 3000.0);
   MakeNormalizedRotation(sweep);
   const auto [low, high] = GetExtremes(sweep);
   EXPECT_LT(high, 1.0f);
   EXPECT_GT(high, 0.0f);
}

TEST(Rotation, NothingNearTheRadar)
{
   VelocitySweep sweep = MakeVortex(30.0, 90.0, 6000.0);
   MakeNormalizedRotation(sweep);
   for (std::size_t r = 0; r < sweep.radials_; ++r)
   {
      for (std::size_t g = 0; g < 30; ++g) // Within 9.4 km
      {
         EXPECT_TRUE(std::isnan(sweep.at(r, g)));
      }
   }
}

TEST(Rotation, SameStrengthFartherOutStaysClose)
{
   VelocitySweep near = MakeVortex(30.0, 200.0, 30000.0, 1500.0);
   VelocitySweep far  = MakeVortex(30.0, 200.0, 90000.0, 1500.0);
   MakeNormalizedRotation(near);
   MakeNormalizedRotation(far);
   const float nearHigh = GetExtremes(near).second;
   const float farHigh  = GetExtremes(far).second;
   EXPECT_GT(farHigh, nearHigh * 0.5f);
   EXPECT_LT(farHigh, nearHigh * 2.0f);
}

TEST(Rotation, MissingDataStaysMissing)
{
   VelocitySweep sweep = MakeVortex(30.0);
   std::fill(sweep.values_.begin(), sweep.values_.end(),
             std::numeric_limits<float>::quiet_NaN());
   MakeNormalizedRotation(sweep);
   for (float value : sweep.values_)
   {
      EXPECT_TRUE(std::isnan(value));
   }
}

} // namespace scwx::storm
