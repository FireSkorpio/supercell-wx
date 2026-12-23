#pragma once

#include <scwx/qt/map/draw_layer.hpp>

#include <memory>
#include <string>

namespace scwx::qt::grui
{

/**
 * Local Storm Reports of the Weather Service on one map panel.
 */
class ReportLayer : public map::DrawLayer
{
   Q_DISABLE_COPY_MOVE(ReportLayer)

public:
   static const std::string kLayerId_;

   explicit ReportLayer(const std::shared_ptr<gl::GlContext>& glContext);
   ~ReportLayer() override;

   void Initialize(const std::shared_ptr<map::MapContext>& mapContext) override;
   void Render(const std::shared_ptr<map::MapContext>& mapContext,
               const QMapLibre::CustomLayerRenderParameters&) override;
   void Deinitialize() override;

   bool
   RunMousePicking(const std::shared_ptr<map::MapContext>&       mapContext,
                   const QMapLibre::CustomLayerRenderParameters& params,
                   const QPointF&                                mouseLocalPos,
                   const QPointF&                                mouseGlobalPos,
                   const glm::vec2&                              mouseCoords,
                   const common::Coordinate&                     mouseGeoCoords,
                   std::shared_ptr<types::EventHandler>& eventHandler) override;

private:
   class Impl;
   std::unique_ptr<Impl> p;
};

} // namespace scwx::qt::grui
