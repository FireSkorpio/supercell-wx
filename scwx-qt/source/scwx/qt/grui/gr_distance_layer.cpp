#include <scwx/qt/grui/gr_distance_layer.hpp>
#include <scwx/qt/grui/gr_distance_tool.hpp>
#include <scwx/qt/grui/gr_map_projection.hpp>
#include <scwx/qt/grui/gr_storm_manager.hpp>
#include <scwx/qt/settings/unit_settings.hpp>
#include <scwx/qt/types/unit_types.hpp>
#include <scwx/qt/util/tooltip.hpp>
#include <scwx/util/logger.hpp>

#include <algorithm>

#include <imgui.h>
#include <QApplication>
#include <QKeyEvent>
#include <QMapLibre/Map>
#include <QMouseEvent>
#include <QPointer>
#include <QWidget>

namespace scwx::qt::grui
{

static const std::string logPrefix_ = "scwx::qt::grui::gr_distance_layer";
static const auto        logger_    = scwx::util::Logger::Create(logPrefix_);

const std::string DistanceLayer::kLayerId_ {"scwx.fork.distance"};

class DistanceLayer::Impl
{
public:
   void UpdateCursor();
   bool HandleMouse(QMouseEvent* event);
   [[nodiscard]] std::optional<common::Coordinate>
   GetPlace(const QPointF& position) const;

   std::shared_ptr<DistanceTool> tool_ {DistanceTool::Instance()};
   std::shared_ptr<StormManager> stormManager_ {StormManager::Instance()};

