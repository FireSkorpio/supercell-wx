#pragma once

#include <scwx/outlook/outlook.hpp>

namespace scwx::outlook
{

/** One place on the track of a storm, now or in the forecast. */
struct StormPosition
{
   common::Coordinate place_ {};
   TimePoint          time_ {};
   int                hours_ {};     // From now, 0 for the current place
   int                windKnots_ {}; // Highest sustained wind
   int                gustKnots_ {};
   std::optional<int> pressure_ {};
   std::optional<int> direction_ {}; // Where it goes, in degrees
   std::optional<int> speedKnots_ {};
   bool               tropical_ {true};
};

/** Part of the coast with a watch or a warning, "HWR". */
struct CoastWarning
{
   std::string        kind_ {};
   std::vector<Shape> shapes_ {};
};

/** Where the wind is at least this strong. */
struct WindField
{
   int                knots_ {}; // 34, 50 or 64
   int                hours_ {}; // From now
   std::vector<Shape> shapes_ {};
};

/** What the National Hurricane Center says about a storm every six hours. */
struct StormAdvisory
{
   std::string                name_ {}; // "Hurricane Helene"
   int                        number_ {};
   std::string                basin_ {}; // "AL", "EP" or "CP"
   TimePoint                  issued_ {};
   std::vector<Shape>         cone_ {};
   std::vector<Shape>         track_ {};
   std::vector<StormPosition> positions_ {};
   std::vector<CoastWarning>  coast_ {};
   std::vector<WindField>     winds_ {};
};

/** Reads the zipped shapefiles with the cone, track and coast. */
std::optional<StormAdvisory> ParseStormAdvisory(const std::string& zip);
/** Adds the wind fields, which are in a file of their own. */
void ParseWindFields(const std::string& zip, StormAdvisory& advisory);

/** "400 AM CDT Thu Sep 26 2024", or "080912/0900" as it was in 2008. */
std::optional<TimePoint> ParseAdvisoryTime(const std::string& text);

/** 0 for less than a hurricane, up to 5. */
int GetHurricaneCategory(int windKnots);

/** A map of storms, with either their cones or their wind fields. */
Outlook MakeStormOutlook(const std::vector<StormAdvisory>& storms,
                         Hazard                            hazard);

/** Reads the zipped shapefiles of where storms may form in the next 7 days. */
std::optional<Outlook> ParseGenesisOutlook(const std::string& zip);

/** Files of a storm that has advisories now. */
struct ActiveStorm
{
   std::string coneUrl_ {};
   std::string windUrl_ {}; // Empty when there is none
};
std::optional<std::vector<ActiveStorm>> ParseActiveStorms(const std::string& text);

/** One line of the list of all storms since 1851. */
struct ListedStorm
{
   std::string id_ {}; // "al092024"
   TimePoint   begin_ {};
   TimePoint   end_ {}; // The latest it can have been, if it does not say
};

/** Storms that may have had an advisory at this time. */
std::vector<ListedStorm> FindListedStorms(std::string_view list,
                                          TimePoint        time);

std::optional<Outlook> DownloadTropics(const Product&           product,
                                       const std::atomic<bool>& running);
std::optional<Outlook> DownloadPastTropics(const Product&           product,
                                           TimePoint                time,
                                           const std::atomic<bool>& running);

} // namespace scwx::outlook
