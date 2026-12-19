#include <scwx/spotter/spotter_network_provider.hpp>
#include <scwx/network/cpr.hpp>
#include <scwx/util/json.hpp>
#include <scwx/util/logger.hpp>

#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>

#include <boost/algorithm/string/trim.hpp>
#include <boost/json.hpp>
#include <cpr/cpr.h>

namespace scwx::spotter
{

static const std::string logPrefix_ = "scwx::spotter::spotter_network_provider";
static const auto        logger_    = util::Logger::Create(logPrefix_);

const std::string SpotterNetworkProvider::kDefaultServer_ {
   "https://www.spotternetwork.org"};

class SpotterNetworkProvider::Impl
{
public:
   explicit Impl(std::string server) : server_ {std::move(server)}
   {
      // The site answers in JSON only when this is set, on every request
      header_.insert_or_assign("Content-Type", "application/json");
   }

   std::optional<std::string> Finish(const std::string&     path,
                                     const ::cpr::Response& response) const;
   std::optional<std::string> Get(const std::string& path);
   std::optional<std::string> Post(const std::string& path,
                                   const std::string& body);

   std::string       server_;
   ::cpr::Header     header_ {network::cpr::GetHeader()};
   std::atomic<bool> running_ {true};
};

SpotterNetworkProvider::SpotterNetworkProvider(std::string server) :
    p(std::make_unique<Impl>(std::move(server)))
{
}
SpotterNetworkProvider::~SpotterNetworkProvider() = default;

std::optional<std::string>
SpotterNetworkProvider::Impl::Finish(const std::string&     path,
                                     const ::cpr::Response& response) const
{
   if (response.status_code != ::cpr::status::HTTP_OK)
   {
      if (running_)
      {
         logger_->warn("Request for {} failed: {} ({})",
                       path,
                       response.status_code == 0 ? response.error.message :
                                                   response.status_line,
                       response.status_code);
      }
      return std::nullopt;
   }

   return response.text;
}

std::optional<std::string>
SpotterNetworkProvider::Impl::Get(const std::string& path)
{
   return Finish(path,
                 ::cpr::Get(::cpr::Url {server_ + path},
                            header_,
                            network::cpr::GetDefaultTimeout(),
                            network::cpr::GetDefaultConnectTimeout(),
                            network::cpr::GetDefaultLowSpeed(),
                            network::cpr::GetDefaultProgressCallback(
                               running_)));
}

std::optional<std::string>
SpotterNetworkProvider::Impl::Post(const std::string& path,
                                   const std::string& body)
{
   return Finish(path,
                 ::cpr::Post(::cpr::Url {server_ + path},
                             header_,
                             ::cpr::Body {body},
                             network::cpr::GetDefaultTimeout(),
                             network::cpr::GetDefaultConnectTimeout(),
                             network::cpr::GetDefaultLowSpeed(),
                             network::cpr::GetDefaultProgressCallback(
                                running_)));
}

std::optional<std::vector<Position>> SpotterNetworkProvider::GetPositions()
{
   const auto text = p->Get("/positions");
   return text.has_value() ? ParsePositions(*text) : std::nullopt;
}

std::optional<std::vector<Position>> SpotterNetworkProvider::GetLastPositions(
   const std::vector<std::string>& markers)
{
   boost::json::array numbers {};

   for (const std::string& marker : markers)
   {
      std::int64_t number = 0;
      const char*  begin  = marker.data();
      const char*  end    = begin + marker.size();

      if (const auto result = std::from_chars(begin, end, number);
          result.ec == std::errc {} && result.ptr == end)
      {
         numbers.emplace_back(number);
      }
   }

   if (numbers.empty())
   {
      return std::vector<Position> {};
   }

   const auto text = p->Post(
      "/positions",
      boost::json::serialize(boost::json::object {{"markers", numbers}}));
   return text.has_value() ? ParsePositions(*text) : std::nullopt;
}

std::optional<std::vector<Report>> SpotterNetworkProvider::GetReports()
{
   const auto text = p->Get("/reports");
   return text.has_value() ? ParseReports(*text) : std::nullopt;
}

void SpotterNetworkProvider::Shutdown() noexcept
{
   p->running_ = false;
}

// Values arrive as strings, numbers or null

static std::string GetText(const boost::json::object& object,
                           std::string_view           key)
{
   std::string text {};

   if (const auto* value = object.if_contains(key); value != nullptr)
   {
      if (const auto* string = value->if_string(); string != nullptr)
      {
         text.assign(string->data(), string->size());
      }
      else if (value->is_number())
      {
         text = boost::json::serialize(*value);
      }
   }

   boost::algorithm::trim(text);
   return text;
}

static std::optional<double> GetNumber(const boost::json::object& object,
                                       std::string_view           key)
{
   const std::string text   = GetText(object, key);
   const char*       begin  = text.data();
   const char*       end    = begin + text.size();
   double            number = 0.0;

   const auto result = std::from_chars(begin, end, number);

   return (!text.empty() && result.ec == std::errc {} && result.ptr == end &&
           std::isfinite(number)) ?
             std::optional<double> {number} :
             std::nullopt;
}

static bool GetFlag(const boost::json::object& object, std::string_view key)
{
   return GetNumber(object, key).value_or(0.0) != 0.0;
}

static std::string GetName(const boost::json::object& object)
{
   std::string name = GetText(object, "first") + " " + GetText(object, "last");
   boost::algorithm::trim(name);
   return name;
}

/** Fills in what both kinds of record share. False if the place is unusable. */
template<class T>
static bool ReadCommon(const boost::json::object& object,
                       std::string_view           markerKey,
                       T&                         record)
{
   static constexpr double kMaxLatitude_  = 90.0;
   static constexpr double kMaxLongitude_ = 180.0;

   const auto latitude  = GetNumber(object, "lat");
   const auto longitude = GetNumber(object, "lon");
   const auto seconds   = GetNumber(object, "unix");

   record.marker_ = GetText(object, markerKey);
   record.name_   = GetName(object);

   if (!latitude.has_value() || !longitude.has_value() ||
       !seconds.has_value() || *seconds <= 0.0 ||
       std::abs(*latitude) > kMaxLatitude_ ||
       std::abs(*longitude) > kMaxLongitude_ ||
       // Nobody is here. It means the position was never set.
       (*latitude == 0.0 && *longitude == 0.0))
   {
      return false;
   }

   record.latitude_  = *latitude;
   record.longitude_ = *longitude;
   record.time_      = TimePoint {
      std::chrono::seconds {static_cast<std::int64_t>(*seconds)}};

   return true;
}

/** The list under a key, or null if the answer is not what we expect. */
static const boost::json::array* GetList(const boost::json::value& json,
                                         std::string_view          key)
{
   const auto* object = json.if_object();
   const auto* value = (object != nullptr) ? object->if_contains(key) : nullptr;
   const auto* list  = (value != nullptr) ? value->if_array() : nullptr;

   if (list == nullptr)
   {
      logger_->warn("Unexpected answer, no list of {}", key);
   }

   return list;
}

std::optional<std::vector<Position>>
SpotterNetworkProvider::ParsePositions(std::string_view text)
{
   const boost::json::value json = util::json::ReadJsonString(text);
   const auto*              list = GetList(json, "positions");

   if (list == nullptr)
   {
      return std::nullopt;
   }

   std::vector<Position> positions {};
   positions.reserve(list->size());

   for (const auto& value : *list)
   {
      const auto* object = value.if_object();
      Position    position {};

      if (object == nullptr || !ReadCommon(*object, "marker", position) ||
          position.marker_.empty())
      {
         continue;
      }

      // Negative is unknown. Nearly everyone who is parked sends 0, so that
      // does not mean north.
      static constexpr double kFullCircle_ = 360.0;
      if (const auto heading = GetNumber(*object, "dir");
          heading.has_value() && *heading > 0.0 && *heading <= kFullCircle_)
      {
         position.heading_ = *heading;
      }
      position.gps_ = GetFlag(*object, "gps");

      positions.push_back(std::move(position));
   }

   return positions;
}

static ReportType GetReportType(const boost::json::object& object)
{
   // Most serious first, for a report that has more than one
   static const std::vector<std::pair<std::string_view, ReportType>> kTypes_ {
      {"tornado", ReportType::Tornado},
      {"funnelcloud", ReportType::FunnelCloud},
      {"wallcloud", ReportType::WallCloud},
      {"hail", ReportType::Hail},
      {"wind", ReportType::Wind},
      {"flashflood", ReportType::FlashFlood},
      {"flood", ReportType::Flood}};

   const auto it =
      std::ranges::find_if(kTypes_,
                           [&](const auto& type)
                           { return GetFlag(object, type.first); });

   return (it != kTypes_.cend()) ? it->second : ReportType::Other;
}

std::optional<std::vector<Report>>
SpotterNetworkProvider::ParseReports(std::string_view text)
{
   const boost::json::value json = util::json::ReadJsonString(text);
   const auto*              list = GetList(json, "reports");

   if (list == nullptr)
   {
      return std::nullopt;
   }

   std::vector<Report> reports {};
   reports.reserve(list->size());

   for (const auto& value : *list)
   {
      const auto* object = value.if_object();
      Report      report {};

      if (object == nullptr || !ReadCommon(*object, "marker", report))
      {
         continue;
      }

      report.id_        = GetText(*object, "report");
      report.type_      = GetReportType(*object);
      report.place_     = GetText(*object, "city1");
      report.narrative_ = GetText(*object, "narrative");
      report.damage_    = GetFlag(*object, "damage");
      report.injury_    = GetFlag(*object, "injury");

      // Zero is how the feed says there is no number
      if (GetFlag(*object, "hailsize"))
      {
         report.hailInches_ = GetNumber(*object, "hailsize");
      }
      if (GetFlag(*object, "windspeed"))
      {
         report.windMph_ = GetNumber(*object, "windspeed");
      }
      report.windMeasured_ =
         GetNumber(*object, "windmeasure").value_or(0.0) == 1.0;

      reports.push_back(std::move(report));
   }

   return reports;
}

} // namespace scwx::spotter
