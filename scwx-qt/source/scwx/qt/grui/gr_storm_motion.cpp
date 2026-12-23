#include <scwx/qt/grui/gr_storm_motion.hpp>
#include <scwx/qt/grui/gr_settings.hpp>
#include <scwx/qt/grui/gr_storm_manager.hpp>
#include <scwx/qt/manager/radar_product_manager.hpp>
#include <scwx/qt/manager/timeline_manager.hpp>
#include <scwx/qt/request/nexrad_file_request.hpp>
#include <scwx/util/logger.hpp>
#include <scwx/util/time.hpp>
#include <scwx/wsr88d/rpg/graphic_product_message.hpp>
#include <scwx/wsr88d/rpg/product_description_block.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <map>
#include <mutex>
#include <vector>

#include <boost/asio/post.hpp>
#include <boost/asio/thread_pool.hpp>
#include <boost/uuid/random_generator.hpp>

namespace scwx::qt::grui
{

using namespace std::chrono_literals;
using TimePoint = std::chrono::system_clock::time_point;

static const std::string logPrefix_ = "scwx::qt::grui::gr_storm_motion";
static const auto        logger_    = scwx::util::Logger::Create(logPrefix_);

// The radar's own storm relative velocity. It says which motion was used, the
// average of all storms the radar tracks.
static const std::string kProduct_ = "N0S";

// Storms as a whole do not turn quickly, so an older one is better than none
static constexpr auto        kOldest_    = 1h;
static constexpr std::size_t kMostTimes_ = 300;
// Radars on screen at once, before one that was not used for longest is dropped
static constexpr std::size_t kMostRadars_ = 6;

static constexpr double kMphPerKnot_ = 1.150779448;
static constexpr double kFullCircle_ = 360.0;
static constexpr double kHalfCircle_ = 180.0;

class StormMotion::Impl
{
public:
   using Message = std::shared_ptr<wsr88d::rpg::Level3Message>;

   struct Radar
   {
      std::shared_ptr<manager::RadarProductManager> products_ {};
      boost::uuids::uuid                            refreshId_ {};
      std::map<TimePoint, storm::Motion>            motions_ {}; // By scan
      std::chrono::steady_clock::time_point         lastUsed_ {};
   };

   explicit Impl(StormMotion* self) : self_ {self} {}

   void Watch(const std::string& radarId);
   void Unwatch(Radar& radar);
   void Query(const std::string& radarId);
   void LoadNewest(const std::string& radarId, TimePoint time);
   void Receive(const std::string& radarId, const Message& message);
   void UpdateStorm();

   StormMotion*             self_;
   boost::asio::thread_pool threadPool_ {1u};

   std::shared_ptr<manager::TimelineManager> timelineManager_ {
      manager::TimelineManager::Instance()};
   std::shared_ptr<StormManager> stormManager_ {StormManager::Instance()};

   std::atomic<bool> dealias_ {
      GrSettings::Instance().dealias_velocity().GetStagedOrValue()};
   std::atomic<bool> stopped_ {false};

