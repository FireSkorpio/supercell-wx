#include <scwx/qt/grui/gr_precip_types.hpp>
#include <scwx/qt/grui/gr_settings.hpp>
#include <scwx/util/logger.hpp>

#include <atomic>
#include <map>
#include <mutex>
#include <sstream>

#include <boost/asio/post.hpp>
#include <boost/asio/thread_pool.hpp>
#include <QFile>
#include <QTimer>

namespace scwx::qt::grui
{

using namespace std::chrono_literals;
using TimePoint = std::chrono::system_clock::time_point;

static const std::string logPrefix_ = "scwx::qt::grui::gr_precip_types";
static const auto        logger_    = scwx::util::Logger::Create(logPrefix_);

static constexpr auto        kReach_     = 2h;
static constexpr auto        kRetry_     = 5min;
static constexpr std::size_t kMostHours_ = 12; // 2 MB each

class PrecipTypes::Impl
{
public:
   struct Entry
   {
      bool                                        loading_ {false};
      std::chrono::steady_clock::time_point       lastTry_ {};
      std::shared_ptr<const storm::PrecipTypeMap> map_ {};
   };

   explicit Impl(PrecipTypes* self) : self_ {self} {}

   void Load(Hour hour);

   PrecipTypes*      self_;
   std::atomic<bool> running_ {true};
   std::atomic<bool> enabled_ {false};

   std::mutex            mutex_ {};
   std::map<Hour, Entry> hours_ {};

   // Last, to stop before the rest is gone
   boost::asio::thread_pool threadPool_ {1u};
};

PrecipTypes::PrecipTypes() : p(std::make_unique<Impl>(this))
{
   p->enabled_ = GrSettings::Instance().precip_types().GetStagedOrValue();
}

PrecipTypes::~PrecipTypes()
{
   Shutdown();
}

void PrecipTypes::Shutdown()
{
   if (p->running_.exchange(false))
   {
      p->threadPool_.stop();
      p->threadPool_.join();
   }
}

bool PrecipTypes::enabled() const
{
   return p->enabled_;
}

void PrecipTypes::SetEnabled(bool enabled)
{
   if (p->enabled_.exchange(enabled) != enabled)
   {
      GrSettings::Instance().precip_types().StageValue(enabled);
      Q_EMIT Changed();
   }
}

std::optional<PrecipTypes::Current> PrecipTypes::Get(TimePoint time)
{
   if (!p->enabled_ || !p->running_ || time == TimePoint {})
   {
      return std::nullopt;
   }

   const Hour hour = std::chrono::round<std::chrono::hours>(time);
   const auto now  = std::chrono::steady_clock::now();

   const std::scoped_lock lock {p->mutex_};

   const auto [it, isNew] = p->hours_.try_emplace(hour);
   Impl::Entry& entry     = it->second;
   if (entry.map_ != nullptr)
   {
      return Current {.hour_ = hour, .map_ = entry.map_};
   }
   if (!entry.loading_ && (isNew || now - entry.lastTry_ >= kRetry_))
   {
      entry.loading_ = true;
      boost::asio::post(p->threadPool_,
                        [this, hour]()
                        {
                           try
                           {
                              p->Load(hour);
                           }
                           catch (const std::exception& ex)
                           {
                              logger_->error(ex.what());
                           }
                        });
   }

   std::optional<Current> closest {};
   for (const auto& [otherHour, other] : p->hours_)
   {
      const auto distance = std::chrono::abs(otherHour - hour);
      if (other.map_ != nullptr && distance <= kReach_ &&
          (!closest.has_value() ||
           distance < std::chrono::abs(closest->hour_ - hour)))
      {
         closest = {.hour_ = otherHour, .map_ = other.map_};
      }
   }
   return closest;
}

void PrecipTypes::Impl::Load(Hour hour)
{
   auto map = storm::DownloadPrecipTypeMap(hour, running_);

   if (!running_)
   {
      return;
   }

   const bool failed = map == nullptr;
   {
      const std::scoped_lock lock {mutex_};

      Entry& entry   = hours_[hour];
      entry.loading_ = false;
      entry.lastTry_ = std::chrono::steady_clock::now();
      entry.map_     = std::move(map);

      // Drop whichever end is farther away
      while (hours_.size() > kMostHours_)
      {
         const auto last = std::prev(hours_.end());
         const auto drop =
            hour - hours_.begin()->first > last->first - hour ?
               hours_.begin() :
               last;
         if (drop->second.loading_)
         {
            break;
         }
         hours_.erase(drop);
      }
   }

   if (failed)
   {
      // Panels ask again when told that something changed
      QMetaObject::invokeMethod(
         self_,
         [this]()
         {
            QTimer::singleShot(kRetry_ + 1s,
                               self_,
                               [this]()
                               {
                                  if (running_)
                                  {
                                     Q_EMIT self_->Changed();
                                  }
                               });
         },
         Qt::QueuedConnection);
   }
   Q_EMIT self_->Changed();
}

static std::shared_ptr<common::ColorTable> LoadColorTable(const QString& path)
{
   QFile file {path};
   if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
   {
      return nullptr;
   }
   std::istringstream text {file.readAll().toStdString()};
   auto               table = common::ColorTable::Load(text);
   return table != nullptr && table->IsValid() ? table : nullptr;
}

std::shared_ptr<common::ColorTable>
PrecipTypes::GetColorTable(storm::PrecipType type)
{
   struct Saved
   {
      std::string                         path_ {};
      std::shared_ptr<common::ColorTable> table_ {};
   };
   static std::mutex                         mutex {};
   static std::map<storm::PrecipType, Saved> tables {};

   std::string path {};
   QString     original {};

   auto& settings = GrSettings::Instance();
   switch (type)
   {
   case storm::PrecipType::Mix:
      path     = settings.precip_mix_colors().GetStagedOrValue();
      original = QStringLiteral(":/res/palettes/fork/Mix.pal");
      break;

   case storm::PrecipType::FreezingRain:
      path     = settings.precip_freezing_rain_colors().GetStagedOrValue();
      original = QStringLiteral(":/res/palettes/fork/FreezingRain.pal");
      break;

   case storm::PrecipType::Snow:
      path     = settings.precip_snow_colors().GetStagedOrValue();
      original = QStringLiteral(":/res/palettes/fork/Snow.pal");
      break;

   case storm::PrecipType::Rain:
   default:
      return nullptr;
   }

   const std::scoped_lock lock {mutex};
   Saved&                 saved = tables[type];
   if (saved.table_ == nullptr || saved.path_ != path)
   {
      saved.path_ = path;
      saved.table_ =
         path.empty() ? nullptr : LoadColorTable(QString::fromStdString(path));
      if (saved.table_ == nullptr)
      {
         if (!path.empty())
         {
            logger_->warn("Unusable color table: {}", path);
         }
         saved.table_ = LoadColorTable(original);
      }
   }
   return saved.table_;
}

std::shared_ptr<PrecipTypes> PrecipTypes::Instance()
{
   static std::weak_ptr<PrecipTypes> reference {};
   static std::mutex                 mutex {};

   const std::scoped_lock lock {mutex};
   auto                   instance = reference.lock();
   if (instance == nullptr)
   {
      instance  = std::make_shared<PrecipTypes>();
      reference = instance;
   }
   return instance;
}

} // namespace scwx::qt::grui
