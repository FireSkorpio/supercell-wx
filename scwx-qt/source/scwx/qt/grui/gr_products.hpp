#pragma once

#include <scwx/common/products.hpp>
#include <scwx/qt/map/map_widget.hpp>

#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace scwx::qt::grui
{

/**
 * One product in the GR-style menus and the Product/Tilt panel.
 *
 * level2_ is used when the radar has Level 2 data. level3_ is the matching
 * Level 3 category, or the only source for products such as SRV and KDP. A
 * product with neither is planned but not built yet, and is shown disabled.
 */
struct Product
{
   const char*                                label_;
   const char*                                name_;
   common::Level2Product                      level2_;
   std::optional<common::Level3ProductCategory> level3_;
   const char* description_; // For hovering

   [[nodiscard]] bool built() const;
};

struct ProductSelection
{
   common::RadarProductGroup group_ {common::RadarProductGroup::Unknown};
   std::string               name_ {};
};

struct Tilt
{
   std::string          label_ {};
   bool                 selected_ {false};
   std::optional<float> elevation_ {}; // Level 2
   std::string          awipsId_ {};   // Level 3
};

/** Every product, in the order used by the Product/Tilt panel. */
const std::vector<Product>& GetProducts();
const Product*              FindProduct(const std::string& label);

/** The product shown by a map, or null for one outside of the list. */
const Product* GetActiveProduct(const map::MapWidget& map);

/**
 * Finds what to load for a product on the map's radar site, or empty if the
 * site does not have it.
 */
std::optional<ProductSelection> ResolveProduct(map::MapWidget& map,
                                               const Product&  product);

/**
 * Level 3 products of one kind, lowest tilt first. When two products have the
 * same tilt, only the better one is listed.
 */
std::vector<std::string> MergeLevel3Tilts(
   common::Level3ProductCategory                                    category,
   const std::unordered_map<std::string, std::vector<std::string>>& available);

/** Whether the radar of a map has the data for custom products. */
bool CanShowCustomProducts(const map::MapWidget* map);

/** The tilts available for the product shown by a map. */
std::vector<Tilt> GetTilts(map::MapWidget& map);

} // namespace scwx::qt::grui
