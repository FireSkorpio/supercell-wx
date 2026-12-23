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
      linkPanels_.SetDefault(true);
      dealiasVelocity_.SetDefault(true);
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

      static constexpr std::int64_t kDriveMph_     = 45;
      static constexpr std::int64_t kMaxDriveMph_  = 100;
      static constexpr std::int64_t kMinDriveMph_  = 5;
      static constexpr std::int64_t kLeadMinutes_  = 15;
      static constexpr std::int64_t kMaxLead_      = 60;
      static constexpr std::int64_t kTownMiles_    = 5;
      static constexpr std::int64_t kMaxTownMiles_ = 30;
      static constexpr std::int64_t kTownMinutes_  = 60;

      interceptDriveMph_.SetDefault(kDriveMph_);
      interceptDriveMph_.SetMinimum(kMinDriveMph_);
      interceptDriveMph_.SetMaximum(kMaxDriveMph_);
      interceptUseRotation_.SetDefault(true);
      interceptLeadMinutes_.SetDefault(kLeadMinutes_);
      interceptLeadMinutes_.SetMinimum(0);
      interceptLeadMinutes_.SetMaximum(kMaxLead_);
      stormTownMiles_.SetDefault(kTownMiles_);
      stormTownMiles_.SetMinimum(1);
      stormTownMiles_.SetMaximum(kMaxTownMiles_);
      stormTownMinutes_.SetDefault(kTownMinutes_);
      stormTownMinutes_.SetMinimum(1);
      stormTownMinutes_.SetMaximum(kLongestMinutes_);
      stormUpdateKey_.SetDefault("F9");
      distanceKey_.SetDefault("R");
      precipTypes_.SetDefault(false);
      precipTypesKey_.SetDefault("T");
      precipMixColors_.SetDefault("");
      precipFreezingRainColors_.SetDefault("");
      precipSnowColors_.SetDefault("");
      customProducts_.SetDefault("");
      outlookProduct_.SetDefault("spc1cat");
      outlookBulletins_.SetDefault(true);
      radarWatches_.SetDefault(false);
      radarDiscussions_.SetDefault(false);

      markersHail_.SetDefault(true);
      markersHailHundredths_.SetDefault(100);
      markersRotation_.SetDefault(true);
      markersRotationRank_.SetDefault(5);
      reportsEnabled_.SetDefault(true);
      reportsMinutes_.SetDefault(120);
      reportsOther_.SetDefault(false);

      static constexpr std::int64_t kMaxHundredths_    = 400;
      static constexpr std::int64_t kStrongestRank_    = 25;
      static constexpr std::int64_t kMaxReportMinutes_ = 360;
      markersHailHundredths_.SetMinimum(1);
      markersHailHundredths_.SetMaximum(kMaxHundredths_);
      markersRotationRank_.SetMinimum(1);
      markersRotationRank_.SetMaximum(kStrongestRank_);
      reportsMinutes_.SetMinimum(1);
      reportsMinutes_.SetMaximum(kMaxReportMinutes_);
   }

   settings::SettingsVariable<bool>        layoutEnabled_ {"layout_enabled"};
   settings::SettingsVariable<bool>        darkTheme_ {"dark_theme"};
   settings::SettingsVariable<bool>        panelOutline_ {"panel_outline"};
   settings::SettingsVariable<bool>        linkPanels_ {"link_panels"};
   settings::SettingsVariable<bool>        dealiasVelocity_ {
      "dealias_velocity"};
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
   settings::SettingsVariable<std::int64_t> interceptDriveMph_ {"intercept_drive_mph"};
   settings::SettingsVariable<std::int64_t> interceptLeadMinutes_ {"intercept_lead_minutes"};
   settings::SettingsVariable<bool> interceptUseRotation_ {"intercept_use_rotation"};
   settings::SettingsVariable<std::int64_t> stormTownMiles_ {"storm_town_miles"};
   settings::SettingsVariable<std::int64_t> stormTownMinutes_ {"storm_town_minutes"};
   settings::SettingsVariable<std::string> stormUpdateKey_ {"storm_update_key"};
   settings::SettingsVariable<std::string> distanceKey_ {"distance_key"};
   settings::SettingsVariable<bool> precipTypes_ {"precip_types"};
   settings::SettingsVariable<std::string> precipTypesKey_ {"precip_types_key"};
   settings::SettingsVariable<std::string> precipMixColors_ {"precip_mix_colors"};
   settings::SettingsVariable<std::string> precipFreezingRainColors_ {
      "precip_freezing_rain_colors"};
   settings::SettingsVariable<std::string> precipSnowColors_ {"precip_snow_colors"};
   settings::SettingsVariable<std::string> customProducts_ {"custom_products"};
   settings::SettingsVariable<std::string> outlookProduct_ {"outlook_product"};
   settings::SettingsVariable<bool> outlookBulletins_ {"outlook_bulletins"};
   settings::SettingsVariable<bool> radarWatches_ {"radar_watches"};
   settings::SettingsVariable<bool> radarDiscussions_ {"radar_discussions"};
   settings::SettingsVariable<bool> markersHail_ {"markers_hail"};
   settings::SettingsVariable<std::int64_t> markersHailHundredths_ {"markers_hail_hundredths"};
   settings::SettingsVariable<bool> markersRotation_ {"markers_rotation"};
   settings::SettingsVariable<std::int64_t> markersRotationRank_ {"markers_rotation_rank"};
   settings::SettingsVariable<bool> reportsEnabled_ {"reports_enabled"};
   settings::SettingsVariable<std::int64_t> reportsMinutes_ {"reports_minutes"};
   settings::SettingsVariable<bool> reportsOther_ {"reports_other"};
};

