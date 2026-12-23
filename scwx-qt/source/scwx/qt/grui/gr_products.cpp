#include <scwx/qt/grui/gr_products.hpp>
#include <scwx/qt/config/radar_site.hpp>
#include <scwx/qt/grui/gr_panel_link.hpp>
#include <scwx/qt/types/radar_site_types.hpp>

#include <algorithm>
#include <cmath>
#include <map>

#include <fmt/format.h>

namespace scwx::qt::grui
{

using Level2 = common::Level2Product;
using Level3 = common::Level3ProductCategory;

static const std::vector<Product> kProducts_ {
   {"BR", "Base Reflectivity", Level2::Reflectivity, Level3::Reflectivity,
    "How much rain, snow or hail the beam hits. The usual radar picture."},
   {"BV", "Base Velocity", Level2::Velocity, Level3::Velocity,
    "How fast wind blows toward the radar (green) or away from it (red), with the default colors."},
   {"SRV",
    "Storm Relative Velocity",
    Level2::StormRelativeVelocity,
    Level3::StormRelativeVelocity,
    "Velocity with the storm's own motion taken out. Rotation is easier to see."},
   {"SW", "Spectrum Width", Level2::SpectrumWidth, Level3::SpectrumWidth,
    "How mixed the wind speeds are in one spot. High values mean turbulence or noisy velocity."},
   {"ET", "Echo Tops", Level2::EchoTops, Level3::EchoTops,
    "How high the storm reaches, above sea level. Close to the radar it can be "
    "higher, because no tilt reaches up there."},
   {"VIL",
    "Vertically Integrated Liquid",
    Level2::Vil,
    Level3::VerticallyIntegratedLiquid,
    "How much water is in the whole column of the storm. High values can mean hail."},
   {"VILD", "VIL Density", Level2::VilDensity, std::nullopt,
    "VIL divided by the height of the storm. Helps to spot large hail: from "
    "about 3.5 severe hail is likely."},
   {"POSH", "Probability of Severe Hail", Level2::SevereHailProbability,
    std::nullopt,
    "The chance of hail of an inch or more, from how strong the storm is above "
    "the freezing level."},
   {"MEHS", "Maximum Expected Hail Size", Level2::HailSize, std::nullopt,
    "The largest hail to expect, from how strong the storm is above the "
    "freezing level. Real hail is often smaller."},
   {"NROT", "Normalized Rotation", Level2::NormalizedRotation, std::nullopt,
    "How strong rotation is, adjusted for the distance from the radar. "
    "1 is significant and 2.5 extreme. Positive turns counterclockwise, like "
    "most tornadoes."},
   {"ZDR",
    "Differential Reflectivity",
    Level2::DifferentialReflectivity,
    Level3::DifferentialReflectivity,
    "The shape of what is falling. High for big flat raindrops, near zero for tumbling hail."},
   {"CC",
    "Correlation Coefficient",
    Level2::CorrelationCoefficient,
    Level3::CorrelationCoefficient,
    "How alike everything in the beam is. A low spot in strong rotation can be tornado debris."},
   {"PHI", "Differential Phase", Level2::DifferentialPhase, std::nullopt,
    "How much rain slows the beam along its path. Mostly used to work out KDP."},
   {"KDP",
    "Specific Differential Phase",
    Level2::Unknown,
    Level3::SpecificDifferentialPhase,
    "Where the heavy rain is. Hail hardly affects it."},
   {"HCA",
    "Hydrometeor Classification",
    Level2::Unknown,
    Level3::HydrometeorClassification,
    "The radar's guess at what is falling, such as rain, hail or snow."}};

bool Product::built() const
{
   return level2_ != Level2::Unknown || level3_.has_value();
}

const std::vector<Product>& GetProducts()
{
   return kProducts_;
}

const Product* FindProduct(const std::string& label)
{
   const auto it =
      std::ranges::find_if(kProducts_,
                           [&](const Product& product)
                           { return label == product.label_; });

   return (it != kProducts_.cend()) ? &*it : nullptr;
}

const Product* GetActiveProduct(const map::MapWidget& map)
{
   const common::RadarProductGroup group = map.GetRadarProductGroup();
   const std::string               name  = map.GetRadarProductName();

   auto it = kProducts_.cend();

   if (group == common::RadarProductGroup::Level2)
   {
      const Level2 level2 = common::GetLevel2Product(name);
      it                  = std::ranges::find_if(
         kProducts_,
         [&](const Product& product)
         { return level2 != Level2::Unknown && product.level2_ == level2; });
   }
   else if (group == common::RadarProductGroup::Level3)
   {
      const Level3 level3 = common::GetLevel3CategoryByAwipsId(name);
      it                  = std::ranges::find_if(
         kProducts_,
         [&](const Product& product) { return product.level3_ == level3; });
   }

   return (it != kProducts_.cend()) ? &*it : nullptr;
}

std::optional<ProductSelection> ResolveProduct(map::MapWidget& map,
                                               const Product&  product)
{
   const auto radarSite = map.GetRadarSite();

   if (radarSite == nullptr || !product.built())
   {
      return std::nullopt;
   }

   // Terminal radars only publish Level 3
   if (product.level2_ != Level2::Unknown &&
       radarSite->type() != types::RadarType::TDWR)
   {
      return ProductSelection {common::RadarProductGroup::Level2,
                               common::GetLevel2Name(product.level2_)};
   }

   if (product.level3_.has_value())
   {
      const auto categories = map.GetAvailableLevel3Categories();

      if (categories.contains(*product.level3_))
      {
         return ProductSelection {
            common::RadarProductGroup::Level3,
            common::GetLevel3CategoryDefaultProduct(*product.level3_,
                                                    categories)};
      }
   }

   return std::nullopt;
}

bool CanShowCustomProducts(const map::MapWidget* map)
{
   const auto radarSite = map != nullptr ? map->GetRadarSite() : nullptr;
   return radarSite != nullptr && radarSite->type() != types::RadarType::TDWR;
}

std::vector<std::string> MergeLevel3Tilts(
   common::Level3ProductCategory                                    category,
   const std::unordered_map<std::string, std::vector<std::string>>& available)
{
   std::map<float, std::string> tilts {};

   for (const std::string& product :
        common::GetLevel3ProductsByCategory(category))
   {
      const auto it = available.find(product);
      if (it != available.cend())
      {
         for (const std::string& awipsId : it->second)
         {
            // Since 2023 radars only send the lowest storm relative tilt. The rest
            // are listed because old files exist, and come up blank.
            if (category == common::Level3ProductCategory::StormRelativeVelocity &&
                awipsId != "N0S")
            {
               continue;
            }

            // The first product that has a tilt is the better one
            if (const auto angle = GetLevel3TiltAngle(awipsId);
                angle.has_value())
            {
               tilts.emplace(*angle, awipsId);
            }
         }
      }
   }

   std::vector<std::string> awipsIds {};
   for (const auto& [angle, awipsId] : tilts)
   {
      awipsIds.push_back(awipsId);
   }
   return awipsIds;
}

std::vector<Tilt> GetTilts(map::MapWidget& map)
{
   // Tilts are repeated to a tenth of a degree
   static constexpr float kSameTilt_ = 0.05f;

   std::vector<Tilt>               tilts {};
   const common::RadarProductGroup group = map.GetRadarProductGroup();

   if (group == common::RadarProductGroup::Level2)
   {
      const std::optional<float> current = map.GetElevation();

      for (const float elevation : map.GetElevationCuts())
      {
         tilts.push_back(
            {.label_    = fmt::format("{:.1f}", elevation),
             .selected_ = current.has_value() &&
                          std::abs(*current - elevation) < kSameTilt_,
             .elevation_ = elevation});
      }
   }
   else if (group == common::RadarProductGroup::Level3)
   {
      const std::string name    = map.GetRadarProductName();
      const std::string product = common::GetLevel3ProductByAwipsId(name);
      const Level3 category     = common::GetLevel3CategoryByAwipsId(name);
      const auto   categories   = map.GetAvailableLevel3Categories();

      const auto categoryIt = categories.find(category);
      if (categoryIt != categories.cend())
      {
         const auto productIt = categoryIt->second.find(product);
         if (productIt != categoryIt->second.cend())
         {
            // Radars send the low velocity tilts in high resolution only, and
            // the higher ones in standard resolution only
            const auto  merged     = MergeLevel3Tilts(category, categoryIt->second);
            const auto& awipsIds   = std::ranges::find(merged, name) !=
                                         merged.cend() ?
                                        merged :
                                        productIt->second;
            std::size_t number     = 1;
            for (const std::string& awipsId : awipsIds)
            {
               tilts.push_back({.label_    = fmt::format("T{}", number++),
                                .selected_ = (awipsId == name),
                                .awipsId_  = awipsId});
            }
         }
      }
   }

   return tilts;
}

} // namespace scwx::qt::grui
