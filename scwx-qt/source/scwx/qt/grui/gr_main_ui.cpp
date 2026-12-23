#include <scwx/qt/grui/gr_main_ui.hpp>
#include <scwx/qt/config/radar_site.hpp>
#include <scwx/qt/grui/gr_chaser_manager.hpp>
#include <scwx/qt/grui/gr_chasers_panel.hpp>
#include <scwx/qt/grui/gr_custom_products.hpp>
#include <scwx/qt/grui/gr_intercept_panel.hpp>
#include <scwx/qt/grui/gr_outlook_manager.hpp>
#include <scwx/qt/grui/gr_outlook_page.hpp>
#include <scwx/qt/grui/gr_panel_link.hpp>
#include <scwx/qt/grui/gr_product_panel.hpp>
#include <scwx/qt/grui/gr_products.hpp>
#include <scwx/qt/grui/gr_readout.hpp>
#include <scwx/qt/grui/gr_report_manager.hpp>
#include <scwx/qt/grui/gr_precip_types.hpp>
#include <scwx/qt/grui/gr_settings.hpp>
#include <scwx/qt/grui/gr_storm_manager.hpp>
#include <scwx/qt/grui/gr_distance_tool.hpp>
#include <scwx/qt/grui/gr_freezing_level.hpp>
#include <scwx/qt/grui/gr_storm_motion.hpp>
#include <scwx/qt/grui/gr_theme.hpp>
#include <scwx/qt/grui/gr_warnings_window.hpp>
#include <scwx/qt/main/theme.hpp>
#include <scwx/qt/manager/timeline_manager.hpp>
#include <scwx/qt/map/map_widget.hpp>
#include <scwx/qt/model/alert_model.hpp>
#include <scwx/qt/model/layer_model.hpp>
#include <scwx/qt/model/radar_site_model.hpp>
#include <scwx/qt/settings/general_settings.hpp>
#include <scwx/qt/settings/map_settings.hpp>
#include <scwx/qt/settings/product_settings.hpp>
#include <scwx/qt/settings/unit_settings.hpp>
#include <scwx/qt/types/layer_types.hpp>
#include <scwx/qt/types/map_types.hpp>
#include <scwx/qt/types/radar_site_types.hpp>
#include <scwx/qt/types/unit_types.hpp>
#include <scwx/qt/ui/alert_dock_widget.hpp>
#include <scwx/util/logger.hpp>
#include <scwx/util/time.hpp>

#include <algorithm>
#include <array>
#include <map>
#include <tuple>
#include <utility>

#include <boost/algorithm/string/case_conv.hpp>
#include <QAbstractButton>
#include <QAction>
#include <QActionGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QEvent>
#include <QDoubleSpinBox>
#include <QDoubleSpinBox>
#include <QFontDatabase>
#include <QGridLayout>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPointer>
#include <QRadioButton>
#include <QSizeGrip>
#include <QSortFilterProxyModel>
#include <QSpinBox>
#include <QStatusBar>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTreeView>

// Qt parents own the widgets and actions created here
// NOLINTBEGIN(cppcoreguidelines-owning-memory)

namespace scwx::qt::grui
{

static const std::string logPrefix_ = "scwx::qt::grui::gr_main_ui";
static const auto        logger_    = scwx::util::Logger::Create(logPrefix_);

static constexpr double kDefaultZoom_ = 7.0;
static constexpr double kMinimumZoom_ = 1.0;
static constexpr double kMaximumZoom_ = 20.0;
static constexpr double kZoomStep_    = 1.0;

static constexpr int kGrWindowState_ = 1;

namespace icon
{
// Shapes from the approved mockup, drawn in a 16x16 box
static const QString kStartPolling {
   "<path d='M8 2v7M5 6.5 8 9.5l3-3'/><path d='M3 11v2.5h10V11'/>"};
static const QString kRefresh {
   "<path d='M13 8a5 5 0 1 1-1.5-3.6'/><path d='M13 2.5V5h-2.5'/>"};
static const QString kStopPolling {
   "<rect x='4' y='4' width='8' height='8' rx='1' fill='currentColor'/>"};
static const QString kFirst {
   "<path d='M3 3v10M13 3 6 8l7 5z' fill='currentColor'/>"};
static const QString kBack {
   "<path d='M12 3 5 8l7 5z' fill='currentColor'/><path d='M4 3v10'/>"};
static const QString kPlay {"<path d='M5 3v10l8-5z' fill='currentColor'/>"};
static const QString kPause {"<path d='M5.5 3v10M10.5 3v10' "
                             "stroke-width='2.5'/>"};
static const QString kForward {
   "<path d='M4 3l7 5-7 5z' fill='currentColor'/><path d='M12 3v10'/>"};
static const QString kLast {
   "<path d='M3 3l7 5-7 5z' fill='currentColor'/><path d='M13 3v10'/>"};
static const QString kPan {
   "<path d='M8 2v12M2 8h12M8 2 6.5 3.5M8 2l1.5 1.5M8 14l-1.5-1.5M8 14l1.5-1.5"
   "M2 8l1.5-1.5M2 8l1.5 1.5M14 8l-1.5-1.5M14 8l-1.5 1.5'/>"};
static const QString kDistance {
   "<path d='M1.8 10.8 10.8 1.8l3.4 3.4-9 9z'/>"
   "<path d='M4.4 8.2l1.5 1.5M6.6 6l2 2M8.8 3.8l1.5 1.5'/>"};
static const QString kCrossSection {
   "<path d='M2.5 13.5 13.5 2.5'/>"
   "<circle cx='2.5' cy='13.5' r='1.4' fill='currentColor'/>"
   "<circle cx='13.5' cy='2.5' r='1.4' fill='currentColor'/>"};
static const QString kVolume {
   "<path d='M8 1.8 13.5 5v6L8 14.2 2.5 11V5z'/>"
   "<path d='M2.5 5 8 8.2 13.5 5M8 8.2v6'/>"};
static const QString kZoomIn {
   "<circle cx='7' cy='7' r='4.5'/>"
   "<path d='m10.5 10.5 3.5 3.5M7 5v4M5 7h4'/>"};
static const QString kZoomOut {"<circle cx='7' cy='7' r='4.5'/>"
                               "<path d='m10.5 10.5 3.5 3.5M5 7h4'/>"};
static const QString kZoomReset {
   "<circle cx='7' cy='7' r='4.5'/><path d='m10.5 10.5 3.5 3.5'/>"
   "<circle cx='7' cy='7' r='1' fill='currentColor'/>"};
static const QString kStormMotion {
   "<path d='M2.5 13.5 12 4'/><path d='M7.5 3.5H12.5V8.5'/>"
   "<path d='M4.5 9.5l2 2M7 7l2 2'/>"};
static const QString kSmoothing {"<path d='M2 11c2-5 4 1 6-3s4-3 6-3'/>"};
static const QString kDealias {
   "<path d='M2 4l3 8 3-8'/><path d='M10 9h4M12 7v4'/>"};
static const QString kRadar {
   "<circle cx='8' cy='8' r='5.8'/><path d='M8 8 12 4'/>"
   "<circle cx='8' cy='8' r='1.2' fill='currentColor'/>"};
static const QString kHail {
   "<circle cx='5' cy='6' r='2.3'/><circle cx='11' cy='5' r='1.7'/>"
   "<circle cx='9' cy='11' r='2.3'/>"};
static const QString kRotation {"<path d='M8 2.5 14 13H2z'/>"};
static const QString kReports {
   "<path d='M3.5 14V2.5'/><path d='M3.5 3h9l-2 3 2 3h-9'/>"};
static const QString kPrecipType {"<path d='M3 3.5h10M8 3.5V13'/>"};
static const QString kOutline {
   "<rect x='2.5' y='2.5' width='11' height='11' rx='1'/>"};
static const QString kLinkPanels {
   "<path d='M7 9.2a2.6 2.6 0 0 0 3.8.2l2-2a2.6 2.6 0 0 0-3.7-3.7L8 4.8'/>"
   "<path d='M9 6.8a2.6 2.6 0 0 0-3.8-.2l-2 2a2.6 2.6 0 0 0 3.7 3.7L8 11.2'/>"};
static const QString kCopy {
   "<rect x='5' y='5' width='9' height='9' rx='1.5'/>"
   "<path d='M11 5V3.5A1.5 1.5 0 0 0 9.5 2h-6A1.5 1.5 0 0 0 2 3.5v6A1.5 1.5 0 "
   "0 0 3.5 11H5'/>"};
static const QString kSave {
   "<path d='M3 2h8l3 3v9H3z'/><path d='M5 2v4h5V2M5 14v-4h6v4'/>"};
static const QString kStormTracks {
   "<circle cx='3.5' cy='12' r='1.3'/><circle cx='6.5' cy='9' r='1.3'/>"
   "<path d='M8 7.5 13 3M10.5 3H13v2.5'/>"};
static const QString kChasers {
   "<circle cx='8' cy='6.2' r='2'/>"
   "<path d='M8 14.2C5 10.8 3.5 8.5 3.5 6.3a4.5 4.5 0 0 1 9 0c0 2.2-1.5 4.5-4.5 "
   "7.9z'/>"};
static const QString kIntercept {
   "<circle cx='8' cy='8' r='4.2'/><path d='M8 1.5v4M8 10.5v4M1.5 8h4M10.5 "
   "8h4'/>"};
static const QString kPlacefile {
   "<path d='M3 2h7l3 3v9H3z'/><path d='M6 8h4M6 11h4'/>"};
} // namespace icon

struct WarningToggle
{
   const char*                      label_;
   const char*                      name_;
   const char*                      color_;
   WarningType                      type_;
   std::optional<awips::Phenomenon> phenomenon_;
};

static const std::vector<WarningToggle> kWarningToggles_ {
   {"SQW",
    "Snow Squall Warnings",
    "#38bdf8",
    WarningType::SnowSquall,
    awips::Phenomenon::SnowSquall},
   {"SMW",
    "Special Marine Warnings",
    "#ffa94d",
    WarningType::Marine,
    awips::Phenomenon::Marine},
   {"FFW",
    "Flash Flood Warnings",
    "#4ade80",
    WarningType::FlashFlood,
    awips::Phenomenon::FlashFlood},
   {"SVR",
    "Severe Thunderstorm Warnings",
    "#ffe14d",
    WarningType::SevereThunderstorm,
    awips::Phenomenon::SevereThunderstorm},
   {"TOR",
    "Tornado Warnings (turns all tornado warnings on or off)",
    "#ff5c5c",
    WarningType::Tornado,
    awips::Phenomenon::Tornado},
   // Upstream draws these in the same layer as TOR
   {"TORR",
    "Confirmed Tornado Warnings",
    "#ff7ad9",
    WarningType::TornadoReported,
    std::nullopt},
   {"TORE",
    "Tornado Emergencies",
    "#e879ff",
    WarningType::TornadoEmergency,
    std::nullopt}};

struct PanelPreset
{
   const char*              name_;
   std::int64_t             width_;
   std::int64_t             height_;
   std::vector<const char*> products_;
};

static const std::vector<PanelPreset> kPanelPresets_ {
   {"BR", 1, 1, {"BR"}},
   {"SRV", 1, 1, {"SRV"}},
   {"BR / SRV", 2, 1, {"BR", "SRV"}},
   {"BR / BV", 2, 1, {"BR", "BV"}},
   {"BR / CC", 2, 1, {"BR", "CC"}},
   {"SRV / CC", 2, 1, {"SRV", "CC"}},
   {"BR / BV / CC / SRV", 2, 2, {"BR", "BV", "CC", "SRV"}},
   {"BR / SRV / CC / NROT", 2, 2, {"BR", "SRV", "CC", "NROT"}},
   {"BR / SRV / ET / MEHS", 2, 2, {"BR", "SRV", "ET", "MEHS"}}};

enum class Tab
{
   Radar,
   Composites,
   Satellite,
   Outlooks,
   Models
};

struct TabInfo
{
   Tab         tab_;
   const char* name_;
   const char* description_;
   bool        built_;
};

static const std::vector<TabInfo> kTabs_ {
   {Tab::Radar, "Radar", "The radar maps.", true},
   {Tab::Composites,
    "Composites",
    "Many radars together on one map.",
    false},
   {Tab::Satellite, "Satellite", "Pictures from the GOES satellites.", false},
   {Tab::Outlooks,
    "Outlooks",
    "Outlooks, watches and mesoscale discussions of the Storm Prediction "
    "Center.",
    true},
   {Tab::Models, "Models", "Forecasts of weather models.", false}};

/** Calls the handler right before the window closes. */
class CloseFilter : public QObject
{
public:
   explicit CloseFilter(QObject* parent, std::function<void()> handler) :
       QObject(parent), handler_ {std::move(handler)}
   {
   }

   bool eventFilter(QObject* object, QEvent* event) override
   {
      if (event->type() == QEvent::Close)
      {
         handler_();
      }
      return QObject::eventFilter(object, event);
   }

private:
   std::function<void()> handler_;
};

class MainUi::Impl
{
public:
   explicit Impl(MainUi* self, MainUiHost host) :
       self_ {self}, host_ {std::move(host)}, panelLink_ {host_}
   {
   }
   ~Impl() = default;

