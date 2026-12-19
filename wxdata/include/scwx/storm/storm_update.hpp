#pragma once

#include <scwx/storm/storm_cells.hpp>
#include <scwx/storm/town_list.hpp>
#include <scwx/util/time.hpp>

#include <optional>
#include <string>
#include <vector>

namespace scwx::storm
{

/** Sizes and speeds at the end of a warning. */
struct WarningTags
{
   std::optional<double> hailInches_ {};
   std::optional<int>    windMph_ {};
};

/** Reads the HAIL and WIND lines of a warning. */
WarningTags ParseWarningTags(const std::vector<std::string>& lines);

struct WarningSummary
{
   std::string name_ {}; // Such as "Tornado Warning"
   std::string note_ {}; // Such as "confirmed", or empty
   TimePoint   end_ {};
   WarningTags tags_ {};
};

struct StormUpdate
{
   std::string                  title_ {}; // Such as "KINX storm V0"
   TimePoint                    time_ {};
   std::optional<TimePoint>     scanTime_ {};
   const util::time_zone*       timeZone_ {nullptr};
   std::string                  place_ {};
   common::Coordinate           position_ {};
   bool                         atRotation_ {false}; // Not the storm middle
   std::optional<Motion>        motion_ {};
   std::vector<TownArrival>     towns_ {};
   bool                         warningsKnown_ {true};
   std::vector<WarningSummary>  warnings_ {};
   bool                         rotationKnown_ {false};
   std::optional<Rotation>      rotation_ {};
   std::optional<Hail>          hail_ {};
   std::optional<int>           maxDbz_ {};
   bool                         lost_ {false}; // Not in the newest scan
};

/** Plain text for a chat or a radio call. */
std::string GetStormUpdateText(const StormUpdate& update);

/** Such as "9:46 PM CDT", or 24-hour when that is what the app uses. */
std::string
GetClockText(TimePoint time, const util::time_zone* timeZone, bool withZone);

/** Such as "NE at 35 mph". */
std::string GetMotionText(const Motion& motion);

/** Such as "1.75 in". */
std::string GetInchesText(double inches);

} // namespace scwx::storm
