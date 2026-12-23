#pragma once

#include <scwx/common/geographic.hpp>

#include <atomic>
#include <chrono>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace scwx::storm
{

enum class StormReportType
{
   Tornado,
   Funnel, // Also over water, and landspouts
   Hail,
   Wind,       // Thunderstorm gust
   WindDamage, // From a thunderstorm
   Flood,
   Other // Snow, rain, wind without a thunderstorm and the rest
};

/** A Local Storm Report of the Weather Service. */
struct StormReport
{
   StormReportType                       type_ {StormReportType::Other};
   std::string                           typeText_ {}; // As sent, "HAIL"
   std::chrono::system_clock::time_point time_ {};     // When it happened
   common::Coordinate                    position_ {};
   std::string                           magnitude_ {}; // Empty if not known
   std::string                           unit_ {};
   bool                                  estimated_ {false};
   std::string                           place_ {}; // "2 E Hominy"
   std::string                           county_ {};
   std::string                           state_ {};
   std::string                           source_ {}; // "Trained Spotter"
   std::string                           office_ {}; // "TSA"
   std::string                           remark_ {};

   bool operator==(const StormReport&) const = default;
};

/** Oldest first. Empty optional when the text is not a list of reports. */
std::optional<std::vector<StormReport>>
ParseStormReports(std::string_view text);

/**
 * Reports for the whole country of what happened in this time, from the Iowa
 * Environmental Mesonet. Blocks. Empty optional when it did not work.
 */
std::optional<std::vector<StormReport>>
DownloadStormReports(std::chrono::system_clock::time_point begin,
                     std::chrono::system_clock::time_point end,
                     const std::atomic<bool>&              running);

/** Such as "Hail 1.75 in", or "Wind gust 75 mph, estimated". */
std::string GetStormReportSummary(const StormReport& report);

} // namespace scwx::storm