   // Radars are added and removed on the main thread, and read on others
   mutable std::mutex           mutex_ {};
   std::map<std::string, Radar> radars_ {};
   Mode                         mode_ {Mode::Automatic};
   storm::Motion                byHand_ {};
   std::optional<storm::Motion> stormMotion_ {};
   std::string                  stormName_ {};
};

StormMotion::StormMotion() : p(std::make_unique<Impl>(this))
{
   connect(p->timelineManager_.get(),
           &manager::TimelineManager::SelectedTimeUpdated,
           this,
           [this]()
           {
              std::vector<std::string> radarIds {};
              {
                 const std::scoped_lock lock {p->mutex_};
                 for (const auto& [radarId, radar] : p->radars_)
                 {
                    radarIds.push_back(radarId);
                 }
              }
              for (const std::string& radarId : radarIds)
              {
                 p->Query(radarId);
              }
           });
   connect(p->stormManager_.get(),
           &StormManager::Updated,
           this,
           [this]() { p->UpdateStorm(); });
}

StormMotion::~StormMotion()
{
   Shutdown();
}

void StormMotion::Shutdown()
{
   if (p->stopped_.exchange(true))
   {
      return;
   }

   p->threadPool_.stop();
   p->threadPool_.join();

   std::map<std::string, Impl::Radar> radars {};
   {
      const std::scoped_lock lock {p->mutex_};
      radars.swap(p->radars_);
   }
   for (auto& [radarId, radar] : radars)
   {
      p->Unwatch(radar);
   }
}

StormMotion::Mode StormMotion::mode() const
{
   const std::scoped_lock lock {p->mutex_};
   return p->mode_;
}

void StormMotion::SetMode(Mode mode)
{
   {
      const std::scoped_lock lock {p->mutex_};
      if (p->mode_ == mode)
      {
         return;
      }
      p->mode_ = mode;
   }
   Q_EMIT Changed();
}

void StormMotion::SetByHand(const storm::Motion& motion)
{
   {
      const std::scoped_lock lock {p->mutex_};
      p->byHand_ = motion;
      p->mode_   = Mode::Hand;
   }
   Q_EMIT Changed();
}

bool StormMotion::dealias() const
{
   return p->dealias_;
}

void StormMotion::SetDealias(bool enabled)
{
   if (p->dealias_.exchange(enabled) == enabled)
   {
      return;
   }
   GrSettings::Instance().dealias_velocity().StageValue(enabled);
   Q_EMIT Changed();
}

std::optional<StormMotion::Current>
StormMotion::Get(const std::string& radarId, TimePoint time)
{
   const std::scoped_lock lock {p->mutex_};

   // Also in the other modes, to have it ready when it is changed back
   const auto radar = p->radars_.find(radarId);
   if (radar == p->radars_.end())
   {
      if (!p->stopped_)
      {
         QMetaObject::invokeMethod(
            this, [this, radarId]() { p->Watch(radarId); }, Qt::QueuedConnection);
      }
   }
   else
   {
      radar->second.lastUsed_ = std::chrono::steady_clock::now();
   }

   if (p->mode_ == Mode::Hand)
   {
      return Current {.motion_ = p->byHand_, .mode_ = Mode::Hand};
   }
   if (p->mode_ == Mode::Storm && p->stormMotion_.has_value())
   {
      return Current {.motion_ = *p->stormMotion_,
                      .mode_   = Mode::Storm,
                      .storm_  = p->stormName_};
   }
   if (radar == p->radars_.end() || radar->second.motions_.empty())
   {
      return std::nullopt;
   }

   // The scan that the sweep is part of, or else the one after it
   const auto& motions = radar->second.motions_;
   auto        scan    = motions.upper_bound(time);
   if (scan != motions.cbegin() && time - std::prev(scan)->first <= kOldest_)
   {
      --scan;
   }
   if (scan == motions.cend() || scan->first - time > kOldest_)
   {
      return std::nullopt;
   }
   return Current {.motion_ = scan->second};
}

void StormMotion::Impl::Watch(const std::string& radarId)
{
   if (stopped_)
   {
      return;
   }

   std::vector<Radar> dropped {};
   {
      const std::scoped_lock lock {mutex_};
      if (radars_.contains(radarId))
      {
         return;
      }
      while (radars_.size() >= kMostRadars_)
      {
         const auto oldest = std::ranges::min_element(
            radars_,
            {},
            [](const auto& entry) { return entry.second.lastUsed_; });
         dropped.push_back(std::move(oldest->second));
         radars_.erase(oldest);
      }
   }
   for (Radar& radar : dropped)
   {
      Unwatch(radar);
   }

   auto       products  = manager::RadarProductManager::Instance(radarId);
   const auto refreshId = boost::uuids::random_generator()();

   // These come from download threads, and have to arrive on this one
   connect(
      products.get(),
      &manager::RadarProductManager::DataReloaded,
      self_,
      [this, radarId](std::shared_ptr<types::RadarProductRecord> record)
      {
         if (record->radar_product_group() ==
                common::RadarProductGroup::Level3 &&
             record->radar_product() == kProduct_)
         {
            Query(radarId);
         }
      },
      Qt::QueuedConnection);
   connect(
      products.get(),
      &manager::RadarProductManager::ProductTimesPopulated,
      self_,
      [this, radarId](common::RadarProductGroup group,
                      const std::string&        product,
                      TimePoint                 queryTime)
      {
         if (group == common::RadarProductGroup::Level3 &&
             product == kProduct_ &&
             queryTime == timelineManager_->GetSelectedTime())
         {
            Query(radarId);
         }
      },
      Qt::QueuedConnection);
   connect(
      products.get(),
      &manager::RadarProductManager::NewDataAvailable,
      self_,
      [this, radarId](common::RadarProductGroup group,
                      const std::string&        product,
                      bool /*isChunks*/,
                      TimePoint latestTime)
      {
         if (group == common::RadarProductGroup::Level3 && product == kProduct_)
         {
            LoadNewest(radarId, latestTime);
         }
      },
      Qt::QueuedConnection);

   products->EnableRefresh(
      common::RadarProductGroup::Level3, kProduct_, true, refreshId);

   {
      const std::scoped_lock lock {mutex_};
      radars_.emplace(radarId,
                      Radar {.products_  = products,
                             .refreshId_ = refreshId,
                             .lastUsed_  = std::chrono::steady_clock::now()});
   }
   Query(radarId);
}

void StormMotion::Impl::Unwatch(Radar& radar)
{
   disconnect(radar.products_.get(), nullptr, self_, nullptr);
   radar.products_->EnableRefresh(common::RadarProductGroup::Level3,
                                  kProduct_,
                                  false,
                                  radar.refreshId_);
   radar.products_.reset();
}

void StormMotion::Impl::Query(const std::string& radarId)
{
   std::shared_ptr<manager::RadarProductManager> products {};
   {
      const std::scoped_lock lock {mutex_};
      if (const auto it = radars_.find(radarId); it != radars_.cend())
      {
         products = it->second.products_;
      }
   }
   if (products == nullptr || stopped_)
   {
      return;
   }

   const auto [message, time, status] =
      products->GetLevel3Data(kProduct_, timelineManager_->GetSelectedTime());

   // Otherwise it is being loaded, and a signal follows
   Receive(radarId, message);
}

void StormMotion::Impl::LoadNewest(const std::string& radarId, TimePoint time)
{
   std::shared_ptr<manager::RadarProductManager> products {};
   {
      const std::scoped_lock lock {mutex_};
      if (const auto it = radars_.find(radarId); it != radars_.cend())
      {
         products = it->second.products_;
      }
   }
   if (products == nullptr || stopped_)
   {
      return;
   }

   auto request = std::make_shared<request::NexradFileRequest>(radarId);
   connect(request.get(),
           &request::NexradFileRequest::RequestComplete,
           self_,
           [this, radarId](
              const std::shared_ptr<request::NexradFileRequest>& completed)
           {
              const auto& record = completed->radar_product_record();
              if (record != nullptr && record->level3_file() != nullptr)
              {
                 Receive(radarId, record->level3_file()->message());
              }
           });

   boost::asio::post(threadPool_,
                     [products, time, request]()
                     {
                        try
                        {
                           products->LoadLevel3Data(kProduct_, time, request);
                        }
                        catch (const std::exception& ex)
                        {
                           logger_->error(ex.what());
                        }
                     });
}

void StormMotion::Impl::Receive(const std::string& radarId,
                                const Message&     message)
{
   const auto graphic =
      std::dynamic_pointer_cast<wsr88d::rpg::GraphicProductMessage>(message);
   const auto description =
      graphic != nullptr ? graphic->description_block() : nullptr;
   const auto motion =
      description != nullptr ? description->storm_motion() : std::nullopt;
   if (!motion.has_value())
   {
      return;
   }

   const auto [knots, direction] = *motion;
   const TimePoint scanTime      = scwx::util::TimePoint(
      description->volume_scan_date(),
      description->volume_scan_start_time() * 1000);
   {
      const std::scoped_lock lock {mutex_};
      const auto             radar = radars_.find(radarId);
      if (radar == radars_.end() ||
          !radar->second.motions_
              .emplace(scanTime, MakeMotionFrom(direction, knots))
              .second)
      {
         return;
      }
      auto& motions = radar->second.motions_;
      if (motions.size() > kMostTimes_)
      {
         // Whichever end is farther from what just arrived
         motions.erase(scanTime - motions.cbegin()->first >
                             std::prev(motions.cend())->first - scanTime ?
                          motions.cbegin() :
                          std::prev(motions.cend()));
      }
   }
   logger_->debug("{}: storms come from {:.0f} degrees at {:.0f} knots",
                  radarId,
                  direction,
                  knots);
   Q_EMIT self_->Changed();
}

void StormMotion::Impl::UpdateStorm()
{
   const auto target = stormManager_->GetTarget();
   const std::optional<storm::Motion> motion =
      target.has_value() ? target->motion_ : std::nullopt;

   bool changed = false;
   {
      const std::scoped_lock lock {mutex_};
      changed =
         motion.has_value() != stormMotion_.has_value() ||
         (motion.has_value() &&
          (motion->headingDegrees_ != stormMotion_->headingDegrees_ ||
           motion->speedMph_ != stormMotion_->speedMph_));
      stormMotion_ = motion;
      stormName_   = target.has_value() ? target->name_ : std::string {};
      changed      = changed && mode_ == Mode::Storm;
   }
   if (changed)
   {
      Q_EMIT self_->Changed();
   }
}

std::shared_ptr<StormMotion> StormMotion::Instance()
{
   static std::weak_ptr<StormMotion> reference {};
   static std::mutex                 mutex {};

   const std::scoped_lock lock {mutex};
   auto                   instance = reference.lock();
   if (instance == nullptr)
   {
      instance  = std::make_shared<StormMotion>();
      reference = instance;
   }
   return instance;
}

QString GetFromMotionText(const storm::Motion& motion)
{
   static constexpr double kStill_ = 0.5;
   if (GetKnots(motion) < kStill_)
   {
      return QStringLiteral("0 kt");
   }

   // A direction of zero reads as north, written as 360
   const int direction =
      static_cast<int>(std::lround(GetFromDirection(motion)));
   return QStringLiteral("%1\u00b0 / %2 kt")
      .arg(direction == 0 ? static_cast<int>(kFullCircle_) : direction)
      .arg(std::lround(GetKnots(motion)));
}

storm::Motion MakeMotionFrom(double directionDegrees, double knots)
{
   return {.headingDegrees_ =
              std::fmod(directionDegrees + kHalfCircle_, kFullCircle_),
           .speedMph_ = knots * kMphPerKnot_};
}

double GetFromDirection(const storm::Motion& motion)
{
   return std::fmod(motion.headingDegrees_ + kHalfCircle_, kFullCircle_);
}

double GetKnots(const storm::Motion& motion)
{
   return motion.speedMph_ / kMphPerKnot_;
}

} // namespace scwx::qt::grui
