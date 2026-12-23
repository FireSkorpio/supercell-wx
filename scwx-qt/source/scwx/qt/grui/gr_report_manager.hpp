#pragma once

#include <scwx/storm/storm_reports.hpp>

#include <chrono>
#include <memory>
#include <vector>

#include <QObject>

namespace scwx::qt::grui
{

/**
 * Local Storm Reports of the Weather Service for the time on screen, live or in
 * the past. Runs on the main thread, except for the downloads.
 */
class ReportManager : public QObject
{
   Q_OBJECT
   Q_DISABLE_COPY_MOVE(ReportManager)

public:
   explicit ReportManager();
   ~ReportManager() override;

   void Start();
   void Shutdown();
   void SetPolling(bool polling);

   /** A setting changed. */
   void Refresh();

   /** The time on screen */
   [[nodiscard]] std::chrono::system_clock::time_point GetTime() const;

   /** What the settings want to show, oldest first. */
   [[nodiscard]] std::vector<storm::StormReport> GetReports() const;

   static std::shared_ptr<ReportManager> Instance();

signals:
   void Updated();

private:
   class Impl;
   std::unique_ptr<Impl> p;
};

} // namespace scwx::qt::grui
