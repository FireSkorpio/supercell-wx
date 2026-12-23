#pragma once

#include <scwx/storm/storm_math.hpp>
#include <scwx/wsr88d/rda/generic_radar_data.hpp>

#include <cstddef>
#include <optional>
#include <vector>

namespace scwx::storm
{

/** Radial velocity of one sweep, in meters per second. Positive is away. */
struct VelocitySweep
{
   std::size_t        radials_ {};
   std::size_t        gates_ {};
   std::vector<float> values_ {};   // By radial, then gate. NaN for no value.
   std::vector<float> nyquist_ {};  // Of each radial, or zero if not known
   std::vector<float> azimuths_ {}; // Of the middle of each radial, in degrees
   float              firstGateMeters_ {}; // Distance to the middle of gate 0
   float              gateMeters_ {};

   [[nodiscard]] float& at(std::size_t radial, std::size_t gate)
   {
      return values_[radial * gates_ + gate];
   }
   [[nodiscard]] float at(std::size_t radial, std::size_t gate) const
   {
      return values_[radial * gates_ + gate];
   }
};

/** Empty when the sweep has no velocity. */
std::optional<VelocitySweep>
GetVelocitySweep(const wsr88d::rda::ElevationScan& scan);

/**
 * Corrects velocity that wrapped around because the wind was faster than the
 * radar can measure.
 *
 * Splits the sweep into regions of similar velocity, and joins them one by one,
 * the longest shared border first. Each time, one of the two is moved by whole
 * wraps, so that the velocity is continuous across the border.
 */
void Dealias(VelocitySweep& sweep);

/** Takes the motion of the storm out of the velocity. */
void MakeStormRelative(VelocitySweep& sweep,
                       const Motion&  motion,
                       float          elevationDegrees);

} // namespace scwx::storm
