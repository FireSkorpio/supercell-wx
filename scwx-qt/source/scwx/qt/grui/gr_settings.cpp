#include <scwx/qt/grui/gr_settings.hpp>
#include <scwx/qt/map/map_provider.hpp>
#include <scwx/qt/settings/general_settings.hpp>
#include <scwx/qt/settings/map_settings.hpp>
#include <scwx/spotter/spotter_network_provider.hpp>
#include <scwx/util/logger.hpp>

#include <algorithm>
#include <array>

namespace scwx::qt::grui
{

static const std::string logPrefix_ = "scwx::qt::grui::gr_settings";
static const auto        logger_    = scwx::util::Logger::Create(logPrefix_);

static constexpr std::int64_t kFirstRunVersion_ = 1;

class GrSettings::Impl
{
public:
   explicit Impl()
   {
      layoutEnabled_.SetDefault(true);
      darkTheme_.SetDefault(true);
      panelOutline_.SetDefault(true);
      warningsWindow_.SetDefault(true);
      warningsWindowGeometry_.SetDefault("");
      firstRunVersion_.SetDefault(0);
      chasersEnabled_.SetDefault(true);
      chaserServer_.SetDefault(spotter::SpotterNetworkProvider::kDefaultServer_);
      chaserTeam_.SetDefault("");
      chaserOthers_.SetDefault("dim");
      chaserNames_.SetDefault(true);
      chaserTrails_.SetDefault(true);
      chaserReports_.SetDefault(true);
      chaserFollowRadar_.SetDefault(true);
      chaserStaleMinutes_.SetDefault(10);
      chaserTrailMinutes_.SetDefault(60);

      static constexpr std::int64_t kLongestMinutes_ = 180;
      chaserStaleMinutes_.SetMinimum(1);
      chaserStaleMinutes_.SetMaximum(kLongestMinutes_);
      chaserTrailMinutes_.SetMinimum(1);
      chaserTrailMinutes_.SetMaximum(kLongestMinutes_);
   }

