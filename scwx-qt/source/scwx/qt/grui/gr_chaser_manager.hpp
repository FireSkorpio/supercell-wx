#pragma once

#include <scwx/spotter/spotter_tracker.hpp>

#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <QObject>
#include <QString>

namespace scwx::qt::grui
{

/** How to draw chasers who are not on the team. */
enum class OtherChasers
{
   Show,
   Dim,
   Hide
};

/**
 * Keeps the chasers and storm reports from Spotter Network up to date, and
 * remembers the team, the followed chaser and the selected one.
 *
 * Everything here runs on the main thread. Only the downloads do not. Positions
 * are kept in memory for a few hours and never saved. The team is saved as
 * spotter numbers, without names.
 */
class ChaserManager : public QObject
{
   Q_OBJECT
   Q_DISABLE_COPY_MOVE(ChaserManager)

public:
   explicit ChaserManager();
   ~ChaserManager() override;

   /** Starts checking for positions, if chasers are turned on. */
   void Start();
   /** Waits for a download in progress to stop. */
   void Shutdown();

   /** Follows the Start and Stop polling buttons. */
   void SetPolling(bool polling);
   void SetEnabled(bool enabled);
   void CheckNow();

   [[nodiscard]] const spotter::SpotterTracker::ChaserMap& chasers() const;
   [[nodiscard]] const spotter::Chaser* Find(const std::string& marker) const;
   [[nodiscard]] const std::vector<spotter::Report>& reports() const;

   [[nodiscard]] bool IsStale(const spotter::Chaser& chaser) const;

   [[nodiscard]] const std::vector<std::string>& team() const;
   [[nodiscard]] bool IsOnTeam(const std::string& marker) const;
   void               SetOnTeam(const std::string& marker, bool onTeam);

   /** Marker of the followed chaser, or empty. */
   [[nodiscard]] const std::string& followed() const;
   void                             Follow(const std::string& marker);

   [[nodiscard]] const std::string& selected() const;
   void                             Select(const std::string& marker);

   /** Draws the map again after a setting changed. */
   void Refresh();

   /** "Updated 20 s ago", or what is wrong. */
   [[nodiscard]] QString GetStatusText() const;
   [[nodiscard]] bool    HasProblem() const;

   static OtherChasers GetOtherChasers();
   static void         SetOtherChasers(OtherChasers others);

   static std::shared_ptr<ChaserManager> Instance();

signals:
   /** Positions, reports, the team or a setting changed. */
   void Updated();
   /** A chaser was picked on the map or in the list. */
   void ChaserSelected(const std::string& marker);
   /** The followed chaser moved, or another one is followed now. */
   void FollowedMoved();

private:
   class Impl;
   std::unique_ptr<Impl> p;
};

/** An age in words, such as "45 s", "12 min" or "2 h 5 min". */
QString GetAgeText(spotter::TimePoint time);

/** "52 mph NE", "stopped", or "--" when it is not known yet. */
QString GetMotionText(const spotter::Chaser& chaser);

/** The name, or the spotter number for someone without one. */
QString GetChaserName(const spotter::Chaser& chaser);

} // namespace scwx::qt::grui
