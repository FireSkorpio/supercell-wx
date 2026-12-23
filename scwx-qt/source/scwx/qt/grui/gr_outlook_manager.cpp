#include <scwx/qt/grui/gr_outlook_manager.hpp>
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
#include <fmt/chrono.h>
#include <fmt/format.h>
#include <QTimer>

namespace scwx::qt::grui
{

using namespace std::chrono_literals;

static const std::string logPrefix_ = "scwx::qt::grui::gr_outlook_manager";
static const auto        logger_    = scwx::util::Logger::Create(logPrefix_);

static constexpr auto kPollInterval_ = 2min;
// Watches and discussions come at any time, outlooks a few times a day
static constexpr auto kOutlookAge_  = 5min;
static constexpr auto kBulletinAge_ = 90s;
static constexpr auto kRetry_       = 1min;
// A loop of the last minutes still is about now
static constexpr auto kLive_ = 20min;
// A loop through a past event does not need new watches for every scan
static constexpr auto        kPastStep_ = 10min;
static constexpr std::size_t kKept_     = 40;

template<typename T>
struct Saved
{
   T                        value_ {};
   OutlookManager::TimePoint loaded_ {};
};

class OutlookManager::Impl
{
public:
   using Bulletins = std::vector<std::shared_ptr<const outlook::Bulletin>>;

   explicit Impl(OutlookManager* self) : self_ {self} {}

   [[nodiscard]] bool WantsBulletins() const
   {
      const auto& settings = GrSettings::Instance();
      return pageOpen_ || settings.radar_watches().GetStagedOrValue() ||
             settings.radar_discussions().GetStagedOrValue();
   }
   [[nodiscard]] TimePoint   GetStep() const;
   [[nodiscard]] std::string GetOutlookKey() const;
   [[nodiscard]] std::string GetBulletinKey() const;

   /** Whether to ask now, and remembers that. */
   template<typename T>
   bool Start(const std::string&                     key,
              const std::map<std::string, Saved<T>>& saved,
              std::chrono::seconds                   age);
   template<typename T>
   static void Keep(std::map<std::string, Saved<T>>& saved,
                    const std::string&               key,
                    T                                value);

   void Update();
   void DownloadOutlook();
   void DownloadBulletins();
   void DownloadText();

   OutlookManager* self_;

   boost::asio::thread_pool threadPool_ {2u};
   std::atomic<bool>        running_ {true};
   QTimer                   pollTimer_ {};
   QTimer                   settleTimer_ {};

   std::shared_ptr<manager::TimelineManager> timelineManager_ {
      manager::TimelineManager::Instance()};

   bool pageOpen_ {false};

   std::string productId_ {
      GrSettings::Instance().outlook_product().GetValue()};

   std::map<std::string, Saved<std::shared_ptr<const outlook::Outlook>>>
                                           outlooks_ {};
   std::map<std::string, Saved<Bulletins>> bulletins_ {};
   std::set<std::string>                   downloading_ {};
   std::map<std::string, TimePoint>        failed_ {};

