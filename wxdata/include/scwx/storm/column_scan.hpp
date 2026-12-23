#pragma once

#include <scwx/storm/hail.hpp>
#include <scwx/wsr88d/rda/generic_radar_data.hpp>

#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace scwx::storm
{

enum class ColumnProduct
{
   EchoTop,           // Kilometers above sea level
   Vil,               // Kilograms per square meter
   VilDensity,        // Grams per cubic meter
   SevereHailPercent, // POSH
   HailInches         // MEHS
};

/** Tilts in degrees with their reflectivity, lowest first. */
using VolumeScan =
   std::vector<std::pair<float, std::shared_ptr<wsr88d::rda::ElevationScan>>>;

/** Hail is only worked out with the height of the freezing level. */
bool NeedsFreezingLevel(ColumnProduct product);

/** The reflectivity of a tilt in each cell of the grid. */
TiltGrid GetTiltGrid(const wsr88d::rda::ElevationScan& scan,
                     float                             elevationDegrees);

/**
 * A sweep with a value for the whole column above each place, in the place of
 * the reflectivity. The time is that of the lowest tilt.
 *
 * Asking again for the same thing gives the same sweep, as long as something
 * still uses it, like GetVelocityScan.
 *
 * @param [in] radarMeters Height of the radar above sea level
 * @param [in] freezingLevel Needed for hail
 *
 * @return Null when something is missing
 */
std::shared_ptr<wsr88d::rda::ElevationScan>
GetColumnScan(const VolumeScan&                   volume,
              ColumnProduct                       product,
              double                              radarMeters,
              const std::optional<FreezingLevel>& freezingLevel);

} // namespace scwx::storm
