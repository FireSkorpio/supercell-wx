#include <scwx/qt/grui/gr_panel_link.hpp>
#include <scwx/qt/grui/gr_main_ui.hpp>
#include <scwx/qt/grui/gr_settings.hpp>
#include <scwx/qt/settings/map_settings.hpp>
#include <scwx/qt/settings/product_settings.hpp>
#include <scwx/qt/settings/ui_settings.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_map>

namespace scwx::qt::grui
{

// Second letter of the name. Checked against the angles inside of current
// files from several radars. Clear air modes with fewer tilts differ by a few
// tenths, which does not change which tilt is closest. X is below the horizon,
// on a few mountain radars.
static const std::unordered_map<char, float> kLevel3Angles_ {{'X', -0.2f},
                                                             {'Y', 0.2f},
                                                             {'Z', 0.3f},
                                                             {'0', 0.5f},
                                                             {'A', 0.9f},
                                                             {'1', 1.3f},
                                                             {'B', 1.8f},
                                                             {'2', 2.4f},
                                                             {'3', 3.1f}};

static constexpr std::size_t kAwipsIdSize_ = 3;

static bool HasTilts(const std::string& awipsId)
{
   return awipsId.size() == kAwipsIdSize_ &&
          common::GetLevel3AwipsIdsByProduct(
             common::GetLevel3ProductByAwipsId(awipsId))
                .size() > 1;
}

std::optional<float> GetLevel3TiltAngle(const std::string& awipsId)
{
   if (!HasTilts(awipsId) || awipsId.front() != 'N')
   {
      return std::nullopt;
   }

   const auto it = kLevel3Angles_.find(awipsId.at(1));
   return (it != kLevel3Angles_.cend()) ? std::make_optional(it->second) :
                                          std::nullopt;
}

std::optional<float> GetTiltAngle(const Tilt& tilt)
{
   return tilt.elevation_.has_value() ? tilt.elevation_ :
                                        GetLevel3TiltAngle(tilt.awipsId_);
}

const Tilt* FindClosestTilt(const std::vector<Tilt>& tilts, const Tilt& target)
{
   const std::optional<float> targetAngle = GetTiltAngle(target);

   if (!targetAngle.has_value())
   {
      // Products of a terminal radar number the same tilts the same way
      const auto it = std::ranges::find_if(
         tilts,
         [&](const Tilt& tilt)
         {
            return HasTilts(target.awipsId_) && HasTilts(tilt.awipsId_) &&
                   target.awipsId_.front() == 'T' &&
                   tilt.awipsId_.front() == 'T' &&
                   tilt.awipsId_.back() == target.awipsId_.back();
         });
      return (it != tilts.cend()) ? &*it : nullptr;
   }

   const Tilt* closest  = nullptr;
   float       distance = std::numeric_limits<float>::max();

   for (const Tilt& tilt : tilts)
   {
      const std::optional<float> angle = GetTiltAngle(tilt);
      if (angle.has_value() && std::abs(*angle - *targetAngle) < distance)
      {
         closest  = &tilt;
         distance = std::abs(*angle - *targetAngle);
      }
   }

   return closest;
}

/** What a panel shows now. */
static std::optional<Tilt> GetCurrentTilt(const map::MapWidget& map)
{
   if (map.GetRadarProductGroup() == common::RadarProductGroup::Level2)
   {
      const std::optional<float> elevation = map.GetElevation();
      // Zero until the first data arrives
      return (elevation.has_value() && *elevation != 0.0f) ?
                std::make_optional(Tilt {.elevation_ = elevation}) :
                std::nullopt;
   }

   const std::string name = map.GetRadarProductName();
   return (map.GetRadarProductGroup() == common::RadarProductGroup::Level3 &&
           HasTilts(name)) ?
             std::make_optional(Tilt {.awipsId_ = name}) :
             std::nullopt;
}

bool PanelLink::enabled()
{
   return GrSettings::Instance().link_panels().GetStagedOrValue();
}

std::vector<map::MapWidget*> PanelLink::GetOthers() const
{
   auto maps = host_.linkedMaps_();
   std::erase(maps, host_.activeMap_());
   std::erase(maps, nullptr);
   return maps;
}

void PanelLink::MirrorAll() const
{
   const map::MapWidget* active = host_.activeMap_();

   if (!enabled() || active == nullptr)
   {
      return;
   }

   MirrorDisplay();
   if (const auto tilt = GetCurrentTilt(*active); tilt.has_value())
   {
      MirrorTilt(*tilt);
   }
}

void PanelLink::MirrorDisplay() const
{
   const map::MapWidget* active = host_.activeMap_();

   if (!enabled() || active == nullptr)
   {
      return;
   }

   auto&             mapSettings = settings::MapSettings::Instance();
   const auto        maps        = host_.maps_();
   const bool        smoothing   = active->GetSmoothingEnabled();
   const std::string style       = active->GetMapStyle();
   // "Match map style" already does this, and keeps the style of each panel
   // for when it is turned off
   const bool mirrorStyle = style != "?" &&
                            !settings::UiSettings::Instance()
                                .panes_match_map_style()
                                .GetStagedOrValue();

   for (map::MapWidget* map : GetOthers())
   {
      const auto index = static_cast<std::size_t>(
         std::distance(maps.cbegin(), std::ranges::find(maps, map)));

      if (map->GetSmoothingEnabled() != smoothing)
      {
         map->SetSmoothingEnabled(smoothing);
         mapSettings.smoothing_enabled(index).StageValue(smoothing);
      }

      if (mirrorStyle && map->GetMapStyle() != style)
      {
         map->SetMapStyle(style);
         mapSettings.map_style(index).StageValue(style);
      }

      // Thresholds are kept for each product, because 20 dBZ means nothing to a
      // velocity panel
      const auto threshold =
         settings::ProductSettings::Instance().color_table_threshold(
            map->GetRadarProductGroup(), map->GetRadarProductName());
      if (map->GetColorTableThreshold() != threshold)
      {
         map->SetColorTableThreshold(threshold);
      }
   }
}

void PanelLink::MirrorTilt(const Tilt& tilt) const
{
   if (!enabled())
   {
      return;
   }

   for (map::MapWidget* map : GetOthers())
   {
      SelectTilt(*map, tilt);
   }
}

std::optional<Tilt> PanelLink::GetSharedTilt(map::MapWidget& map) const
{
   if (!enabled())
   {
      return std::nullopt;
   }

   auto maps = host_.linkedMaps_();
   if (std::ranges::find(maps, &map) == maps.cend())
   {
      return std::nullopt;
   }

   // Level 2 has every tilt, so such a panel is where the tilt was picked
   std::erase(maps, &map);
   maps.insert(maps.begin(), &map);
   const auto level2 =
      std::ranges::find_if(maps,
                           [](const map::MapWidget* other)
                           {
                              return other->GetRadarProductGroup() ==
                                        common::RadarProductGroup::Level2 &&
                                     GetCurrentTilt(*other).has_value();
                           });
   if (level2 != maps.cend())
   {
      return GetCurrentTilt(**level2);
   }

   // Otherwise, most panels agree. One may be on the closest tilt it has, such as a Level 3
   // product that is only sent for the lowest tilt.
   std::erase(maps, &map);
   maps.push_back(&map);

   std::optional<Tilt>           shared {};
   std::unordered_map<long, int> votes {};
   int                           mostVotes = 0;
   for (const map::MapWidget* other : maps)
   {
      const auto tilt = GetCurrentTilt(*other);
      const auto angle =
         tilt.has_value() ? GetTiltAngle(*tilt) : std::optional<float> {};
      if (angle.has_value())
      {
         ++votes[std::lround(*angle * 10.0f)];
      }
   }
   for (const map::MapWidget* other : maps)
   {
      const auto tilt = GetCurrentTilt(*other);
      const auto angle =
         tilt.has_value() ? GetTiltAngle(*tilt) : std::optional<float> {};
      const int count =
         angle.has_value() ? votes[std::lround(*angle * 10.0f)] : 0;
      if (tilt.has_value() && (!shared.has_value() || count > mostVotes))
      {
         shared    = tilt;
         mostVotes = count;
      }
   }

   return shared;
}

void PanelLink::SelectTilt(map::MapWidget& map, const Tilt& tilt) const
{
   const auto  tilts   = GetTilts(map);
   const Tilt* closest = FindClosestTilt(tilts, tilt);

   if (map.GetRadarProductGroup() == common::RadarProductGroup::Level2)
   {
      // The list is empty until data arrives. The view finds the closest then.
      const auto angle = (closest != nullptr) ? closest->elevation_ :
                                                GetTiltAngle(tilt);
      if (angle.has_value())
      {
         host_.selectElevation_(&map, *angle);
      }
   }
   else if (closest != nullptr && !closest->selected_)
   {
      host_.selectProduct_(
         &map, common::RadarProductGroup::Level3, closest->awipsId_);
   }
}

} // namespace scwx::qt::grui
