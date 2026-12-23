#pragma once

#include <scwx/storm/velocity.hpp>
#include <scwx/wsr88d/rda/generic_radar_data.hpp>

#include <cstddef>
#include <optional>
#include <vector>

namespace scwx::storm
{

/** Any kind of data of one sweep, not only velocity. */
using MomentSweep = VelocitySweep;

/** Empty when the sweep does not have it. */
std::optional<MomentSweep>
GetMomentSweep(const wsr88d::rda::ElevationScan& scan,
               wsr88d::rda::DataBlockType        type);

/**
 * Specific differential phase (KDP) in degrees per kilometer: how fast the phase
 * changes along the beam, there and not back.
 *
 * Works like the radar's own product. Where the reflectivity is 40 dBZ or more
 * it looks at 2 km along the beam, and elsewhere at 6 km. Only where the
 * correlation coefficient is that of rain, snow or hail.
 *
 * @param [in] phase Differential phase in degrees
 * @param [in] correlation 0 to 1, of the same radials
 * @param [in] dbz Reflectivity, of the same radials
 */
MomentSweep GetSpecificPhase(const MomentSweep& phase,
                             const MomentSweep& correlation,
                             const MomentSweep& dbz);

/**
 * The value right above each place on the ground, by radial of half a degree and
 * then gate of 250 meters, like TiltGrid. NaN where there is nothing.
 *
 * @param [in] gates Along each radial
 */
std::vector<float>
GetGroundGrid(const MomentSweep& sweep, double elevationDegrees, std::size_t gates);

} // namespace scwx::storm
