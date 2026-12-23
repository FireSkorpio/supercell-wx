#include <scwx/qt/grui/gr_freezing_level.hpp>
#include <scwx/storm/freezing_level.hpp>
#include <scwx/storm/live_table.hpp>
#include <scwx/util/logger.hpp>
#include <scwx/util/time.hpp>
#include <scwx/wsr88d/rpg/graphic_product_message.hpp>

#include <atomic>
#include <map>
#include <mutex>
#include <vector>

#include <boost/asio/post.hpp>
#include <boost/asio/thread_pool.hpp>
#include <QTimer>

namespace scwx::qt::grui
{

using namespace std::chrono_literals;
using TimePoint   = std::chrono::system_clock::time_point;
using SteadyPoint = std::chrono::steady_clock::time_point;

static const std::string logPrefix_ = "scwx::qt::grui::gr_freezing_level";
static const auto        logger_    = scwx::util::Logger::Create(logPrefix_);

// Radars get a new level once an hour, from a forecast model
static constexpr auto kTableInterval_ = 15min;
static constexpr auto kTableReach_    = 2h;

// Balloons go up twice a day everywhere, at 00 and 12 UTC, and take about two
// hours
static constexpr auto kLaunchInterval_ = 12h;
static constexpr auto kFlight_         = 2h;

static constexpr auto        kRetry_        = 2min;
static constexpr std::size_t kMostLaunches_ = 12;

static constexpr double kMetersPerKilofoot_ = 304.8;

class FreezingLevels::Impl
{
public:
   struct Radar
   {
      bool                                      loading_ {false};
      std::optional<SteadyPoint>                lastTry_ {};
      std::map<TimePoint, storm::FreezingLevel> levels_ {};
   };

   struct Launch
   {
      bool                         loading_ {false};
      bool                         loaded_ {false};
      SteadyPoint                  lastTry_ {};
      std::vector<storm::Sounding> soundings_ {};
   };

   explicit Impl(FreezingLevels* self) : self_ {self} {}

   // The mutex is held for these
   [[nodiscard]] std::optional<storm::FreezingLevel>
   GetFromRadar(const std::string& radarId, TimePoint time, bool& loading);
   [[nodiscard]] std::optional<storm::FreezingLevel>
   GetFromBalloons(const common::Coordinate& place,
                   TimePoint                 time,
                   bool&                     loading);
   /** Null while it is loading, or when it did not work */
   const Launch* GetLaunch(TimePoint time, bool& loading);

   void LoadTable(const std::string& radarId);
   void LoadLaunch(TimePoint time);
   void RetryLater();

   template<typename Task>
   void Post(Task task)
   {
      boost::asio::post(threadPool_,
                        [task = std::move(task)]()
                        {
                           try
                           {
                              task();
                           }
                           catch (const std::exception& ex)
                           {
                              logger_->error(ex.what());
                           }
                        });
   }

   FreezingLevels*   self_;
   std::atomic<bool> running_ {true};
   std::atomic<bool> polling_ {true};

   mutable std::mutex                  mutex_ {};
   std::optional<storm::FreezingLevel> byHand_ {};
   std::map<std::string, Radar>        radars_ {};
   std::map<TimePoint, Launch>         launches_ {};
   storm::StationMap                   stations_ {};

