#pragma once

#include <scwx/common/geographic.hpp>
#include <scwx/storm/hail.hpp>

#include <atomic>
#include <chrono>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace scwx::wsr88d::rpg
{
class GraphicProductMessage;
} // namespace scwx::wsr88d::rpg

namespace scwx::storm
{

/** What a weather balloon found. */
struct Sounding
{
   std::string   station_ {}; // "KOUN"
   FreezingLevel level_ {};
};

using StationMap = std::map<std::string, common::Coordinate>;

/** The level the radar uses itself, from the end of its hail table (NHI). */
std::optional<FreezingLevel>
GetFreezingLevel(const wsr88d::rpg::GraphicProductMessage& hailTable);

/** Places of balloon stations, from the station list of Iowa State. */
std::optional<StationMap> ParseStations(std::string_view text);

/**
 * Balloons launched at one time, from Iowa State. Without the ones that did not
 * reach the cold air, or started in it.
 */
std::optional<std::vector<Sounding>> ParseSoundings(std::string_view text);

/**
 * Average of the nearest balloons, where near ones count more.
 *
 * @return Empty when none is near
 */
std::optional<FreezingLevel>
GetFreezingLevel(const std::vector<Sounding>& soundings,
                 const StationMap&            stations,
                 const common::Coordinate&    place);

/** Between two, or beyond them the nearest. */
FreezingLevel GetBetween(const FreezingLevel& before,
                         const FreezingLevel& after,
                         double               part);

/** Both block. Empty when it did not work. */
std::optional<StationMap> DownloadStations(const std::atomic<bool>& running);
std::optional<std::vector<Sounding>>
DownloadSoundings(std::chrono::system_clock::time_point launch,
                  const std::atomic<bool>&              running);

} // namespace scwx::storm
