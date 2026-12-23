#pragma once

#include <scwx/common/geographic.hpp>

#include <atomic>
#include <chrono>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace scwx::outlook
{

using TimePoint = std::chrono::system_clock::time_point;

enum class ShapeType
{
   Polygon, // The first ring is the outside, the rest are holes
   Line,    // One ring, not closed
   Point    // One ring with one place
};

struct Shape
{
   ShapeType                                    type_ {ShapeType::Polygon};
   std::vector<std::vector<common::Coordinate>> rings_ {};
};

/** One color of a map, such as the slight risk. */
struct Area
{
   std::string        label_ {}; // As in the legend, "SLGT" or "15%"
   std::string        name_ {};  // "Slight risk"
   std::string        fill_ {};  // "#ffe066", empty for none
   std::string        line_ {};
   int                hatch_ {0}; // 0 is none. More lines for a higher number.
   int                order_ {0}; // The highest one is drawn on top
   std::vector<Shape> shapes_ {};
   double             opacity_ {1.0};  // Of the inside
   int                width_ {2};      // Of the line, in pixels
   std::string        symbol_ {};      // Letter for places, "3" or "X"
   TimePoint          time_ {};        // When a storm is there
   bool               legend_ {true};  // Whether the legend lists it
};

struct Outlook
{
   TimePoint         issued_ {};
   TimePoint         begin_ {};
   TimePoint         end_ {};
   std::string       period_ {}; // "Jan to Mar 2027", instead of hours
   std::string       note_ {};  // "Less than 2% all areas", when there is one
   std::string       textId_ {}; // Instead of the one of the product
   std::vector<Area> areas_ {}; // In drawing order

   [[nodiscard]] bool empty() const { return areas_.empty(); }
};

enum class Center
{
   Spc, // Storm Prediction Center
   Wpc, // Weather Prediction Center
   Cpc, // Climate Prediction Center
   Nhc  // National Hurricane Center
};

enum class Hazard
{
   Category,
   Tornado,
   Wind,
   Hail,
   AnySevere,
   ExcessiveRain,
   Temperature,
   Precipitation,
   StormTrack,
   StormWind,
   StormGenesis
};

/** A map that can be shown. */
struct Product
{
   std::string id_ {}; // For the settings, "spc1torn"
   Center      center_ {Center::Spc};
   Hazard      hazard_ {Hazard::Category};
   int         day_ {1};
   std::string period_ {}; // "Day 1"
   std::string name_ {};   // "Tornado"
   std::string textId_ {}; // Name of the text that goes with it, "SWODY1"
   std::string layer_ {};  // On the map service, for the climate outlooks
   int         season_ {0}; // 1 for the next three months, 2 a month later
};

/** In the order of the menu. */
const std::vector<Product>& GetProducts();
/** The first one when there is none with this id. */
const Product& GetProduct(std::string_view id);

/** Whether past ones can be downloaded. */
bool HasArchive(const Product& product);

/** Joins areas with the same label. */
void AddArea(Outlook& outlook, Area area);

/** Reads the GeoJSON files of the Storm Prediction Center. */
std::optional<Outlook> ParseSpcOutlook(std::string_view text, Hazard hazard);

/**
 * Reads the archive of the Iowa Environmental Mesonet, where one file has every
 * hazard of the day. Empty areas when it has nothing for this one.
 */
std::optional<Outlook> ParseIemOutlook(std::string_view text, Hazard hazard);

/** One issuance in the archive. */
struct ArchiveIssuance
{
   std::string date_ {}; // First day it is for, "2024-05-06"
   int         cycle_ {};
   bool        operator==(const ArchiveIssuance&) const = default;
};

/** What could have been the latest at this time, the newest first. */
std::vector<ArchiveIssuance> GetArchiveIssuances(int day, TimePoint time);

/** The latest one. Blocks. Empty optional when it did not work. */
std::optional<Outlook> DownloadOutlook(const Product&           product,
                                       const std::atomic<bool>& running);

/** The one that was the latest at a time in the past. */
std::optional<Outlook> DownloadPastOutlook(const Product&           product,
                                           TimePoint                time,
                                           const std::atomic<bool>& running);

/** The text that was the latest at this time. Several with commas between. */
std::optional<std::string> DownloadText(const std::string&       textId,
                                        TimePoint                time,
                                        const std::atomic<bool>& running);

/** The highest area at a place, and the hatched one there. */
struct AreasAt
{
   const Area* area_ {nullptr};
   const Area* hatched_ {nullptr};
};
AreasAt FindAreas(const Outlook& outlook, const common::Coordinate& position);

/** Whether a place is in a polygon, and not in one of its holes. */
bool IsInside(const Shape& polygon, const common::Coordinate& position);

} // namespace scwx::outlook
