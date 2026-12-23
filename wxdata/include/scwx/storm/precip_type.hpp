#pragma once

#include <scwx/common/geographic.hpp>
#include <scwx/grib/grib_field.hpp>
#include <scwx/wsr88d/rda/generic_radar_data.hpp>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace scwx::storm
{

/** What falls at the ground. The order is that of the colors. */
enum class PrecipType : std::uint8_t
{
   Rain,
   Mix, // Sleet, or more than one kind
   FreezingRain,
   Snow
};

static constexpr std::size_t kPrecipTypeCount_ = 4;

/** Such as "freezing rain". */
const std::string& GetPrecipTypeName(PrecipType type);

/** The type at each place, whether or not anything falls there. */
class PrecipTypeMap
{
public:
   explicit PrecipTypeMap(const grib::LambertGrid& grid,
                          std::vector<PrecipType>  types) :
       grid_ {grid}, types_ {std::move(types)}
   {
   }

   /** Empty outside of the contiguous United States. */
   [[nodiscard]] std::optional<PrecipType>
   Get(const common::Coordinate& place) const;

private:
   grib::LambertGrid       grid_;
   std::vector<PrecipType> types_;
};

/**
 * Puts together the four kinds of precipitation of the model. Where it has
 * none, the closest one within 30 km counts if it is cold enough for it, and
 * otherwise the wet-bulb temperature decides between rain and snow.
 *
 * @param [in] fields Rain, snow, sleet, freezing rain, temperature and dew point
 *
 * @return Null when a field is missing
 */
std::shared_ptr<const PrecipTypeMap>
MakePrecipTypeMap(const std::vector<grib::GribField>& fields);

/** Wet-bulb temperature near sea level. All in Celsius. */
double GetWetBulb(double celsius, double dewPointCelsius);

struct ByteRange
{
   std::size_t                first_ {};
   std::optional<std::size_t> last_ {}; // Up to the end when empty

   bool operator==(const ByteRange&) const = default;
};

/**
 * Where the fields for MakePrecipTypeMap are in a file of the model.
 *
 * @param [in] index The .idx file that goes with it
 *
 * @return Empty when a field is missing
 */
std::vector<ByteRange> FindPrecipFields(std::string_view index);

/**
 * From the HRRR model, which NOAA runs every hour. Takes the newest run that is
 * there and at least an hour old at that time.
 *
 * @param [in] hour A full hour
 */
std::shared_ptr<const PrecipTypeMap>
DownloadPrecipTypeMap(std::chrono::sys_time<std::chrono::hours> hour,
                      const std::atomic<bool>&                  running);

/** Levels of reflectivity for each type in the sweep of GetPrecipScan */
static constexpr std::uint16_t kPrecipLevels_ = 256;

/**
 * A copy of a sweep with the type of precipitation in its reflectivity: the
 * original level, plus kPrecipLevels_ times the number of the type. Shared like
 * GetVelocityScan.
 *
 * @return The original scan when there is nothing to do
 */
std::shared_ptr<wsr88d::rda::ElevationScan>
GetPrecipScan(const std::shared_ptr<wsr88d::rda::ElevationScan>& scan,
              const std::shared_ptr<const PrecipTypeMap>&        types,
              const common::Coordinate&                          radar,
              float elevationDegrees);

} // namespace scwx::storm
