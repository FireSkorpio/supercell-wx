#include <scwx/qt/grui/gr_settings.hpp>
#include <scwx/qt/map/map_provider.hpp>
#include <scwx/qt/settings/general_settings.hpp>
#include <scwx/qt/settings/map_settings.hpp>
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
   }

   settings::SettingsVariable<bool>        layoutEnabled_ {"layout_enabled"};
   settings::SettingsVariable<bool>        darkTheme_ {"dark_theme"};
   settings::SettingsVariable<bool>        panelOutline_ {"panel_outline"};
   settings::SettingsVariable<bool>        warningsWindow_ {"warnings_window"};
   settings::SettingsVariable<std::string> warningsWindowGeometry_ {
      "warnings_window_geometry"};
   settings::SettingsVariable<std::int64_t> firstRunVersion_ {
      "first_run_version"};
};

GrSettings::GrSettings() :
    SettingsCategory("gr"), p(std::make_unique<Impl>())
{
   RegisterVariables({&p->layoutEnabled_,
                      &p->darkTheme_,
                      &p->panelOutline_,
                      &p->warningsWindow_,
                      &p->warningsWindowGeometry_,
                      &p->firstRunVersion_});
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
