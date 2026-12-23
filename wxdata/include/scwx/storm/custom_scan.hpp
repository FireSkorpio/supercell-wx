#pragma once

#include <scwx/storm/column_scan.hpp>
#include <scwx/storm/custom_product.hpp>
#include <scwx/storm/storm_math.hpp>
#include <scwx/wsr88d/rda/generic_radar_data.hpp>

#include <array>
#include <memory>
#include <optional>

namespace scwx::storm
{

struct CustomInputs
{
   // By CustomMoment, for the ones the product uses. KDP needs the tilts with
   // differential phase, and everything about wind those with velocity.
   std::array<VolumeScan, kCustomMoments_> volumes_ {};

   double radarMeters_ {}; // Above sea level

   std::optional<FreezingLevel> freezingLevel_ {};
   std::optional<Motion>        motion_ {};
};

/** What the sweeps for this have to contain. */
wsr88d::rda::DataBlockType GetDataBlockType(CustomMoment moment);

/**
 * A sweep with the values of a custom product in the place of the reflectivity,
 * up to 230 km from the radar. Shared like GetColumnScan.
 *
 * @return Null when something it needs is missing
 */
std::shared_ptr<wsr88d::rda::ElevationScan>
GetCustomScan(const std::shared_ptr<const CustomProduct>& product,
              const CustomInputs&                         inputs);

} // namespace scwx::storm
