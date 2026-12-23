#pragma once

#include <cstddef>
#include <optional>
#include <vector>

namespace scwx::storm
{

/** Where the air is this cold, in meters above sea level. */
struct FreezingLevel
{
   double zeroMeters_ {};    // 0 degrees Celsius
   double minus20Meters_ {}; // -20 degrees Celsius

   bool operator==(const FreezingLevel&) const = default;
};

/**
 * Everything the radar saw on one tilt, in cells of one degree by one kilometer
 * along the ground. The radar uses the same cells for its own VIL.
 */
struct TiltGrid
{
   static constexpr std::size_t kRadials_    = 360;
   static constexpr std::size_t kGates_      = 230; // As far as hail is tested
   static constexpr double      kGateMeters_ = 1000.0;

   double             elevationDegrees_ {};
   // The strongest in each cell, NaN where there is nothing. Hail is worked out
   // from the average of three gates in a row, like the radar does, so that one
   // odd gate does not make hail.
   std::vector<float> dbz_ {};
   std::vector<float> hailDbz_ {};

   [[nodiscard]] static std::size_t index(std::size_t radial, std::size_t gate)
   {
      return radial * kGates_ + gate;
   }
};

/** Worked out from every tilt above each cell. NaN where there is nothing. */
struct ColumnGrid
{
   std::vector<float> vil_ {};     // Kilograms per square meter
   std::vector<float> echoTop_ {}; // Meters above the radar
   std::vector<float> hailIndex_ {}; // Severe hail index, J/m/s
};

/** Height of the middle of the beam above the radar. */
double GetBeamHeight(double groundMeters, double elevationDegrees);

/** How far the beam travels to get above a place on the ground. */
double GetSlantRange(double groundMeters, double elevationDegrees);

/**
 * @param [in] tilts Lowest first
 * @param [in] radarMeters Height of the radar above sea level
 * @param [in] freezingLevel Without it there is no hail index
 */
ColumnGrid GetColumns(const std::vector<TiltGrid>&        tilts,
                      double                              radarMeters,
                      const std::optional<FreezingLevel>& freezingLevel);

/** Grams per cubic meter. */
float GetVilDensity(float vil, float echoTopMeters);

/** Largest hail to expect, in inches. */
float GetHailInches(float hailIndex);

/** Chance of severe hail, 0 to 100 percent. */
float GetSevereHailPercent(float hailIndex, const FreezingLevel& freezingLevel);

} // namespace scwx::storm
