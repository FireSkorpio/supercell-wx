#pragma once

#include <scwx/util/iterator.hpp>

#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace scwx
{
namespace common
{

enum class RadarProductGroup
{
   Level2,
   Level3,
   Unknown
};
typedef util::Iterator<RadarProductGroup,
                       RadarProductGroup::Level2,
                       RadarProductGroup::Level3>
   RadarProductGroupIterator;

enum class Level2Product
{
   Reflectivity,
   Velocity,
   SpectrumWidth,
   DifferentialReflectivity,
   DifferentialPhase,
   CorrelationCoefficient,
   ClutterFilterPowerRemoved,
   StormRelativeVelocity, // FORK: worked out from Velocity
   NormalizedRotation,    // FORK: worked out from Velocity
   EchoTops,              // FORK: worked out from every tilt of Reflectivity
   Vil,                   // FORK: the same
   VilDensity,            // FORK: the same
   SevereHailProbability, // FORK: the same
   HailSize,              // FORK: the same
   Custom,                // FORK: up to 16 that the user wrote, by slot
   CustomLast = Custom + 15,
   Unknown
};
typedef util::Iterator<Level2Product,
                       Level2Product::Reflectivity,
                       Level2Product::HailSize> // FORK
   Level2ProductIterator;

enum class Level3ProductCategory
{
   Reflectivity,
   Velocity,
   StormRelativeVelocity,
   SpectrumWidth,
   DifferentialReflectivity,
   SpecificDifferentialPhase,
   CorrelationCoefficient,
   VerticallyIntegratedLiquid,
   EchoTops,
   HydrometeorClassification,
   PrecipitationAccumulation,
   Unknown
};
typedef util::Iterator<Level3ProductCategory,
                       Level3ProductCategory::Reflectivity,
                       Level3ProductCategory::PrecipitationAccumulation>
   Level3ProductCategoryIterator;

typedef std::unordered_map<
   common::Level3ProductCategory,
   std::unordered_map<std::string, std::vector<std::string>>>
   Level3ProductCategoryMap;

const std::string& GetRadarProductGroupName(RadarProductGroup group);
RadarProductGroup  GetRadarProductGroup(const std::string& name);

const std::string& GetLevel2Name(Level2Product product);
const std::string& GetLevel2Description(Level2Product product);
const std::string& GetLevel2Palette(Level2Product product);
Level2Product      GetLevel2Product(const std::string& name);

// FORK: Products the user wrote. Each has a slot, named "USR1" and so on.
inline constexpr std::size_t kCustomSlots_ =
   static_cast<std::size_t>(Level2Product::CustomLast) -
   static_cast<std::size_t>(Level2Product::Custom) + 1;

/** Empty for any other product. */
std::optional<std::size_t> GetCustomSlot(Level2Product product);
Level2Product              GetCustomProduct(std::size_t slot);

const std::string& GetLevel3CategoryName(Level3ProductCategory category);
const std::string& GetLevel3CategoryDescription(Level3ProductCategory category);
std::string
GetLevel3CategoryDefaultProduct(Level3ProductCategory           category,
                                const Level3ProductCategoryMap& categoryMap);
Level3ProductCategory GetLevel3Category(const std::string& categoryName);
Level3ProductCategory
GetLevel3CategoryByProduct(const std::string& productName);
Level3ProductCategory GetLevel3CategoryByAwipsId(const std::string& awipsId);
const std::string&    GetLevel3Palette(int16_t productCode);

std::string        GetLevel3ProductByAwipsId(const std::string& awipsId);
const std::string& GetLevel3ProductDescription(const std::string& productName);
int16_t            GetLevel3ProductCodeByAwipsId(const std::string& awipsId);
int16_t GetLevel3ProductCodeByProduct(const std::string& productName);
const std::vector<std::string>&
GetLevel3ProductsByCategory(Level3ProductCategory category);
const std::vector<std::string>&
GetLevel3AwipsIdsByProduct(const std::string& productName);

inline constexpr size_t kLevel3ProductMaxTilts = 9;

} // namespace common
} // namespace scwx
