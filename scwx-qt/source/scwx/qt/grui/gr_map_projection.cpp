#include <scwx/qt/grui/gr_map_projection.hpp>
#include <scwx/qt/util/maplibre.hpp>

#include <cmath>

#include <mbgl/util/constants.hpp>

namespace scwx::qt::grui
{

void MapProjection::Update(
   const QMapLibre::CustomLayerRenderParameters& params)
{
   mapCenter_ = util::maplibre::LatLongToScreenCoordinate(
      {params.latitude, params.longitude});
   mapScale_ = std::pow(2.0, params.zoom) * mbgl::util::tileSize_D /
               mbgl::util::DEGREES_MAX;
   bearingCos_ = std::cos(params.bearing * common::kDegreesToRadians);
   bearingSin_ = std::sin(params.bearing * common::kDegreesToRadians);
   halfWidth_  = static_cast<float>(params.width / 2.0);
   halfHeight_ = static_cast<float>(params.height / 2.0);
}

ImVec2 MapProjection::Project(const common::Coordinate& place) const
{
   const glm::vec2 point = util::maplibre::LatLongToScreenCoordinate(
                              {place.latitude_, place.longitude_}) -
                           mapCenter_;
   const double x = point.x * mapScale_;
   const double y = point.y * mapScale_;

   // The map counts up from the bottom, the screen down from the top
   return {halfWidth_ + static_cast<float>(x * bearingCos_ - y * bearingSin_),
           halfHeight_ - static_cast<float>(x * bearingSin_ + y * bearingCos_)};
}

ImVec2 MapProjection::GetDirection(double headingDegrees) const
{
   const double east  = std::sin(headingDegrees * common::kDegreesToRadians);
   const double north = std::cos(headingDegrees * common::kDegreesToRadians);

   return {static_cast<float>(east * bearingCos_ - north * bearingSin_),
           static_cast<float>(-(east * bearingSin_ + north * bearingCos_))};
}

bool MapProjection::IsOnScreen(const ImVec2& point, float margin) const
{
   return point.x > -margin && point.x < halfWidth_ * 2.0f + margin &&
          point.y > -margin && point.y < halfHeight_ * 2.0f + margin;
}

void DrawShadowedText(ImDrawList*   drawList,
                      const ImVec2& position,
                      ImU32         color,
                      const char*   text)
{
   static constexpr ImU32 kShadow_ = IM_COL32(0, 0, 0, 230);

   for (const ImVec2& offset : {ImVec2 {-1.0f, 0.0f},
                                ImVec2 {1.0f, 0.0f},
                                ImVec2 {0.0f, -1.0f},
                                ImVec2 {0.0f, 1.0f}})
   {
      drawList->AddText(
         {position.x + offset.x, position.y + offset.y}, kShadow_, text);
   }
   drawList->AddText(position, color, text);
}

} // namespace scwx::qt::grui
