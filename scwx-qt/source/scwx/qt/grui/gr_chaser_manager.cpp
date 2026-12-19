#include <scwx/qt/grui/gr_chaser_manager.hpp>
#include <scwx/qt/grui/gr_settings.hpp>
#include <scwx/qt/settings/unit_settings.hpp>
#include <scwx/qt/types/unit_types.hpp>
#include <scwx/spotter/spotter_network_provider.hpp>
#include <scwx/util/logger.hpp>
#include <scwx/util/time.hpp>

#include <algorithm>
#include <array>

#include <boost/algorithm/string/classification.hpp>
#include <boost/algorithm/string/join.hpp>
#include <boost/algorithm/string/split.hpp>
#include <boost/asio/post.hpp>
#include <boost/asio/thread_pool.hpp>
#include <QTimer>

namespace scwx::qt::grui
{

using namespace std::chrono_literals;

static const std::string logPrefix_ = "scwx::qt::grui::gr_chaser_manager";
static const auto        logger_    = scwx::util::Logger::Create(logPrefix_);

// What Spotter Network asks for in their own feed
static constexpr auto kPollInterval_ = 60s;
// A list this old means something is wrong, not just slow
static constexpr auto kListTooOld_ = 3min;

static const std::array<std::pair<OtherChasers, std::string>, 3>
   kOtherChasersNames_ {{{OtherChasers::Show, "show"},
                         {OtherChasers::Dim, "dim"},
                         {OtherChasers::Hide, "hide"}}};

/** What one round of downloads brought back. */
struct Download
{
   std::optional<std::vector<spotter::Position>> positions_ {};
   std::optional<std::vector<spotter::Position>> team_ {};
   std::optional<std::vector<spotter::Report>>   reports_ {};
};

class ChaserManager::Impl
{
public:
   explicit Impl(ChaserManager* self) : self_ {self}
   {
      boost::algorithm::split(
         team_,
         GrSettings::Instance().chaser_team().GetStagedOrValue(),
         boost::algorithm::is_any_of(","),
         boost::algorithm::token_compress_on);
      std::erase(team_, std::string {});
   }

   void Receive(Download download);
   void SaveTeam() const;

   ChaserManager* self_;

   boost::asio::thread_pool         threadPool_ {1u};
   spotter::SpotterNetworkProvider provider_ {
      GrSettings::Instance().chaser_server().GetValue()};
   QTimer pollTimer_ {};

   bool started_ {false};
   bool stopped_ {false};
   bool polling_ {true};
   bool downloading_ {false};
   bool failed_ {false};

   spotter::TimePoint           lastList_ {};
   spotter::SpotterTracker      tracker_ {};
   std::vector<spotter::Report> reports_ {};

