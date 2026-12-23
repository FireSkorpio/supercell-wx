#include <scwx/qt/grui/gr_storm_manager.hpp>
#include <scwx/awips/impact_based_warnings.hpp>
#include <scwx/qt/grui/gr_chaser_manager.hpp>
#include <scwx/qt/grui/gr_settings.hpp>
#include <scwx/qt/manager/radar_product_manager.hpp>
#include <scwx/qt/manager/text_event_manager.hpp>
#include <scwx/qt/manager/timeline_manager.hpp>
#include <scwx/qt/request/nexrad_file_request.hpp>
#include <scwx/qt/settings/unit_settings.hpp>
#include <scwx/qt/types/unit_types.hpp>
#include <scwx/qt/util/geographic_lib.hpp>
#include <scwx/spotter/spotter_tracker.hpp>
#include <scwx/storm/live_table.hpp>
#include <scwx/util/logger.hpp>
#include <scwx/util/time.hpp>
#include <scwx/wsr88d/rpg/graphic_product_message.hpp>
#include <scwx/wsr88d/rpg/product_description_block.hpp>
#include <scwx/wsr88d/rpg/storm_tracking_information_message.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <map>
#include <sstream>

#include <boost/asio/post.hpp>
#include <boost/asio/thread_pool.hpp>
#include <boost/uuid/random_generator.hpp>
#include <fmt/format.h>
#include <QFile>
#include <QTimer>

namespace scwx::qt::grui
{

using namespace std::chrono_literals;

static const std::string logPrefix_ = "scwx::qt::grui::gr_storm_manager";
static const auto        logger_    = scwx::util::Logger::Create(logPrefix_);

static const std::string kTracks_   = "NST";
static const std::string kRotation_ = "NMD";

static const std::array<std::string, 2> kProducts_ {kTracks_, kRotation_};

// Hail and tornado signatures are not in the archive the rest comes from
static const std::array<storm::LiveTable, 2> kLiveTables_ {
   storm::LiveTable::Hail, storm::LiveTable::TornadoSignature};
static constexpr auto kLiveInterval_ = 60s;
// Kept for loops
static constexpr auto kLiveKept_ = 3h;

// A scan takes up to ten minutes, and a storm changes a lot after that
static constexpr auto kOldestScan_ = 20min;
// Rotation and hail have to come from the same scan as the storms
static constexpr auto kSameScan_ = 2min;

static constexpr double kMphPerKnot_ = 1.150779448;

static double GetMiles(const common::Coordinate& a, const common::Coordinate& b)
{
   return spotter::GetDistanceMiles(
      a.latitude_, a.longitude_, b.latitude_, b.longitude_);
}

static double GetMinutes(storm::TimePoint from, storm::TimePoint to)
{
   return std::chrono::duration<double, std::ratio<60>>(to - from).count();
}

class StormManager::Impl
{
public:
   using Message = std::shared_ptr<wsr88d::rpg::Level3Message>;

   explicit Impl(StormManager* self) : self_ {self}
   {
      for (const std::string& product : kProducts_)
      {
         refreshIds_.emplace(product, boost::uuids::random_generator()());
      }
   }

   void UpdateActive();
   void Connect();
   void Disconnect();
   void LoadNewest(const std::string& product, storm::TimePoint time);
   void Query(const std::string& product);
   void QueryAll();
   void Receive(const std::string& product, const Message& message);
   void Rebuild();
   void RebuildCells();
   void RebuildMarkers();
   void MatchSelection();

   void DownloadLiveTables();
   void ReceiveLiveTable(storm::LiveTable table, const Message& message);

   [[nodiscard]] std::optional<storm::TimePoint>
   GetScanTime(const Message& message) const;
   /** The one for the time on screen, or null */
   [[nodiscard]] Message GetLiveTable(storm::LiveTable table) const;
   [[nodiscard]] std::optional<storm::Motion>
   GetWarningMotion(const common::Coordinate& place) const;

   template<typename Handler>
   void ForEachWarning(const common::Coordinate& place, Handler handler) const;

   StormManager* self_;

   boost::asio::thread_pool                  threadPool_ {1u};
   std::map<std::string, boost::uuids::uuid> refreshIds_ {};

   std::shared_ptr<manager::TimelineManager> timelineManager_ {
      manager::TimelineManager::Instance()};
   std::shared_ptr<manager::TextEventManager> textEventManager_ {
      manager::TextEventManager::Instance()};
   std::shared_ptr<ChaserManager> chaserManager_ {ChaserManager::Instance()};

   std::function<std::vector<types::TextEventKey>()> warningKeys_ {};

   QTimer            liveTimer_ {};
   std::atomic<bool> running_ {true};
   bool              polling_ {true};
   int               liveDownloads_ {0};
   std::map<storm::LiveTable, std::map<storm::TimePoint, Message>>
      liveTables_ {}; // By scan

   bool windowOpen_ {false};
   bool markersWanted_ {false};
   bool active_ {false};
   bool stopped_ {false};

   std::shared_ptr<config::RadarSite>            radarSite_ {};
   std::shared_ptr<manager::RadarProductManager> products_ {};
   std::map<std::string, Message>                messages_ {};

