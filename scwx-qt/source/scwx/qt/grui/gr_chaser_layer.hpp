#pragma once

#include <scwx/qt/map/draw_layer.hpp>

#include <memory>
#include <string>

namespace scwx::qt::grui
{

/**
 * Chasers, their trails and Spotter Network storm reports on one map panel.
 */
class ChaserLayer : public map::DrawLayer
{
   Q_DISABLE_COPY_MOVE(ChaserLayer)

public:
   static const std::string kLayerId_;

   explicit ChaserLayer(const std::shared_ptr<gl::GlContext>& glContext);
   ~ChaserLayer() override;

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