   Impl(const Impl&)            = delete;
   Impl& operator=(const Impl&) = delete;
   Impl(Impl&&)                 = delete;
   Impl& operator=(Impl&&)      = delete;

   void BuildPanels();
   void BuildMenus();
   void BuildTabBar();
   void BuildToolBar();
   void BuildStatusBar();

   void BuildFileMenu(QMenu* menu);
   void BuildViewMenu(QMenu* menu);
   void BuildSiteMenu(QMenu* menu);
   void BuildDerivedMenu(QMenu* menu);
   void BuildCustomProductsMenu(QMenu* menu);
   void OpenCustomProductsFolder();
   void BuildAlgorithmsMenu(QMenu* menu);
   void BuildGisMenu(QMenu* menu);
   void BuildPanelsMenu(QMenu* menu);
   void BuildChasersMenu(QMenu* menu);
   void BuildWindowsMenu(QMenu* menu);
   void PopulateProductMenu(QMenu* menu, const Product& product);
   void AddLevel3Products(QMenu* menu, common::Level3ProductCategory category);

   void RefreshNow();
   void UpdateReadoutNow();

   void ApplyPanelPreset(const PanelPreset& preset);
   void EditThreshold();
   void EditStormMotion();
   void EditEnvironment();
   void FollowChaser();
   void ResetZoom();
   void SelectTab(Tab tab);
   void HideRadarWidgets();
   void SaveAsPanelDefault();
   void SelectProduct(const Product& product);
   void SelectCustomProduct(common::Level2Product product);
   void SetPrecipTypes(bool enabled);
   void SelectTilt(const Tilt& tilt);
   void SetMetricUnits(bool metric);
   void SetPolling(bool enabled);
   void SetStormTracks(bool enabled);
   void SetWarningsVisible(bool visible);
   void Zoom(double delta);

   /** An action or widget made by main_window.ui. */
   template<typename T>
   T* Find(const char* name) const
   {
      T* object = host_.window_->findChild<T*>(QLatin1String {name});
      if (object == nullptr)
      {
         // An upstream rename. Leave the control out rather than crash.
         logger_->error("Not found in the main window: {}", name);
      }
      return object;
   }

   void AddExisting(QMenu* menu, const char* name, const QString& text = {})
   {
      if (auto* action = Find<QAction>(name); action != nullptr)
      {
         if (!text.isEmpty())
         {
            action->setText(text);
         }
         menu->addAction(action);
      }
   }

   QAction* Add(QMenu* menu, const QString& text, std::function<void()> handler)
   {
      QAction* action = menu->addAction(text);
      connect(action, &QAction::triggered, self_, std::move(handler));
      return action;
   }

   QAction*
   AddToggle(QMenu* menu, const QString& text, std::function<void(bool)> handler)
   {
      QAction* action = menu->addAction(text);
      action->setCheckable(true);
      connect(action, &QAction::triggered, self_, std::move(handler));
      return action;
   }

   static QAction* AddNotBuilt(QMenu* menu, const QString& text)
   {
      QAction* action = menu->addAction(text);
      action->setEnabled(false);
      action->setToolTip(QObject::tr("Not built yet"));
      return action;
   }

   QAction* AddTool(const QString&            shapes,
                    const QString&            text,
                    const QString&            description,
                    std::function<void(bool)> handler,
                    bool                      checkable = false)
   {
      QAction* action = AddTool(shapes, text, std::move(handler), checkable);
      action->setToolTip(MakeToolTip(text, description));
      return action;
   }

   QAction* AddTool(const QString&            shapes,
                    const QString&            text,
                    std::function<void(bool)> handler,
                    bool                      checkable = false)
   {
      QAction* action = toolBar_->addAction(MakeIcon(shapes), text);
      action->setToolTip(text);
      action->setCheckable(checkable);
      connect(action, &QAction::triggered, self_, std::move(handler));
      return action;
   }

   QAction* AddToolNotBuilt(const QString& shapes,
                            const QString& text,
                            const QString& description)
   {
      QAction* action = toolBar_->addAction(MakeIcon(shapes), text);
      action->setToolTip(MakeToolTip(
         QObject::tr("%1 (not built yet)").arg(text), description));
      action->setEnabled(false);
      return action;
   }

   static QMenu* MakeMenu(QMenu* parent, const QString& title)
   {
      QMenu* menu = parent->addMenu(title);
      menu->setToolTipsVisible(true);
      return menu;
   }

   [[nodiscard]] bool IsLayerDisplayed(types::LayerType        type,
                                       types::LayerDescription description) const
   {
      const types::LayerInfo layer =
         layerModel_->GetLayerInfo(type, std::move(description));
      return std::ranges::find(layer.displayed_, true) !=
             layer.displayed_.cend();
   }

   MainUi*    self_;
   MainUiHost host_;
   PanelLink  panelLink_;

   std::shared_ptr<model::LayerModel> layerModel_ {
      model::LayerModel::Instance()};
   std::shared_ptr<model::RadarSiteModel> radarSiteModel_ {
      model::RadarSiteModel::Instance()};
   std::shared_ptr<manager::TimelineManager> timelineManager_ {
      manager::TimelineManager::Instance()};

   std::shared_ptr<ChaserManager> chaserManager_ {ChaserManager::Instance()};
   std::shared_ptr<StormManager>  stormManager_ {StormManager::Instance()};
   std::shared_ptr<StormMotion>   stormMotion_ {StormMotion::Instance()};
   std::shared_ptr<FreezingLevels> freezingLevels_ {FreezingLevels::Instance()};
   std::shared_ptr<ReportManager> reportManager_ {ReportManager::Instance()};
   std::shared_ptr<OutlookManager> outlookManager_ {OutlookManager::Instance()};
   std::shared_ptr<DistanceTool>  distanceTool_ {DistanceTool::Instance()};
   std::shared_ptr<PrecipTypes>   precipTypes_ {PrecipTypes::Instance()};
   std::shared_ptr<CustomProducts> customProducts_ {CustomProducts::Instance()};

   ProductPanel*      productPanel_ {nullptr};
   ChasersPanel*      chasersPanel_ {nullptr};
   InterceptPanel*    interceptPanel_ {nullptr};
   WarningsWindow*    warningsWindow_ {nullptr};
   model::AlertModel* alertModel_ {nullptr};
   QToolBar*          toolBar_ {nullptr};
   QToolBar*          tabBar_ {nullptr};
   OutlookPage*       outlookPage_ {nullptr}; // Made when first opened

   Tab                            tab_ {Tab::Radar};
   std::map<Tab, QAction*>        tabActions_ {};
   std::vector<QPointer<QWidget>> hiddenWidgets_ {}; // To show again

   QAction* startPollingAction_ {nullptr};
   QAction* stopPollingAction_ {nullptr};
   QAction* refreshAction_ {nullptr};
   QAction* playAction_ {nullptr};
   QAction* smoothingAction_ {nullptr};
   QAction* dealiasAction_ {nullptr};
   QAction* linkPanelsAction_ {nullptr};
   QAction* smoothingMenuAction_ {nullptr};
   QAction* showRadarAction_ {nullptr};
   QAction* chasersAction_ {nullptr};
   QAction* interceptAction_ {nullptr};
   QAction* hailMarkersAction_ {nullptr};
   QAction* rotationMarkersAction_ {nullptr};
   QAction* reportsAction_ {nullptr};
   QAction* stormTracksAction_ {nullptr};
   QAction* stormTracksPastAction_ {nullptr};
   QAction* stormTracksForecastAction_ {nullptr};
   QAction* warningsWindowAction_ {nullptr};

   std::map<WarningType, QCheckBox*> warningCheckBoxes_ {};

   QLabel* azimuthLabel_ {nullptr};
   QLabel* valueLabel_ {nullptr};
   QLabel* heightLabel_ {nullptr};
   QLabel* coordinateLabel_ {nullptr};
   QLabel* scaleLabel_ {nullptr};
   QLabel* pollingLabel_ {nullptr};
   QLabel* timeLabel_ {nullptr};

   QIcon playIcon_ {MakeIcon(icon::kPlay)};
   QIcon pauseIcon_ {MakeIcon(icon::kPause)};

   QTimer refreshTimer_ {};
   QTimer cursorTimer_ {};
   QTimer clockTimer_ {};
   QTimer alertDistanceTimer_ {};

