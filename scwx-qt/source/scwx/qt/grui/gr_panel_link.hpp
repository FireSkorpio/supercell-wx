#pragma once

#include <scwx/qt/grui/gr_products.hpp>

#include <optional>
#include <string>
#include <vector>

namespace scwx::qt::grui
{

struct MainUiHost;

/**
 * Elevation angle of a Level 3 product, read from its name. Empty for products
 * without tilts, and for terminal radars, whose angles differ by site.
 */
std::optional<float> GetLevel3TiltAngle(const std::string& awipsId);

/** Level 2 angle, or the one of the Level 3 product. */
std::optional<float> GetTiltAngle(const Tilt& tilt);

/** The tilt that is closest to another one, or null if they cannot be compared.
 */
const Tilt* FindClosestTilt(const std::vector<Tilt>& tilts, const Tilt& target);

/**
 * Keeps the panels alike while "Link panels" is on. Each panel keeps its own
 * product. Only panels that also move together are linked.
 */
class PanelLink
{
public:
   explicit PanelLink(const MainUiHost& host) : host_ {host} {}
   ~PanelLink() = default;

   PanelLink(const PanelLink&)            = delete;
   PanelLink& operator=(const PanelLink&) = delete;
   PanelLink(PanelLink&&)                 = delete;
   PanelLink& operator=(PanelLink&&)      = delete;

   [[nodiscard]] static bool enabled();

   /** Brings the other panels in line with the active one. */
   void MirrorAll() const;
   /** Smoothing, threshold and map style. */
   void MirrorDisplay() const;
   void MirrorTilt(const Tilt& tilt) const;

   /** The tilt the panels share, for a panel that is about to change product.
    */
   [[nodiscard]] std::optional<Tilt> GetSharedTilt(map::MapWidget& map) const;

   /** Puts one panel on a tilt, or on the closest one it has. */
   void SelectTilt(map::MapWidget& map, const Tilt& tilt) const;

private:
   [[nodiscard]] std::vector<map::MapWidget*> GetOthers() const;

   const MainUiHost& host_;
};

} // namespace scwx::qt::grui
