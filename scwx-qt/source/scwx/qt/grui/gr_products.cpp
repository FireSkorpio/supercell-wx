#include <scwx/qt/grui/gr_products.hpp>
#include <scwx/qt/config/radar_site.hpp>
#include <scwx/qt/types/radar_site_types.hpp>

#include <algorithm>
#include <cmath>

#include <fmt/format.h>

namespace scwx::qt::grui
{

using Level2 = common::Level2Product;
using Level3 = common::Level3ProductCategory;

static const std::vector<Product> kProducts_ {
   {"BR", "Base Reflectivity", Level2::Reflectivity, Level3::Reflectivity},
   {"BV", "Base Velocity", Level2::Velocity, Level3::Velocity},
   {"SRV",
    "Storm Relative Velocity",
    Level2::Unknown,
    Level3::StormRelativeVelocity},
   {"SW", "Spectrum Width", Level2::SpectrumWidth, Level3::SpectrumWidth},
   {"ET", "Echo Tops", Level2::Unknown, Level3::EchoTops},
   {"VIL",
    "Vertically Integrated Liquid",
    Level2::Unknown,
    Level3::VerticallyIntegratedLiquid},
   {"VILD", "VIL Density", Level2::Unknown, std::nullopt},
   {"POSH", "Probability of Severe Hail", Level2::Unknown, std::nullopt},
   {"MEHS", "Maximum Expected Hail Size", Level2::Unknown, std::nullopt},
   {"NROT", "Normalized Rotation", Level2::Unknown, std::nullopt},
   {"ZDR",
    "Differential Reflectivity",
    Level2::DifferentialReflectivity,
    Level3::DifferentialReflectivity},
   {"CC",
    "Correlation Coefficient",
    Level2::CorrelationCoefficient,
    Level3::CorrelationCoefficient},
   {"PHI", "Differential Phase", Level2::DifferentialPhase, std::nullopt},
   {"KDP",
    "Specific Differential Phase",
    Level2::Unknown,
    Level3::SpecificDifferentialPhase},
   {"HCA",
    "Hydrometeor Classification",
    Level2::Unknown,
    Level3::HydrometeorClassification}};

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
            std::size_t number = 1;
            for (const std::string& awipsId : productIt->second)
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