   std::weak_ptr<QMapLibre::Map> map_ {};
   QPointer<QWidget>             widget_ {};
   QPointF                       pressed_ {};
   bool                          crossCursor_ {false};
   MapProjection                 projection_ {};
};

DistanceLayer::DistanceLayer(const std::shared_ptr<gl::GlContext>& glContext) :
    DrawLayer(glContext, "DistanceLayer"), p(std::make_unique<Impl>())
{
   connect(p->tool_.get(),
           &DistanceTool::Changed,
           this,
           [this]()
           {
              p->UpdateCursor();
              Q_EMIT NeedsRendering();
           });
}

DistanceLayer::~DistanceLayer() = default;

void DistanceLayer::Initialize(
   const std::shared_ptr<map::MapContext>& mapContext)
{
   DrawLayer::Initialize(mapContext);

   p->map_    = mapContext->map();
   p->widget_ = mapContext->widget();
   if (p->widget_ != nullptr)
   {
      p->widget_->installEventFilter(this);
   }
   p->UpdateCursor();
}

void DistanceLayer::Deinitialize()
{
   if (p->widget_ != nullptr)
   {
      p->widget_->removeEventFilter(this);
   }
   DrawLayer::Deinitialize();
}

void DistanceLayer::Impl::UpdateCursor()
{
   if (widget_ == nullptr || crossCursor_ == tool_->enabled())
   {
      return;
   }
   crossCursor_ = tool_->enabled();
   if (crossCursor_)
   {
      widget_->setCursor(Qt::CrossCursor);
   }
   else
   {
      widget_->unsetCursor();
   }
}

std::optional<common::Coordinate>
DistanceLayer::Impl::GetPlace(const QPointF& position) const
{
   const auto map = map_.lock();
   if (map == nullptr)
   {
      return std::nullopt;
   }
   const auto place = map->coordinateForPixel(position);
   return common::Coordinate {place.first, place.second};
}

bool DistanceLayer::Impl::HandleMouse(QMouseEvent* event)
{
   const auto place = GetPlace(event->position());
   if (!place.has_value())
   {
      return false;
   }

   switch (event->type())
   {
   case QEvent::Type::MouseButtonPress:
   case QEvent::Type::MouseButtonDblClick:
      // Ctrl still moves the map, and picking a point for the Intercept window
      // still works
      if (event->button() != Qt::MouseButton::LeftButton ||
          event->modifiers().testFlag(Qt::ControlModifier) ||
          stormManager_->pick_mode() != PickMode::None)
      {
         return false;
      }
      pressed_ = event->position();
      tool_->Start(*place);
      return true;

   case QEvent::Type::MouseMove:
      if (!tool_->dragging() ||
          !event->buttons().testFlag(Qt::MouseButton::LeftButton))
      {
         return false;
      }
      if (tool_->line().has_value() ||
          (event->position() - pressed_).manhattanLength() >=
             QApplication::startDragDistance())
      {
         tool_->Drag(*place);
      }
      {
         // Without buttons, so that the map does not move, but the values under
         // the cursor keep up
         QMouseEvent hover {QEvent::Type::MouseMove,
                            event->position(),
                            event->globalPosition(),
                            Qt::MouseButton::NoButton,
                            Qt::MouseButton::NoButton,
                            event->modifiers()};
         QCoreApplication::sendEvent(widget_, &hover);
      }
      return true;

   case QEvent::Type::MouseButtonRelease:
      if (!tool_->dragging() || event->button() != Qt::MouseButton::LeftButton)
      {
         return false;
      }
      tool_->Finish();
      return true;

   default:
      return false;
   }
}

bool DistanceLayer::eventFilter(QObject* object, QEvent* event)
{
   if (p->tool_->enabled() && object == p->widget_)
   {
      switch (event->type())
      {
      case QEvent::Type::MouseButtonPress:
      case QEvent::Type::MouseButtonDblClick:
      case QEvent::Type::MouseMove:
      case QEvent::Type::MouseButtonRelease:
         if (p->HandleMouse(static_cast<QMouseEvent*>(event)))
         {
            return true;
         }
         break;

      case QEvent::Type::KeyPress:
         if (static_cast<QKeyEvent*>(event)->key() == Qt::Key::Key_Escape)
         {
            p->tool_->SetEnabled(false);
            return true;
         }
         break;

      default:
         break;
      }
   }
   return DrawLayer::eventFilter(object, event);
}

void DistanceLayer::Render(
   const std::shared_ptr<map::MapContext>&       mapContext,
   const QMapLibre::CustomLayerRenderParameters& params)
{
   static constexpr ImU32 kColor_      = IM_COL32(255, 255, 255, 255);
   static constexpr ImU32 kEdge_       = IM_COL32(0, 0, 0, 230);
   static constexpr ImU32 kBackground_ = IM_COL32(13, 17, 23, 225);
   static constexpr float kRadius_     = 3.5f;
   static constexpr float kOffset_     = 14.0f;
   static constexpr float kPadding_    = 5.0f;

   const auto line = p->tool_->line();
   if (!line.has_value())
   {
      return;
   }

   p->projection_.Update(params);
   const ImVec2 start = p->projection_.Project(line->start_);
   const ImVec2 end   = p->projection_.Project(line->end_);

   ImGuiFrameStart(mapContext);
   ImDrawList* drawList = ImGui::GetBackgroundDrawList();

   drawList->AddLine(start, end, kEdge_, 4.5f);
   drawList->AddLine(start, end, kColor_, 2.0f);
   for (const ImVec2& point : {start, end})
   {
      drawList->AddCircleFilled(point, kRadius_ + 1.5f, kEdge_);
      drawList->AddCircleFilled(point, kRadius_, kColor_);
   }

   const bool metric =
      types::GetDistanceUnitsFromName(settings::UnitSettings::Instance()
                                         .distance_units()
                                         .GetValue()) ==
      types::DistanceUnits::Kilometers;
   const std::string text = GetDistanceText(*line, metric);
   const ImVec2      size = ImGui::CalcTextSize(text.c_str());

   // Next to the end, or the middle on a panel that does not reach the end
   ImVec2 anchor = end;
   if (!p->projection_.IsOnScreen(end, 0.0f))
   {
      anchor = {(start.x + end.x) * 0.5f, (start.y + end.y) * 0.5f};
   }
   if (p->projection_.IsOnScreen(anchor, 0.0f))
   {
      const float right =
         static_cast<float>(params.width) - size.x - kPadding_ * 2.0f;
      const float bottom =
         static_cast<float>(params.height) - size.y - kPadding_ * 2.0f;
      // On the side the line does not come from
      const float x = (end.x >= start.x) ?
                         anchor.x + kOffset_ :
                         anchor.x - kOffset_ - size.x - kPadding_ * 2.0f;
      const float y = (end.y >= start.y) ?
                         anchor.y + kOffset_ :
                         anchor.y - kOffset_ - size.y - kPadding_ * 2.0f;
      const ImVec2 corner {std::clamp(x, 0.0f, std::max(right, 0.0f)),
                           std::clamp(y, 0.0f, std::max(bottom, 0.0f))};

      drawList->AddRectFilled(corner,
                              {corner.x + size.x + kPadding_ * 2.0f,
                               corner.y + size.y + kPadding_ * 2.0f},
                              kBackground_,
                              3.0f);
      drawList->AddText({corner.x + kPadding_, corner.y + kPadding_},
                        kColor_,
                        text.c_str());
   }

   ImGuiFrameEnd();
   SCWX_GL_CHECK_ERROR();
}

bool DistanceLayer::RunMousePicking(
   const std::shared_ptr<map::MapContext>& /* mapContext */,
   const QMapLibre::CustomLayerRenderParameters& /* params */,
   const QPointF& /* mouseLocalPos */,
   const QPointF& /* mouseGlobalPos */,
   const glm::vec2& /* mouseCoords */,
   const common::Coordinate& /* mouseGeoCoords */,
   std::shared_ptr<types::EventHandler>& /* eventHandler */)
{
   // Nothing pops up while drawing the line
   if (p->tool_->dragging())
   {
      util::tooltip::Hide();
      return true;
   }
   return false;
}

} // namespace scwx::qt::grui
