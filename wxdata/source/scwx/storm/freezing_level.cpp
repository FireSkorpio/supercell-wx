#include <scwx/storm/freezing_level.hpp>
#include <scwx/network/cpr.hpp>
#include <scwx/spotter/spotter_tracker.hpp>
#include <scwx/util/json.hpp>
#include <scwx/util/logger.hpp>
#include <scwx/wsr88d/rpg/graphic_product_message.hpp>

#include <algorithm>
#include <cmath>
#include <regex>
#include <utility>

#include <boost/json.hpp>
#include <cpr/cpr.h>
#include <fmt/chrono.h>
#include <fmt/format.h>

namespace scwx::storm
{

static const std::string logPrefix_ = "scwx::storm::freezing_level";
static const auto        logger_    = util::Logger::Create(logPrefix_);

static const std::string kStationUrl_ {
   "https://mesonet.agron.iastate.edu/geojson/network/RAOB.geojson"};
static const std::string kSoundingUrl_ {
   "https://mesonet.agron.iastate.edu/json/raob.py"};

static constexpr double kMetersPerKilofoot_ = 304.8;

std::optional<FreezingLevel>
GetFreezingLevel(const wsr88d::rpg::GraphicProductMessage& hailTable)
{
   //    8.6 (KFT) HEIGHT (0 DEG CELSIUS)    | 1.625  (KM) POH HEIGHT ...
   //   18.6 (KFT) HEIGHT (-20 DEG CELSIUS)  | 1.875  (KM) POH HEIGHT ...
   static const std::regex kLine_ {
      R"(^\s*(\d+\.\d+)\s*\(KFT\)\s*HEIGHT\s*\((0|-20) DEG CELSIUS\).*)"};

   const auto table = hailTable.tabular_block();
   if (table == nullptr)
   {
      return std::nullopt;
   }

   std::optional<double> zero {};
   std::optional<double> minus20 {};
   for (const auto& page : table->page_list())
   {
      for (const std::string& line : page)
      {
         std::smatch match;
         if (std::regex_match(line, match, kLine_))
         {
            (match[2] == "0" ? zero : minus20) =
               std::stod(match[1]) * kMetersPerKilofoot_;
         }
      }
   }

   if (!zero.has_value() || !minus20.has_value() || *minus20 <= *zero)
   {
      return std::nullopt;
   }
   return FreezingLevel {.zeroMeters_ = *zero, .minus20Meters_ = *minus20};
}

static const boost::json::array* GetList(const boost::json::value& json,
                                         std::string_view          key)
{
   const auto* object = json.if_object();
   const auto* value = object != nullptr ? object->if_contains(key) : nullptr;
   return value != nullptr ? value->if_array() : nullptr;
}

static std::optional<double> GetNumber(const boost::json::object& object,
                                       std::string_view           key)
{
   const auto* value = object.if_contains(key);
   return value != nullptr && value->is_number() ?
             std::optional {value->to_number<double>()} :
             std::nullopt;
}

static std::string GetText(const boost::json::object& object,
                           std::string_view           key)
{
   const auto* value = object.if_contains(key);
   const auto* text  = value != nullptr ? value->if_string() : nullptr;
   return text != nullptr ? std::string {text->data(), text->size()} :
                            std::string {};
}

std::optional<StationMap> ParseStations(std::string_view text)
{
   const boost::json::value json = util::json::ReadJsonString(text);
   const auto*              list = GetList(json, "features");
   if (list == nullptr)
   {
      logger_->warn("Unexpected answer, no list of stations");
      return std::nullopt;
   }

   StationMap stations {};
   for (const auto& feature : *list)
   {
      const auto* object = feature.if_object();
      const auto* geometry =
         object != nullptr ? object->if_contains("geometry") : nullptr;
      const auto* point =
         geometry != nullptr ? GetList(*geometry, "coordinates") : nullptr;
      if (point == nullptr || point->size() < 2 ||
          !point->at(0).is_number() || !point->at(1).is_number())
      {
         continue;
      }

      std::string id = GetText(*object, "id");
      if (!id.empty())
      {
         stations.emplace(std::move(id),
                          common::Coordinate {point->at(1).to_number<double>(),
                                              point->at(0).to_number<double>()});
      }
   }
   return stations;
}

// The highest place where it gets this cold on the way up. In winter, warm air
// can lie above cold air near the ground.
static std::optional<double>
GetHeight(const std::vector<std::pair<double, double>>& levels, double celsius)
{
   static constexpr double kStratosphere_ = 12000.0;

   std::optional<double> height {};
   for (std::size_t i = 1; i < levels.size(); ++i)
   {
      const auto& [low, warm]  = levels[i - 1];
      const auto& [high, cold] = levels[i];
      if (low > kStratosphere_)
      {
         break;
      }
      if (warm > celsius && cold <= celsius && high > low)
      {
         height = low + (high - low) * (warm - celsius) / (warm - cold);
      }
   }
   return height;
}

std::optional<std::vector<Sounding>> ParseSoundings(std::string_view text)
{
   const boost::json::value json = util::json::ReadJsonString(text);
   const auto*              list = GetList(json, "profiles");
   if (list == nullptr)
   {
      logger_->warn("Unexpected answer, no list of soundings");
      return std::nullopt;
   }

   std::vector<Sounding> soundings {};
   for (const auto& entry : *list)
   {
      const auto* object  = entry.if_object();
      const auto* profile = GetList(entry, "profile");
      if (object == nullptr || profile == nullptr)
      {
         continue;
      }

      std::vector<std::pair<double, double>> levels {}; // Meters, Celsius
      for (const auto& value : *profile)
      {
         const auto* level = value.if_object();
         if (level == nullptr)
         {
            continue;
         }
         const auto meters  = GetNumber(*level, "hght");
         const auto celsius = GetNumber(*level, "tmpc");
         if (meters.has_value() && celsius.has_value())
         {
            levels.emplace_back(*meters, *celsius);
         }
      }

      static constexpr double kCold_   = -20.0;
      const auto              zero     = GetHeight(levels, 0.0);
      const auto              minus20  = GetHeight(levels, kCold_);
      if (zero.has_value() && minus20.has_value() && *minus20 > *zero)
      {
         soundings.push_back({.station_ = GetText(*object, "station"),
                              .level_   = {.zeroMeters_    = *zero,
                                           .minus20Meters_ = *minus20}});
      }
   }
   return soundings;
}

std::optional<FreezingLevel>
GetFreezingLevel(const std::vector<Sounding>& soundings,
                 const StationMap&            stations,
                 const common::Coordinate&    place)
{
   static constexpr std::size_t kMost_          = 3;
   static constexpr double      kFarthestMiles_ = 350.0;
   static constexpr double      kNextDoorMiles_ = 15.0;

   std::vector<std::pair<double, FreezingLevel>> near {};
   for (const Sounding& sounding : soundings)
   {
      const auto station = stations.find(sounding.station_);
      if (station == stations.cend())
      {
         continue;
      }
      const double miles = spotter::GetDistanceMiles(place.latitude_,
                                                     place.longitude_,
                                                     station->second.latitude_,
                                                     station->second.longitude_);
      if (miles <= kFarthestMiles_)
      {
         near.emplace_back(std::max(miles, kNextDoorMiles_), sounding.level_);
      }
   }
   if (near.empty())
   {
      return std::nullopt;
   }

   std::ranges::sort(near, {}, &std::pair<double, FreezingLevel>::first);
   near.resize(std::min(near.size(), kMost_));

   double        total = 0.0;
   FreezingLevel sum {};
   for (const auto& [miles, level] : near)
   {
      const double weight = 1.0 / (miles * miles);
      total += weight;
      sum.zeroMeters_ += weight * level.zeroMeters_;
      sum.minus20Meters_ += weight * level.minus20Meters_;
   }
   return FreezingLevel {.zeroMeters_    = sum.zeroMeters_ / total,
                         .minus20Meters_ = sum.minus20Meters_ / total};
}

FreezingLevel GetBetween(const FreezingLevel& before,
                         const FreezingLevel& after,
                         double               part)
{
   const double t = std::clamp(part, 0.0, 1.0);
   return {.zeroMeters_ = std::lerp(before.zeroMeters_, after.zeroMeters_, t),
           .minus20Meters_ =
              std::lerp(before.minus20Meters_, after.minus20Meters_, t)};
}

static std::optional<std::string> Download(const std::string&       url,
                                           const ::cpr::Parameters& parameters,
                                           const std::atomic<bool>& running)
{
   auto response = ::cpr::Get(::cpr::Url {url},
                              parameters,
                              network::cpr::GetHeader(),
                              network::cpr::GetDefaultTimeout(),
                              network::cpr::GetDefaultConnectTimeout(),
                              network::cpr::GetDefaultLowSpeed(),
                              network::cpr::GetDefaultProgressCallback(running));

   if (response.status_code != ::cpr::status::HTTP_OK)
   {
      if (running)
      {
         logger_->warn("Request for {} failed: {} ({})",
                       url,
                       response.status_code == 0 ? response.error.message :
                                                   response.status_line,
                       response.status_code);
      }
      return std::nullopt;
   }
   return std::move(response.text);
}

std::optional<StationMap> DownloadStations(const std::atomic<bool>& running)
{
   const auto text = Download(kStationUrl_, {}, running);
   return text.has_value() ? ParseStations(*text) : std::nullopt;
}

std::optional<std::vector<Sounding>>
DownloadSoundings(std::chrono::system_clock::time_point launch,
                  const std::atomic<bool>&              running)
{
   const auto text = Download(
      kSoundingUrl_,
      {{"ts",
        fmt::format("{:%Y%m%d%H%M}",
                    std::chrono::floor<std::chrono::minutes>(launch))}},
      running);
   return text.has_value() ? ParseSoundings(*text) : std::nullopt;
}

} // namespace scwx::storm
