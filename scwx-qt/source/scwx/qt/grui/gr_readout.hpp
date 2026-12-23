#pragma once

#include <scwx/common/geographic.hpp>

#include <chrono>
#include <memory>
#include <optional>
#include <utility>

#include <QString>

namespace scwx::qt::map
{
class MapWidget;
}

namespace scwx::qt::grui
{

/** What is under the cursor. Empty text means there is nothing to show. */
struct Readout
{
   QString azimuth_ {};
   QString range_ {};
   QString height_ {};
   QString value_ {};
};

Readout GetReadout(const map::MapWidget&     map,
                   const common::Coordinate& coordinate);

/**
 * False while the map says there is no data. The view then still holds the
 * last sweep it had, which is not what is on screen.
 */
bool HasSweep(const map::MapWidget& map);

/** Highest and lowest value in the sweep shown by the map, with units. */
std::pair<QString, QString> GetSweepRange(const map::MapWidget& map);

/**
 * When the radar made the sweep, or the time on screen while there is none.
 */
std::chrono::system_clock::time_point GetSweepTime(const map::MapWidget& map);

/** Map scale at a latitude, such as "310 m/px". */
QString GetMapScale(double latitude, double zoom);

} // namespace scwx::qt::grui
