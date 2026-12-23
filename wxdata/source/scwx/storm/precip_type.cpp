#include "changed_moment.hpp"

#include <scwx/network/cpr.hpp>
#include <scwx/storm/precip_type.hpp>
#include <scwx/util/logger.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <functional>
#include <list>
#include <mutex>
#include <numeric>

#include <cpr/cpr.h>
#include <fmt/chrono.h>
#include <fmt/format.h>

namespace scwx::storm
{

using wsr88d::rda::DataBlockType;
using wsr88d::rda::ElevationScan;

static const std::string logPrefix_ = "scwx::storm::precip_type";
static const auto        logger_    = util::Logger::Create(logPrefix_);

// NOAA Open Data on AWS, free and without a key
static const std::string kUrl_ {
   "https://noaa-hrrr-bdp-pds.s3.amazonaws.com/"
   "hrrr.{0:%Y%m%d}/conus/hrrr.t{0:%H}z.wrfsfcf{1:02}.grib2"};

const std::string& GetPrecipTypeName(PrecipType type)
{
   static const std::array<std::string, kPrecipTypeCount_> kNames_ {
      "rain", "sleet or mix", "freezing rain", "snow"};
   return kNames_.at(static_cast<std::size_t>(type));
}

std::optional<PrecipType>
PrecipTypeMap::Get(const common::Coordinate& place) const
{
   const auto index = grid_.GetIndex(place);
   return index.has_value() ? std::optional {types_[*index]} : std::nullopt;
}

double GetWetBulb(double celsius, double dewPointCelsius)
{
   // Magnus formula for the pressure of water vapor in hPa
   static constexpr double kA_ = 6.112;
   static constexpr double kB_ = 17.62;
   static constexpr double kC_ = 243.12;

   // Psychrometer equation near sea level, hPa per degree
   static constexpr double kPsychrometer_ = 0.662;
   static constexpr int    kSteps_        = 20;

   const auto getPressure = [](double temperature)
   { return kA_ * std::exp(kB_ * temperature / (kC_ + temperature)); };

   const double vapor = getPressure(std::min(dewPointCelsius, celsius));

   double low  = std::min(dewPointCelsius, celsius);
   double high = celsius;
   for (int i = 0; i < kSteps_; ++i)
   {
      const double middle = std::midpoint(low, high);
      if (getPressure(middle) - kPsychrometer_ * (celsius - middle) > vapor)
      {
         high = middle;
      }
      else
      {
         low = middle;
      }
   }
   return std::midpoint(low, high);
}

namespace
{

struct Fields
{
   const grib::GribField* rain_ {};
   const grib::GribField* snow_ {};
   const grib::GribField* sleet_ {};
   const grib::GribField* freezingRain_ {};
   const grib::GribField* temperature_ {};
   const grib::GribField* dewPoint_ {};
};

} // namespace

static std::optional<Fields>
FindFields(const std::vector<grib::GribField>& fields)
{
   // Category and number. The second number is what NCEP used at first.
   static constexpr std::uint8_t kTemperature_ = 0;
   static constexpr std::uint8_t kMoisture_    = 1;

   const auto find = [&](std::uint8_t                category,
                         std::array<std::uint8_t, 2> numbers)
      -> const grib::GribField*
   {
      const auto it = std::ranges::find_if(
         fields,
         [&](const grib::GribField& field)
         {
            return field.category_ == category &&
                   std::ranges::find(numbers, field.number_) != numbers.cend();
         });
      return it != fields.cend() ? &*it : nullptr;
   };

   // NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers)
   const Fields found {.rain_         = find(kMoisture_, {33, 192}),
                       .snow_         = find(kMoisture_, {36, 195}),
                       .sleet_        = find(kMoisture_, {35, 194}),
                       .freezingRain_ = find(kMoisture_, {34, 193}),
                       .temperature_  = find(kTemperature_, {0, 0}),
                       .dewPoint_     = find(kTemperature_, {6, 6})};
   // NOLINTEND(cppcoreguidelines-avoid-magic-numbers)

   for (const auto* field : {found.rain_,
                             found.snow_,
                             found.sleet_,
                             found.freezingRain_,
                             found.temperature_,
                             found.dewPoint_})
   {
      if (field == nullptr ||
          field->grid_.definition() != found.rain_->grid_.definition())
      {
         return std::nullopt;
      }
   }
   return found;
}

/** Spreads the types to empty places within so many cells. */
static void Spread(std::vector<std::optional<PrecipType>>& types,
                   std::size_t                             columns,
                   std::size_t                             cells)
{
   std::vector<std::size_t> edge {};
   for (std::size_t i = 0; i < types.size(); ++i)
   {
      if (types[i].has_value())
      {
         edge.push_back(i);
      }
   }

   std::vector<std::size_t> next {};
   for (std::size_t step = 0; step < cells && !edge.empty(); ++step)
   {
      next.clear();
      const auto fill = [&](std::size_t from, std::size_t to)
      {
         if (!types[to].has_value())
         {
            types[to] = types[from];
            next.push_back(to);
         }
      };
      for (const std::size_t i : edge)
      {
         if (i % columns > 0)
         {
            fill(i, i - 1);
         }
         if (i % columns + 1 < columns)
         {
            fill(i, i + 1);
         }
         if (i >= columns)
         {
            fill(i, i - columns);
         }
         if (i + columns < types.size())
         {
            fill(i, i + columns);
         }
      }
      std::swap(edge, next);
   }
}

std::shared_ptr<const PrecipTypeMap>
MakePrecipTypeMap(const std::vector<grib::GribField>& fields)
{
   static constexpr float       kYes_        = 0.5f;
   static constexpr std::size_t kSpread_     = 10; // Cells of 3 km
   static constexpr double      kKelvin_     = 273.15;
   static constexpr double      kSnow_       = 1.0; // Wet bulb, Celsius
   static constexpr double      kWarmest_    = 2.0;

   const auto found = FindFields(fields);
   if (!found.has_value())
   {
      return nullptr;
   }

   const grib::LambertGrid& grid = found->rain_->grid_;
   const std::size_t        size = grid.size();

   std::vector<std::optional<PrecipType>> known(size);
   for (std::size_t i = 0; i < size; ++i)
   {
      const bool rain     = found->rain_->values_[i] > kYes_;
      const bool snow     = found->snow_->values_[i] > kYes_;
      const bool sleet    = found->sleet_->values_[i] > kYes_;
      const bool freezing = found->freezingRain_->values_[i] > kYes_;

      if (freezing)
      {
         known[i] = PrecipType::FreezingRain; // The most dangerous
      }
      else if (sleet || (rain && snow))
      {
         known[i] = PrecipType::Mix;
      }
      else if (snow)
      {
         known[i] = PrecipType::Snow;
      }
      else if (rain)
      {
         known[i] = PrecipType::Rain;
      }
   }

   auto near = known;
   Spread(near, grid.definition().columns_, kSpread_);

   std::vector<PrecipType> types(size, PrecipType::Rain);
   for (std::size_t i = 0; i < size; ++i)
   {
      if (known[i].has_value())
      {
         types[i] = *known[i];
         continue;
      }

      const double celsius = found->temperature_->values_[i] - kKelvin_;
      if (celsius > 0.0 &&
          (celsius + found->dewPoint_->values_[i] - kKelvin_) / 2.0 >
             2.0 * kWarmest_)
      {
         continue; // Clearly rain. The rest takes longer to work out.
      }

      const double wetBulb =
         GetWetBulb(celsius, found->dewPoint_->values_[i] - kKelvin_);
      if (wetBulb > kWarmest_)
      {
         continue;
      }

      if (near[i].has_value() && *near[i] != PrecipType::Rain &&
          (*near[i] != PrecipType::FreezingRain || celsius <= kSnow_))
      {
         types[i] = *near[i];
      }
      else if (near[i] == PrecipType::Rain && wetBulb > 0.0)
      {
         types[i] = PrecipType::Rain;
      }
      else
      {
         types[i] = wetBulb <= kSnow_ ? PrecipType::Snow : PrecipType::Rain;
      }
   }

   return std::make_shared<const PrecipTypeMap>(grid, std::move(types));
}

std::vector<ByteRange> FindPrecipFields(std::string_view index)
{
   // 71:47905340:d=2021021512:TMP:2 m above ground:1 hour fcst:
   static constexpr std::array<std::string_view, 6> kFields_ {
      ":TMP:2 m above ground:",
      ":DPT:2 m above ground:",
      ":CSNOW:surface:",
      ":CICEP:surface:",
      ":CFRZR:surface:",
      ":CRAIN:surface:"};

   std::vector<ByteRange>              ranges {};
   std::array<bool, kFields_.size()>   found {};
   std::optional<std::size_t>          lastWanted {};

   while (!index.empty())
   {
      const std::string_view line = index.substr(0, index.find('\n'));
      index.remove_prefix(std::min(line.size() + 1, index.size()));

      const std::size_t colon = line.find(':');
      std::size_t       start = 0;
      if (colon == std::string_view::npos ||
          std::from_chars(line.data() + colon + 1, // NOLINT
                          line.data() + line.size(), // NOLINT
                          start)
                .ec != std::errc {})
      {
         continue;
      }

      const auto field = std::ranges::find_if(
         kFields_,
         [&](std::string_view name)
         { return line.find(name) != std::string_view::npos; });
      // An average over the hour can have the same name
      const auto number =
         static_cast<std::size_t>(std::distance(kFields_.begin(), field));
      const bool wanted = field != kFields_.end() && !found[number] &&
                          line.find(" ave ") == std::string_view::npos;

      if (lastWanted.has_value() && start > 0)
      {
         ranges[*lastWanted].last_ = start - 1;
      }
      if (wanted)
      {
         found[number] = true;
         if (!lastWanted.has_value())
         {
            ranges.push_back({.first_ = start, .last_ = {}});
            lastWanted = ranges.size() - 1;
         }
         else
         {
            ranges[*lastWanted].last_.reset(); // Goes on
         }
      }
      else
      {
         lastWanted.reset();
      }
   }

   // A server answers an impossible range with the whole file
   const bool usable = std::ranges::all_of(
      ranges,
      [](const ByteRange& range)
      { return !range.last_.has_value() || *range.last_ > range.first_; });

   return usable && std::ranges::all_of(found, std::identity {}) ?
             ranges :
             std::vector<ByteRange> {};
}

static std::optional<std::string>
Download(const std::string&              url,
         const std::optional<ByteRange>& range,
         const std::atomic<bool>&        running)
{
   auto header = network::cpr::GetHeader();
   if (range.has_value())
   {
      header["Range"] = fmt::format(
         "bytes={}-{}",
         range->first_,
         range->last_.has_value() ? std::to_string(*range->last_) : "");
   }

   auto response = ::cpr::Get(::cpr::Url {url},
                              header,
                              network::cpr::GetDefaultTimeout(),
                              network::cpr::GetDefaultConnectTimeout(),
                              network::cpr::GetDefaultLowSpeed(),
                              network::cpr::GetDefaultProgressCallback(running));

   // Never the whole file. It has more than 100 MB.
   if (response.status_code != (range.has_value() ?
                                   ::cpr::status::HTTP_PARTIAL_CONTENT :
                                   ::cpr::status::HTTP_OK))
   {
      if (running)
      {
         logger_->debug("Request for {} failed: {} ({})",
                        url,
                        response.status_code == 0 ? response.error.message :
                                                    response.status_line,
                        response.status_code);
      }
      return std::nullopt;
   }
   return std::move(response.text);
}

std::shared_ptr<const PrecipTypeMap>
DownloadPrecipTypeMap(std::chrono::sys_time<std::chrono::hours> hour,
                      const std::atomic<bool>&                  running)
{
   // A run is there about 55 minutes after its hour. Late ones happen.
   static constexpr int kMostHours_ = 4;

   for (int ahead = 1; ahead <= kMostHours_ && running; ++ahead)
   {
      const auto        run = hour - std::chrono::hours {ahead};
      const std::string url = fmt::format(fmt::runtime(kUrl_), run, ahead);

      const auto index  = Download(url + ".idx", std::nullopt, running);
      const auto ranges = index.has_value() ? FindPrecipFields(*index) :
                                              std::vector<ByteRange> {};

      std::string data {};
      bool        complete = !ranges.empty();
      for (const ByteRange& range : ranges)
      {
         const auto part = Download(url, range, running);
         if (!part.has_value())
         {
            complete = false;
            break;
         }
         data += *part;
      }
      if (!complete)
      {
         continue;
      }

      const auto fields = grib::ParseGrib(data);
      if (auto map =
             fields.has_value() ? MakePrecipTypeMap(*fields) : nullptr;
          map != nullptr)
      {
         logger_->debug("Precipitation types from {}", url);
         return map;
      }
   }

   if (running)
   {
      logger_->warn("No precipitation types for {:%Y-%m-%d %H}Z", hour);
   }
   return nullptr;
}

/** The types along a radial, one for each kilometer. */
static std::vector<std::uint16_t> GetOffsets(const PrecipTypeMap&      types,
                                             const common::Coordinate& radar,
                                             double      azimuthDegrees,
                                             double      groundScale,
                                             std::size_t kilometers)
{
   static constexpr double kEarthKilometers_ = 6371.0;
   static constexpr double kHalf_            = 0.5;

   const double latitude = radar.latitude_ * common::kDegreesToRadians;
   const double azimuth  = azimuthDegrees * common::kDegreesToRadians;
   const double north    = std::cos(azimuth);
   const double east     = std::sin(azimuth);

   std::vector<std::uint16_t> offsets(kilometers);
   for (std::size_t i = 0; i < kilometers; ++i)
   {
      const double angle =
         (static_cast<double>(i) + kHalf_) * groundScale / kEarthKilometers_;
      const double sine = std::sin(latitude) * std::cos(angle) +
                          std::cos(latitude) * std::sin(angle) * north;
      const double longitude =
         std::atan2(east * std::sin(angle) * std::cos(latitude),
                    std::cos(angle) - std::sin(latitude) * sine);

      const auto type = types.Get(
         {std::asin(sine) / common::kDegreesToRadians,
          radar.longitude_ + longitude / common::kDegreesToRadians});
      offsets[i] = static_cast<std::uint16_t>(
         static_cast<std::uint16_t>(type.value_or(PrecipType::Rain)) *
         kPrecipLevels_);
   }
   return offsets;
}

static std::shared_ptr<ElevationScan> MakeScan(const ElevationScan&      scan,
                                               const PrecipTypeMap&      types,
                                               const common::Coordinate& radar,
                                               float elevationDegrees)
{
   static constexpr double kMetersPerKilometer_ = 1000.0;

   const double groundScale =
      std::cos(elevationDegrees * common::kDegreesToRadians);

   auto result = std::make_shared<ElevationScan>();
   for (const auto& [index, radial] : scan)
   {
      const auto moment =
         radial != nullptr ?
            radial->moment_data_block(DataBlockType::MomentRef) :
            nullptr;
      if (moment == nullptr)
      {
         result->emplace(index, radial);
         continue;
      }

      const auto*  original =
         static_cast<const std::uint8_t*>(moment->data_moments());
      const double first    = moment->data_moment_range_raw();
      const double interval = moment->data_moment_range_sample_interval_raw();

      static constexpr std::uint8_t kRangeFolded_ = 1;
      const std::int16_t            threshold =
         std::max<std::int16_t>(2, moment->snr_threshold_raw());

      std::vector<std::uint16_t> levels(moment->number_of_data_moment_gates());
      const auto                 getKilometer = [&](std::size_t gate)
      {
         return static_cast<std::size_t>(
            std::max(0.0, first + static_cast<double>(gate) * interval) /
            kMetersPerKilometer_);
      };
      const auto offsets = GetOffsets(types,
                                      radar,
                                      radial->azimuth_angle().value(),
                                      groundScale,
                                      getKilometer(levels.size()) + 1);

      for (std::size_t gate = 0; gate < levels.size(); ++gate)
      {
         // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic)
         const std::uint8_t level = original[gate];
         if (level == kRangeFolded_)
         {
            levels[gate] = level;
         }
         else if (level >= threshold)
         {
            levels[gate] = static_cast<std::uint16_t>(
               level + offsets[getKilometer(gate)]);
         }
      }

      result->emplace(index,
                      std::make_shared<ChangedRadial>(
                         radial,
                         DataBlockType::MomentRef,
                         std::make_shared<ChangedBlock>(moment,
                                                        std::move(levels),
                                                        moment->scale(),
                                                        moment->offset())));
   }
   return result;
}

std::shared_ptr<ElevationScan>
GetPrecipScan(const std::shared_ptr<ElevationScan>&       scan,
              const std::shared_ptr<const PrecipTypeMap>& types,
              const common::Coordinate&                   radar,
              float                                       elevationDegrees)
{
   struct Saved
   {
      std::weak_ptr<ElevationScan>       scan_ {};
      std::weak_ptr<const PrecipTypeMap> types_ {};
      std::weak_ptr<ElevationScan>       result_ {};
   };
   static std::mutex       mutex {};
   static std::list<Saved> list {};

   if (scan == nullptr || types == nullptr)
   {
      return scan;
   }

   // Radars send reflectivity in 8 bits. Leave anything else alone.
   static constexpr std::uint8_t kWordSize_ = 8;
   for (const auto& [index, radial] : *scan)
   {
      const auto moment =
         radial != nullptr ?
            radial->moment_data_block(DataBlockType::MomentRef) :
            nullptr;
      if (moment != nullptr && moment->data_word_size() != kWordSize_)
      {
         return scan;
      }
   }

   // Panels that ask at the same time wait here, and then share the result
   const std::scoped_lock lock {mutex};

   std::erase_if(list,
                 [](const Saved& saved)
                 {
                    return saved.scan_.expired() || saved.types_.expired() ||
                           saved.result_.expired();
                 });
   for (const Saved& saved : list)
   {
      if (saved.scan_.lock() == scan && saved.types_.lock() == types)
      {
         if (auto result = saved.result_.lock(); result != nullptr)
         {
            return result;
         }
      }
   }

   auto result = MakeScan(*scan, *types, radar, elevationDegrees);
   list.push_back({scan, types, result});
   return result;
}

} // namespace scwx::storm
