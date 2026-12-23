#pragma once

#include <scwx/qt/config/radar_site.hpp>
#include <scwx/qt/types/text_event_key.hpp>
#include <scwx/storm/storm_cells.hpp>
#include <scwx/storm/storm_update.hpp>
#include <scwx/storm/town_list.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <QObject>
#include <QString>

namespace scwx::qt::grui
{

enum class MotionSource
{
   None,
   Radar,   // Storm tracking
   Warning, // Written in a warning for this storm
   Hand
};

/** The selected storm, moved ahead to the time on screen. */
struct StormTarget
{
   std::string                     name_ {}; // "T3", or empty for a picked point
   common::Coordinate              position_ {};
   storm::TimePoint                fixTime_ {}; // When it was last seen
   std::optional<storm::Motion>    motion_ {};
   MotionSource                    motionSource_ {MotionSource::None};
   std::optional<storm::StormCell> cell_ {};
   bool                            lost_ {false}; // Not in the newest scan
   bool                            atRotation_ {false}; // Not its middle
};

struct InterceptStart
{
   QString            name_ {};
   common::Coordinate position_ {};
   bool               stale_ {false};
};

enum class PickMode
{
   None,
   Start,
   Storm
};

/**
 * Storms of the radar on screen, the selected one, and what the intercept tool
 * and the storm update make of it.
 *
 * Everything here runs on the main thread. Only the downloads do not.
 */
class StormManager : public QObject
{
   Q_OBJECT
   Q_DISABLE_COPY_MOVE(StormManager)

public:
   explicit StormManager();
   ~StormManager() override;

   void Shutdown();

   /** Storms are only downloaded while something shows them. */
   void               SetWindowOpen(bool open);
   [[nodiscard]] bool window_open() const;

   void SetPolling(bool polling);

   /** Also downloaded for the markers, when the settings show any. */
   void RefreshMarkers();

   /** Cheap when the site did not change. */
   void SetRadarSite(const std::shared_ptr<config::RadarSite>& radarSite);
   void SetWarningKeys(
      std::function<std::vector<types::TextEventKey>()> warningKeys);

   /** The time on screen: now, or the selected time of a past event. */
   [[nodiscard]] storm::TimePoint GetTime() const;
   [[nodiscard]] bool             IsLive() const;

   [[nodiscard]] const std::vector<storm::StormCell>& cells() const;
   [[nodiscard]] std::optional<storm::TimePoint>      scan_time() const;
   [[nodiscard]] bool                                 HasHail() const;

   /** What the settings want on the map. Hail is only sent live. */
   [[nodiscard]] std::vector<storm::StormCell>        GetHailMarkers() const;
   [[nodiscard]] std::vector<storm::Rotation>         GetRotationMarkers() const;
   [[nodiscard]] std::vector<storm::TornadoSignature> GetTvsMarkers() const;

   void SelectStorm(const std::string& id);
   void ClearStorm();
   /** Uses this motion in place of the one from the radar. */
   void SetMotionByHand(std::optional<storm::Motion> motion);
   [[nodiscard]] const std::optional<storm::Motion>& motion_by_hand() const;

   /** Empty follows the followed or selected chaser. */
   void                             SetStartMarker(const std::string& marker);
   [[nodiscard]] const std::string& start_marker() const;
   [[nodiscard]] bool               has_start_point() const;
   void                             UseStartPoint();

   /** The next click on the map sets a point. */
   void                   SetPickMode(PickMode mode);
   [[nodiscard]] PickMode pick_mode() const;
   void                   Pick(const common::Coordinate& place);

   [[nodiscard]] std::optional<StormTarget>      GetTarget() const;
   [[nodiscard]] std::optional<InterceptStart>   GetStart() const;
   [[nodiscard]] std::optional<storm::Intercept> GetIntercept() const;

   [[nodiscard]] std::vector<storm::WarningSummary>
   GetWarnings(const common::Coordinate& place) const;
   /** False until warnings from around the time on screen were loaded. */
   [[nodiscard]] bool AreWarningsLoaded() const;

   /** Text for a chat, or empty when no storm is selected. */
   [[nodiscard]] std::string GetUpdateText() const;

   /** Clock time for a number of minutes from the time on screen. */
   [[nodiscard]] QString GetClockText(double minutesAhead) const;

   [[nodiscard]] const storm::TownList& towns() const;

   [[nodiscard]] QString GetStatusText() const;

   static std::shared_ptr<StormManager> Instance();

signals:
   /** Storms, the selection or a setting changed. */
   void Updated();
   /** A storm was picked on the map. */
   void StormSelected();

private:
   class Impl;
   std::unique_ptr<Impl> p;
};

/** Such as "58 dBZ", "75 kt TVS" or "1.75 in" for the list and tool tips. */
QString GetRotationSummary(const storm::StormCell& cell);
QString GetHailSummary(const storm::StormCell& cell);
QString GetStormMotionText(const storm::Motion& motion);

/** Such as "NE 35", with the unit below. */
QString GetShortMotionText(const storm::Motion& motion);
QString GetSpeedUnit();
/** Distance in the units of the settings, such as "12 mi". */
QString GetDistanceText(double miles);

} // namespace scwx::qt::grui
