#include <scwx/qt/grui/gr_report_manager.hpp>
#include <scwx/qt/grui/gr_settings.hpp>
#include <scwx/qt/manager/timeline_manager.hpp>
#include <scwx/util/logger.hpp>
#include <scwx/util/time.hpp>

#include <algorithm>
#include <atomic>
#include <map>
#include <set>

#include <boost/asio/post.hpp>
#include <boost/asio/thread_pool.hpp>
#include <QTimer>

namespace scwx::qt::grui
{

using namespace std::chrono_literals;

static const std::string logPrefix_ = "scwx::qt::grui::gr_report_manager";
static const auto        logger_    = scwx::util::Logger::Create(logPrefix_);

using TimePoint = std::chrono::system_clock::time_point;

// Reports come in minutes to hours after the fact
static constexpr auto kPollInterval_ = 2min;
// The longest a report can stay on the map
static constexpr auto kLongest_ = 6h;
// Live also covers a loop of the last hours
static constexpr auto kLive_ = 12h;
// Past events are loaded in blocks, so that a loop needs one or two of them
static constexpr auto        kBlock_      = 6h;
static constexpr std::size_t kBlocksKept_ = 4;
// Do not ask again and again when the site is down
static constexpr auto kRetry_ = 1min;

class ReportManager::Impl
{
public:
   using Reports = std::vector<storm::StormReport>;

   explicit Impl(ReportManager* self) : self_ {self} {}

   [[nodiscard]] static bool IsEnabled()
   {
      return GrSettings::Instance().reports_enabled().GetStagedOrValue();
   }
   [[nodiscard]] static bool IsRecent(TimePoint time)
   {
      return scwx::util::time::now() - time < kLive_ - kLongest_;
   }

   void DownloadLive();
   void DownloadBlock();

   ReportManager* self_;

   boost::asio::thread_pool threadPool_ {1u};
   std::atomic<bool>        running_ {true};
   QTimer                   pollTimer_ {};

   std::shared_ptr<manager::TimelineManager> timelineManager_ {
      manager::TimelineManager::Instance()};

   bool started_ {false};
   bool polling_ {true};

   Reports   live_ {};
   bool      downloadingLive_ {false};
   TimePoint lastTry_ {};

