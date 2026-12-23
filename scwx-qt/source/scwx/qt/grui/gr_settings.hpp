#pragma once

#include <scwx/qt/settings/settings_category.hpp>
#include <scwx/qt/settings/settings_variable.hpp>

#include <cstdint>
#include <memory>
#include <string>

namespace scwx::qt::grui
{

/**
 * Settings for the GR-style interface. Saved in the "gr" category of
 * settings.json, separate from the upstream categories.
 */
class GrSettings : public settings::SettingsCategory
{
public:
   explicit GrSettings();
   ~GrSettings() override;

   GrSettings(const GrSettings&)            = delete;
   GrSettings& operator=(const GrSettings&) = delete;

   GrSettings(GrSettings&&) noexcept;
   GrSettings& operator=(GrSettings&&) noexcept;

   // GR-style menus, toolbar and panels. When false, the original Supercell Wx
   // layout is used. Applies at the next start.
   [[nodiscard]] settings::SettingsVariable<bool>& layout_enabled() const;
   // Dark theme that goes with the layout. When false, the theme from the
   // settings dialog is used.
   [[nodiscard]] settings::SettingsVariable<bool>& dark_theme() const;
   // White outline around the active panel
   [[nodiscard]] settings::SettingsVariable<bool>& panel_outline() const;
   // Tilt, smoothing, threshold and map style change on every panel at once
   [[nodiscard]] settings::SettingsVariable<bool>& link_panels() const;
   // Correct velocity that wrapped around
   [[nodiscard]] settings::SettingsVariable<bool>& dealias_velocity() const;
   [[nodiscard]] settings::SettingsVariable<bool>& warnings_window() const;
   // "x,y,width,height" inside the map area
   [[nodiscard]] settings::SettingsVariable<std::string>&
   warnings_window_geometry() const;
   // Version of the one-time first run choices that were already applied
   [[nodiscard]] settings::SettingsVariable<std::int64_t>&
   first_run_version() const;

   // Chasers and Spotter Network reports, and checking for them at all
   [[nodiscard]] settings::SettingsVariable<bool>&
   chasers_enabled() const;
   // Where positions come from. Read at startup.
   [[nodiscard]] settings::SettingsVariable<std::string>&
   chaser_server() const;
   // Spotter numbers of the team, separated by commas
   [[nodiscard]] settings::SettingsVariable<std::string>&
   chaser_team() const;
   // Chasers who are not on the team: "show", "dim" or "hide"
   [[nodiscard]] settings::SettingsVariable<std::string>&
   chaser_others() const;
   // Names next to the team
   [[nodiscard]] settings::SettingsVariable<bool>&
   chaser_names() const;
   // Where the team has been
   [[nodiscard]] settings::SettingsVariable<bool>&
   chaser_trails() const;
   // Spotter Network storm reports on the map
   [[nodiscard]] settings::SettingsVariable<bool>&
   chaser_reports() const;
   // Change to the nearest radar while following
   [[nodiscard]] settings::SettingsVariable<bool>&
   chaser_follow_radar() const;
   // Positions older than this are marked as old
   [[nodiscard]] settings::SettingsVariable<std::int64_t>&
   chaser_stale_minutes() const;
   // Length of the trails
   [[nodiscard]] settings::SettingsVariable<std::int64_t>&
   chaser_trail_minutes() const;

   // Hail sizes from the radar on the map
   [[nodiscard]] settings::SettingsVariable<bool>&
   markers_hail() const;
   // Smallest hail size to mark, in hundredths of an inch
   [[nodiscard]] settings::SettingsVariable<std::int64_t>&
   markers_hail_hundredths() const;
   // Rotation and tornado signatures from the radar on the map
   [[nodiscard]] settings::SettingsVariable<bool>&
   markers_rotation() const;
   // Weakest rotation to mark, by strength rank. Signatures always show.
   [[nodiscard]] settings::SettingsVariable<std::int64_t>&
   markers_rotation_rank() const;
   // Weather Service storm reports on the map
   [[nodiscard]] settings::SettingsVariable<bool>&
   reports_enabled() const;
   // How long a report stays on the map
   [[nodiscard]] settings::SettingsVariable<std::int64_t>&
   reports_minutes() const;
   // Also snow, rain, wind without a thunderstorm and the rest
   [[nodiscard]] settings::SettingsVariable<bool>&
   reports_other() const;

   // Average speed along a straight line, for the intercept tool
   [[nodiscard]] settings::SettingsVariable<std::int64_t>&
   intercept_drive_mph() const;
   // How long before the storm to be at the meeting point
   [[nodiscard]] settings::SettingsVariable<std::int64_t>&
   intercept_lead_minutes() const;
   // Track the rotation of a storm, not the middle of its rain and hail
   [[nodiscard]] settings::SettingsVariable<bool>&
   intercept_use_rotation() const;
   // Towns in the storm update: how far to the side of the path, and how far
   // ahead
   [[nodiscard]] settings::SettingsVariable<std::int64_t>&
   storm_town_miles() const;
   [[nodiscard]] settings::SettingsVariable<std::int64_t>&
   storm_town_minutes() const;
   // Key that copies the storm update. Read at startup.
   [[nodiscard]] settings::SettingsVariable<std::string>&
   storm_update_key() const;
   // Key that turns the distance tool on and off. Read at startup.
   [[nodiscard]] settings::SettingsVariable<std::string>&
   distance_key() const;

   // Reflectivity in other colors where snow or ice falls
   [[nodiscard]] settings::SettingsVariable<bool>&
   precip_types() const;
   // Key that turns it on and off. Read at startup.
   [[nodiscard]] settings::SettingsVariable<std::string>&
   precip_types_key() const;
   // Color tables (.pal) for it. Empty for the ones that come with the app.
   [[nodiscard]] settings::SettingsVariable<std::string>&
   precip_mix_colors() const;
   [[nodiscard]] settings::SettingsVariable<std::string>&
   precip_freezing_rain_colors() const;
   [[nodiscard]] settings::SettingsVariable<std::string>&
   precip_snow_colors() const;

   // Files of custom products, in the order of their slots, with a / between them
   [[nodiscard]] settings::SettingsVariable<std::string>&
   custom_products() const;

   // Map on the Outlooks tab
   [[nodiscard]] settings::SettingsVariable<std::string>&
   outlook_product() const;
   // Watches and discussions on the Outlooks tab
   [[nodiscard]] settings::SettingsVariable<bool>&
   outlook_bulletins() const;
   // The same on the radar maps
   [[nodiscard]] settings::SettingsVariable<bool>&
   radar_watches() const;
   [[nodiscard]] settings::SettingsVariable<bool>&
   radar_discussions() const;

   bool Shutdown();

   static GrSettings& Instance();

private:
   class Impl;
   std::unique_ptr<Impl> p;
};

/**
 * One-time choices for the first start with the GR-style layout. Picks the dark
 * map style of the selected map provider. Does nothing on later starts, so a
 * style chosen afterward is kept.
 */
void ApplyFirstRunDefaults();

} // namespace scwx::qt::grui
