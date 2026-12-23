#pragma once

#include <scwx/outlook/bulletins.hpp>
#include <scwx/outlook/outlook.hpp>

#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <QObject>

namespace scwx::qt::grui
{

/**
 * Outlooks, watches and mesoscale discussions for the time on screen, live or in
 * the past. Only downloads what somebody is looking at. Runs on the main
 * thread, except for the downloads.
 */
class OutlookManager : public QObject
{
   Q_OBJECT
   Q_DISABLE_COPY_MOVE(OutlookManager)

public:
   using TimePoint = std::chrono::system_clock::time_point;

   enum class State
   {
      Loading,
      Ready,
      Failed,
      OnlyLive // Not in any archive the app can use
   };

   struct Shown
   {
      State                                   state_ {State::Loading};
      std::shared_ptr<const outlook::Outlook> outlook_ {};
   };

   explicit OutlookManager();
   ~OutlookManager() override;

   void Shutdown();

   /** Whether the outlook page is open. */
   void SetPageOpen(bool open);
   /** The settings of watches and discussions on the radar changed. */
   void Refresh();
   /** Asks again, also for what is still new. */
   void Reload();

   [[nodiscard]] const outlook::Product& GetProduct() const;
   void SelectProduct(const std::string& id);

   [[nodiscard]] Shown GetOutlook() const;
   /** In effect at the time on screen. */
   [[nodiscard]] std::vector<std::shared_ptr<const outlook::Bulletin>>
   GetBulletins() const;

   /** The time on screen, and whether that is now. */
   [[nodiscard]] TimePoint GetTime() const;
   [[nodiscard]] bool      IsLive() const;

   /** Text of the outlook, or of a bulletin. TextChanged follows. */
   void RequestText(const std::shared_ptr<const outlook::Bulletin>& bulletin);
   [[nodiscard]] std::string GetText() const;

   static std::shared_ptr<OutlookManager> Instance();

signals:
   void Changed();
   void TextChanged();

private:
   class Impl;
   std::unique_ptr<Impl> p;
};

} // namespace scwx::qt::grui