   // Last, to stop before the rest is gone
   boost::asio::thread_pool threadPool_ {1u};
};

FreezingLevels::FreezingLevels() : p(std::make_unique<Impl>(this)) {}

FreezingLevels::~FreezingLevels()
{
   Shutdown();
}

void FreezingLevels::Shutdown()
{
   if (p->running_.exchange(false))
   {
      p->threadPool_.stop();
      p->threadPool_.join();
   }
}

void FreezingLevels::SetPolling(bool polling)
{
   p->polling_ = polling;
}

void FreezingLevels::SetAutomatic()
{
   {
      const std::scoped_lock lock {p->mutex_};
      if (!p->byHand_.has_value())
      {
         return;
      }
      p->byHand_.reset();
   }
   Q_EMIT Changed();
}

void FreezingLevels::SetByHand(const storm::FreezingLevel& level)
{
   {
      const std::scoped_lock lock {p->mutex_};
      if (p->byHand_ == level)
      {
         return;
      }
      p->byHand_ = level;
   }
   Q_EMIT Changed();
}

bool FreezingLevels::by_hand() const
{
   const std::scoped_lock lock {p->mutex_};
   return p->byHand_.has_value();
}

std::optional<FreezingLevels::Current>
FreezingLevels::Get(const std::string&        radarId,
                    const common::Coordinate& place,
                    TimePoint                 time)
{
   const std::scoped_lock lock {p->mutex_};

   if (p->byHand_.has_value())
   {
      return Current {.level_ = *p->byHand_, .source_ = Source::Hand};
   }
   if (!p->running_ || time == TimePoint {})
   {
      return std::nullopt;
   }

   bool loading = false;
   if (const auto level = p->GetFromRadar(radarId, time, loading);
       level.has_value())
   {
      return Current {.level_ = *level, .source_ = Source::Radar};
   }
   if (loading)
   {
      return std::nullopt;
   }
   if (const auto level = p->GetFromBalloons(place, time, loading);
       level.has_value())
   {
      return Current {.level_ = *level, .source_ = Source::Balloons};
   }
   return std::nullopt;
}

std::optional<storm::FreezingLevel>
FreezingLevels::Impl::GetFromRadar(const std::string& radarId,
                                   TimePoint          time,
                                   bool&              loading)
{
   const bool live = time > scwx::util::time::now() - kTableReach_;

   Radar& radar = radars_[radarId];
   if (live && polling_ && !radar.loading_ &&
       (!radar.lastTry_.has_value() ||
        std::chrono::steady_clock::now() - *radar.lastTry_ > kTableInterval_))
   {
      radar.loading_ = true;
      Post([this, radarId]() { LoadTable(radarId); });
   }

   // The nearest in time
   const auto&                         levels = radar.levels_;
   std::optional<storm::FreezingLevel> level {};
   auto                                distance = TimePoint::duration {kTableReach_};
   for (const auto& [tableTime, tableLevel] : levels)
   {
      const auto difference = std::chrono::abs(time - tableTime);
      if (difference <= distance)
      {
         distance = difference;
         level    = tableLevel;
      }
   }
   loading = !level.has_value() && live && radar.loading_;
   return level;
}

void FreezingLevels::Impl::LoadTable(const std::string& radarId)
{
   const auto message = std::dynamic_pointer_cast<
      wsr88d::rpg::GraphicProductMessage>(storm::DownloadLiveTable(
      radarId, storm::LiveTable::Hail, running_));
   const auto description =
      message != nullptr ? message->description_block() : nullptr;
   const auto level = description != nullptr ?
                         storm::GetFreezingLevel(*message) :
                         std::nullopt;

   if (!running_)
   {
      return;
   }
   {
      const std::scoped_lock lock {mutex_};
      Radar&                 radar = radars_[radarId];

      radar.loading_ = false;
      radar.lastTry_ = std::chrono::steady_clock::now();
      if (level.has_value())
      {
         const TimePoint time = scwx::util::TimePoint(
            description->volume_scan_date(),
            description->volume_scan_start_time() * 1000);
         radar.levels_.insert_or_assign(time, *level);
         logger_->debug("{}: freezing at {:.0f} m, -20 at {:.0f} m",
                        radarId,
                        level->zeroMeters_,
                        level->minus20Meters_);
      }
   }
   // Also without a table. Whoever waits for it has to try the balloons.
   Q_EMIT self_->Changed();
}

std::optional<storm::FreezingLevel>
FreezingLevels::Impl::GetFromBalloons(const common::Coordinate& place,
                                      TimePoint                 time,
                                      bool&                     loading)
{
   const TimePoint landed = scwx::util::time::now() - kFlight_;
   const auto      since  = time.time_since_epoch();
   TimePoint       before {since - since % kLaunchInterval_};
   if (before > landed)
   {
      before -= kLaunchInterval_;
   }
   const TimePoint after = before + kLaunchInterval_;

   const Launch* first = GetLaunch(before, loading);
   const Launch* second =
      after <= landed ? GetLaunch(after, loading) : nullptr;
   if (loading)
   {
      return std::nullopt; // It would change again in a moment
   }

   const auto getLevel =
      [&](const Launch* launch) -> std::optional<storm::FreezingLevel>
   {
      return launch != nullptr ?
                storm::GetFreezingLevel(launch->soundings_, stations_, place) :
                std::nullopt;
   };
   const auto firstLevel  = getLevel(first);
   const auto secondLevel = getLevel(second);

   if (firstLevel.has_value() && secondLevel.has_value())
   {
      return storm::GetBetween(
         *firstLevel,
         *secondLevel,
         std::chrono::duration<double>(time - before) /
            std::chrono::duration<double>(kLaunchInterval_));
   }
   return firstLevel.has_value() ? firstLevel : secondLevel;
}

const FreezingLevels::Impl::Launch*
FreezingLevels::Impl::GetLaunch(TimePoint time, bool& loading)
{
   const auto now         = std::chrono::steady_clock::now();
   const auto [it, isNew] = launches_.try_emplace(time);
   Launch&    launch      = it->second;

   if (!launch.loaded_ && !launch.loading_ &&
       (isNew || now - launch.lastTry_ >= kRetry_))
   {
      launch.loading_ = true;
      launch.lastTry_ = now;
      Post([this, time]() { LoadLaunch(time); });
   }
   loading = loading || launch.loading_;
   return launch.loaded_ ? &launch : nullptr;
}

void FreezingLevels::Impl::LoadLaunch(TimePoint time)
{
   bool noStations = false;
   {
      const std::scoped_lock lock {mutex_};
      noStations = stations_.empty();
   }
   std::optional<storm::StationMap> stations {};
   if (noStations)
   {
      stations = storm::DownloadStations(running_);
   }
   auto soundings = storm::DownloadSoundings(time, running_);

   if (!running_)
   {
      return;
   }

   bool failed = false;
   {
      const std::scoped_lock lock {mutex_};
      if (stations.has_value())
      {
         stations_ = std::move(*stations);
      }

      Launch& launch  = launches_[time];
      launch.loading_ = false;
      launch.loaded_ =
         soundings.has_value() && !soundings->empty() && !stations_.empty();
      launch.lastTry_ = std::chrono::steady_clock::now();
      failed          = !launch.loaded_;
      if (!failed)
      {
         logger_->debug("{} balloons from {}",
                        soundings->size(),
                        scwx::util::TimeString(time));
         launch.soundings_ = std::move(*soundings);
      }

      // Drop whichever end is farther away
      while (launches_.size() > kMostLaunches_)
      {
         const auto last = std::prev(launches_.end());
         const auto drop =
            time - launches_.begin()->first > last->first - time ?
               launches_.begin() :
               last;
         if (drop->second.loading_)
         {
            break;
         }
         launches_.erase(drop);
      }
   }

   if (failed)
   {
      QMetaObject::invokeMethod(
         self_, [this]() { RetryLater(); }, Qt::QueuedConnection);
   }
   Q_EMIT self_->Changed();
}

void FreezingLevels::Impl::RetryLater()
{
   // Panels ask again when told that something changed
   QTimer::singleShot(kRetry_ + 1s,
                      self_,
                      [this]()
                      {
                         if (running_)
                         {
                            Q_EMIT self_->Changed();
                         }
                      });
}

std::shared_ptr<FreezingLevels> FreezingLevels::Instance()
{
   static std::weak_ptr<FreezingLevels> reference {};
   static std::mutex                    mutex {};

   const std::scoped_lock lock {mutex};
   auto                   instance = reference.lock();
   if (instance == nullptr)
   {
      instance  = std::make_shared<FreezingLevels>();
      reference = instance;
   }
   return instance;
}

QString GetFreezingLevelText(const storm::FreezingLevel& level)
{
   return QStringLiteral("%1 / %2 kft")
      .arg(GetKilofeet(level.zeroMeters_), 0, 'f', 1)
      .arg(GetKilofeet(level.minus20Meters_), 0, 'f', 1);
}

double GetKilofeet(double meters)
{
   return meters / kMetersPerKilofoot_;
}

double GetMetersFromKilofeet(double kilofeet)
{
   return kilofeet * kMetersPerKilofoot_;
}

} // namespace scwx::qt::grui
