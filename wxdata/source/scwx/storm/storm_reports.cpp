#include <scwx/storm/storm_reports.hpp>
#include <scwx/network/cpr.hpp>
#include <scwx/util/json.hpp>
#include <scwx/util/logger.hpp>
#include <scwx/util/time.hpp>

#include <algorithm>
#include <cmath>

#include <boost/algorithm/string/case_conv.hpp>
#include <boost/algorithm/string/trim.hpp>
#include <boost/json.hpp>
#include <cpr/cpr.h>
#include <fmt/chrono.h>
#include <fmt/format.h>

namespace scwx::storm
{

static const std::string logPrefix_ = "scwx::storm::storm_reports";
static const auto        logger_    = util::Logger::Create(logPrefix_);

static const std::string kUrl_ {
   "https://mesonet.agron.iastate.edu/geojson/lsr.geojson"};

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
   }
   boost::algorithm::trim(text);
   return text;
}

static std::optional<double> GetNumber(const boost::json::object& object,
                                       std::string_view           key)
{
   const auto* value = object.if_contains(key);
   if (value == nullptr || !value->is_number())
   {
      return std::nullopt;
   }
   return value->to_number<double>();
}

static StormReportType GetType(const std::string& text)
{
   const auto has = [&](std::string_view part)
   { return text.find(part) != std::string::npos; };

   if (has("NON-TSTM"))
   {
      return StormReportType::Other;
   }
   if (has("TORNADO"))
   {
      return StormReportType::Tornado;
   }
   if (has("FUNNEL") || has("WATERSPOUT") || has("LANDSPOUT") ||
       has("WATER SPOUT"))
   {
      return StormReportType::Funnel;
   }
   if (has("HAIL"))
   {
      return StormReportType::Hail;
   }
   if (has("TSTM WND DMG"))
   {
      return StormReportType::WindDamage;
   }
   if (has("TSTM W"))
   {
      return StormReportType::Wind;
   }
   return has("FLOOD") ? StormReportType::Flood : StormReportType::Other;
}

std::optional<std::vector<StormReport>>
ParseStormReports(std::string_view text)
{
   const boost::json::value json   = util::json::ReadJsonString(text);
   const auto*              object = json.if_object();
   const auto*              value =
      object != nullptr ? object->if_contains("features") : nullptr;
   const auto* list = value != nullptr ? value->if_array() : nullptr;
   if (list == nullptr)
   {
      logger_->warn("Unexpected answer, no list of reports");
      return std::nullopt;
   }

   std::vector<StormReport> reports {};
   reports.reserve(list->size());

   for (const auto& feature : *list)
   {
      const auto* outer = feature.if_object();
      const auto* inner =
         outer != nullptr ? outer->if_contains("properties") : nullptr;
      const auto* properties = inner != nullptr ? inner->if_object() : nullptr;
      if (properties == nullptr)
      {
         continue;
      }

      static constexpr double kMaxLatitude_  = 90.0;
      static constexpr double kMaxLongitude_ = 180.0;

      const auto latitude  = GetNumber(*properties, "lat");
      const auto longitude = GetNumber(*properties, "lon");
      const auto time      = util::TryParseDateTime<std::chrono::seconds>(
         "%Y-%m-%dT%H:%M:%SZ", GetText(*properties, "valid"));
      if (!latitude.has_value() || !longitude.has_value() ||
          !time.has_value() || std::abs(*latitude) > kMaxLatitude_ ||
          std::abs(*longitude) > kMaxLongitude_)
      {
         continue;
      }

      StormReport report {};
      report.typeText_ =
         boost::algorithm::to_upper_copy(GetText(*properties, "typetext"));
      report.type_      = GetType(report.typeText_);
      report.time_      = *time;
      report.position_  = {*latitude, *longitude};
      report.magnitude_ = GetText(*properties, "magnitude");
      report.unit_ =
         boost::algorithm::to_lower_copy(GetText(*properties, "unit"));
      report.estimated_ = GetText(*properties, "qualifier") == "E";
      report.place_     = GetText(*properties, "city");
      report.county_    = GetText(*properties, "county");
      report.state_     = GetText(*properties, "st");
      report.source_    = GetText(*properties, "source");
      report.office_    = GetText(*properties, "wfo");
      report.remark_    = GetText(*properties, "remark");
      if (report.remark_ == "&&") // End mark of the original text
      {
         report.remark_.clear();
      }

      // Offices send some of them twice
      if (std::ranges::find(reports, report) == reports.cend())
      {
         reports.push_back(std::move(report));
      }
   }

   std::ranges::stable_sort(reports, {}, &StormReport::time_);
   return reports;
}

std::optional<std::vector<StormReport>>
DownloadStormReports(std::chrono::system_clock::time_point begin,
                     std::chrono::system_clock::time_point end,
                     const std::atomic<bool>&              running)
{
   const auto getTime = [](std::chrono::system_clock::time_point time)
   {
      return fmt::format("{:%Y-%m-%dT%H:%MZ}",
                         std::chrono::floor<std::chrono::minutes>(time));
   };

   const auto response =
      ::cpr::Get(::cpr::Url {kUrl_},
                 ::cpr::Parameters {{"sts", getTime(begin)},
                                    {"ets", getTime(end)}},
                 network::cpr::GetHeader(),
                 network::cpr::GetDefaultTimeout(),
                 network::cpr::GetDefaultConnectTimeout(),
                 network::cpr::GetDefaultLowSpeed(),
                 network::cpr::GetDefaultProgressCallback(running));

   if (response.status_code != ::cpr::status::HTTP_OK)
   {
      if (running)
      {
         logger_->warn("Storm reports failed: {} ({})",
                       response.status_code == 0 ? response.error.message :
                                                   response.status_line,
                       response.status_code);
      }
      return std::nullopt;
   }
   return ParseStormReports(response.text);
}

std::string GetStormReportSummary(const StormReport& report)
{
   std::string name {};
   switch (report.type_)
   {
   case StormReportType::Tornado: name = "Tornado"; break;
   case StormReportType::Hail: name = "Hail"; break;
   case StormReportType::Wind: name = "Wind gust"; break;
   case StormReportType::WindDamage: name = "Wind damage"; break;
   default:
      name = boost::algorithm::to_lower_copy(report.typeText_);
      if (!name.empty())
      {
         name.front() = report.typeText_.front();
      }
      break;
   }

   if (report.magnitude_.empty())
   {
      return name;
   }
   return fmt::format("{} {} {}{}",
                      name,
                      report.magnitude_,
                      report.unit_ == "inch" ? "in" : report.unit_,
                      report.estimated_ ? ", estimated" : "");
}

} // namespace scwx::storm
