#pragma once

#include <scwx/storm/storm_math.hpp>
#include <scwx/wsr88d/rda/generic_radar_data.hpp>

#include <memory>
#include <optional>

namespace scwx::storm
{

/**
 * A copy of a sweep with its velocity changed. Everything else, such as angles
 * and other data, comes from the original.
 *
 * Asking again for the same thing gives the same copy, as long as something
 * still uses it. That tells a view that there is nothing new to draw, and lets
 * panels share the work.
 *
 * @param [in] scan Sweep with velocity
 * @param [in] dealias Correct velocity that wrapped around
 * @param [in] motion Storm motion to take out, for storm relative velocity
 * @param [in] elevationDegrees How far up the radar looked
 *
 * @return The original scan when nothing is to be done or it has no velocity
 */
std::shared_ptr<wsr88d::rda::ElevationScan>
GetVelocityScan(const std::shared_ptr<wsr88d::rda::ElevationScan>& scan,
                bool                                               dealias,
                const std::optional<Motion>&                       motion,
                float elevationDegrees);

/**
 * A copy of a sweep with normalized rotation of the dealiased velocity in place
 * of the velocity. Shared like GetVelocityScan.
 */
std::shared_ptr<wsr88d::rda::ElevationScan>
GetRotationScan(const std::shared_ptr<wsr88d::rda::ElevationScan>& scan);

} // namespace scwx::storm
