#include <scwx/storm/velocity.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace scwx::storm
{

static constexpr float kNyquist_ = 25.0f;

static VelocitySweep MakeSweep(std::size_t radials, std::size_t gates)
{
   VelocitySweep sweep {.radials_ = radials, .gates_ = gates};
   sweep.values_.assign(radials * gates, 0.0f);
   sweep.nyquist_.assign(radials, kNyquist_);
   for (std::size_t i = 0; i < radials; ++i)
   {
      sweep.azimuths_.push_back(static_cast<float>(i) * 360.0f /
                                static_cast<float>(radials));
   }
   return sweep;
}

/** What the radar would have measured. */
static void Fold(VelocitySweep& sweep)
{
   for (std::size_t r = 0; r < sweep.radials_; ++r)
   {
      const float wrap = 2.0f * sweep.nyquist_[r];
      for (std::size_t g = 0; g < sweep.gates_; ++g)
      {
         sweep.at(r, g) -= std::round(sweep.at(r, g) / wrap) * wrap;
      }
   }
}

static float GetLargestError(const VelocitySweep& a, const VelocitySweep& b)
{
   float largest = 0.0f;
   for (std::size_t i = 0; i < a.values_.size(); ++i)
   {
      if (!std::isnan(a.values_[i]) && !std::isnan(b.values_[i]))
      {
         largest = std::max(largest, std::abs(a.values_[i] - b.values_[i]));
      }
   }
   return largest;
}

/** Wind from one side, faster farther out, with a tight couplet in it. */
static VelocitySweep MakeWind(float outerSpeed)
{
   VelocitySweep sweep = MakeSweep(360, 200);
   for (std::size_t r = 0; r < sweep.radials_; ++r)
   {
      const double angle = sweep.azimuths_[r] * std::numbers::pi / 180.0;
      for (std::size_t g = 0; g < sweep.gates_; ++g)
      {
         const double speed =
            10.0 + (outerSpeed - 10.0) * static_cast<double>(g) / 200.0;
         const double dr = (static_cast<double>(r) - 200.0) / 4.0;
         const double dg = (static_cast<double>(g) - 100.0) / 8.0;
         sweep.at(r, g)  = static_cast<float>(
            speed * std::cos(angle) +
            30.0 * dr * std::exp(-(dr * dr + dg * dg) / 2.0));
      }
   }
   return sweep;
}

TEST(VelocityTest, DealiasRestoresFastWind)
{
   const VelocitySweep truth = MakeWind(60.0f);
   VelocitySweep       sweep = truth;
   Fold(sweep);
   ASSERT_GT(GetLargestError(sweep, truth), 40.0f);

   Dealias(sweep);
   EXPECT_LT(GetLargestError(sweep, truth), 0.01f);
}

TEST(VelocityTest, DealiasAcrossGapsAndSectors)
{
   VelocitySweep truth = MakeWind(60.0f);
   // Another pulse rate for part of the circle
   for (std::size_t r = 100; r < 180; ++r)
   {
      truth.nyquist_[r] = 31.0f;
   }
   VelocitySweep sweep = truth;
   Fold(sweep);
   for (std::size_t r = 0; r < sweep.radials_; ++r)
   {
      for (std::size_t g = 60; g < 75; ++g)
      {
         sweep.at(r, g) = std::numeric_limits<float>::quiet_NaN();
      }
   }

   Dealias(sweep);
   EXPECT_LT(GetLargestError(sweep, truth), 0.01f);
   EXPECT_TRUE(std::isnan(sweep.at(10, 65)));
}

TEST(VelocityTest, DealiasLeavesSlowWindAlone)
{
   const VelocitySweep truth = [] {
      VelocitySweep sweep = MakeSweep(360, 50);
      for (std::size_t r = 0; r < sweep.radials_; ++r)
      {
         for (std::size_t g = 0; g < sweep.gates_; ++g)
         {
            sweep.at(r, g) = static_cast<float>(
               15.0 * std::cos(sweep.azimuths_[r] * std::numbers::pi / 180.0));
         }
      }
      return sweep;
   }();
   VelocitySweep sweep = truth;
   Dealias(sweep);
   EXPECT_EQ(sweep.values_, truth.values_);

   // Without a known limit there is nothing to go by
   VelocitySweep unknown = MakeWind(60.0f);
   Fold(unknown);
   std::ranges::fill(unknown.nyquist_, 0.0f);
   const auto before = unknown.values_;
   Dealias(unknown);
   EXPECT_EQ(unknown.values_, before);
}

TEST(VelocityTest, StormRelative)
{
   VelocitySweep sweep = MakeSweep(360, 2);
   sweep.at(0, 1)      = std::numeric_limits<float>::quiet_NaN();

   // To the east at 22.4 m/s, over still air
   MakeStormRelative(sweep, {.headingDegrees_ = 90.0, .speedMph_ = 50.0}, 0.0f);

   EXPECT_NEAR(sweep.at(90, 0), -22.35f, 0.01f);
   EXPECT_NEAR(sweep.at(270, 0), 22.35f, 0.01f);
   EXPECT_NEAR(sweep.at(0, 0), 0.0f, 0.01f);
   EXPECT_TRUE(std::isnan(sweep.at(0, 1)));
}

} // namespace scwx::storm