GrSettings::GrSettings() :
    SettingsCategory("gr"), p(std::make_unique<Impl>())
{
   RegisterVariables({&p->layoutEnabled_,
                      &p->darkTheme_,
                      &p->panelOutline_,
                      &p->linkPanels_,
                      &p->dealiasVelocity_,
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
                      &p->chaserTrailMinutes_,
                      &p->interceptDriveMph_,
                      &p->interceptLeadMinutes_,
                      &p->interceptUseRotation_,
                      &p->stormTownMiles_,
                      &p->stormTownMinutes_,
                      &p->stormUpdateKey_,
                      &p->distanceKey_,
                      &p->precipTypes_,
                      &p->precipTypesKey_,
                      &p->precipMixColors_,
                      &p->precipFreezingRainColors_,
                      &p->precipSnowColors_,
                      &p->customProducts_,
                      &p->outlookProduct_,
                      &p->outlookBulletins_,
                      &p->radarWatches_,
                      &p->radarDiscussions_,
                      &p->markersHail_,
                      &p->markersHailHundredths_,
                      &p->markersRotation_,
                      &p->markersRotationRank_,
                      &p->reportsEnabled_,
                      &p->reportsMinutes_,
                      &p->reportsOther_});
   SetDefaults();
}
GrSettings::~GrSettings() = default;

GrSettings::GrSettings(GrSettings&&) noexcept            = default;
GrSettings& GrSettings::operator=(GrSettings&&) noexcept = default;

settings::SettingsVariable<bool>& GrSettings::markers_hail() const
{
   return p->markersHail_;
}

settings::SettingsVariable<std::int64_t>& GrSettings::markers_hail_hundredths() const
{
   return p->markersHailHundredths_;
}

settings::SettingsVariable<bool>& GrSettings::markers_rotation() const
{
   return p->markersRotation_;
}

settings::SettingsVariable<std::int64_t>& GrSettings::markers_rotation_rank() const
{
   return p->markersRotationRank_;
}

settings::SettingsVariable<bool>& GrSettings::reports_enabled() const
{
   return p->reportsEnabled_;
}

settings::SettingsVariable<std::int64_t>& GrSettings::reports_minutes() const
{
   return p->reportsMinutes_;
}

settings::SettingsVariable<bool>& GrSettings::reports_other() const
{
   return p->reportsOther_;
}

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

settings::SettingsVariable<bool>& GrSettings::dealias_velocity() const
{
   return p->dealiasVelocity_;
}

settings::SettingsVariable<bool>& GrSettings::link_panels() const
{
   return p->linkPanels_;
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

settings::SettingsVariable<std::int64_t>& GrSettings::intercept_drive_mph() const
{
   return p->interceptDriveMph_;
}

settings::SettingsVariable<std::int64_t>& GrSettings::intercept_lead_minutes() const
{
   return p->interceptLeadMinutes_;
}

settings::SettingsVariable<bool>& GrSettings::intercept_use_rotation() const
{
   return p->interceptUseRotation_;
}

settings::SettingsVariable<std::int64_t>& GrSettings::storm_town_miles() const
{
   return p->stormTownMiles_;
}

settings::SettingsVariable<std::int64_t>& GrSettings::storm_town_minutes() const
{
   return p->stormTownMinutes_;
}

settings::SettingsVariable<std::string>& GrSettings::storm_update_key() const
{
   return p->stormUpdateKey_;
}

settings::SettingsVariable<std::string>& GrSettings::distance_key() const
{
   return p->distanceKey_;
}

settings::SettingsVariable<bool>& GrSettings::precip_types() const
{
   return p->precipTypes_;
}

settings::SettingsVariable<std::string>& GrSettings::precip_types_key() const
{
   return p->precipTypesKey_;
}

settings::SettingsVariable<std::string>& GrSettings::precip_mix_colors() const
{
   return p->precipMixColors_;
}

settings::SettingsVariable<std::string>& GrSettings::precip_freezing_rain_colors() const
{
   return p->precipFreezingRainColors_;
}

settings::SettingsVariable<std::string>& GrSettings::precip_snow_colors() const
{
   return p->precipSnowColors_;
}

settings::SettingsVariable<std::string>& GrSettings::outlook_product() const
{
   return p->outlookProduct_;
}

settings::SettingsVariable<bool>& GrSettings::outlook_bulletins() const
{
   return p->outlookBulletins_;
}

settings::SettingsVariable<bool>& GrSettings::radar_watches() const
{
   return p->radarWatches_;
}

settings::SettingsVariable<bool>& GrSettings::radar_discussions() const
{
   return p->radarDiscussions_;
}

settings::SettingsVariable<std::string>& GrSettings::custom_products() const
{
   return p->customProducts_;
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