   std::shared_ptr<const outlook::Bulletin> textBulletin_ {};
   std::string                              textKey_ {};
   std::string                              text_ {};
};

OutlookManager::OutlookManager() : p(std::make_unique<Impl>(this))
{
   p->pollTimer_.setInterval(kPollInterval_);
   connect(&p->pollTimer_, &QTimer::timeout, this, [this]() { p->Update(); });

   // Stepping through time should not ask for everything on the way
   static constexpr auto kSettle_ = 400ms;
   p->settleTimer_.setSingleShot(true);
   p->settleTimer_.setInterval(kSettle_);
   connect(&p->settleTimer_, &QTimer::timeout, this, [this]() { p->Update(); });
   connect(p->timelineManager_.get(),
           &manager::TimelineManager::SelectedTimeUpdated,
           this,
           [this]()
           {
              if (p->WantsBulletins())
              {
                 p->settleTimer_.start();
                 Q_EMIT Changed();
              }
           });
}

OutlookManager::~OutlookManager()
{
   Shutdown();
}

void OutlookManager::Shutdown()
{
   if (!p->running_)
   {
      return;
   }
   p->running_ = false;
   p->pollTimer_.stop();
   p->settleTimer_.stop();
   p->threadPool_.stop();
   p->threadPool_.join();
}

void OutlookManager::SetPageOpen(bool open)
{
   p->pageOpen_ = open;
   Refresh();
}

void OutlookManager::Refresh()
{
   p->Update();
   Q_EMIT Changed();
}

void OutlookManager::Reload()
{
   for (auto& [key, saved] : p->outlooks_)
   {
      saved.loaded_ = {};
   }
   for (auto& [key, saved] : p->bulletins_)
   {
      saved.loaded_ = {};
   }
   p->failed_.clear();
   p->textKey_.clear();
   Refresh();
}

const outlook::Product& OutlookManager::GetProduct() const
{
   return outlook::GetProduct(p->productId_);
}

void OutlookManager::SelectProduct(const std::string& id)
{
   p->productId_ = id;
   GrSettings::Instance().outlook_product().StageValue(id);
   p->textBulletin_ = nullptr;
   Refresh();
}

OutlookManager::TimePoint OutlookManager::GetTime() const
{
   const TimePoint selected = p->timelineManager_->GetSelectedTime();
   return selected == TimePoint {} ? scwx::util::time::now() : selected;
}

bool OutlookManager::IsLive() const
{
   return scwx::util::time::now() - GetTime() < kLive_;
}

OutlookManager::TimePoint OutlookManager::Impl::GetStep() const
{
   const TimePoint time = self_->GetTime();
   return time - time.time_since_epoch() % TimePoint::duration {kPastStep_};
}

std::string OutlookManager::Impl::GetOutlookKey() const
{
   const auto& product = self_->GetProduct();
   if (self_->IsLive())
   {
      return "live " + product.id_;
   }
   // One download for as long as it could have been the latest
   const auto issuances =
      outlook::GetArchiveIssuances(product.day_, self_->GetTime());
   return fmt::format("{} {} {} {}",
                      product.id_,
                      issuances.front().date_,
                      issuances.front().cycle_,
                      std::chrono::floor<std::chrono::hours>(self_->GetTime())
                         .time_since_epoch()
                         .count());
}

std::string OutlookManager::Impl::GetBulletinKey() const
{
   return self_->IsLive() ? "live bulletins" :
                            fmt::format("bulletins {:%Y%m%d%H%M}",
                                        std::chrono::floor<std::chrono::minutes>(
                                           GetStep()));
}

template<typename T>
bool OutlookManager::Impl::Start(const std::string&                     key,
                                 const std::map<std::string, Saved<T>>& saved,
                                 std::chrono::seconds                   age)
{
   const TimePoint now = scwx::util::time::now();
   const auto      it  = saved.find(key);
   if (downloading_.contains(key) ||
       (it != saved.cend() && it->second.loaded_ != TimePoint {} &&
        // What is in the archive stays the same
        (!key.starts_with("live") || now - it->second.loaded_ < age)) ||
       (failed_.contains(key) && now - failed_.at(key) < kRetry_))
   {
      return false;
   }
   downloading_.insert(key);
   return true;
}

template<typename T>
void OutlookManager::Impl::Keep(std::map<std::string, Saved<T>>& saved,
                                const std::string&               key,
                                T                                value)
{
   if (saved.size() >= kKept_ && !saved.contains(key))
   {
      saved.erase(std::ranges::min_element(
         saved, {}, [](const auto& item) { return item.second.loaded_; }));
   }
   saved.insert_or_assign(
      key,
      Saved<T> {.value_ = std::move(value), .loaded_ = scwx::util::time::now()});
}

void OutlookManager::Impl::Update()
{
   if (!running_)
   {
      return;
   }
   if (!WantsBulletins())
   {
      pollTimer_.stop();
      return;
   }
   if (!pollTimer_.isActive())
   {
      pollTimer_.start();
   }

   DownloadBulletins();
   if (pageOpen_)
   {
      DownloadOutlook();
      DownloadText();
   }
}

void OutlookManager::Impl::DownloadOutlook()
{
   if (!self_->IsLive() && !outlook::HasArchive(self_->GetProduct()))
   {
      return;
   }
   const std::string key = GetOutlookKey();
   if (!Start(key, outlooks_, kOutlookAge_))
   {
      return;
   }

   boost::asio::post(
      threadPool_,
      [this,
       key,
       product = self_->GetProduct(),
       live    = self_->IsLive(),
       time    = self_->GetTime()]()
      {
         auto outlook =
            live ? outlook::DownloadOutlook(product, running_) :
                   outlook::DownloadPastOutlook(product, time, running_);
         QMetaObject::invokeMethod(
            self_,
            [this, key, outlook = std::move(outlook)]() mutable
            {
               downloading_.erase(key);
               if (outlook.has_value())
               {
                  failed_.erase(key);
                  Keep(outlooks_,
                       key,
                       std::shared_ptr<const outlook::Outlook> {
                          std::make_shared<outlook::Outlook>(
                             std::move(*outlook))});
                  DownloadText(); // There may be a newer one
               }
               else
               {
                  failed_.insert_or_assign(key, scwx::util::time::now());
               }
               Q_EMIT self_->Changed();
            },
            Qt::QueuedConnection);
      });
}

void OutlookManager::Impl::DownloadBulletins()
{
   const std::string key = GetBulletinKey();
   if (!Start(key, bulletins_, kBulletinAge_))
   {
      return;
   }

   boost::asio::post(
      threadPool_,
      [this, key, time = self_->IsLive() ? scwx::util::time::now() : GetStep()]()
      {
         auto downloaded = outlook::DownloadBulletins(time, running_);
         QMetaObject::invokeMethod(
            self_,
            [this, key, downloaded = std::move(downloaded)]() mutable
            {
               downloading_.erase(key);
               if (downloaded.has_value())
               {
                  Bulletins bulletins {};
                  for (outlook::Bulletin& bulletin : *downloaded)
                  {
                     bulletins.push_back(std::make_shared<outlook::Bulletin>(
                        std::move(bulletin)));
                  }
                  logger_->debug("{} watches and discussions",
                                 bulletins.size());
                  failed_.erase(key);
                  Keep(bulletins_, key, std::move(bulletins));
               }
               else
               {
                  failed_.insert_or_assign(key, scwx::util::time::now());
               }
               Q_EMIT self_->Changed();
            },
            Qt::QueuedConnection);
      });
}

void OutlookManager::Impl::DownloadText()
{
   const auto& product = self_->GetProduct();
   std::string id {product.textId_};
   std::string key {};
   TimePoint   time {};

   if (textBulletin_ != nullptr)
   {
      key = fmt::format("{} {} {}",
                        outlook::GetBulletinName(*textBulletin_),
                        textBulletin_->textId_,
                        textBulletin_->begin_.time_since_epoch().count());
   }
   else
   {
      const auto shown = self_->GetOutlook();
      if (shown.outlook_ == nullptr && shown.state_ != State::OnlyLive)
      {
         // Comes back here when it is there
         textKey_.clear();
         text_.clear();
         Q_EMIT self_->TextChanged();
         return;
      }
      if (shown.outlook_ != nullptr && !shown.outlook_->textId_.empty())
      {
         id = shown.outlook_->textId_;
      }
      time = self_->IsLive() ? scwx::util::time::now() : self_->GetTime();
      // The texts are in the archive also when the map is not
      const TimePoint version =
         shown.outlook_ != nullptr && shown.outlook_->issued_ != TimePoint {} ?
            shown.outlook_->issued_ :
            TimePoint {std::chrono::floor<std::chrono::hours>(time)};
      key = fmt::format("{} {}", id, version.time_since_epoch().count());
   }

   if (key == textKey_)
   {
      return;
   }
   textKey_ = key;
   text_.clear();
   Q_EMIT self_->TextChanged();

   boost::asio::post(
      threadPool_,
      [this, key, time, bulletin = textBulletin_, id]()
      {
         auto text = bulletin != nullptr ?
                        outlook::DownloadBulletinText(*bulletin, running_) :
                        outlook::DownloadText(id, time, running_);
         QMetaObject::invokeMethod(
            self_,
            [this, key, text = std::move(text)]()
            {
               if (key != textKey_)
               {
                  return; // Something else was chosen
               }
               if (!text.has_value())
               {
                  textKey_.clear(); // The next poll tries again
               }
               text_ = text.value_or("The text could not be downloaded.");
               Q_EMIT self_->TextChanged();
            },
            Qt::QueuedConnection);
      });
}

OutlookManager::Shown OutlookManager::GetOutlook() const
{
   if (!IsLive() && !outlook::HasArchive(GetProduct()))
   {
      return {.state_ = State::OnlyLive};
   }
   const std::string key = p->GetOutlookKey();
   if (const auto it = p->outlooks_.find(key); it != p->outlooks_.cend())
   {
      return {.state_ = State::Ready, .outlook_ = it->second.value_};
   }
   return {.state_   = p->failed_.contains(key) ? State::Failed : State::Loading,
           .outlook_ = nullptr};
}

std::vector<std::shared_ptr<const outlook::Bulletin>>
OutlookManager::GetBulletins() const
{
   Impl::Bulletins bulletins {};
   if (const auto it = p->bulletins_.find(p->GetBulletinKey());
       it != p->bulletins_.cend())
   {
      // One can end between two polls
      const TimePoint time = GetTime();
      std::ranges::copy_if(it->second.value_,
                           std::back_inserter(bulletins),
                           [&](const auto& bulletin)
                           { return time < bulletin->end_; });
   }
   return bulletins;
}

void OutlookManager::RequestText(
   const std::shared_ptr<const outlook::Bulletin>& bulletin)
{
   p->textBulletin_ = bulletin;
   p->DownloadText();
}

std::string OutlookManager::GetText() const
{
   return p->text_;
}

std::shared_ptr<OutlookManager> OutlookManager::Instance()
{
   static std::weak_ptr<OutlookManager> reference_ {};
   std::shared_ptr<OutlookManager>      manager = reference_.lock();
   if (manager == nullptr)
   {
      manager    = std::make_shared<OutlookManager>();
      reference_ = manager;
   }
   return manager;
}

} // namespace scwx::qt::grui
