#pragma once

#include <scwx/common/geographic.hpp>

#include <imgui.h>
#include <glm/glm.hpp>
#include <QMapLibre/Types>

namespace scwx::qt::grui
{

/** Turns places into points on one map panel, for drawing with ImGui. */
class MapProjection
{
public:
   void Update(const QMapLibre::CustomLayerRenderParameters& params);

   [[nodiscard]] ImVec2 Project(const common::Coordinate& place) const;

   /** Screen direction for a compass direction, one pixel long. */
   [[nodiscard]] ImVec2 GetDirection(double headingDegrees) const;

   [[nodiscard]] bool IsOnScreen(const ImVec2& point, float margin) const;

private:
   glm::vec2 mapCenter_ {};
   double    mapScale_ {1.0};
   double    bearingCos_ {1.0};
   double    bearingSin_ {0.0};
   float     halfWidth_ {};
   float     halfHeight_ {};
};

/** Text with a dark edge, readable over any radar color. */
void DrawShadowedText(ImDrawList*   drawList,
                      const ImVec2& position,
                      ImU32         color,
                      const char*   text);

} // namespace scwx::qt::grui