   std::map<TimePoint, Reports>   blocks_ {}; // By the start
   std::set<TimePoint>            downloading_ {};
   std::map<TimePoint, TimePoint> failed_ {};
};

ReportManager::ReportManager() : p(std::make_unique<Impl>(this))
{
   p->pollTimer_.setInterval(kPollInterval_);
   connect(&p->pollTimer_, &QTimer::timeout, this, [this]() { Refresh(); });
   connect(p->timelineManager_.get(),
           &manager::TimelineManager::SelectedTimeUpdated,
           this,
           [this]()
           {
              if (p->started_ && Impl::IsEnabled())
              {
                 p->DownloadLive();
                 p->DownloadBlock();
                 Q_EMIT Updated();
              }
           });
}

ReportManager::~ReportManager()
{
   Shutdown();
}

void ReportManager::Start()
{
   p->started_ = true;
   p->pollTimer_.start();
   Refresh();
}

void ReportManager::Shutdown()
{
   if (!p->running_)
   {
      return;
   }
   p->running_ = false;
   p->started_ = false;
   p->pollTimer_.stop();
   p->threadPool_.stop();
   p->threadPool_.join();
}

void ReportManager::SetPolling(bool polling)
{
   p->polling_ = polling;
   if (polling)
   {
      Refresh();
   }
}

void ReportManager::Refresh()
{
   if (p->started_ && Impl::IsEnabled())
   {
      p->DownloadLive();
      p->DownloadBlock();
   }
   Q_EMIT Updated();
}

TimePoint ReportManager::GetTime() const
{
   const TimePoint selected = p->timelineManager_->GetSelectedTime();
   return selected == TimePoint {} ? scwx::util::time::now() : selected;
}

void ReportManager::Impl::DownloadLive()
{
   const TimePoint now = scwx::util::time::now();
   // Settings come through here too, and do not need a new list
   if (!polling_ || downloadingLive_ || !IsRecent(self_->GetTime()) ||
       now - lastTry_ < kRetry_)
   {
      return;
   }
   downloadingLive_ = true;
   lastTry_         = now;

   boost::asio::post(
      threadPool_,
      [this, now]()
      {
         // A clock that is a little off should not hide the newest
         auto reports =
            storm::DownloadStormReports(now - kLive_, now + 10min, running_);
         QMetaObject::invokeMethod(
            self_,
            [this, reports = std::move(reports)]() mutable
            {
               downloadingLive_ = false;
               if (reports.has_value())
               {
                  live_ = std::move(*reports);
                  logger_->debug("{} storm reports", live_.size());
               }
               Q_EMIT self_->Updated();
            },
            Qt::QueuedConnection);
      });
}

void ReportManager::Impl::DownloadBlock()
{
   const TimePoint time = self_->GetTime();
   if (IsRecent(time))
   {
      return;
   }

   const TimePoint now   = scwx::util::time::now();
   const TimePoint block = std::chrono::floor<std::chrono::hours>(time) -
                           (std::chrono::floor<std::chrono::hours>(
                               time.time_since_epoch()) %
                            kBlock_);
   if (blocks_.contains(block) || downloading_.contains(block) ||
       (failed_.contains(block) && now - failed_.at(block) < kRetry_))
   {
      return;
   }
   downloading_.insert(block);

   boost::asio::post(
      threadPool_,
      [this, block]()
      {
         auto reports = storm::DownloadStormReports(
            block - kLongest_, block + kBlock_, running_);
         QMetaObject::invokeMethod(
            self_,
            [this, block, reports = std::move(reports)]() mutable
            {
               downloading_.erase(block);
               if (reports.has_value())
               {
                  // Leave out the one farthest from the time on screen
                  while (blocks_.size() >= kBlocksKept_)
                  {
                     const TimePoint shown = self_->GetTime();
                     blocks_.erase(std::ranges::max_element(
                        blocks_,
                        {},
                        [&](const auto& saved)
                        { return std::chrono::abs(saved.first - shown); }));
                  }
                  logger_->debug("{} storm reports from the past",
                                 reports->size());
                  blocks_.insert_or_assign(block, std::move(*reports));
                  failed_.erase(block);
               }
               else
               {
                  failed_.insert_or_assign(block, scwx::util::time::now());
               }
               Q_EMIT self_->Updated();
            },
            Qt::QueuedConnection);
      });
}

std::vector<storm::StormReport> ReportManager::GetReports() const
{
   std::vector<storm::StormReport> shown {};
   if (!Impl::IsEnabled())
   {
      return shown;
   }

   const auto&     grSettings = GrSettings::Instance();
   const TimePoint time       = GetTime();
   const auto      oldest =
      time - std::chrono::minutes {
                grSettings.reports_minutes().GetStagedOrValue()};
   const bool other = grSettings.reports_other().GetStagedOrValue();

   const Impl::Reports* reports = &p->live_;
   if (!Impl::IsRecent(time))
   {
      const auto it = p->blocks_.upper_bound(time);
      if (it == p->blocks_.cbegin() ||
          time - std::prev(it)->first >= kBlock_)
      {
         return shown;
      }
      reports = &std::prev(it)->second;
   }

   std::ranges::copy_if(*reports,
                        std::back_inserter(shown),
                        [&](const storm::StormReport& report)
                        {
                           return report.time_ >= oldest &&
                                  report.time_ <= time &&
                                  (other ||
                                   report.type_ !=
                                      storm::StormReportType::Other);
                        });
   return shown;
}

std::shared_ptr<ReportManager> ReportManager::Instance()
{
   static std::weak_ptr<ReportManager> reference_ {};
   std::shared_ptr<ReportManager>      manager = reference_.lock();
   if (manager == nullptr)
   {
      manager    = std::make_shared<ReportManager>();
      reference_ = manager;
   }
   return manager;
}

} // namespace scwx::qt::grui