   std::vector<std::string> team_ {};
   std::string              followed_ {};
   std::string              selected_ {};
};

ChaserManager::ChaserManager() : p(std::make_unique<Impl>(this))
{
   p->pollTimer_.setInterval(kPollInterval_);
   connect(
      &p->pollTimer_, &QTimer::timeout, this, [this]() { CheckNow(); });
}

ChaserManager::~ChaserManager()
{
   Shutdown();
}

void ChaserManager::Start()
{
   p->started_ = true;
   p->pollTimer_.start();
   CheckNow();
}

void ChaserManager::Shutdown()
{
   if (p->stopped_)
   {
      return;
   }

   p->stopped_ = true;
   p->pollTimer_.stop();
   p->provider_.Shutdown();
   p->threadPool_.stop();
   p->threadPool_.join();
}

void ChaserManager::SetPolling(bool polling)
{
   p->polling_ = polling;
   CheckNow();
}

void ChaserManager::SetEnabled(bool enabled)
{
   GrSettings::Instance().chasers_enabled().StageValue(enabled);
   if (!enabled)
   {
      Follow({});
   }
   CheckNow();
}

void ChaserManager::CheckNow()
{
   const bool enabled =
      GrSettings::Instance().chasers_enabled().GetStagedOrValue();

   if (p->started_ && !p->stopped_ && p->polling_ && enabled &&
       !p->downloading_)
   {
      p->downloading_ = true;

      boost::asio::post(
         p->threadPool_,
         [this, team = p->team_]()
         {
            Download download {.positions_ = p->provider_.GetPositions()};

            // The main list leaves out anyone quiet for 3 hours. Ask for a
            // missing team member by number, so they do not just disappear.
            std::vector<std::string> missing {};
            if (download.positions_.has_value())
            {
               std::ranges::copy_if(
                  team,
                  std::back_inserter(missing),
                  [&](const std::string& marker)
                  {
                     return std::ranges::none_of(
                        *download.positions_,
                        [&](const spotter::Position& position)
                        { return position.marker_ == marker; });
                  });
            }
            if (!missing.empty())
            {
               download.team_ = p->provider_.GetLastPositions(missing);
            }

            download.reports_ = p->provider_.GetReports();

            QMetaObject::invokeMethod(
               this,
               [this, download = std::move(download)]() mutable
               { p->Receive(std::move(download)); },
               Qt::QueuedConnection);
         });
   }

   // Ages change even when nothing was downloaded
   Q_EMIT Updated();
}

void ChaserManager::Impl::Receive(Download download)
{
   downloading_ = false;
   failed_      = !download.positions_.has_value();

   const auto now = scwx::util::time::now();

   const auto getFollowedTime = [this]()
   {
      const spotter::Chaser* chaser = tracker_.Find(followed_);
      return chaser != nullptr ? chaser->position_.time_ :
                                 spotter::TimePoint {};
   };
   const auto followedTime = getFollowedTime();

   if (download.positions_.has_value())
   {
      std::vector<spotter::Position> positions =
         std::move(*download.positions_);
      if (download.team_.has_value())
      {
         std::ranges::move(*download.team_, std::back_inserter(positions));
      }

      std::vector<std::string> keep = team_;
      keep.push_back(followed_);

      tracker_.Update(positions, now, keep);
      lastList_ = now;

      logger_->debug("{} chasers", tracker_.chasers().size());
   }

   if (download.reports_.has_value())
   {
      reports_ = std::move(*download.reports_);
   }

   // Reports leave the map after 3 hours, also while there is no connection
   std::erase_if(reports_,
                 [&](const spotter::Report& report)
                 {
                    return report.time_ <
                           now - spotter::SpotterTracker::kTrackLength_;
                 });

   Q_EMIT self_->Updated();

   if (!followed_.empty() && getFollowedTime() != followedTime)
   {
      Q_EMIT self_->FollowedMoved();
   }
}

const spotter::SpotterTracker::ChaserMap& ChaserManager::chasers() const
{
   return p->tracker_.chasers();
}

const spotter::Chaser* ChaserManager::Find(const std::string& marker) const
{
   return p->tracker_.Find(marker);
}

const std::vector<spotter::Report>& ChaserManager::reports() const
{
   return p->reports_;
}

bool ChaserManager::IsStale(const spotter::Chaser& chaser) const
{
   const std::chrono::minutes limit {
      GrSettings::Instance().chaser_stale_minutes().GetStagedOrValue()};
   return scwx::util::time::now() - chaser.position_.time_ > limit;
}

const std::vector<std::string>& ChaserManager::team() const
{
   return p->team_;
}

bool ChaserManager::IsOnTeam(const std::string& marker) const
{
   return std::ranges::find(p->team_, marker) != p->team_.cend();
}

void ChaserManager::SetOnTeam(const std::string& marker, bool onTeam)
{
   if (marker.empty() || IsOnTeam(marker) == onTeam)
   {
      return;
   }

   if (onTeam)
   {
      p->team_.push_back(marker);
   }
   else
   {
      std::erase(p->team_, marker);
   }

   p->SaveTeam();
   Q_EMIT Updated();
}

void ChaserManager::Impl::SaveTeam() const
{
   GrSettings::Instance().chaser_team().StageValue(
      boost::algorithm::join(team_, ","));
}

const std::string& ChaserManager::followed() const
{
   return p->followed_;
}

void ChaserManager::Follow(const std::string& marker)
{
   if (p->followed_ == marker)
   {
      return;
   }

   p->followed_ = marker;
   Q_EMIT Updated();

   if (!marker.empty())
   {
      Q_EMIT FollowedMoved();
   }
}

const std::string& ChaserManager::selected() const
{
   return p->selected_;
}

void ChaserManager::Select(const std::string& marker)
{
   p->selected_ = marker;
   Q_EMIT ChaserSelected(marker);
   Q_EMIT Updated();
}

void ChaserManager::Refresh()
{
   Q_EMIT Updated();
}

bool ChaserManager::HasProblem() const
{
   return p->failed_ ||
          (p->lastList_ != spotter::TimePoint {} &&
           scwx::util::time::now() - p->lastList_ > kListTooOld_);
}

QString ChaserManager::GetStatusText() const
{
   if (!GrSettings::Instance().chasers_enabled().GetStagedOrValue())
   {
      return tr("Chasers are turned off");
   }

   const bool    hasList = p->lastList_ != spotter::TimePoint {};
   const QString age     = hasList ? GetAgeText(p->lastList_) : QString {};

   if (!p->polling_)
   {
      return hasList ? tr("Polling is stopped. Positions are %1 old.").arg(age) :
                       tr("Polling is stopped");
   }
   if (HasProblem())
   {
      return hasList ? tr("Can't reach Spotter Network. Positions are %1 old.")
                          .arg(age) :
                       tr("Can't reach Spotter Network");
   }
   return hasList ? tr("Spotter Network, updated %1 ago").arg(age) :
                    tr("Getting positions...");
}

OtherChasers ChaserManager::GetOtherChasers()
{
   const std::string name =
      GrSettings::Instance().chaser_others().GetStagedOrValue();
   const auto it = std::ranges::find(
      kOtherChasersNames_, name, &std::pair<OtherChasers, std::string>::second);
   return it != kOtherChasersNames_.cend() ? it->first : OtherChasers::Dim;
}

void ChaserManager::SetOtherChasers(OtherChasers others)
{
   const auto it =
      std::ranges::find(kOtherChasersNames_,
                        others,
                        &std::pair<OtherChasers, std::string>::first);
   GrSettings::Instance().chaser_others().StageValue(it->second);
   Instance()->Refresh();
}

std::shared_ptr<ChaserManager> ChaserManager::Instance()
{
   static std::weak_ptr<ChaserManager> chaserManagerReference_ {};

   std::shared_ptr<ChaserManager> chaserManager =
      chaserManagerReference_.lock();
   if (chaserManager == nullptr)
   {
      chaserManager            = std::make_shared<ChaserManager>();
      chaserManagerReference_ = chaserManager;
   }
   return chaserManager;
}

QString GetAgeText(spotter::TimePoint time)
{
   static constexpr std::int64_t kSixty_          = 60;
   static constexpr std::int64_t kSecondsShown_   = 90;
   static constexpr std::int64_t kHoursInTwoDays_ = 48;
   static constexpr std::int64_t kHoursInDay_     = 24;

   const std::int64_t seconds =
      std::max<std::int64_t>(0,
                             std::chrono::duration_cast<std::chrono::seconds>(
                                scwx::util::time::now() - time)
                                .count());
   const std::int64_t minutes = seconds / kSixty_;
   const std::int64_t hours   = minutes / kSixty_;

   if (seconds < kSecondsShown_)
   {
      return QObject::tr("%1 s").arg(seconds);
   }
   if (hours == 0)
   {
      return QObject::tr("%1 min").arg(minutes);
   }
   if (hours < kHoursInTwoDays_)
   {
      return QObject::tr("%1 h %2 min").arg(hours).arg(minutes % kSixty_);
   }
   return QObject::tr("%1 days").arg(hours / kHoursInDay_);
}

QString GetMotionText(const spotter::Chaser& chaser)
{
   // Below this it is GPS noise
   static constexpr double kStoppedMph_  = 2.0;
   static constexpr double kKmhPerMile_  = 1.609344;

   if (!chaser.speedMph_.has_value())
   {
      return QStringLiteral("--");
   }
   if (*chaser.speedMph_ < kStoppedMph_)
   {
      return QObject::tr("stopped");
   }

   const bool metric =
      types::GetDistanceUnitsFromName(
         settings::UnitSettings::Instance().distance_units().GetValue()) ==
      types::DistanceUnits::Kilometers;
   QString text =
      metric ?
         QStringLiteral("%1 km/h").arg(*chaser.speedMph_ * kKmhPerMile_, 0, 'f', 0) :
         QStringLiteral("%1 mph").arg(*chaser.speedMph_, 0, 'f', 0);

   if (chaser.heading_.has_value())
   {
      text += QLatin1Char {' '} + QString::fromStdString(
                                     spotter::GetCompassPoint(*chaser.heading_));
   }
   return text;
}

QString GetChaserName(const spotter::Chaser& chaser)
{
   return chaser.position_.name_.empty() ?
             QStringLiteral("#%1").arg(
                QString::fromStdString(chaser.position_.marker_)) :
             QString::fromStdString(chaser.position_.name_);
}

} // namespace scwx::qt::grui
