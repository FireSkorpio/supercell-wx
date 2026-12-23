#pragma once

#include <scwx/common/color_table.hpp>

#include <array>
#include <cstddef>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace scwx::storm
{

/** What a custom product can ask for at a height. */
enum class CustomMoment
{
   Reflectivity,             // dBZ
   DifferentialReflectivity, // dB
   CorrelationCoefficient,   // 0 to 1
   SpecificPhase,            // KDP, degrees per kilometer
   Velocity,                 // Meters per second, dealiased
   SpectrumWidth,            // Meters per second
   StormRelativeVelocity,    // Meters per second, dealiased
   NormalizedRotation
};
static constexpr std::size_t kCustomMoments_ = 8;

/** What a program gets where the radar has nothing. */
float GetMissingValue(CustomMoment moment);

/** What the numbers of a product are, and how to show them. */
struct CustomCategory
{
   std::string name_ {};  // "BR"
   float       missing_ {}; // Not shown
   float       minimum_ {};
   float       maximum_ {};
   std::string units_ {};
   // From what the program returns to the units here
   float       factor_ {1.0f};
   // Null for the colors of the product with that name
   std::shared_ptr<common::ColorTable> colorTable_ {};
};

/** Everything above one place, for one run of a program. */
struct CustomColumn
{
   struct Levels
   {
      // Meters above the radar, lowest first, and the value at each of them
      std::span<const float> heights_ {};
      std::vector<float>     values_ {}; // Without NaN
   };

   std::array<Levels, kCustomMoments_> moments_ {};

   // Meters above the radar
   float zeroMeters_ {};
   float minus20Meters_ {};

   float rangeKilometers_ {};
   float areaSquareKilometers_ {};
   float radarMeters_ {}; // Above sea level
};

/**
 * A product the user wrote, in the format of GR2Analyst 3 (.rsl.txt files).
 *
 * Made from the public guide, "User Defined Products in GR2Analyst 3". The
 * program in the file runs once for each place, with the column of radar data
 * above it.
 */
class CustomProduct
{
public:
   struct Result
   {
      std::shared_ptr<const CustomProduct> product_ {}; // Null with an error
      std::string                          error_ {};   // "Line 12: ..."
   };

   ~CustomProduct();

   CustomProduct(const CustomProduct&)            = delete;
   CustomProduct& operator=(const CustomProduct&) = delete;
   CustomProduct(CustomProduct&&)                 = delete;
   CustomProduct& operator=(CustomProduct&&)      = delete;

   static Result Parse(std::string_view text);

   [[nodiscard]] const std::string&    name() const;
   [[nodiscard]] const CustomCategory& category() const;
   /** Without reflectivity of this much, the program does not run. */
   [[nodiscard]] float least_reflectivity() const;

   [[nodiscard]] bool Uses(CustomMoment moment) const;
   [[nodiscard]] bool UsesTemperature() const;

   /**
    * Can be called from several threads.
    *
    * @return In the units of the category, or NaN for no data
    */
   [[nodiscard]] float Run(const CustomColumn& column) const;

private:
   class Impl;
   friend class CustomParser;

   explicit CustomProduct(std::unique_ptr<Impl> impl);
   std::unique_ptr<Impl> p;
};

} // namespace scwx::storm
