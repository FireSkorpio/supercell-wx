#pragma once

#include <scwx/qt/map/draw_layer.hpp>

#include <memory>
#include <string>

namespace scwx::qt::grui
{

/**
 * The line of the distance tool on one map panel, and the mouse for it.
 */
class DistanceLayer : public map::DrawLayer
{
   Q_DISABLE_COPY_MOVE(DistanceLayer)

public:
   static const std::string kLayerId_;

   explicit DistanceLayer(const std::shared_ptr<gl::GlContext>& glContext);
   ~DistanceLayer() override;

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

protected:
   bool eventFilter(QObject* object, QEvent* event) override;

private:
   class Impl;
   std::unique_ptr<Impl> p;
};

} // namespace scwx::qt::grui