   settings::SettingsVariable<bool>        layoutEnabled_ {"layout_enabled"};
   settings::SettingsVariable<bool>        darkTheme_ {"dark_theme"};
   settings::SettingsVariable<bool>        panelOutline_ {"panel_outline"};
   settings::SettingsVariable<bool>        warningsWindow_ {"warnings_window"};
   settings::SettingsVariable<std::string> warningsWindowGeometry_ {
      "warnings_window_geometry"};
   settings::SettingsVariable<std::int64_t> firstRunVersion_ {
      "first_run_version"};
   settings::SettingsVariable<bool> chasersEnabled_ {"chasers_enabled"};
   settings::SettingsVariable<std::string> chaserServer_ {"chaser_server"};
   settings::SettingsVariable<std::string> chaserTeam_ {"chaser_team"};
   settings::SettingsVariable<std::string> chaserOthers_ {"chaser_others"};
   settings::SettingsVariable<bool> chaserNames_ {"chaser_names"};
   settings::SettingsVariable<bool> chaserTrails_ {"chaser_trails"};
   settings::SettingsVariable<bool> chaserReports_ {"chaser_reports"};
   settings::SettingsVariable<bool> chaserFollowRadar_ {"chaser_follow_radar"};
   settings::SettingsVariable<std::int64_t> chaserStaleMinutes_ {"chaser_stale_minutes"};
   settings::SettingsVariable<std::int64_t> chaserTrailMinutes_ {"chaser_trail_minutes"};
};

GrSettings::GrSettings() :
    SettingsCategory("gr"), p(std::make_unique<Impl>())
{
   RegisterVariables({&p->layoutEnabled_,
                      &p->darkTheme_,
                      &p->panelOutline_,
                      &p->warningsWindow_,
                      &p->warningsWindowGeometry_,
                      &p->firstRunVersion_,
                      &p->chasersEnabled_,
                      &p->chaserServer_,
                      &p->chaserTeam_,
                      &p->chaserOthers_,
                      &p->chaserNames_,
                      &p->chaserTrails_,
                      &p->chaserReports_,
                      &p->chaserFollowRadar_,
                      &p->chaserStaleMinutes_,
                      &p->chaserTrailMinutes_});
   SetDefaults();
}
GrSettings::~GrSettings() = default;

GrSettings::GrSettings(GrSettings&&) noexcept            = default;
GrSettings& GrSettings::operator=(GrSettings&&) noexcept = default;

settings::SettingsVariable<bool>& GrSettings::layout_enabled() const
{
   return p->layoutEnabled_;
}

settings::SettingsVariable<bool>& GrSettings::dark_theme() const
{
   return p->darkTheme_;
}

settings::SettingsVariable<bool>& GrSettings::panel_outline() const
{
   return p->panelOutline_;
}

settings::SettingsVariable<bool>& GrSettings::warnings_window() const
{
   return p->warningsWindow_;
}

settings::SettingsVariable<std::string>&
GrSettings::warnings_window_geometry() const
{
   return p->warningsWindowGeometry_;
}

settings::SettingsVariable<std::int64_t>& GrSettings::first_run_version() const
{
   return p->firstRunVersion_;
}

settings::SettingsVariable<bool>& GrSettings::chasers_enabled() const
{
   return p->chasersEnabled_;
}

settings::SettingsVariable<std::string>& GrSettings::chaser_server() const
{
   return p->chaserServer_;
}

settings::SettingsVariable<std::string>& GrSettings::chaser_team() const
{
   return p->chaserTeam_;
}

settings::SettingsVariable<std::string>& GrSettings::chaser_others() const
{
   return p->chaserOthers_;
}

settings::SettingsVariable<bool>& GrSettings::chaser_names() const
{
   return p->chaserNames_;
}

settings::SettingsVariable<bool>& GrSettings::chaser_trails() const
{
   return p->chaserTrails_;
}

settings::SettingsVariable<bool>& GrSettings::chaser_reports() const
{
   return p->chaserReports_;
}

settings::SettingsVariable<bool>& GrSettings::chaser_follow_radar() const
{
   return p->chaserFollowRadar_;
}

settings::SettingsVariable<std::int64_t>& GrSettings::chaser_stale_minutes() const
{
   return p->chaserStaleMinutes_;
}

settings::SettingsVariable<std::int64_t>& GrSettings::chaser_trail_minutes() const
{
   return p->chaserTrailMinutes_;
}

bool GrSettings::Shutdown()
{
   // These are changed from menus rather than the settings dialog
   return Commit();
}

GrSettings& GrSettings::Instance()
{
   static GrSettings grSettings_;
   return grSettings_;
}

void ApplyFirstRunDefaults()
{
   auto& grSettings = GrSettings::Instance();

   if (!grSettings.layout_enabled().GetValue() ||
       grSettings.first_run_version().GetStagedOrValue() >= kFirstRunVersion_)
   {
      return;
   }

   static const std::array<std::string, 2> kDarkStyles_ {"Dataviz Dark",
                                                         "Dark"};

   const map::MapProvider mapProvider = map::GetMapProvider(
      settings::GeneralSettings::Instance().map_provider().GetValue());

   if (mapProvider != map::MapProvider::Unknown)
   {
      auto&       mapSettings = settings::MapSettings::Instance();
      const auto& mapStyles   = map::GetMapProviderInfo(mapProvider).mapStyles_;

      for (const std::string& darkStyle : kDarkStyles_)
      {
         if (std::ranges::any_of(mapStyles,
                                 [&](const map::MapStyle& mapStyle)
                                 { return mapStyle.name_ == darkStyle; }))
         {
            logger_->info("Using map style for the dark layout: {}", darkStyle);

            for (std::size_t i = 0; i < mapSettings.count(); ++i)
            {
               mapSettings.map_style(i).StageValue(darkStyle);
               mapSettings.map_style(i).Commit();
            }
            break;
         }
      }
   }

   grSettings.first_run_version().StageValue(kFirstRunVersion_);
}

} // namespace scwx::qt::grui