   common::Coordinate cursor_ {};
   bool               polling_ {true};
   bool               live_ {true};
};

bool IsLayoutEnabled()
{
   // Read once. Switching layouts takes effect at the next start.
   static const bool enabled =
      GrSettings::Instance().layout_enabled().GetValue();
   return enabled;
}

int WindowStateVersion()
{
   return IsLayoutEnabled() ? kGrWindowState_ : 0;
}

static void StageLayout(bool enabled, QWidget* parent)
{
   GrSettings::Instance().layout_enabled().StageValue(enabled);
   QMessageBox::information(
      parent,
      QObject::tr("Layout"),
      QObject::tr("The layout changes the next time the app starts."));
}

void AddLayoutSwitch(QMenu* menu)
{
   menu->addSeparator();
   QAction* action = menu->addAction(QObject::tr("Use the GR-style layout"));
   QObject::connect(action,
                    &QAction::triggered,
                    menu,
                    [menu]() { StageLayout(true, menu->window()); });
}

MainUi::MainUi(MainUiHost host) :
    p(std::make_unique<Impl>(this, std::move(host)))
{
   // Several parts of the main window update at once. Do the work one time.
   p->refreshTimer_.setSingleShot(true);
   p->refreshTimer_.setInterval(0);
   connect(
      &p->refreshTimer_, &QTimer::timeout, this, [this]() { p->RefreshNow(); });

   static constexpr int kCursorIntervalMs_ = 50;
   p->cursorTimer_.setSingleShot(true);
   p->cursorTimer_.setInterval(kCursorIntervalMs_);
   connect(&p->cursorTimer_,
           &QTimer::timeout,
           this,
           [this]() { p->UpdateReadoutNow(); });

   p->BuildPanels();
   p->BuildTabBar();
   p->BuildToolBar();
   p->BuildMenus();
   p->BuildStatusBar();

   connect(p->layerModel_.get(),
           &QAbstractItemModel::dataChanged,
           this,
           [this]() { Refresh(); });
   connect(p->layerModel_.get(),
           &QAbstractItemModel::modelReset,
           this,
           [this]() { Refresh(); });
   connect(p->timelineManager_.get(),
           &manager::TimelineManager::AnimationStateUpdated,
           this,
           [this](types::AnimationState state)
           {
              const bool playing = (state == types::AnimationState::Play);
              p->playAction_->setIcon(playing ? p->pauseIcon_ : p->playIcon_);
              p->playAction_->setToolTip(playing ? tr("Pause loop") :
                                                   tr("Play loop"));
           });
   connect(p->timelineManager_.get(),
           &manager::TimelineManager::LiveStateUpdated,
           this,
           [this](bool isLive)
           {
              p->live_ = isLive;
              Refresh();
           });

   connect(p->chaserManager_.get(),
           &ChaserManager::Updated,
           this,
           [this]() { Refresh(); });
   p->chaserManager_->Start();
   p->reportManager_->Start();
   p->outlookManager_->Refresh();
   p->stormManager_->RefreshMarkers();

   connect(p->stormMotion_.get(),
           &StormMotion::Changed,
           this,
           [this]() { Refresh(); });
   connect(p->freezingLevels_.get(),
           &FreezingLevels::Changed,
           this,
           [this]() { Refresh(); });
   connect(p->customProducts_.get(),
           &CustomProducts::Changed,
           this,
           [this]() { Refresh(); });
   connect(p->precipTypes_.get(),
           &PrecipTypes::Changed,
           this,
           [this]() { Refresh(); });

   if (p->precipTypes_->enabled())
   {
      // Once the panels have their products from last time
      QTimer::singleShot(0, this, [this]() { p->SetPrecipTypes(true); });
   }

   Refresh();
}

MainUi::~MainUi()
{
   p->precipTypes_->Shutdown();
   p->freezingLevels_->Shutdown();
   p->stormMotion_->Shutdown();
   p->outlookManager_->Shutdown();
   p->reportManager_->Shutdown();
   p->stormManager_->Shutdown();
   p->chaserManager_->Shutdown();
}

void MainUi::Refresh()
{
   p->refreshTimer_.start();
}

void MainUi::UpdateCursor(const common::Coordinate& coordinate)
{
   p->cursor_ = coordinate;
   if (!p->cursorTimer_.isActive())
   {
      p->cursorTimer_.start();
   }
}

const PanelLink& MainUi::panel_link() const
{
   return p->panelLink_;
}

void MainUi::Impl::BuildPanels()
{
   QMainWindow* window = host_.window_;

   // Hover labels also while another window is in use
   window->setAttribute(Qt::WA_AlwaysShowToolTips);
   window->setCorner(Qt::BottomRightCorner, Qt::RightDockWidgetArea);

   productPanel_ = new ProductPanel(window);
   window->addDockWidget(Qt::RightDockWidgetArea, productPanel_);
   productPanel_->SetProductHandler([this](const Product& product)
                                    { SelectProduct(product); });
   productPanel_->SetCustomProductHandler(
      [this](common::Level2Product product) { SelectCustomProduct(product); });
   productPanel_->SetTiltHandler([this](const Tilt& tilt)
                                 { SelectTilt(tilt); });

   chasersPanel_ = new ChasersPanel(window);
   window->addDockWidget(Qt::LeftDockWidgetArea, chasersPanel_);
   chasersPanel_->hide();
   chasersPanel_->SetMoveHandler(
      [this](double latitude, double longitude)
      { Q_EMIT host_.alertDock_->MoveMap(latitude, longitude); });
   connect(chaserManager_.get(),
           &ChaserManager::ChaserSelected,
           self_,
           [this]() { chasersPanel_->show(); });
   connect(chaserManager_.get(),
           &ChaserManager::FollowedMoved,
           self_,
           [this]() { FollowChaser(); });

   interceptPanel_ = new InterceptPanel(window);
   window->addDockWidget(Qt::LeftDockWidgetArea, interceptPanel_);
   window->tabifyDockWidget(chasersPanel_, interceptPanel_);
   interceptPanel_->hide();
   // They share a place, so bring the opened one to the front
   for (QDockWidget* panel :
        {static_cast<QDockWidget*>(chasersPanel_),
         static_cast<QDockWidget*>(interceptPanel_)})
   {
      connect(panel->toggleViewAction(),
              &QAction::triggered,
              panel,
              [panel](bool open)
              {
                 if (open)
                 {
                    panel->raise();
                 }
              });
   }
   stormManager_->SetWarningKeys(
      [this]()
      {
         std::vector<types::TextEventKey> keys {};
         for (int row = 0;
              alertModel_ != nullptr && row < alertModel_->rowCount();
              ++row)
         {
            keys.push_back(alertModel_->key(alertModel_->index(row, 0)));
         }
         return keys;
      });

   // The original panels stay available from the Windows menu
   host_.radarToolbox_->hide();
   host_.alertDock_->hide();

   // Share the alert list that the original Alerts panel already keeps
   if (auto* alertView = host_.alertDock_->findChild<QTreeView*>("alertView");
       alertView != nullptr)
   {
      if (auto* proxy =
             qobject_cast<QSortFilterProxyModel*>(alertView->model());
          proxy != nullptr)
      {
         alertModel_ = dynamic_cast<model::AlertModel*>(proxy->sourceModel());
      }
   }

   if (alertModel_ == nullptr)
   {
      logger_->error("The alert list was not found");
      return;
   }

   warningsWindow_ = new WarningsWindow(alertModel_, window->centralWidget());
   warningsWindow_->hide();
   warningsWindow_->SetCountsHandler(
      [this](const std::map<WarningType, int>& counts)
      {
         for (const WarningToggle& toggle : kWarningToggles_)
         {
            const auto it = counts.find(toggle.type_);
            warningCheckBoxes_.at(toggle.type_)
               ->setText(
                  QStringLiteral("%1 %2").arg(toggle.label_).arg(
                     it != counts.cend() ? it->second : 0));
         }
      });
   warningsWindow_->SetReadHandler([this](const types::TextEventKey& key)
                                   { host_.alertDock_->SelectAlert(key); });
   warningsWindow_->SetMoveHandler(
      [this](double latitude, double longitude)
      { Q_EMIT host_.alertDock_->MoveMap(latitude, longitude); });
   warningsWindow_->SetCloseHandler([this]() { SetWarningsVisible(false); });

   // The Alerts panel only works out distances while it is open
   static constexpr int kDistanceIntervalMs_ = 5000;
   alertDistanceTimer_.setInterval(kDistanceIntervalMs_);
   connect(&alertDistanceTimer_,
           &QTimer::timeout,
           self_,
           [this]()
           {
              const map::MapWidget* map = host_.activeMap_();
              if (map == nullptr || host_.alertDock_->isVisible() ||
                  !warningsWindow_->isVisible())
              {
                 return;
              }

              double latitude  = 0.0;
              double longitude = 0.0;
              double zoom      = 0.0;
              double bearing   = 0.0;
              double pitch     = 0.0;
              map->GetMapViewParameters(
                 latitude, longitude, zoom, bearing, pitch);
              alertModel_->HandleMapUpdate(latitude, longitude);
           });
   alertDistanceTimer_.start();
}

void MainUi::Impl::BuildTabBar()
{
   QMainWindow* window = host_.window_;

   tabBar_ = new QToolBar(tr("Data Tabs"), window);
   tabBar_->setObjectName("grTabBar");
   tabBar_->setMovable(false);
   // There would be no way back from another tab
   tabBar_->toggleViewAction()->setVisible(false);
   tabBar_->setToolButtonStyle(Qt::ToolButtonTextOnly);
   window->addToolBar(Qt::TopToolBarArea, tabBar_);
   window->addToolBarBreak(Qt::TopToolBarArea);

   auto* group = new QActionGroup(tabBar_);
   for (const TabInfo& info : kTabs_)
   {
      QAction* action = tabBar_->addAction(tr(info.name_));
      action->setCheckable(true);
      action->setChecked(info.tab_ == tab_);
      action->setEnabled(info.built_);
      action->setToolTip(MakeToolTip(
         info.built_ ? tr(info.name_) :
                       tr("%1 (not built yet)").arg(tr(info.name_)),
         tr(info.description_)));
      group->addAction(action);
      tabActions_.emplace(info.tab_, action);
      connect(action,
              &QAction::triggered,
              self_,
              [this, tab = info.tab_]() { SelectTab(tab); });
   }

   // The window saves which panels are open when it closes
   window->installEventFilter(
      new CloseFilter(self_, [this]() { SelectTab(Tab::Radar); }));
}

void MainUi::Impl::SelectTab(Tab tab)
{
   tabActions_.at(tab)->setChecked(true);
   if (tab == tab_)
   {
      return;
   }
   tab_ = tab;

   if (tab == Tab::Outlooks)
   {
      if (outlookPage_ == nullptr)
      {
         QWidget* parent = host_.window_->centralWidget();
         outlookPage_    = new OutlookPage(parent);
         outlookPage_->hide();
         parent->layout()->addWidget(outlookPage_);
      }
      HideRadarWidgets();
      outlookPage_->show();
   }
   else
   {
      outlookPage_->hide();
      for (const auto& widget : std::exchange(hiddenWidgets_, {}))
      {
         if (widget != nullptr)
         {
            widget->show();
         }
      }
   }
   self_->Refresh();
}

/**
 * The maps, the windows on top of them and the panels at the sides. Also takes
 * what was opened or made since the last time, such as a new panel layout.
 */
void MainUi::Impl::HideRadarWidgets()
{
   const auto hide = [this](QWidget* widget)
   {
      if (widget != outlookPage_ && !widget->isWindow() && !widget->isHidden())
      {
         widget->hide();
         hiddenWidgets_.emplace_back(widget);
      }
   };
   for (auto* widget : host_.window_->centralWidget()->findChildren<QWidget*>(
           QString {}, Qt::FindDirectChildrenOnly))
   {
      hide(widget);
   }
   for (auto* dock : host_.window_->findChildren<QDockWidget*>(
           QString {}, Qt::FindDirectChildrenOnly))
   {
      hide(dock);
   }
}

void MainUi::Impl::BuildToolBar()
{
   QMainWindow* window = host_.window_;

   toolBar_ = new QToolBar(tr("Main Toolbar"), window);
   toolBar_->setObjectName("grToolBar");
   toolBar_->setIconSize({color::kIconSize, color::kIconSize});
   toolBar_->setMovable(false);
   window->addToolBar(Qt::TopToolBarArea, toolBar_);

   // Polling
   startPollingAction_ = AddTool(icon::kStartPolling,
                                 tr("Start polling for new data"),
      tr("Checks for new scans on its own."),
                                 [this](bool) { SetPolling(true); });
   refreshAction_      = AddTool(icon::kRefresh,
                            tr("Check for new data now"),
      tr("Asks for the latest scan right away."),
                            [this](bool)
                            {
                               SetPolling(false);
                               SetPolling(true);
                            });
   stopPollingAction_  = AddTool(icon::kStopPolling,
                                tr("Stop polling for new data"),
      tr("The picture stays as it is until you start again."),
                                [this](bool) { SetPolling(false); });
   toolBar_->addSeparator();

   // Loop
   auto* timeline = timelineManager_.get();
   AddTool(icon::kFirst,
           tr("First frame"),
           [timeline](bool) { timeline->AnimationStepBegin(); });
   AddTool(icon::kBack,
           tr("Step back"),
           [timeline](bool) { timeline->AnimationStepBack(); });
   playAction_ =
      AddTool(icon::kPlay,
              tr("Play loop"),
              [timeline](bool) { timeline->AnimationPlayPause(); });
   AddTool(icon::kForward,
           tr("Step forward"),
           [timeline](bool) { timeline->AnimationStepNext(); });
   AddTool(icon::kLast,
           tr("Last frame"),
           [timeline](bool) { timeline->AnimationStepEnd(); });
   toolBar_->addSeparator();

   // What dragging with the left mouse button does
   auto*    mouseModes = new QActionGroup(self_);
   QAction* panAction =
      AddTool(icon::kPan, tr("Pan the map"), [](bool) {}, true);
   mouseModes->addAction(panAction);
   panAction->setChecked(true);

   const QKeySequence distanceKey = QKeySequence::fromString(
      QString::fromStdString(
         GrSettings::Instance().distance_key().GetStagedOrValue()));
   QAction* distanceAction = AddTool(
      icon::kDistance,
      distanceKey.isEmpty() ?
         tr("Measure distance") :
         tr("Measure distance (%1)").arg(distanceKey.toString()),
      tr("Drag on the map to see how far it is and in which direction. Click "
         "to remove the line, or hold Ctrl to move the map."),
      [this, panAction](bool)
      {
         // The second time turns it off
         if (distanceTool_->enabled())
         {
            panAction->setChecked(true);
         }
         distanceTool_->SetEnabled(!distanceTool_->enabled());
      },
      true);
   distanceAction->setShortcut(distanceKey);
   mouseModes->addAction(distanceAction);
   connect(panAction,
           &QAction::triggered,
           self_,
           [this]() { distanceTool_->SetEnabled(false); });
   connect(distanceTool_.get(),
           &DistanceTool::Changed,
           self_,
           [this, panAction]()
           {
              // Escape on the map
              if (!distanceTool_->enabled())
              {
                 panAction->setChecked(true);
              }
           });

   AddToolNotBuilt(icon::kCrossSection, tr("Cross section"),
      tr("A side view of a storm along a line you draw."));
   AddToolNotBuilt(icon::kVolume, tr("3D volume"),
      tr("The storm in three dimensions."));
   toolBar_->addSeparator();

   AddTool(
      icon::kZoomIn, tr("Zoom in"), [this](bool) { Zoom(kZoomStep_); });
   AddTool(
      icon::kZoomOut, tr("Zoom out"), [this](bool) { Zoom(-kZoomStep_); });
   AddTool(icon::kZoomReset,
           tr("Center on the radar"),
      tr("Goes back to the radar of the active panel at the normal zoom."),
           [this](bool) { ResetZoom(); });
   toolBar_->addSeparator();

   AddTool(icon::kStormMotion,
           tr("Set the storm motion"),
           tr("Direction and speed used for storm relative velocity. The radar "
              "works it out unless you set your own."),
           [this](bool) { EditStormMotion(); });
   smoothingAction_ = AddTool(
      icon::kSmoothing,
      tr("Smoothing"),
      tr("Blends the radar pixels. Off shows the data as it came."),
      [this](bool checked)
      {
         if (auto* box = Find<QCheckBox>("smoothRadarDataCheckBox");
             box != nullptr)
         {
            box->setChecked(checked);
         }
      },
      true);
   dealiasAction_ = AddTool(
      icon::kDealias,
      tr("Dealias velocity"),
      tr("Fixes velocity that wraps around to the wrong color when the wind is "
         "too fast for the radar. Works on BV and SRV."),
      [this](bool checked) { stormMotion_->SetDealias(checked); },
      true);
   dealiasAction_->setChecked(stormMotion_->dealias());
   toolBar_->addSeparator();

   showRadarAction_ = AddTool(
      icon::kRadar,
      tr("Show radar"),
      tr("Hides or shows the radar picture. The map and warnings stay."),
      [this](bool checked)
      {
         layerModel_->SetLayerDisplayed(
            types::LayerType::Radar, std::monostate {}, checked);
      },
      true);
   hailMarkersAction_ = AddTool(
      icon::kHail,
      tr("Hail markers"),
      tr("Marks storms where the radar expects large hail, with the size. Live "
         "only. The smallest size is in the Algorithms menu."),
      [this](bool checked)
      {
         GrSettings::Instance().markers_hail().StageValue(checked);
         stormManager_->RefreshMarkers();
         self_->Refresh();
      },
      true);
   rotationMarkersAction_ = AddTool(
      icon::kRotation,
      tr("Rotation and TVS markers"),
      tr("A yellow circle is rotation, a red triangle a tornado vortex "
         "signature. How strong it has to be is in the Algorithms menu."),
      [this](bool checked)
      {
         GrSettings::Instance().markers_rotation().StageValue(checked);
         stormManager_->RefreshMarkers();
         self_->Refresh();
      },
      true);
   reportsAction_ = AddTool(
      icon::kReports,
      tr("Storm reports"),
      tr("What people reported, such as hail, wind or a tornado. Round ones are "
         "from the Weather Service, square ones from Spotter Network. The "
         "Chasers menu can turn on just one of them."),
      [this](bool checked)
      {
         GrSettings::Instance().chaser_reports().StageValue(checked);
         GrSettings::Instance().reports_enabled().StageValue(checked);
         chaserManager_->Refresh();
         reportManager_->Refresh();
      },
      true);

   const QKeySequence precipKey = QKeySequence::fromString(
      QString::fromStdString(
         GrSettings::Instance().precip_types_key().GetStagedOrValue()));
   QAction* precipAction = AddTool(
      icon::kPrecipType,
      precipKey.isEmpty() ? tr("Color by precipitation type") :
                            tr("Color by precipitation type (%1)")
                               .arg(precipKey.toString()),
      tr("Blue for snow, pink for freezing rain and purple for sleet or a mix. "
         "Rain keeps its colors. For BR, and only in the lower 48 states."),
      [this](bool checked) { SetPrecipTypes(checked); },
      true);
   precipAction->setShortcut(precipKey);
   precipAction->setChecked(precipTypes_->enabled());

   QAction* outlineAction = AddTool(
      icon::kOutline,
      tr("Outline the active panel"),
      tr("A white line around the panel that the buttons work on."),
      [this](bool checked)
      {
         GrSettings::Instance().panel_outline().StageValue(checked);
         for (map::MapWidget* map : host_.maps_())
         {
            map->update();
         }
      },
      true);
   outlineAction->setChecked(
      GrSettings::Instance().panel_outline().GetStagedOrValue());

   linkPanelsAction_ = AddTool(
      icon::kLinkPanels,
      tr("Link panels"),
      tr("Tilt, smoothing, threshold and map style change on all panels "
         "together. Each panel keeps its own product."),
      [](bool) {},
      true);
   linkPanelsAction_->setChecked(PanelLink::enabled());
   linkPanelsAction_->setIconVisibleInMenu(false);
   connect(linkPanelsAction_,
           &QAction::toggled,
           self_,
           [this](bool checked)
           {
              GrSettings::Instance().link_panels().StageValue(checked);
              panelLink_.MirrorAll();
              self_->Refresh();
           });
   toolBar_->addSeparator();

   const auto trigger = [this](const char* name)
   {
      return [this, name](bool)
      {
         if (auto* action = Find<QAction>(name); action != nullptr)
         {
            action->trigger();
         }
      };
   };
   AddTool(icon::kCopy, tr("Copy image"),
      tr("Copies the map, ready to paste."), trigger("actionScreenCaptureCopy"));
   AddTool(
      icon::kSave, tr("Save image"),
      tr("Saves the map as a picture."), trigger("actionScreenCaptureSaveImage"));
   stormTracksAction_ = AddTool(
      icon::kStormTracks,
      tr("Storm tracks"),
      tr("Where the radar's tracked storms came from and where they are going."),
      [this](bool checked) { SetStormTracks(checked); },
      true);
   chasersAction_ = AddTool(
      icon::kChasers,
      tr("Chasers"),
      tr("Spotter Network positions on the map. Click one to select it."),
      [this](bool checked) { chaserManager_->SetEnabled(checked); },
      true);
   interceptAction_ = AddTool(
      icon::kIntercept,
      tr("Intercept"),
      tr("Opens the window that works out where to meet a storm and writes the storm update."),
      [this](bool checked)
      {
         interceptPanel_->setVisible(checked);
         if (checked)
         {
            interceptPanel_->raise();
         }
      },
      true);
   AddTool(icon::kPlacefile,
           tr("Placefile Manager"),
      tr("Adds and removes placefiles, which are extra map layers from the web."),
           trigger("actionPlacefileManager"));

   auto* spacer = new QWidget(toolBar_);
   spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
   toolBar_->addWidget(spacer);

   // Warnings, with how many are active across the country
   for (const WarningToggle& toggle : kWarningToggles_)
   {
      auto* checkBox =
         new QCheckBox(QStringLiteral("%1 0").arg(toggle.label_), toolBar_);

      checkBox->setFocusPolicy(Qt::NoFocus);
      checkBox->setStyleSheet(
         QStringLiteral(
            "QCheckBox { color: %1; font-weight: 600; padding: 0 5px; "
            "background: transparent; }"
            "QCheckBox:disabled { color: %2; }"
            "QCheckBox::indicator { width: 12px; height: 12px; border-radius: "
            "4px; border: 1px solid %3; background: transparent; }"
            "QCheckBox::indicator:checked { background: %3; }"
            "QCheckBox::indicator:disabled { border-color: %4; }"
            "QCheckBox::indicator:checked:disabled { background: %4; }")
            .arg(color::kText, color::kMuted, toggle.color_, color::kDisabled));
      toolBar_->addWidget(checkBox);
      warningCheckBoxes_.emplace(toggle.type_, checkBox);

      if (toggle.phenomenon_.has_value())
      {
         checkBox->setToolTip(MakeToolTip(
            tr(toggle.name_),
            tr("Shows or hides them on the map. The number is how many are in "
               "the Active Warnings list.")));
         connect(checkBox,
                 &QCheckBox::clicked,
                 self_,
                 [this, &toggle](bool checked)
                 {
                    layerModel_->SetLayerDisplayed(
                       types::LayerType::Alert, *toggle.phenomenon_, checked);
                 });
      }
      else
      {
         checkBox->setEnabled(false);
         checkBox->setToolTip(tr("%1. These follow TOR for now. Turning them "
                                 "on and off alone is not built yet.")
                                 .arg(tr(toggle.name_)));
      }
   }
}

void MainUi::Impl::BuildMenus()
{
   QMenuBar* menuBar = host_.window_->menuBar();

   // The original menus keep existing, off the bar. Their actions are reused.
   menuBar->clear();

   const auto add = [menuBar](const QString& title)
   {
      QMenu* menu = menuBar->addMenu(title);
      menu->setToolTipsVisible(true);
      return menu;
   };

   BuildFileMenu(add(tr("&File")));
   BuildViewMenu(add(tr("&View")));
   BuildSiteMenu(add(tr("&Site")));

   for (const char* label : {"BR",
                             "BV",
                             "SRV",
                             "NROT",
                             "SW",
                             "ZDR",
                             "CC",
                             "PHI",
                             "KDP",
                             "HCA"})
   {
      const Product* product = FindProduct(label);
      QMenu*         menu    = add(QString {label});

      menu->setStatusTip(product->name_);
      connect(menu,
              &QMenu::aboutToShow,
              self_,
              [this, menu, product]() { PopulateProductMenu(menu, *product); });
      // A menu that starts out empty may never open
      PopulateProductMenu(menu, *product);
   }

   QMenu* derivedMenu = add(tr("&Derived"));
   connect(derivedMenu,
           &QMenu::aboutToShow,
           self_,
           [this, derivedMenu]() { BuildDerivedMenu(derivedMenu); });
   BuildDerivedMenu(derivedMenu);

   BuildAlgorithmsMenu(add(tr("&Algorithms")));
   BuildGisMenu(add(tr("&GIS")));
   BuildPanelsMenu(add(tr("&Panels")));
   BuildChasersMenu(add(tr("&Chasers")));
   BuildWindowsMenu(add(tr("&Windows")));

   if (auto* helpMenu = Find<QMenu>("menuHelp"); helpMenu != nullptr)
   {
      menuBar->addMenu(helpMenu);
   }
}

void MainUi::Impl::BuildFileMenu(QMenu* menu)
{
   AddExisting(menu, "actionOpenNexrad", tr("&Open..."));
   AddExisting(
      menu, "actionOpenTextEvent", tr("Open &Text Event Product..."));
   menu->addSeparator();
   AddNotBuilt(menu, tr("Configure Polling..."));
   menu->addSeparator();

   QMenu* gpsMenu = MakeMenu(menu, tr("&GPS"));
   AddExisting(gpsMenu, "actionGpsInfo", tr("GPS Info"));

   QMenu* imageMenu = MakeMenu(menu, tr("Save I&mage"));
   AddExisting(imageMenu, "actionScreenCaptureCopy");
   AddExisting(imageMenu, "actionScreenCaptureSaveImage");
   menu->addSeparator();

   AddExisting(menu, "actionImport");
   AddExisting(menu, "actionExport");
   menu->addSeparator();
   AddExisting(menu, "actionSettings", tr("&Settings..."));
   menu->addSeparator();
   AddExisting(menu, "actionExit");
}

void MainUi::Impl::BuildViewMenu(QMenu* menu)
{
   auto& generalSettings = settings::GeneralSettings::Instance();

   Add(menu,
       tr("&Animation..."),
       [this]()
       {
          // Loop length, speed and archive time live in the Radar Toolbox
          host_.radarToolbox_->show();
          host_.radarToolbox_->raise();
       })
      ->setToolTip(tr("Loop length, speed and archive time, in the Radar "
                      "Toolbox"));
   AddExisting(menu, "actionColorTable", tr("&Color Table"));

   QAction* cursorAction = AddToggle(
      menu,
      tr("C&ursor on Every Panel"),
      [&generalSettings](bool checked)
      { generalSettings.cursor_icon_always_on().SetValue(checked); });
   QAction* dealiasMenuAction = menu->addAction(tr("&Dealias Velocity"));
   dealiasMenuAction->setCheckable(true);
   connect(dealiasMenuAction,
           &QAction::triggered,
           dealiasAction_,
           &QAction::trigger);
   AddNotBuilt(menu, tr("Icon..."));
   QAction* logoAction =
      AddToggle(menu,
                tr("Map &Logo"),
                [&generalSettings](bool checked)
                { generalSettings.show_map_logo().SetValue(checked); });
   smoothingMenuAction_ = menu->addAction(tr("&Smoothing"));
   smoothingMenuAction_->setCheckable(true);
   connect(smoothingMenuAction_,
           &QAction::triggered,
           smoothingAction_,
           &QAction::trigger);
   if (auto* settingsAction = Find<QAction>("actionSettings");
       settingsAction != nullptr)
   {
      Add(menu,
          tr("&Warning Settings..."),
          [settingsAction]() { settingsAction->trigger(); })
         ->setToolTip(tr("Opens Settings. Warning colors are under Palettes, "
                         "Alerts."));
   }
   menu->addSeparator();

   QAction* metricAction = AddToggle(menu,
                                     tr("Show &Metric Units"),
                                     [this](bool checked)
                                     { SetMetricUnits(checked); });

   QMenu* styleMenu = MakeMenu(menu, tr("Map St&yle"));
   connect(styleMenu,
           &QMenu::aboutToShow,
           self_,
           [this, styleMenu]()
           {
              styleMenu->clear();
              auto* comboBox = Find<QComboBox>("mapStyleComboBox");
              if (comboBox == nullptr)
              {
                 return;
              }
              for (int i = 0; i < comboBox->count(); ++i)
              {
                 const QString text = comboBox->itemText(i);
                 AddToggle(styleMenu,
                           text,
                           [comboBox, text](bool)
                           { comboBox->setCurrentText(text); })
                    ->setChecked(i == comboBox->currentIndex());
              }
           });

   QMenu* opacityMenu = MakeMenu(menu, tr("Radar &Opacity"));
   for (const int percent : {100, 90, 80, 70, 60, 50, 40, 30})
   {
      Add(opacityMenu,
          QStringLiteral("%1%").arg(percent),
          [this, percent]()
          {
             if (auto* spinBox = Find<QSpinBox>("radarOpacitySpinBox");
                 spinBox != nullptr)
             {
                spinBox->setValue(percent);
             }
          });
   }
   menu->addSeparator();

   QAction* themeAction =
      AddToggle(menu,
                tr("&Dark GR Theme"),
                [](bool checked)
                {
                   GrSettings::Instance().dark_theme().StageValue(checked);
                   main::ApplyTheme();
                });
   themeAction->setToolTip(
      tr("Turn this off to use the theme picked in Settings"));
   AddExisting(menu, "actionFullScreen");

   connect(menu,
           &QMenu::aboutToShow,
           self_,
           [=, this, &generalSettings]()
           {
              cursorAction->setChecked(
                 generalSettings.cursor_icon_always_on().GetValue());
              dealiasMenuAction->setChecked(dealiasAction_->isChecked());
              logoAction->setChecked(
                 generalSettings.show_map_logo().GetValue());
              metricAction->setChecked(
                 types::GetDistanceUnitsFromName(
                    settings::UnitSettings::Instance()
                       .distance_units()
                       .GetValue()) == types::DistanceUnits::Kilometers);
              themeAction->setChecked(
                 GrSettings::Instance().dark_theme().GetStagedOrValue());
           });
}

void MainUi::Impl::BuildSiteMenu(QMenu* menu)
{
   QAction* favoriteAction = Add(
      menu,
      tr("&Add to Favorites"),
      [this]()
      {
         const map::MapWidget* map = host_.activeMap_();
         const auto radarSite = (map != nullptr) ? map->GetRadarSite() : nullptr;
         if (radarSite == nullptr)
         {
            return;
         }

         const QString siteId = QString::fromStdString(radarSite->id());
         const int     column =
            static_cast<int>(model::RadarSiteModel::Column::SiteId);
         for (int row = 0; row < radarSiteModel_->rowCount(); ++row)
         {
            if (radarSiteModel_->data(radarSiteModel_->index(row, column))
                   .toString() == siteId)
            {
               radarSiteModel_->TogglePreset(row);
               break;
            }
         }
      });
   Add(menu,
       tr("&Select Live Radar..."),
       [this]()
       {
          if (auto* button =
                 Find<QAbstractButton>("radarSiteSelectButton");
              button != nullptr)
          {
             button->click();
          }
       });
   if (auto* settingsAction = Find<QAction>("actionSettings");
       settingsAction != nullptr)
   {
      Add(menu,
          tr("S&ite Settings..."),
          [settingsAction]() { settingsAction->trigger(); })
         ->setToolTip(tr("Opens Settings. The startup radar is at the top."));
   }
   menu->addSeparator();

   QAction* trackAction =
      AddToggle(menu,
                tr("&Track Location (GPS)"),
                [this](bool checked)
                {
                   if (auto* box = Find<QCheckBox>("trackLocationCheckBox");
                       box != nullptr)
                   {
                      box->setChecked(checked);
                   }
                });
   QAction* favoritesBreak = menu->addSeparator();

   connect(
      menu,
      &QMenu::aboutToShow,
      self_,
      [=, this]()
      {
         const map::MapWidget* map = host_.activeMap_();
         const auto radarSite = (map != nullptr) ? map->GetRadarSite() : nullptr;

         favoriteAction->setEnabled(radarSite != nullptr);
         if (radarSite != nullptr)
         {
            const QString siteId = QString::fromStdString(radarSite->id());
            favoriteAction->setText(
               radarSiteModel_->presets().contains(radarSite->id()) ?
                  tr("&Remove %1 from Favorites").arg(siteId) :
                  tr("&Add %1 to Favorites").arg(siteId));
         }

         if (const auto* box = Find<QCheckBox>("trackLocationCheckBox");
             box != nullptr)
         {
            trackAction->setChecked(box->isChecked());
         }

         // Show the favorites that the main window keeps up to date
         const QList<QAction*> current = menu->actions();
         for (qsizetype i = current.indexOf(favoritesBreak) + 1;
              i < current.size();
              ++i)
         {
            menu->removeAction(current.at(i));
         }
         menu->addActions(host_.siteFavorites_->actions());
      });
}

void MainUi::Impl::AddLevel3Products(QMenu*                        menu,
                                     common::Level3ProductCategory category)
{
   map::MapWidget* map = host_.activeMap_();

   if (map == nullptr)
   {
      menu->menuAction()->setEnabled(false);
      return;
   }

   const std::string current    = map->GetRadarProductName();
   const auto        categories = map->GetAvailableLevel3Categories();
   const auto        categoryIt = categories.find(category);

   if (categoryIt == categories.cend())
   {
      menu->menuAction()->setEnabled(false);
      return;
   }

   for (const std::string& product :
        common::GetLevel3ProductsByCategory(category))
   {
      const auto productIt = categoryIt->second.find(product);
      if (productIt == categoryIt->second.cend() || productIt->second.empty())
      {
         continue;
      }

      const QString name =
         QString::fromStdString(common::GetLevel3ProductDescription(product));
      QMenu* tiltMenu =
         (productIt->second.size() > 1) ? MakeMenu(menu, name) : menu;

      std::size_t tilt = 1;
      for (const std::string& awipsId : productIt->second)
      {
         AddToggle(tiltMenu,
                   tiltMenu == menu ?
                      name :
                      tr("Tilt %1 (%2)")
                         .arg(tilt)
                         .arg(QString::fromStdString(awipsId)),
                   [this, awipsId](bool)
                   {
                      host_.selectProduct_(host_.activeMap_(),
                                           common::RadarProductGroup::Level3,
                                           awipsId);
                      panelLink_.MirrorTilt({.awipsId_ = awipsId});
                   })
            ->setChecked(awipsId == current);
         ++tilt;
      }
   }
}

void MainUi::Impl::PopulateProductMenu(QMenu* menu, const Product& product)
{
   menu->clear();
   // Submenus made for the last opening
   qDeleteAll(
      menu->findChildren<QMenu*>(QString {}, Qt::FindDirectChildrenOnly));

   map::MapWidget* map      = host_.activeMap_();
   const bool      isActive = map != nullptr && GetActiveProduct(*map) == &product;
   const bool      available =
      map != nullptr && ResolveProduct(*map, product).has_value();

   QAction* showAction = Add(menu,
                             tr("Show %1").arg(product.name_),
                             [this, &product]() { SelectProduct(product); });
   showAction->setEnabled(available);
   if (!product.built())
   {
      showAction->setToolTip(tr("Not built yet"));
   }
   else if (!available)
   {
      showAction->setToolTip(tr("This radar is not sending it right now"));
   }
   menu->addSeparator();

   if (isActive)
   {
      for (const Tilt& tilt : GetTilts(*map))
      {
         const QString text =
            tilt.elevation_.has_value() ?
               QString::fromStdString(tilt.label_) + QStringLiteral("\u00b0") :
               tr("Tilt %1").arg(
                  QString::fromStdString(tilt.label_).mid(1) +
                  QStringLiteral(" (") + QString::fromStdString(tilt.awipsId_) +
                  QStringLiteral(")"));
         AddToggle(
            menu, text, [this, tilt](bool) { SelectTilt(tilt); })
            ->setChecked(tilt.selected_);
      }
      menu->addSeparator();
   }

   if (product.level3_.has_value())
   {
      AddLevel3Products(MakeMenu(menu, tr("Level 3")), *product.level3_);
   }

   QAction* thresholdAction =
      Add(menu, tr("Threshold..."), [this]() { EditThreshold(); });
   thresholdAction->setEnabled(isActive);

   AddNotBuilt(menu, tr("Declutter"));

   QAction* defaultAction = Add(menu,
                                tr("Set as Default for This Panel"),
                                [this]() { SaveAsPanelDefault(); });
   defaultAction->setEnabled(isActive);

   if (!isActive && product.built())
   {
      thresholdAction->setToolTip(tr("Show this product first"));
      defaultAction->setToolTip(tr("Show this product first"));
   }
}

void MainUi::Impl::BuildDerivedMenu(QMenu* menu)
{
   menu->clear();
   qDeleteAll(
      menu->findChildren<QMenu*>(QString {}, Qt::FindDirectChildrenOnly));

   map::MapWidget* map    = host_.activeMap_();
   const Product*  active = (map != nullptr) ? GetActiveProduct(*map) : nullptr;

   for (const char* label : {"ET", "MEHS", "POSH", "VIL", "VILD"})
   {
      const Product* product = FindProduct(label);
      const QString  text =
         QStringLiteral("%1 (%2)").arg(product->name_, product->label_);

      if (!product->built())
      {
         AddNotBuilt(menu, text);
         continue;
      }

      QAction* action = AddToggle(
         menu, text, [this, product](bool) { SelectProduct(*product); });
      action->setChecked(active == product);

      if (map == nullptr || !ResolveProduct(*map, *product).has_value())
      {
         action->setEnabled(false);
         action->setToolTip(tr("This radar is not sending it right now"));
      }
   }

   menu->addSeparator();
   BuildCustomProductsMenu(MakeMenu(menu, tr("&Custom Products")));
   AddLevel3Products(
      MakeMenu(menu, tr("Rainfall")),
      common::Level3ProductCategory::PrecipitationAccumulation);
}

void MainUi::Impl::BuildCustomProductsMenu(QMenu* menu)
{
   map::MapWidget* map     = host_.activeMap_();
   const auto      entries = customProducts_->GetAll();

   for (const CustomProducts::Entry& entry : entries)
   {
      const QString file = QString::fromStdString(entry.file_);
      if (entry.product_ == nullptr)
      {
         QAction* action = menu->addAction(tr("%1 (has an error)").arg(file));
         action->setEnabled(false);
         action->setToolTip(QString::fromStdString(entry.error_));
         continue;
      }

      const auto product = entry.slot_.has_value() ?
                              common::GetCustomProduct(*entry.slot_) :
                              common::Level2Product::Unknown;
      QAction*   action  = AddToggle(
         menu,
         QStringLiteral("%1 (%2)").arg(
            QString::fromStdString(entry.product_->name()), file),
         [this, product](bool) { SelectCustomProduct(product); });
      action->setChecked(map != nullptr &&
                         map->GetRadarProductGroup() ==
                            common::RadarProductGroup::Level2 &&
                         common::GetLevel2Product(map->GetRadarProductName()) ==
                            product);
      if (!entry.slot_.has_value())
      {
         action->setEnabled(false);
         action->setToolTip(
            tr("Up to %1 custom products work at once. Move others out of the "
               "folder.")
               .arg(common::kCustomSlots_));
      }
      else if (!CanShowCustomProducts(map))
      {
         action->setEnabled(false);
         action->setToolTip(tr("This radar has no Level 2 data"));
      }
   }
   if (entries.empty())
   {
      menu->addAction(tr("The folder is empty"))->setEnabled(false);
   }

   menu->addSeparator();
   Add(menu, tr("&Open Folder"), [this]() { OpenCustomProductsFolder(); })
      ->setToolTip(tr("Put .rsl.txt files made for GR2Analyst here, or write "
                      "your own. They show up as soon as they are saved."));
}

void MainUi::Impl::OpenCustomProductsFolder()
{
   const QString folder = CustomProducts::GetFolder();
   if (!QDesktopServices::openUrl(QUrl::fromLocalFile(folder)))
   {
      QMessageBox::information(
         host_.window_,
         tr("Custom Products"),
         tr("The folder could not be opened here. It is:\n%1").arg(folder));
   }
}

void MainUi::Impl::BuildAlgorithmsMenu(QMenu* menu)
{
   menu->addAction(tr("Environment Settings..."),
                   self_,
                   [this]() { EditEnvironment(); })
      ->setToolTip(tr("How high the freezing level is, for POSH and MEHS"));
   AddNotBuilt(menu, tr("Algorithm Settings..."));
   AddNotBuilt(menu, tr("MDA Settings..."));
   menu->addSeparator();

   stormTracksPastAction_ =
      AddToggle(menu,
                tr("Storm Tracks (&Past)"),
                [this](bool checked)
                {
                   settings::ProductSettings::Instance()
                      .sti_past_enabled()
                      .StageValue(checked);
                   self_->Refresh();
                });
   stormTracksForecastAction_ =
      AddToggle(menu,
                tr("Storm Tracks (&Forecast)"),
                [this](bool checked)
                {
                   settings::ProductSettings::Instance()
                      .sti_forecast_enabled()
                      .StageValue(checked);
                   self_->Refresh();
                });
   menu->addSeparator();
   // The menu shows a check mark instead
   hailMarkersAction_->setIconVisibleInMenu(false);
   rotationMarkersAction_->setIconVisibleInMenu(false);
   menu->addAction(hailMarkersAction_);
   menu->addAction(rotationMarkersAction_);

   const auto addChoices =
      [this, menu](const QString&                            title,
                   settings::SettingsVariable<std::int64_t>& variable,
                   const std::vector<std::pair<std::int64_t, QString>>& choices)
   {
      QMenu* choiceMenu = MakeMenu(menu, title);
      for (const auto& [value, text] : choices)
      {
         QAction* action = AddToggle(choiceMenu,
                                     text,
                                     [this, &variable, value](bool)
                                     {
                                        variable.StageValue(value);
                                        stormManager_->RefreshMarkers();
                                     });
         connect(choiceMenu,
                 &QMenu::aboutToShow,
                 action,
                 [action, &variable, value]()
                 { action->setChecked(variable.GetStagedOrValue() == value); });
      }
   };
   addChoices(tr("Hail Markers: &Smallest Size"),
              GrSettings::Instance().markers_hail_hundredths(),
              {{50, tr("0.50 in")},
               {75, tr("0.75 in")},
               {100, tr("1.00 in (severe)")},
               {150, tr("1.50 in")},
               {200, tr("2.00 in")}});
   addChoices(tr("Rotation Markers: &Weakest"),
              GrSettings::Instance().markers_rotation_rank(),
              {{1, tr("Strength 1 (all)")},
               {3, tr("Strength 3")},
               {5, tr("Strength 5 (mesocyclone)")},
               {7, tr("Strength 7")},
               {10, tr("Strength 10")}});
}

void MainUi::Impl::BuildGisMenu(QMenu* menu)
{
   AddNotBuilt(menu, tr("Load Shapefile..."));
   AddNotBuilt(menu, tr("Unload Shapefile..."));
   menu->addSeparator();
   AddNotBuilt(menu, tr("Show Shapefiles"));
   AddNotBuilt(menu, tr("Show Places"));
   AddNotBuilt(menu, tr("Base Roads"));
   AddNotBuilt(menu, tr("Base Counties"));
   AddNotBuilt(menu, tr("Base States"));
   AddNotBuilt(menu, tr("Background"));
   AddNotBuilt(menu, tr("County Names"));
   AddNotBuilt(menu, tr("City Names"));
   for (const auto& [text, tip, setting] :
        {std::tuple {tr("SPC &Watches"),
                     tr("Outlines of tornado (red) and severe thunderstorm "
                        "(blue) watches on the radar maps"),
                     &GrSettings::Instance().radar_watches()},
         std::tuple {tr("SPC Mesoscale &Discussions"),
                     tr("Outlines on the radar maps, purple"),
                     &GrSettings::Instance().radar_discussions()}})
   {
      QAction* action =
         AddToggle(menu,
                   text,
                   [this, setting](bool checked)
                   {
                      setting->StageValue(checked);
                      outlookManager_->Refresh();
                   });
      action->setToolTip(tip);
      action->setChecked(setting->GetValue());
   }
   AddExisting(menu, "actionRadarSites", tr("&Radar Sites"));
   AddExisting(menu, "actionRadarRange", tr("Radar Ra&nge Ring"));
   menu->addSeparator();

   QMenu* settingsMenu = MakeMenu(menu, tr("&Settings"));
   AddExisting(settingsMenu, "actionLayerManager", tr("&Layer Manager..."));
   AddExisting(settingsMenu, "actionMarkerManager", tr("Location &Markers..."));
   settingsMenu->addSeparator();
   for (const QString& text : {tr("County Font..."),
                               tr("City Font..."),
                               tr("City Thresholds..."),
                               tr("Roads..."),
                               tr("Show Always List..."),
                               tr("Boundary Lines..."),
                               tr("Background Color..."),
                               tr("Map Imagery Colors...")})
   {
      AddNotBuilt(settingsMenu, text);
   }
}

void MainUi::Impl::BuildPanelsMenu(QMenu* menu)
{
   AddExisting(menu, "actionPanes1x1", tr("&One"));
   AddExisting(menu, "actionPanes2x1", tr("&Two, Side by Side"));
   AddExisting(menu, "actionPanes1x2", tr("Two, &Stacked"));
   AddExisting(menu, "actionPanes2x2", tr("&Four"));
   AddExisting(menu, "actionPanes3x3", tr("&Nine"));
   AddExisting(menu, "actionPanesCustom", tr("&Custom..."));
   menu->addSeparator();

   AddNotBuilt(menu, tr("Save Current Panels As..."));
   Add(menu,
       tr("Save Current Panels as the &Default"),
       [this]()
       {
          if (auto* button =
                 Find<QAbstractButton>("saveRadarProductsButton");
              button != nullptr)
          {
             button->click();
          }
       })
      ->setToolTip(tr("The app opens with these products next time"));
   menu->addSeparator();

   for (const PanelPreset& preset : kPanelPresets_)
   {
      const bool built =
         std::ranges::all_of(preset.products_,
                             [](const char* label)
                             { return FindProduct(label)->built(); });
      if (built)
      {
         Add(menu,
             QString {preset.name_},
             [this, &preset]() { ApplyPanelPreset(preset); });
      }
      else
      {
         AddNotBuilt(menu, QString {preset.name_});
      }
   }
   menu->addSeparator();

   linkPanelsAction_->setText(tr("&Link Panels"));
   menu->addAction(linkPanelsAction_);
   AddExisting(menu, "actionPanesMatchMapStyle");
   AddExisting(menu, "actionPanesLinkColumnWidth");
   AddExisting(menu, "actionPanesLinkColumnHeight");
   AddExisting(menu, "actionRecreateMapLayout");
}

void MainUi::Impl::BuildChasersMenu(QMenu* menu)
{
   auto& grSettings = GrSettings::Instance();

   QAction* showAction =
      AddToggle(menu,
                tr("&Show Chasers"),
                [this](bool checked) { chaserManager_->SetEnabled(checked); });

   QAction* windowAction = chasersPanel_->toggleViewAction();
   windowAction->setText(tr("Chasers &Window"));
   menu->addAction(windowAction);

   QAction* stopAction = Add(menu,
                             tr("Stop &Following"),
                             [this]() { chaserManager_->Follow({}); });
   menu->addSeparator();

   const auto addSetting =
      [this, menu](const QString&                    text,
                   settings::SettingsVariable<bool>& variable)
   {
      return AddToggle(menu,
                       text,
                       [this, &variable](bool checked)
                       {
                          variable.StageValue(checked);
                          chaserManager_->Refresh();
                          reportManager_->Refresh();
                          self_->Refresh();
                       });
   };
   QAction* namesAction =
      addSetting(tr("Team &Names"), grSettings.chaser_names());
   QAction* trailsAction =
      addSetting(tr("Team &Trails"), grSettings.chaser_trails());
   QAction* reportsAction =
      addSetting(tr("Spotter &Reports"), grSettings.chaser_reports());
   QAction* officialAction = addSetting(tr("&Weather Service Reports"),
                                        grSettings.reports_enabled());
   QAction* otherReportsAction =
      addSetting(tr("Weather Service: Also Snow, Rain and Other"),
                 grSettings.reports_other());
   QAction* radarAction = addSetting(tr("Switch Radar While Following"),
                                     grSettings.chaser_follow_radar());
   radarAction->setToolTip(
      tr("Change to the nearest radar as the followed chaser moves"));

   QMenu* othersMenu = MakeMenu(menu, tr("&Other Chasers"));
   QAction* othersShowAction =
      AddToggle(othersMenu,
                tr("Show"),
                [](bool)
                { ChaserManager::SetOtherChasers(OtherChasers::Show); });
   QAction* othersDimAction =
      AddToggle(othersMenu,
                tr("Dim"),
                [](bool) { ChaserManager::SetOtherChasers(OtherChasers::Dim); });
   QAction* othersHideAction =
      AddToggle(othersMenu,
                tr("Hide"),
                [](bool)
                { ChaserManager::SetOtherChasers(OtherChasers::Hide); });

   const auto addMinutes =
      [this, menu](const QString&                            title,
                   settings::SettingsVariable<std::int64_t>& variable,
                   const std::vector<std::int64_t>&          choices)
   {
      QMenu* minutesMenu = MakeMenu(menu, title);
      for (const std::int64_t minutes : choices)
      {
         QAction* action =
            AddToggle(minutesMenu,
                      tr("%1 minutes").arg(minutes),
                      [this, &variable, minutes](bool)
                      {
                         variable.StageValue(minutes);
                         chaserManager_->Refresh();
                         reportManager_->Refresh();
                      });
         connect(minutesMenu,
                 &QMenu::aboutToShow,
                 action,
                 [action, &variable, minutes]() {
                    action->setChecked(variable.GetStagedOrValue() == minutes);
                 });
      }
   };
   addMinutes(tr("Trail &Length"),
              grSettings.chaser_trail_minutes(),
              {15, 30, 60, 120, 180});
   addMinutes(tr("Mark Positions as Old &After"),
              grSettings.chaser_stale_minutes(),
              {5, 10, 15, 30, 60});
   addMinutes(tr("Weather Service Reports: &Keep For"),
              grSettings.reports_minutes(),
              {30, 60, 120, 180, 360});

   menu->addSeparator();
   QAction* interceptAction = interceptPanel_->toggleViewAction();
   interceptAction->setText(tr("&Intercept Window"));
   menu->addAction(interceptAction);

   QAction* updateAction = Add(menu,
                               tr("&Copy Storm Update"),
                               [this]() { interceptPanel_->CopyUpdate(); });
   updateAction->setShortcut(QKeySequence::fromString(QString::fromStdString(
      grSettings.storm_update_key().GetStagedOrValue())));
   updateAction->setShortcutContext(Qt::ApplicationShortcut);

   addMinutes(tr("Towns in the Update: Time &Ahead"),
              grSettings.storm_town_minutes(),
              {30, 60, 90, 120});
   QMenu* townMenu = MakeMenu(menu, tr("Towns in the Update: &Distance"));
   for (const std::int64_t miles : {3, 5, 10, 15})
   {
      QAction* action =
         AddToggle(townMenu,
                   tr("%1 miles from the path").arg(miles),
                   [this, &grSettings, miles](bool)
                   {
                      grSettings.storm_town_miles().StageValue(miles);
                      chaserManager_->Refresh();
                   });
      connect(townMenu,
              &QMenu::aboutToShow,
              action,
              [action, &grSettings, miles]()
              {
                 action->setChecked(
                    grSettings.storm_town_miles().GetStagedOrValue() == miles);
              });
   }

   connect(menu,
           &QMenu::aboutToShow,
           self_,
           [=, this, &grSettings]()
           {
              showAction->setChecked(
                 grSettings.chasers_enabled().GetStagedOrValue());
              stopAction->setEnabled(!chaserManager_->followed().empty());
              namesAction->setChecked(
                 grSettings.chaser_names().GetStagedOrValue());
              trailsAction->setChecked(
                 grSettings.chaser_trails().GetStagedOrValue());
              reportsAction->setChecked(
                 grSettings.chaser_reports().GetStagedOrValue());
              officialAction->setChecked(
                 grSettings.reports_enabled().GetStagedOrValue());
              otherReportsAction->setChecked(
                 grSettings.reports_other().GetStagedOrValue());
              radarAction->setChecked(
                 grSettings.chaser_follow_radar().GetStagedOrValue());

              const OtherChasers others = ChaserManager::GetOtherChasers();
              othersShowAction->setChecked(others == OtherChasers::Show);
              othersDimAction->setChecked(others == OtherChasers::Dim);
              othersHideAction->setChecked(others == OtherChasers::Hide);
           });
}

void MainUi::Impl::FollowChaser()
{
   const spotter::Chaser* chaser =
      chaserManager_->Find(chaserManager_->followed());
   map::MapWidget* activeMap = host_.activeMap_();

   if (chaser == nullptr || activeMap == nullptr)
   {
      return;
   }

   const double latitude  = chaser->position_.latitude_;
   const double longitude = chaser->position_.longitude_;

   bool changeRadar = false;

   if (GrSettings::Instance().chaser_follow_radar().GetStagedOrValue())
   {
      // Same choice as MapWidget::SetMapLocation makes
      std::optional<types::RadarType> type = std::nullopt;
      if (settings::GeneralSettings::Instance()
             .auto_navigate_to_wsr88d_only()
             .GetValue())
      {
         type = types::RadarType::WSR88D;
      }

      const auto current = activeMap->GetRadarSite();
      const auto nearest = config::RadarSite::FindNearest(
         latitude, longitude, type, false, false);

      const auto distanceTo = [&](const config::RadarSite& radarSite)
      {
         return spotter::GetDistanceMiles(latitude,
                                          longitude,
                                          radarSite.latitude(),
                                          radarSite.longitude());
      };

      // Halfway between two radars, do not go back and forth
      static constexpr double kClearlyCloserMiles_ = 6.0;
      changeRadar =
         nearest != nullptr &&
         (current == nullptr ||
          (nearest->id() != current->id() &&
           (current->status() == types::RadarSiteStatus::Down ||
            distanceTo(*current) - distanceTo(*nearest) >
               kClearlyCloserMiles_)));
   }

   for (map::MapWidget* map : host_.linkedMaps_())
   {
      map->SetMapLocation(latitude, longitude, changeRadar);
   }
   if (changeRadar)
   {
      host_.radarSiteChanged_();
   }
   self_->Refresh();
}

void MainUi::Impl::BuildWindowsMenu(QMenu* menu)
{
   AddExisting(menu, "actionGpsInfo");
   AddExisting(menu, "actionPlacefileManager", tr("&Placefile Manager"));
   menu->addSeparator();

   QAction* productAction = productPanel_->toggleViewAction();
   productAction->setText(tr("Product / &Tilt"));
   menu->addAction(productAction);
   menu->addAction(chasersPanel_->toggleViewAction());
   menu->addAction(interceptPanel_->toggleViewAction());

   warningsWindowAction_ = AddToggle(menu,
                                     tr("&Warnings"),
                                     [this](bool checked)
                                     { SetWarningsVisible(checked); });
   warningsWindowAction_->setEnabled(warningsWindow_ != nullptr);
   AddNotBuilt(menu, tr("Volume Explorer"));
   AddNotBuilt(menu, tr("Cross Section"));
   menu->addSeparator();

   menu->addAction(host_.radarToolbox_->toggleViewAction());
   QAction* alertsAction = host_.alertDock_->toggleViewAction();
   alertsAction->setText(tr("&Alerts (full list)"));
   menu->addAction(alertsAction);
   menu->addSeparator();

   if (auto* debugMenu = Find<QMenu>("menuDebug"); debugMenu != nullptr)
   {
      menu->addMenu(debugMenu);
   }
   Add(menu,
       tr("Use the Original Layout"),
       [this]() { StageLayout(false, host_.window_); });

   if (warningsWindow_ != nullptr &&
       GrSettings::Instance().warnings_window().GetStagedOrValue())
   {
      // The map area has its real size once the window is up
      QTimer::singleShot(
         0, self_, [this]() { SetWarningsVisible(true); });
   }
}

void MainUi::Impl::BuildStatusBar()
{
   QStatusBar* statusBar = host_.window_->statusBar();

   // Replace the two original boxes, which this bar covers
   for (QWidget* child : statusBar->findChildren<QWidget*>(
           QString {}, Qt::FindDirectChildrenOnly))
   {
      if (qobject_cast<QSizeGrip*>(child) == nullptr)
      {
         statusBar->removeWidget(child);
      }
   }

   auto* contents = new QWidget(statusBar);
   auto* layout   = new QHBoxLayout(contents);
   layout->setContentsMargins(4, 0, 4, 0);
   layout->setSpacing(0);

   const QFont font =
      QFontDatabase::systemFont(QFontDatabase::SystemFont::FixedFont);

   const auto addField = [&](const QString& toolTip,
                             const char*    textColor,
                             const QString& widest)
   {
      auto* label = new QLabel(contents);
      label->setFont(font);
      label->setToolTip(MakeToolTip(toolTip));
      label->setStyleSheet(
         QStringLiteral(".QLabel { color: %1; padding: 0 9px; border-right: 1px "
                        "solid %2; }")
            .arg(textColor, color::kBorder));
      // Fixed width keeps the bar from shifting as the mouse moves
      static constexpr int kPadding_ = 22;
      label->setMinimumWidth(
         QFontMetrics {font}.horizontalAdvance(widest) + kPadding_);
      layout->addWidget(label);
      return label;
   };

   azimuthLabel_ = addField(tr("Direction and distance from the radar"),
                            color::kMuted,
                            QStringLiteral("000\u00b0 / 000.0 mi"));
   valueLabel_   = addField(tr("Radar value under the cursor"),
                          color::kText,
                          QStringLiteral("-000.0 kts"));
   heightLabel_ = addField(tr("Height of the beam under the cursor"),
                           color::kMuted,
                           QStringLiteral("00,000 ft MSL"));
   coordinateLabel_ = addField(tr("Latitude and longitude"),
                               color::kMuted,
                               QStringLiteral("00.0000, -000.0000"));
   scaleLabel_ =
      addField(tr("Map scale"), color::kMuted, QStringLiteral("0000 m/px"));

   layout->addStretch(1);

   for (const auto& [name, toolTip] :
        {std::pair {QStringLiteral("AVSET --"),
                    tr("AVSET: the radar skips high tilts with nothing in them, "
                       "so scans finish sooner (not built yet)")},
         std::pair {QStringLiteral("SAILS --"),
                    tr("SAILS: the radar repeats the lowest tilt during a scan "
                       "(not built yet)")}})
   {
      QLabel* label = addField(toolTip, color::kDisabled, name);
      label->setText(name);
   }
   pollingLabel_ = addField(tr("Polling: checking for new scans. Stopped: not checking. "
                               "Archive: showing a past time."),
                            color::kGood,
                            QStringLiteral("\u25cf Polling"));
   timeLabel_ =
      addField(tr("Current time"), color::kText, QStringLiteral("00:00:00Z"));

   statusBar->addWidget(contents, 1);

   static constexpr int kClockIntervalMs_ = 1000;
   const auto           updateClock       = [this]()
   {
      timeLabel_->setText(
         QString::fromStdString(scwx::util::TimeString(
                                   scwx::util::time::now(),
                                   scwx::util::time::default_clock_format(),
                                   scwx::util::time::current_time_zone(),
                                   false))
            .section(QLatin1Char {' '}, 1));
   };
   connect(&clockTimer_, &QTimer::timeout, self_, updateClock);
   clockTimer_.start(kClockIntervalMs_);
   updateClock();
}

void MainUi::Impl::RefreshNow()
{
   map::MapWidget* map = host_.activeMap_();

   productPanel_->Update(map);

   if (map != nullptr)
   {
      stormManager_->SetRadarSite(map->GetRadarSite());
      smoothingAction_->setChecked(map->GetSmoothingEnabled());
      smoothingMenuAction_->setChecked(map->GetSmoothingEnabled());
   }

   showRadarAction_->setChecked(
      IsLayerDisplayed(types::LayerType::Radar, std::monostate {}));

   for (const WarningToggle& toggle : kWarningToggles_)
   {
      warningCheckBoxes_.at(toggle.type_)
         ->setChecked(IsLayerDisplayed(
            types::LayerType::Alert,
            toggle.phenomenon_.value_or(awips::Phenomenon::Tornado)));
   }

   auto&      productSettings = settings::ProductSettings::Instance();
   const bool past = productSettings.sti_past_enabled().GetStagedOrValue();
   const bool forecast =
      productSettings.sti_forecast_enabled().GetStagedOrValue();
   interceptAction_->setChecked(
      interceptPanel_->toggleViewAction()->isChecked());
   chasersAction_->setChecked(
      GrSettings::Instance().chasers_enabled().GetStagedOrValue());
   reportsAction_->setChecked(
      GrSettings::Instance().chaser_reports().GetStagedOrValue() ||
      GrSettings::Instance().reports_enabled().GetStagedOrValue());
   hailMarkersAction_->setChecked(
      GrSettings::Instance().markers_hail().GetStagedOrValue());
   rotationMarkersAction_->setChecked(
      GrSettings::Instance().markers_rotation().GetStagedOrValue());
   stormTracksAction_->setChecked(past || forecast);
   stormTracksPastAction_->setChecked(past);
   stormTracksForecastAction_->setChecked(forecast);

   startPollingAction_->setEnabled(!polling_);
   stopPollingAction_->setEnabled(polling_);
   pollingLabel_->setText(!polling_ ? tr("\u25a0 Stopped") :
                          live_     ? tr("\u25cf Polling") :
                                      tr("\u25cf Archive"));
   pollingLabel_->setStyleSheet(
      QStringLiteral(".QLabel { color: %1; padding: 0 9px; border-right: 1px "
                        "solid %2; }")
         .arg(polling_ && live_ ? color::kGood : color::kAttention,
              color::kBorder));

   // What the window saved before there were tabs puts them somewhere else
   if (QMainWindow* window = host_.window_;
       !window->toolBarBreak(toolBar_) || tabBar_->isHidden())
   {
      window->insertToolBar(toolBar_, tabBar_);
      window->insertToolBarBreak(toolBar_);
      tabBar_->show();
   }

   if (tab_ != Tab::Radar)
   {
      HideRadarWidgets();
   }

   // A new panel layout is added on top of everything else in the map area
   if (warningsWindow_ != nullptr && warningsWindow_->isVisible())
   {
      warningsWindow_->raise();
   }
}

void MainUi::Impl::UpdateReadoutNow()
{
   const map::MapWidget* map = host_.activeMap_();

   if (map == nullptr)
   {
      return;
   }

   const Readout readout = GetReadout(*map, cursor_);

   azimuthLabel_->setText(
      readout.azimuth_.isEmpty() ?
         QString {} :
         QStringLiteral("%1 / %2").arg(readout.azimuth_, readout.range_));
   valueLabel_->setText(readout.value_);
   heightLabel_->setText(readout.height_);

   static constexpr int kDecimals_ = 4;
   coordinateLabel_->setText(
      QStringLiteral("%1, %2")
         .arg(cursor_.latitude_, 0, 'f', kDecimals_)
         .arg(cursor_.longitude_, 0, 'f', kDecimals_));

   double latitude  = 0.0;
   double longitude = 0.0;
   double zoom      = 0.0;
   double bearing   = 0.0;
   double pitch     = 0.0;
   map->GetMapViewParameters(latitude, longitude, zoom, bearing, pitch);
   scaleLabel_->setText(GetMapScale(latitude, zoom));

   productPanel_->UpdateReadout(readout);
}

void MainUi::Impl::ApplyPanelPreset(const PanelPreset& preset)
{
   SelectTab(Tab::Radar);

   const auto& generalSettings = settings::GeneralSettings::Instance();

   if (generalSettings.grid_width().GetValue() != preset.width_ ||
       generalSettings.grid_height().GetValue() != preset.height_)
   {
      host_.applyGrid_(preset.width_, preset.height_);
   }

   const auto  maps = host_.maps_();
   QStringList missing {};

   // Before the first change, because a changed panel has no tilt until its data
   // arrives
   map::MapWidget*           active = host_.activeMap_();
   const std::optional<Tilt> sharedTilt =
      (active != nullptr) ? panelLink_.GetSharedTilt(*active) : std::nullopt;

   for (std::size_t i = 0; i < preset.products_.size() && i < maps.size(); ++i)
   {
      const Product* product = FindProduct(preset.products_.at(i));
      const auto     resolved = ResolveProduct(*maps.at(i), *product);

      if (resolved.has_value())
      {
         host_.selectProduct_(maps.at(i), resolved->group_, resolved->name_);
         if (sharedTilt.has_value())
         {
            panelLink_.SelectTilt(*maps.at(i), *sharedTilt);
         }
      }
      else
      {
         missing.push_back(product->label_);
      }
   }

   if (!missing.isEmpty())
   {
      QMessageBox::information(
         host_.window_,
         tr("Panels"),
         tr("This radar is not sending %1 right now, so that panel kept its "
            "product.")
            .arg(missing.join(QStringLiteral(", "))));
   }

   self_->Refresh();
}

void MainUi::Impl::SelectProduct(const Product& product)
{
   SelectTab(Tab::Radar);

   map::MapWidget* map = host_.activeMap_();

   if (map != nullptr)
   {
      const auto resolved = ResolveProduct(*map, product);
      if (resolved.has_value())
      {
         // Stay on the same tilt. Level 2 products share their tilts.
         const bool keepTilt =
            map->GetRadarProductGroup() == common::RadarProductGroup::Level2 &&
            resolved->group_ == common::RadarProductGroup::Level2;
         const std::optional<float> elevation =
            keepTilt ? map->GetElevation() : std::nullopt;
         const std::optional<Tilt> sharedTilt = panelLink_.GetSharedTilt(*map);

         host_.selectProduct_(map, resolved->group_, resolved->name_);

         if (sharedTilt.has_value())
         {
            panelLink_.SelectTilt(*map, *sharedTilt);
         }
         else if (elevation.has_value())
         {
            host_.selectElevation_(map, *elevation);
         }
      }
   }

   self_->Refresh();
}

void MainUi::Impl::SelectCustomProduct(common::Level2Product product)
{
   SelectTab(Tab::Radar);

   if (map::MapWidget* map = host_.activeMap_(); CanShowCustomProducts(map))
   {
      host_.selectProduct_(map,
                           common::RadarProductGroup::Level2,
                           common::GetLevel2Name(product));
   }
   self_->Refresh();
}

void MainUi::Impl::SetPrecipTypes(bool enabled)
{
   precipTypes_->SetEnabled(enabled);

   for (map::MapWidget* map : host_.maps_())
   {
      // Only the Level 2 reflectivity can have the colors
      const Product* product = enabled ? GetActiveProduct(*map) : nullptr;
      if (product == nullptr ||
          product->level2_ != common::Level2Product::Reflectivity ||
          map->GetRadarProductGroup() == common::RadarProductGroup::Level2)
      {
         continue;
      }

      const auto resolved = ResolveProduct(*map, *product);
      if (resolved.has_value() &&
          resolved->group_ == common::RadarProductGroup::Level2)
      {
         const std::optional<float> elevation = map->GetElevation();
         host_.selectProduct_(map, resolved->group_, resolved->name_);
         if (elevation.has_value())
         {
            host_.selectElevation_(map, *elevation);
         }
      }
   }

   self_->Refresh();
}

void MainUi::Impl::SelectTilt(const Tilt& tilt)
{
   map::MapWidget* map = host_.activeMap_();

   if (map != nullptr)
   {
      if (tilt.elevation_.has_value())
      {
         host_.selectElevation_(map, *tilt.elevation_);
      }
      else if (!tilt.awipsId_.empty())
      {
         host_.selectProduct_(
            map, common::RadarProductGroup::Level3, tilt.awipsId_);
      }
      panelLink_.MirrorTilt(tilt);
   }

   self_->Refresh();
}

void MainUi::Impl::SaveAsPanelDefault()
{
   const map::MapWidget* activeMap = host_.activeMap_();
   const auto            maps      = host_.maps_();
   const auto            it        = std::ranges::find(maps, activeMap);

   if (activeMap == nullptr || it == maps.cend())
   {
      return;
   }

   const auto index = static_cast<std::size_t>(std::distance(maps.cbegin(), it));
   auto&      mapSettings = settings::MapSettings::Instance();

   // The group first, because the product is checked against it
   mapSettings.radar_product_group(index).StageValue(
      common::GetRadarProductGroupName(activeMap->GetRadarProductGroup()));
   mapSettings.radar_product(index).StageValue(
      activeMap->GetRadarProductName());
}

void MainUi::Impl::EditThreshold()
{
   map::MapWidget* map = host_.activeMap_();

   if (map == nullptr)
   {
      return;
   }

   const auto [minimum, maximum] = map->GetColorTableRange();
   if (!(minimum < maximum))
   {
      return;
   }

   const std::optional<float> current = map->GetColorTableThreshold();

   QDialog dialog {host_.window_};
   dialog.setWindowTitle(tr("Threshold"));

   auto* layout = new QGridLayout(&dialog);
   auto* enabledBox =
      new QCheckBox(tr("Hide values below"), &dialog);
   auto* valueBox = new QDoubleSpinBox(&dialog);
   auto* buttons  = new QDialogButtonBox(
      QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);

   valueBox->setRange(minimum, maximum);
   valueBox->setDecimals((maximum - minimum) < 10.0f ? 2 : 1);
   valueBox->setSingleStep((maximum - minimum) < 10.0f ? 0.05 : 1.0);
   valueBox->setValue(current.value_or(minimum));
   valueBox->setSuffix(QStringLiteral(" ") +
                       QString::fromStdString(map->GetColorTableUnits()));
   enabledBox->setChecked(current.has_value());
   valueBox->setEnabled(current.has_value());

   layout->addWidget(enabledBox, 0, 0);
   layout->addWidget(valueBox, 0, 1);
   layout->addWidget(buttons, 1, 0, 1, 2);

   connect(enabledBox, &QCheckBox::toggled, valueBox, &QWidget::setEnabled);
   connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
   connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

   if (dialog.exec() != QDialog::Accepted)
   {
      return;
   }

   const std::optional<float> threshold =
      enabledBox->isChecked() ?
         std::make_optional(static_cast<float>(valueBox->value())) :
         std::nullopt;

   settings::ProductSettings::Instance().set_color_table_threshold(
      map->GetRadarProductGroup(), map->GetRadarProductName(), threshold);
   map->SetColorTableThreshold(threshold);
   panelLink_.MirrorDisplay();
}

void MainUi::Impl::EditStormMotion()
{
   static constexpr int kLastDirection_    = 360;
   static constexpr int kDirectionStep_    = 5;
   static constexpr int kMostKnots_        = 120;
   static constexpr int kUsualDirection_   = 240;
   static constexpr int kUsualKnots_       = 30;

   using Mode = StormMotion::Mode;

   const map::MapWidget* map  = host_.activeMap_();
   const auto            site = map != nullptr ? map->GetRadarSite() : nullptr;
   const auto current =
      site != nullptr ?
         stormMotion_->Get(site->id(), GetSweepTime(*map)) :
         std::nullopt;
   const auto target = stormManager_->GetTarget();
   const Mode mode   = stormMotion_->mode();

   QDialog dialog {host_.window_};
   dialog.setWindowTitle(tr("Storm Motion"));

   auto* layout       = new QGridLayout(&dialog);
   auto* automaticBox = new QRadioButton(tr("Automatic"), &dialog);
   auto* stormBox     = new QRadioButton(tr("Selected storm"), &dialog);
   auto* handBox      = new QRadioButton(tr("Set by hand"), &dialog);
   auto* directionBox = new QSpinBox(&dialog);
   auto* speedBox     = new QSpinBox(&dialog);
   auto* buttons      = new QDialogButtonBox(
      QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);

   const auto makeNote = [&dialog](const QString& text)
   {
      auto* note = new QLabel(text, &dialog);
      note->setStyleSheet(
         QStringLiteral(".QLabel { color: %1; }").arg(color::kMuted));
      return note;
   };

   const bool stormKnown = target.has_value() && target->motion_.has_value();
   const QString automaticText =
      current.has_value() && current->mode_ == Mode::Automatic ?
         tr("Average of all storms, from the radar: %1")
            .arg(GetFromMotionText(current->motion_)) :
         tr("Average of all storms, from the radar");
   const QString stormText =
      stormKnown ?
         tr("%1: %2")
            .arg(target->name_.empty() ? tr("Picked point") :
                                         QString::fromStdString(target->name_),
                 GetFromMotionText(*target->motion_)) :
         tr("None yet. Pick one in the Intercept window.");

   directionBox->setRange(1, kLastDirection_);
   directionBox->setWrapping(true);
   directionBox->setSingleStep(kDirectionStep_);
   directionBox->setPrefix(tr("from "));
   directionBox->setSuffix(QStringLiteral("\u00b0"));
   speedBox->setRange(0, kMostKnots_);
   speedBox->setSuffix(tr(" kt"));

   // Start from what is in use now, which is still air without storms
   if (current.has_value() && GetKnots(current->motion_) >= 1.0)
   {
      const int direction = static_cast<int>(
         std::lround(GetFromDirection(current->motion_)));
      directionBox->setValue(direction == 0 ? kLastDirection_ : direction);
      speedBox->setValue(
         static_cast<int>(std::lround(GetKnots(current->motion_))));
   }
   else
   {
      directionBox->setValue(kUsualDirection_);
      speedBox->setValue(kUsualKnots_);
   }

   stormBox->setEnabled(stormKnown || mode == Mode::Storm);
   automaticBox->setChecked(mode == Mode::Automatic);
   stormBox->setChecked(mode == Mode::Storm);
   handBox->setChecked(mode == Mode::Hand);
   directionBox->setEnabled(mode == Mode::Hand);
   speedBox->setEnabled(mode == Mode::Hand);

   layout->addWidget(automaticBox, 0, 0);
   layout->addWidget(makeNote(automaticText), 0, 1, 1, 2);
   layout->addWidget(stormBox, 1, 0);
   layout->addWidget(makeNote(stormText), 1, 1, 1, 2);
   layout->addWidget(handBox, 2, 0);
   layout->addWidget(directionBox, 2, 1);
   layout->addWidget(speedBox, 2, 2);
   layout->addWidget(
      makeNote(tr("The direction is where storms come from, like wind. This "
                  "changes SRV on every panel.")),
      3,
      0,
      1,
      3);
   layout->addWidget(buttons, 4, 0, 1, 3);

   connect(
      handBox, &QRadioButton::toggled, directionBox, &QWidget::setEnabled);
   connect(handBox, &QRadioButton::toggled, speedBox, &QWidget::setEnabled);
   connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
   connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

   if (dialog.exec() != QDialog::Accepted)
   {
      return;
   }

   if (handBox->isChecked())
   {
      stormMotion_->SetByHand(
         MakeMotionFrom(directionBox->value(), speedBox->value()));
   }
   else
   {
      stormMotion_->SetMode(stormBox->isChecked() ? Mode::Storm :
                                                    Mode::Automatic);
   }
}

void MainUi::Impl::EditEnvironment()
{
   static constexpr double kUsualZero_    = 13.0;
   static constexpr double kUsualMinus20_ = 23.0;
   static constexpr double kHighest_      = 40.0;
   static constexpr double kStep_         = 0.5;
   static constexpr double kLeastApart_   = 1.0;

   using Source = FreezingLevels::Source;

   const map::MapWidget* map  = host_.activeMap_();
   const auto            site = map != nullptr ? map->GetRadarSite() : nullptr;
   const auto            current =
      site != nullptr ?
                    freezingLevels_->Get(site->id(),
                              {site->latitude(), site->longitude()},
                              GetSweepTime(*map)) :
                    std::nullopt;
   const bool byHand = freezingLevels_->by_hand();

   QDialog dialog {host_.window_};
   dialog.setWindowTitle(tr("Environment Settings"));

   auto* layout       = new QGridLayout(&dialog);
   auto* automaticBox = new QRadioButton(tr("Automatic"), &dialog);
   auto* handBox      = new QRadioButton(tr("Set by hand"), &dialog);
   auto* zeroBox      = new QDoubleSpinBox(&dialog);
   auto* minus20Box   = new QDoubleSpinBox(&dialog);
   auto* buttons      = new QDialogButtonBox(
      QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);

   const auto makeNote = [&dialog](const QString& text)
   {
      auto* note = new QLabel(text, &dialog);
      note->setStyleSheet(
         QStringLiteral(".QLabel { color: %1; }").arg(color::kMuted));
      return note;
   };

   const QString automaticText =
      !current.has_value() || current->source_ == Source::Hand ?
         tr("From the radar when live, or else from weather balloons") :
      current->source_ == Source::Radar ?
         tr("From the radar: %1").arg(GetFreezingLevelText(current->level_)) :
         tr("From weather balloons: %1")
            .arg(GetFreezingLevelText(current->level_));

   for (QDoubleSpinBox* box : {zeroBox, minus20Box})
   {
      box->setDecimals(1);
      box->setSingleStep(kStep_);
      box->setSuffix(tr(" kft"));
      box->setEnabled(byHand);
      connect(handBox, &QRadioButton::toggled, box, &QWidget::setEnabled);
   }
   zeroBox->setPrefix(QStringLiteral("0 \u00b0C: "));
   minus20Box->setPrefix(QStringLiteral("-20 \u00b0C: "));
   zeroBox->setRange(0.0, kHighest_ - kLeastApart_);
   minus20Box->setRange(kLeastApart_, kHighest_);
   zeroBox->setValue(current.has_value() ?
                        GetKilofeet(current->level_.zeroMeters_) :
                        kUsualZero_);
   minus20Box->setValue(current.has_value() ?
                           GetKilofeet(current->level_.minus20Meters_) :
                           kUsualMinus20_);

   automaticBox->setChecked(!byHand);
   handBox->setChecked(byHand);

   layout->addWidget(automaticBox, 0, 0);
   layout->addWidget(makeNote(automaticText), 0, 1, 1, 2);
   layout->addWidget(handBox, 1, 0);
   layout->addWidget(zeroBox, 1, 1);
   layout->addWidget(minus20Box, 1, 2);
   layout->addWidget(
      makeNote(tr("How high the air is this cold, above sea level. This "
                  "changes POSH and MEHS on every panel.\nSet by hand, it "
                  "stays the same for every radar and time until the app "
                  "closes.")),
      2,
      0,
      1,
      3);
   layout->addWidget(buttons, 3, 0, 1, 3);

   // It is always colder higher up
   connect(zeroBox,
           &QDoubleSpinBox::valueChanged,
           minus20Box,
           [minus20Box](double value)
           { minus20Box->setMinimum(value + kLeastApart_); });
   minus20Box->setMinimum(zeroBox->value() + kLeastApart_);

   connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
   connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

   if (dialog.exec() != QDialog::Accepted)
   {
      return;
   }

   if (handBox->isChecked())
   {
      freezingLevels_->SetByHand(
         {.zeroMeters_    = GetMetersFromKilofeet(zeroBox->value()),
          .minus20Meters_ = GetMetersFromKilofeet(minus20Box->value())});
   }
   else
   {
      freezingLevels_->SetAutomatic();
   }
}

void MainUi::Impl::Zoom(double delta)
{
   if (tab_ == Tab::Outlooks)
   {
      outlookPage_->Zoom(delta);
      return;
   }

   const map::MapWidget* activeMap = host_.activeMap_();

   if (activeMap == nullptr)
   {
      return;
   }

   double latitude  = 0.0;
   double longitude = 0.0;
   double zoom      = 0.0;
   double bearing   = 0.0;
   double pitch     = 0.0;
   activeMap->GetMapViewParameters(latitude, longitude, zoom, bearing, pitch);

   zoom = std::clamp(zoom + delta, kMinimumZoom_, kMaximumZoom_);

   for (map::MapWidget* map : host_.linkedMaps_())
   {
      map->SetMapParameters(latitude, longitude, zoom, bearing, pitch);
   }
}

void MainUi::Impl::ResetZoom()
{
   if (tab_ == Tab::Outlooks)
   {
      outlookPage_->ResetView();
      return;
   }

   const map::MapWidget* activeMap = host_.activeMap_();
   const auto            radarSite =
      (activeMap != nullptr) ? activeMap->GetRadarSite() : nullptr;

   if (radarSite == nullptr)
   {
      return;
   }

   for (map::MapWidget* map : host_.linkedMaps_())
   {
      map->SetMapParameters(
         radarSite->latitude(), radarSite->longitude(), kDefaultZoom_, 0.0, 0.0);
   }
}

void MainUi::Impl::SetMetricUnits(bool metric)
{
   auto& unitSettings = settings::UnitSettings::Instance();

   const auto set = [](auto& variable, std::string name)
   {
      boost::to_lower(name);
      variable.SetValue(name);
   };

   set(unitSettings.distance_units(),
       types::GetDistanceUnitsName(metric ? types::DistanceUnits::Kilometers :
                                            types::DistanceUnits::Miles));
   set(unitSettings.echo_tops_units(),
       types::GetEchoTopsUnitsName(metric ? types::EchoTopsUnits::Kilometers :
                                            types::EchoTopsUnits::Kilofeet));
   UpdateReadoutNow();
}

void MainUi::Impl::SetPolling(bool enabled)
{
   // Panels share their downloads. All of them have to let go before one stops.
   for (map::MapWidget* map : host_.maps_())
   {
      map->SetAutoRefresh(enabled);
   }

   polling_ = enabled;
   chaserManager_->SetPolling(enabled);
   reportManager_->SetPolling(enabled);
   stormManager_->SetPolling(enabled);
   freezingLevels_->SetPolling(enabled);
   self_->Refresh();
}

void MainUi::Impl::SetStormTracks(bool enabled)
{
   auto& productSettings = settings::ProductSettings::Instance();
   productSettings.sti_past_enabled().StageValue(enabled);
   productSettings.sti_forecast_enabled().StageValue(enabled);
   self_->Refresh();
}

void MainUi::Impl::SetWarningsVisible(bool visible)
{
   GrSettings::Instance().warnings_window().StageValue(visible);
   warningsWindowAction_->setChecked(visible);

   if (visible)
   {
      warningsWindow_->RestorePlace();
      warningsWindow_->show();
      warningsWindow_->raise();
   }
   else
   {
      warningsWindow_->hide();
   }
}

} // namespace scwx::qt::grui

// NOLINTEND(cppcoreguidelines-owning-memory)
