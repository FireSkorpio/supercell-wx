#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

namespace scwx::spotter
{

using TimePoint = std::chrono::system_clock::time_point;

/**
 * One spotter's position from Spotter Network.
 *
 * The feed also has phone numbers, email addresses and other contact details.
 * They are left out on purpose, so they are never kept, shown or logged.
 */
struct Position
{
   std::string marker_ {}; // Public spotter number
   std::string name_ {};
   double      latitude_ {};
   double      longitude_ {};
   TimePoint   time_ {};
   // Direction of travel reported by the spotter's software, in degrees
   std::optional<double> heading_ {};
   bool                  gps_ {false}; // Otherwise entered by hand
};

enum class ReportType : std::uint8_t
{
   Tornado,
   FunnelCloud,
   WallCloud,
   Hail,
   Wind,
   Flood,
   FlashFlood,
   Other
};

/** One storm report from Spotter Network. */
struct Report
{
   std::string           id_ {};
   std::string           marker_ {};
   std::string           name_ {};
   ReportType            type_ {ReportType::Other};
   double                latitude_ {};
   double                longitude_ {};
   TimePoint             time_ {};
   std::string           place_ {}; // Such as "3 miles NE of Example, OK"
   std::string           narrative_ {};
   std::optional<double> hailInches_ {}; // Below zero is larger than 4.5
   std::optional<double> windMph_ {};
   bool                  windMeasured_ {false};
   bool                  damage_ {false};
   bool                  injury_ {false};
};

const std::string& GetReportTypeName(ReportType type);

/** Report type with its size or speed, such as "Hail 1.75 in". */
std::string GetReportSummary(const Report& report);

} // namespace scwx::spotter