   std::vector<storm::StormCell>   cells_ {};
   std::optional<storm::TimePoint> scanTime_ {};
   std::vector<storm::StormCell>        hailCells_ {};
   std::vector<storm::Rotation>         rotations_ {};
   std::vector<storm::TornadoSignature> signatures_ {};
   bool                            rotationKnown_ {false};
   bool                            hailKnown_ {false};

   // The selected storm as it was last seen, or a picked point
   std::optional<storm::StormCell> selected_ {};
   bool                            selectedLost_ {false};
   std::string                     selectedRadar_ {};
   std::optional<storm::Motion>    motionByHand_ {};

   std::string                       startMarker_ {};
   std::optional<common::Coordinate> startPoint_ {};
   bool                              useStartPoint_ {false};

   PickMode pickMode_ {PickMode::None};

   mutable storm::TownList towns_ {};
   mutable bool            townsLoaded_ {false};
};

StormManager::StormManager() : p(std::make_unique<Impl>(this))
{
   p->liveTimer_.setInterval(kLiveInterval_);
   connect(&p->liveTimer_,
           &QTimer::timeout,
           this,
           [this]() { p->DownloadLiveTables(); });
   connect(p->timelineManager_.get(),
           &manager::TimelineManager::SelectedTimeUpdated,
           this,
           [this]()
           {
              if (p->active_)
              {
                 p->QueryAll();
                 Q_EMIT Updated();
              }
           });
   connect(p->chaserManager_.get(),
           &ChaserManager::Updated,
           this,
           [this]()
           {
              if (p->active_)
              {
                 // Storms get too old also when nothing new comes in
                 p->Rebuild();
                 Q_EMIT Updated();
              }
           });
}

StormManager::~StormManager()
{
   Shutdown();
}

void StormManager::Shutdown()
{
   if (p->stopped_)
   {
      return;
   }
   p->Disconnect();
   p->stopped_ = true;
   p->running_ = false;
   p->threadPool_.stop();
   p->threadPool_.join();
}

void StormManager::SetWindowOpen(bool open)
{
   if (p->windowOpen_ == open)
   {
      return;
   }
   p->windowOpen_ = open;
   if (!open)
   {
      p->pickMode_ = PickMode::None;
   }
   p->UpdateActive();
   Q_EMIT Updated();
}

bool StormManager::window_open() const
{
   return p->windowOpen_;
}

void StormManager::SetPolling(bool polling)
{
   p->polling_ = polling;
   p->DownloadLiveTables();
}

void StormManager::RefreshMarkers()
{
   const auto& grSettings = GrSettings::Instance();
   p->markersWanted_ = grSettings.markers_hail().GetStagedOrValue() ||
                       grSettings.markers_rotation().GetStagedOrValue();
   p->UpdateActive();
   Q_EMIT Updated();
}

void StormManager::Impl::UpdateActive()
{
   const bool active =
      !stopped_ && (windowOpen_ || markersWanted_ || selected_.has_value());
   if (active == active_)
   {
      return;
   }

   if (active)
   {
      active_ = true;
      Connect();
   }
   else
   {
      Disconnect();
      active_ = false;
   }
}

void StormManager::SetRadarSite(
   const std::shared_ptr<config::RadarSite>& radarSite)
{
   const std::string oldId = p->radarSite_ ? p->radarSite_->id() : "";
   const std::string newId = radarSite ? radarSite->id() : "";
   if (oldId == newId)
   {
      return;
   }

   p->Disconnect();
   p->radarSite_ = radarSite;
   p->messages_.clear();
   p->liveTables_.clear();
   p->Rebuild();
   if (p->active_)
   {
      p->Connect();
   }
   Q_EMIT Updated();
}

void StormManager::SetWarningKeys(
   std::function<std::vector<types::TextEventKey>()> warningKeys)
{
   p->warningKeys_ = std::move(warningKeys);
}

void StormManager::Impl::Connect()
{
   if (radarSite_ == nullptr || stopped_)
   {
      return;
   }

   products_ = manager::RadarProductManager::Instance(radarSite_->id());

   const auto isOurs =
      [](common::RadarProductGroup group, const std::string& product)
   {
      return group == common::RadarProductGroup::Level3 &&
             std::ranges::find(kProducts_, product) != kProducts_.cend();
   };

   // These come from download threads, and have to arrive on this one
   connect(
      products_.get(),
      &manager::RadarProductManager::DataReloaded,
      self_,
      [this, isOurs](std::shared_ptr<types::RadarProductRecord> record)
      {
         if (isOurs(record->radar_product_group(), record->radar_product()))
         {
            Query(record->radar_product());
         }
      },
      Qt::QueuedConnection);
   connect(
      products_.get(),
      &manager::RadarProductManager::ProductTimesPopulated,
      self_,
      [this, isOurs](common::RadarProductGroup             group,
                     const std::string&                    product,
                     std::chrono::system_clock::time_point queryTime)
      {
         if (isOurs(group, product) &&
             queryTime == timelineManager_->GetSelectedTime())
         {
            Query(product);
         }
      },
      Qt::QueuedConnection);
   connect(
      products_.get(),
      &manager::RadarProductManager::NewDataAvailable,
      self_,
      [this, isOurs](common::RadarProductGroup group,
                     const std::string&        product,
                     bool /*isChunks*/,
                     std::chrono::system_clock::time_point latestTime)
      {
         if (isOurs(group, product) && self_->IsLive())
         {
            LoadNewest(product, latestTime);
         }
      },
      Qt::QueuedConnection);

   for (const std::string& product : kProducts_)
   {
      products_->EnableRefresh(common::RadarProductGroup::Level3,
                               product,
                               true,
                               refreshIds_.at(product));
   }

   QueryAll();
   liveTimer_.start();
   DownloadLiveTables();
}

void StormManager::Impl::DownloadLiveTables()
{
   if (products_ == nullptr || !polling_ || liveDownloads_ > 0)
   {
      return;
   }

   for (const storm::LiveTable table : kLiveTables_)
   {
      ++liveDownloads_;
      boost::asio::post(
         threadPool_,
         [this, table, radarId = radarSite_->id()]()
         {
            const Message message =
               storm::DownloadLiveTable(radarId, table, running_);
            QMetaObject::invokeMethod(
               self_,
               [this, table, radarId, message]()
               {
                  --liveDownloads_;
                  if (radarSite_ != nullptr && radarSite_->id() == radarId)
                  {
                     ReceiveLiveTable(table, message);
                  }
                  else if (liveDownloads_ == 0)
                  {
                     // The radar changed in the meantime
                     DownloadLiveTables();
                  }
               },
               Qt::QueuedConnection);
         });
   }
}

void StormManager::Impl::ReceiveLiveTable(storm::LiveTable table,
                                          const Message&   message)
{
   const auto time   = GetScanTime(message);
   auto&      tables = liveTables_[table];
   if (!time.has_value() || !tables.emplace(*time, message).second)
   {
      return;
   }
   std::erase_if(tables,
                 [](const auto& saved)
                 {
                    return saved.first <
                           scwx::util::time::now() - kLiveKept_;
                 });
   Rebuild();
   Q_EMIT self_->Updated();
}

StormManager::Impl::Message
StormManager::Impl::GetLiveTable(storm::LiveTable table) const
{
   const auto tables = liveTables_.find(table);
   if (tables == liveTables_.cend())
   {
      return nullptr;
   }
   // The newest scan that started before the time on screen
   const auto it = tables->second.upper_bound(self_->GetTime());
   return it != tables->second.cbegin() ? std::prev(it)->second : nullptr;
}

void StormManager::Impl::Disconnect()
{
   liveTimer_.stop();
   if (products_ == nullptr)
   {
      return;
   }
   disconnect(products_.get(), nullptr, self_, nullptr);
   for (const std::string& product : kProducts_)
   {
      products_->EnableRefresh(common::RadarProductGroup::Level3,
                               product,
                               false,
                               refreshIds_.at(product));
   }
   products_.reset();
}

void StormManager::Impl::LoadNewest(const std::string& product,
                                    storm::TimePoint   time)
{
   auto request =
      std::make_shared<request::NexradFileRequest>(radarSite_->id());

   connect(request.get(),
           &request::NexradFileRequest::RequestComplete,
           self_,
           [this, product, radarId = radarSite_->id()](
              const std::shared_ptr<request::NexradFileRequest>& completed)
           {
              const auto& record = completed->radar_product_record();
              // The radar can have changed since
              if (radarSite_ != nullptr && radarSite_->id() == radarId &&
                  self_->IsLive() && record != nullptr &&
                  record->level3_file() != nullptr)
              {
                 Receive(product, record->level3_file()->message());
              }
           });

   boost::asio::post(threadPool_,
                     [products = products_, product, time, request]()
                     {
                        try
                        {
                           products->LoadLevel3Data(product, time, request);
                        }
                        catch (const std::exception& ex)
                        {
                           logger_->error(ex.what());
                        }
                     });
}

void StormManager::Impl::Query(const std::string& product)
{
   if (products_ == nullptr)
   {
      return;
   }

   const auto [message, time, status] = products_->GetLevel3Data(
      product, timelineManager_->GetSelectedTime());

   // Otherwise it is being loaded, and a signal follows
   if (message != nullptr)
   {
      Receive(product, message);
   }
}

void StormManager::Impl::QueryAll()
{
   for (const std::string& product : kProducts_)
   {
      Query(product);
   }
   // What is here may be too old or too new for another time
   Rebuild();
}

std::optional<storm::TimePoint>
StormManager::Impl::GetScanTime(const Message& message) const
{
   const auto description =
      message != nullptr ? message->description_block() : nullptr;
   if (description == nullptr)
   {
      return std::nullopt;
   }
   return scwx::util::TimePoint(description->volume_scan_date(),
                                description->volume_scan_start_time() * 1000);
}

void StormManager::Impl::Receive(const std::string& product,
                                 const Message&     message)
{
   if (message == nullptr || messages_[product] == message)
   {
      return;
   }

   // Never go back in time while live
   if (self_->IsLive() && messages_[product] != nullptr &&
       GetScanTime(message) < GetScanTime(messages_[product]))
   {
      return;
   }

   messages_[product] = message;
   Rebuild();
   Q_EMIT self_->Updated();
}

void StormManager::Impl::RebuildMarkers()
{
   hailCells_.clear();
   rotations_.clear();
   signatures_.clear();
   if (radarSite_ == nullptr)
   {
      return;
   }

   const common::Coordinate radar {radarSite_->latitude(),
                                   radarSite_->longitude()};

   // These do not wait for each other. One comes a little after the next, and
   // markers would blink with every scan.
   const auto getRecent = [&](const Message& newest)
   {
      const auto message =
         std::dynamic_pointer_cast<wsr88d::rpg::GraphicProductMessage>(newest);
      const auto time = GetScanTime(message);
      return time.has_value() &&
                   std::chrono::abs(self_->GetTime() - *time) <= kOldestScan_ ?
                message :
                nullptr;
   };

   if (const auto message = getRecent(messages_[kRotation_]); message != nullptr)
   {
      rotations_ = storm::GetRotations(*message, radar);
   }
   if (const auto message = getRecent(GetLiveTable(storm::LiveTable::TornadoSignature)); message != nullptr)
   {
      signatures_ = storm::GetTornadoSignatures(*message, radar);
   }
   if (const auto message = getRecent(GetLiveTable(storm::LiveTable::Hail));
       message != nullptr && !cells_.empty())
   {
      hailCells_ = cells_;
      for (storm::StormCell& cell : hailCells_)
      {
         cell.hail_.reset();
      }
      storm::AddHail(hailCells_, *message);
   }
}

void StormManager::Impl::Rebuild()
{
   RebuildCells();
   RebuildMarkers();
}

void StormManager::Impl::RebuildCells()
{
   cells_.clear();
   scanTime_.reset();
   rotationKnown_ = false;
   hailKnown_     = false;

   const auto tracks = std::dynamic_pointer_cast<
      wsr88d::rpg::StormTrackingInformationMessage>(messages_[kTracks_]);
   const auto time = GetScanTime(tracks);
   if (radarSite_ == nullptr || !time.has_value() ||
       std::chrono::abs(self_->GetTime() - *time) > kOldestScan_)
   {
      MatchSelection();
      return;
   }

   const common::Coordinate radar {radarSite_->latitude(),
                                   radarSite_->longitude()};
   scanTime_ = time;
   cells_    = storm::GetStormCells(*tracks, radar);

   const auto getSameScan = [&](const Message& newest)
   {
      const auto message =
         std::dynamic_pointer_cast<wsr88d::rpg::GraphicProductMessage>(newest);
      const auto productTime = GetScanTime(message);
      return productTime.has_value() &&
                   std::chrono::abs(*productTime - *time) <= kSameScan_ ?
                message :
                nullptr;
   };
   if (const auto rotation = getSameScan(messages_[kRotation_]); rotation != nullptr)
   {
      storm::AddRotation(cells_, *rotation, radar);
      rotationKnown_ = true;
   }
   if (const auto hail = getSameScan(GetLiveTable(storm::LiveTable::Hail)); hail != nullptr)
   {
      storm::AddHail(cells_, *hail);
      hailKnown_ = true;
   }

   MatchSelection();
}

void StormManager::Impl::MatchSelection()
{
   if (!selected_.has_value() || selected_->id_.empty() ||
       !scanTime_.has_value())
   {
      return;
   }

   const std::string radarId = radarSite_->id();

   auto it = cells_.cend();
   if (radarId == selectedRadar_)
   {
      it = std::ranges::find(cells_, selected_->id_, &storm::StormCell::id_);
   }

   // Every radar has its own names, and names are used again after a while
   static constexpr double kSameStormMiles_ = 10.0;
   const auto getMilesOff = [&](const storm::StormCell& cell)
   {
      const double minutes = GetMinutes(selected_->time_, cell.time_);
      return GetMiles(
         selected_->motion_.has_value() ?
            storm::MoveAlong(selected_->position_, *selected_->motion_, minutes) :
            selected_->position_,
         cell.position_);
   };

   if (it == cells_.cend() && radarId != selectedRadar_ && !cells_.empty())
   {
      it = std::ranges::min_element(cells_, {}, getMilesOff);
   }
   if (it != cells_.cend() && getMilesOff(*it) <= kSameStormMiles_ * 2.0 &&
       (radarId == selectedRadar_ || getMilesOff(*it) <= kSameStormMiles_))
   {
      selected_      = *it;
      selectedRadar_ = radarId;
      selectedLost_  = false;
   }
   else
   {
      selectedLost_ = true;
   }
}

storm::TimePoint StormManager::GetTime() const
{
   const auto selectedTime = p->timelineManager_->GetSelectedTime();
   return IsLive() ? scwx::util::time::now() : selectedTime;
}

bool StormManager::IsLive() const
{
   return p->timelineManager_->GetSelectedTime() == storm::TimePoint {};
}

const std::vector<storm::StormCell>& StormManager::cells() const
{
   return p->cells_;
}

std::optional<storm::TimePoint> StormManager::scan_time() const
{
   return p->scanTime_;
}

bool StormManager::HasHail() const
{
   return p->hailKnown_;
}

std::vector<storm::StormCell> StormManager::GetHailMarkers() const
{
   const auto& grSettings = GrSettings::Instance();
   std::vector<storm::StormCell> cells {};
   if (grSettings.markers_hail().GetStagedOrValue())
   {
      const double smallest =
         static_cast<double>(
            grSettings.markers_hail_hundredths().GetStagedOrValue()) /
         100.0;
      std::ranges::copy_if(p->hailCells_,
                           std::back_inserter(cells),
                           [&](const storm::StormCell& cell)
                           {
                              return cell.hail_.has_value() &&
                                     !cell.hail_->lessThan_ &&
                                     cell.hail_->inches_ >= smallest;
                           });
   }
   return cells;
}

std::vector<storm::Rotation> StormManager::GetRotationMarkers() const
{
   const auto& grSettings = GrSettings::Instance();
   std::vector<storm::Rotation> rotations {};
   if (grSettings.markers_rotation().GetStagedOrValue())
   {
      const auto weakest =
         grSettings.markers_rotation_rank().GetStagedOrValue();
      std::ranges::copy_if(p->rotations_,
                           std::back_inserter(rotations),
                           [&](const storm::Rotation& rotation)
                           { return !rotation.tvs_ && rotation.rank_ >= weakest; });
   }
   return rotations;
}

std::vector<storm::TornadoSignature> StormManager::GetTvsMarkers() const
{
   if (!GrSettings::Instance().markers_rotation().GetStagedOrValue())
   {
      return {};
   }

   // The list of signatures has more in it, but it is only sent live. For a past
   // event, the list of rotation still says which ones had a signature.
   static constexpr double kSameMiles_ = 4.0;

   std::vector<storm::TornadoSignature> signatures = p->signatures_;
   for (const storm::Rotation& rotation : p->rotations_)
   {
      if (rotation.tvs_ &&
          std::ranges::none_of(
             p->signatures_,
             [&](const storm::TornadoSignature& signature)
             {
                return GetMiles(signature.position_, rotation.position_) <=
                       kSameMiles_;
             }))
      {
         signatures.push_back({.stormId_       = rotation.stormId_,
                               .lowLevelKnots_ = 0,
                               .position_      = rotation.position_,
                               .time_          = rotation.time_});
      }
   }
   return signatures;
}

void StormManager::SelectStorm(const std::string& id)
{
   const auto it = std::ranges::find(p->cells_, id, &storm::StormCell::id_);
   if (it == p->cells_.cend())
   {
      return;
   }

   if (!p->selected_.has_value() || p->selected_->id_ != id)
   {
      // That motion was for another storm
      p->motionByHand_.reset();
   }
   p->selected_      = *it;
   p->selectedRadar_ = p->radarSite_->id();
   p->selectedLost_  = false;
   p->UpdateActive();
   Q_EMIT StormSelected();
   Q_EMIT Updated();
}

void StormManager::ClearStorm()
{
   p->selected_.reset();
   p->motionByHand_.reset();
   p->selectedLost_ = false;
   p->UpdateActive();
   Q_EMIT Updated();
}

void StormManager::SetMotionByHand(std::optional<storm::Motion> motion)
{
   p->motionByHand_ = motion;
   Q_EMIT Updated();
}

const std::optional<storm::Motion>& StormManager::motion_by_hand() const
{
   return p->motionByHand_;
}

void StormManager::SetStartMarker(const std::string& marker)
{
   p->startMarker_   = marker;
   p->useStartPoint_ = false;
   Q_EMIT Updated();
}

const std::string& StormManager::start_marker() const
{
   return p->startMarker_;
}

bool StormManager::has_start_point() const
{
   return p->useStartPoint_;
}

void StormManager::UseStartPoint()
{
   if (p->startPoint_.has_value())
   {
      p->useStartPoint_ = true;
      Q_EMIT Updated();
   }
   else
   {
      SetPickMode(PickMode::Start);
   }
}

void StormManager::SetPickMode(PickMode mode)
{
   p->pickMode_ = mode;
   Q_EMIT Updated();
}

PickMode StormManager::pick_mode() const
{
   return p->pickMode_;
}

void StormManager::Pick(const common::Coordinate& place)
{
   const PickMode mode = p->pickMode_;
   p->pickMode_        = PickMode::None;

   if (mode == PickMode::Start)
   {
      p->startPoint_    = place;
      p->useStartPoint_ = true;
   }
   else if (mode == PickMode::Storm)
   {
      // Moves like the nearest tracked storm
      static constexpr double kSameMotionMiles_ = 20.0;

      storm::StormCell point {};
      point.position_ = place;
      point.time_     = GetTime();
      double nearest  = kSameMotionMiles_;
      for (const storm::StormCell& cell : p->cells_)
      {
         const double miles = GetMiles(place, cell.position_);
         if (cell.motion_.has_value() && miles < nearest)
         {
            nearest       = miles;
            point.motion_ = cell.motion_;
         }
      }
      p->selected_     = std::move(point);
      p->selectedLost_ = false;
      p->motionByHand_.reset();
      p->UpdateActive();
      Q_EMIT StormSelected();
   }
   Q_EMIT Updated();
}

std::optional<StormTarget> StormManager::GetTarget() const
{
   if (!p->selected_.has_value())
   {
      return std::nullopt;
   }

   StormTarget target {};
   target.name_    = p->selected_->id_;
   target.fixTime_ = p->selected_->time_;
   target.lost_    = p->selectedLost_;
   if (!target.name_.empty())
   {
      target.cell_ = p->selected_;
   }

   if (p->motionByHand_.has_value())
   {
      target.motion_       = p->motionByHand_;
      target.motionSource_ = MotionSource::Hand;
   }
   else if (p->selected_->motion_.has_value())
   {
      target.motion_       = p->selected_->motion_;
      target.motionSource_ = MotionSource::Radar;
   }
   else if (const auto motion = p->GetWarningMotion(p->selected_->position_);
            motion.has_value())
   {
      target.motion_       = motion;
      target.motionSource_ = MotionSource::Warning;
   }

   // The rotation can be miles from the middle of the storm
   common::Coordinate seen     = p->selected_->position_;
   storm::TimePoint   seenTime = p->selected_->time_;
   if (p->selected_->rotation_.has_value() &&
       GrSettings::Instance().intercept_use_rotation().GetStagedOrValue())
   {
      seen               = p->selected_->rotation_->position_;
      seenTime           = p->selected_->rotation_->time_;
      target.atRotation_ = true;
   }

   // Works backward too, for a past time before the scan
   static constexpr double kMaxMinutes_ = 45.0;
   const double            minutes =
      std::clamp(GetMinutes(seenTime, GetTime()),
                 -kMaxMinutes_,
                 kMaxMinutes_);
   target.position_ =
      target.motion_.has_value() ?
         storm::MoveAlong(seen, *target.motion_, minutes) :
         seen;
   return target;
}

std::optional<InterceptStart> StormManager::GetStart() const
{
   if (p->useStartPoint_ && p->startPoint_.has_value())
   {
      return InterceptStart {tr("the point"), *p->startPoint_, false};
   }

   // Where chasers are now says nothing about an old event
   static constexpr auto kRecent_ = 30min;
   if (scwx::util::time::now() - GetTime() > kRecent_)
   {
      return std::nullopt;
   }

   std::string marker = p->startMarker_;
   if (marker.empty())
   {
      marker = p->chaserManager_->followed();
   }
   if (marker.empty())
   {
      marker = p->chaserManager_->selected();
   }
   const spotter::Chaser* chaser = p->chaserManager_->Find(marker);
   if (chaser == nullptr)
   {
      return std::nullopt;
   }
   return InterceptStart {
      GetChaserName(*chaser),
      {chaser->position_.latitude_, chaser->position_.longitude_},
      p->chaserManager_->IsStale(*chaser)};
}

std::optional<storm::Intercept> StormManager::GetIntercept() const
{
   const auto target = GetTarget();
   const auto start  = GetStart();
   if (!target.has_value() || !target->motion_.has_value() ||
       !start.has_value())
   {
      return std::nullopt;
   }

   const auto& grSettings = GrSettings::Instance();
   return storm::FindIntercept(
      start->position_,
      target->position_,
      *target->motion_,
      static_cast<double>(grSettings.intercept_drive_mph().GetStagedOrValue()),
      static_cast<double>(
         grSettings.intercept_lead_minutes().GetStagedOrValue()));
}

template<typename Handler>
void StormManager::Impl::ForEachWarning(const common::Coordinate& place,
                                        Handler                   handler) const
{
   // The middle of a storm can be just outside of the warning for it
   static constexpr units::length::meters<double> kNearby_ {5000.0};

   if (!warningKeys_)
   {
      return;
   }

   const storm::TimePoint time = self_->GetTime();

   for (const types::TextEventKey& key : warningKeys_())
   {
      if (key.significance_ != awips::Significance::Warning)
      {
         continue;
      }

      // The newest message at the time on screen
      std::shared_ptr<awips::TextProductMessage> current {};
      for (const auto& message : textEventManager_->message_list(key))
      {
         if (message->segment_count() > 0 &&
             message->segment_event_begin(0) <= time)
         {
            current = message;
         }
      }
      if (current == nullptr)
      {
         continue;
      }

      for (const auto& segment : current->segments())
      {
         if (!segment->codedLocation_.has_value() ||
             !segment->header_.has_value() ||
             segment->header_->vtecString_.empty())
         {
            continue;
         }

         const auto action = segment->header_->vtecString_[0].pVtec_.action();
         if (action == awips::PVtec::Action::Canceled ||
             action == awips::PVtec::Action::Expired ||
             segment->event_end() <= time ||
             !util::GeographicLib::AreaInRangeOfPoint(
                segment->codedLocation_->coordinates(), place, kNearby_))
         {
            continue;
         }

         handler(key, *segment);
         break;
      }
   }
}

std::optional<storm::Motion>
StormManager::Impl::GetWarningMotion(const common::Coordinate& place) const
{
   std::optional<storm::Motion> motion {};
   ForEachWarning(place,
                  [&](const types::TextEventKey& /* key */,
                      const awips::Segment&      segment)
                  {
                     if (!motion.has_value() &&
                         segment.codedMotion_.has_value())
                     {
                        // Written as the direction the storm comes from
                        motion = storm::Motion {
                           static_cast<double>(
                              (segment.codedMotion_->direction() + 180) % 360),
                           segment.codedMotion_->speed() * kMphPerKnot_};
                     }
                  });
   return motion;
}

std::vector<storm::WarningSummary>
StormManager::GetWarnings(const common::Coordinate& place) const
{
   struct Ranked
   {
      int                   rank_;
      storm::WarningSummary warning_;
   };
   std::vector<Ranked> found {};

   p->ForEachWarning(
      place,
      [&](const types::TextEventKey& key, const awips::Segment& segment)
      {
         Ranked ranked {0, {}};
         auto&  warning = ranked.warning_;
         warning.end_   = segment.event_end();
         warning.tags_  = storm::ParseWarningTags(segment.productContent_);

         const auto threat = segment.threatCategory_;
         switch (key.phenomenon_)
         {
         case awips::Phenomenon::Tornado:
            warning.name_ = "Tornado Warning";
            if (threat == awips::ibw::ThreatCategory::Catastrophic)
            {
               warning.name_ = "TORNADO EMERGENCY";
            }
            else if (threat == awips::ibw::ThreatCategory::Considerable)
            {
               warning.name_ = "PDS Tornado Warning";
            }
            warning.note_ =
               segment.observed_ ? "confirmed" : "radar indicated";
            break;
         case awips::Phenomenon::SevereThunderstorm:
            ranked.rank_  = 1;
            warning.name_ = "Severe Thunderstorm Warning";
            if (threat == awips::ibw::ThreatCategory::Destructive)
            {
               warning.note_ = "destructive";
            }
            else if (threat == awips::ibw::ThreatCategory::Considerable)
            {
               warning.note_ = "considerable";
            }
            if (segment.tornadoPossible_)
            {
               warning.note_ += warning.note_.empty() ? "tornado possible" :
                                                        ", tornado possible";
            }
            break;
         case awips::Phenomenon::Marine:
            ranked.rank_  = 2;
            warning.name_ = "Special Marine Warning";
            break;
         case awips::Phenomenon::FlashFlood:
            ranked.rank_  = 3;
            warning.name_ = "Flash Flood Warning";
            if (threat == awips::ibw::ThreatCategory::Catastrophic)
            {
               warning.name_ = "FLASH FLOOD EMERGENCY";
            }
            break;
         default:
            return;
         }
         found.push_back(std::move(ranked));
      });

   std::ranges::stable_sort(found, {}, &Ranked::rank_);

   std::vector<storm::WarningSummary> warnings {};
   for (Ranked& ranked : found)
   {
      warnings.push_back(std::move(ranked.warning_));
   }
   return warnings;
}

bool StormManager::AreWarningsLoaded() const
{
   if (!p->warningKeys_)
   {
      return false;
   }

   // Any warning in the country shows that the download worked. The app keeps a
   // few days while live. A past event is loaded by date, and one date can fail,
   // so there it has to be from about the same time.
   const storm::TimePoint time   = GetTime();
   const auto             oldest = time - (IsLive() ? 72h : 3h);

   return std::ranges::any_of(
      p->warningKeys_(),
      [&](const types::TextEventKey& key)
      {
         return std::ranges::any_of(
            p->textEventManager_->message_list(key),
            [&](const auto& message)
            {
               return message->segment_count() > 0 &&
                      message->segment_event_begin(0) >= oldest &&
                      message->segment_event_begin(0) <= time;
            });
      });
}

const storm::TownList& StormManager::towns() const
{
   if (!p->townsLoaded_)
   {
      p->townsLoaded_ = true;

      QFile file {QStringLiteral(":/res/fork/towns.csv")};
      if (file.open(QIODevice::ReadOnly))
      {
         std::istringstream is {file.readAll().toStdString()};
         p->towns_.Load(is);
      }
      logger_->debug("{} towns", p->towns_.size());
   }
   return p->towns_;
}

static const scwx::util::time_zone*
GetTimeZone(const std::shared_ptr<config::RadarSite>& radarSite)
{
   // What the maps show, or the time where the radar is
   const auto* timeZone = scwx::util::time::current_time_zone();
   return timeZone != nullptr   ? timeZone :
          radarSite != nullptr ? radarSite->time_zone() :
                                 nullptr;
}

QString StormManager::GetClockText(double minutesAhead) const
{
   return QString::fromStdString(storm::GetClockText(
      GetTime() + std::chrono::seconds {static_cast<std::int64_t>(
                     minutesAhead * 60.0)},
      GetTimeZone(p->radarSite_),
      false));
}

std::string StormManager::GetUpdateText() const
{
   const auto target = GetTarget();
   if (!target.has_value())
   {
      return {};
   }

   const auto& grSettings = GrSettings::Instance();

   static constexpr std::size_t kMaxTowns_ = 5;

   storm::StormUpdate update {};
   update.title_ = target->name_.empty() ?
                      "marked storm" :
                      fmt::format("{} storm {}",
                                  p->selectedRadar_,
                                  target->name_);
   update.time_          = GetTime();
   update.timeZone_      = GetTimeZone(p->radarSite_);
   update.place_         = towns().Describe(target->position_);
   update.position_      = target->position_;
   update.motion_        = target->motion_;
   update.atRotation_    = target->atRotation_;
   update.warningsKnown_ = AreWarningsLoaded();
   update.warnings_      = GetWarnings(target->position_);
   if (target->motion_.has_value())
   {
      update.towns_ = towns().FindInPath(
         target->position_,
         *target->motion_,
         static_cast<double>(
            grSettings.storm_town_minutes().GetStagedOrValue()),
         static_cast<double>(grSettings.storm_town_miles().GetStagedOrValue()),
         kMaxTowns_);
   }
   if (target->cell_.has_value())
   {
      update.scanTime_      = target->cell_->time_;
      update.rotationKnown_ = p->rotationKnown_ && !target->lost_;
      update.rotation_      = target->cell_->rotation_;
      update.hail_          = target->cell_->hail_;
      update.maxDbz_        = target->cell_->maxDbz_;
      update.lost_          = target->lost_;
   }
   return storm::GetStormUpdateText(update);
}

QString StormManager::GetStatusText() const
{
   if (p->pickMode_ == PickMode::Start)
   {
      return tr("Click the map where the drive starts.");
   }
   if (p->pickMode_ == PickMode::Storm)
   {
      return tr("Click the map where the storm is now.");
   }
   if (!p->scanTime_.has_value())
   {
      return p->radarSite_ == nullptr ?
                tr("No radar selected.") :
                tr("No storm list from %1 for this time.")
                   .arg(QString::fromStdString(p->radarSite_->id()));
   }
   return tr("%1 scan from %2, %n storm(s)",
             nullptr,
             static_cast<int>(p->cells_.size()))
      .arg(QString::fromStdString(p->radarSite_->id()),
           GetClockText(GetMinutes(GetTime(), *p->scanTime_)));
}

std::shared_ptr<StormManager> StormManager::Instance()
{
   static std::weak_ptr<StormManager> stormManagerReference_ {};

   std::shared_ptr<StormManager> stormManager = stormManagerReference_.lock();
   if (stormManager == nullptr)
   {
      stormManager           = std::make_shared<StormManager>();
      stormManagerReference_ = stormManager;
   }
   return stormManager;
}

QString GetRotationSummary(const storm::StormCell& cell)
{
   if (!cell.rotation_.has_value())
   {
      return {};
   }
   return QObject::tr("%1 kt%2")
      .arg(cell.rotation_->lowLevelKnots_)
      .arg(cell.rotation_->tvs_ ? QStringLiteral(" TVS") : QString {});
}

QString GetHailSummary(const storm::StormCell& cell)
{
   if (!cell.hail_.has_value() || cell.hail_->inches_ <= 0.0)
   {
      return {};
   }
   return (cell.hail_->lessThan_ ? QStringLiteral("<") : QString {}) +
          QString::fromStdString(storm::GetInchesText(cell.hail_->inches_));
}

static bool IsMetric()
{
   return types::GetDistanceUnitsFromName(
             settings::UnitSettings::Instance().distance_units().GetValue()) ==
          types::DistanceUnits::Kilometers;
}

static constexpr double kKilometersPerMile_ = 1.609344;

QString GetStormMotionText(const storm::Motion& motion)
{
   if (IsMetric())
   {
      return QObject::tr("%1 at %2 km/h")
         .arg(QString::fromStdString(
            spotter::GetCompassPoint(motion.headingDegrees_)))
         .arg(motion.speedMph_ * kKilometersPerMile_, 0, 'f', 0);
   }
   return QString::fromStdString(storm::GetMotionText(motion));
}

QString GetSpeedUnit()
{
   return IsMetric() ? QStringLiteral("km/h") : QStringLiteral("mph");
}

QString GetShortMotionText(const storm::Motion& motion)
{
   return QStringLiteral("%1 %2")
      .arg(QString::fromStdString(
         spotter::GetCompassPoint(motion.headingDegrees_)))
      .arg(motion.speedMph_ * (IsMetric() ? kKilometersPerMile_ : 1.0),
           0,
           'f',
           0);
}

QString GetDistanceText(double miles)
{
   const bool   metric   = IsMetric();
   const double distance = metric ? miles * kKilometersPerMile_ : miles;
   const int    decimals = distance < 10.0 ? 1 : 0;
   return QStringLiteral("%1 %2").arg(distance, 0, 'f', decimals).arg(
      metric ? QStringLiteral("km") : QStringLiteral("mi"));
}

} // namespace scwx::qt::grui
