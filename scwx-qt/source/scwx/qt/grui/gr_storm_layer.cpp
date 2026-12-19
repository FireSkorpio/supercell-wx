#include <scwx/qt/grui/gr_storm_layer.hpp>
#include <scwx/qt/grui/gr_map_projection.hpp>
#include <scwx/qt/grui/gr_storm_manager.hpp>
#include <scwx/qt/types/event_types.hpp>
#include <scwx/qt/util/tooltip.hpp>
#include <scwx/util/logger.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>

#include <imgui.h>
#include <QMouseEvent>

namespace scwx::qt::grui
{

static const std::string logPrefix_ = "scwx::qt::grui::gr_storm_layer";
static const auto        logger_    = scwx::util::Logger::Create(logPrefix_);

const std::string StormLayer::kLayerId_ {"scwx.fork.storms"};

static constexpr ImU32 kBlack_     = IM_COL32(0, 0, 0, 230);
static constexpr ImU32 kWhite_     = IM_COL32(255, 255, 255, 255);
static constexpr ImU32 kStorm_     = IM_COL32(255, 168, 64, 255);
static constexpr ImU32 kIntercept_ = IM_COL32(120, 255, 130, 255);
static constexpr ImU32 kRotation_  = IM_COL32(255, 80, 80, 255);

static constexpr float kCellRadius_     = 5.0f;
static constexpr float kSelectedRadius_ = 9.0f;

struct StormSpot
{
   ImVec2      position_ {};
   std::string id_ {};
};

class StormLayer::Impl
{
public:
   void DrawCells(ImDrawList* drawList);
   void DrawTarget(ImDrawList* drawList) const;
   void DrawIntercept(ImDrawList* drawList) const;

   static void
   DrawLine(ImDrawList* drawList, const ImVec2& a, const ImVec2& b, ImU32 color);

   std::shared_ptr<StormManager> stormManager_ {StormManager::Instance()};

   MapProjection          projection_ {};
   std::vector<StormSpot> spots_ {};

   common::Coordinate mousePlace_ {};
   std::string        handlerId_ {};

   // The map keeps only a weak reference to the one in use
   std::shared_ptr<types::EventHandler> selectHandler_ {};
   std::shared_ptr<types::EventHandler> pickHandler_ {};
};

StormLayer::StormLayer(const std::shared_ptr<gl::GlContext>& glContext) :
    DrawLayer(glContext, "StormLayer"), p(std::make_unique<Impl>())
{
   connect(p->stormManager_.get(),
           &StormManager::Updated,
           this,
           [this]() { Q_EMIT NeedsRendering(); });
}

StormLayer::~StormLayer() = default;

void StormLayer::Initialize(const std::shared_ptr<map::MapContext>& mapContext)
{
   logger_->debug("Initialize()");
   DrawLayer::Initialize(mapContext);
}

void StormLayer::Deinitialize()
{
   logger_->debug("Deinitialize()");
   p->spots_.clear();
   DrawLayer::Deinitialize();
}

void StormLayer::Render(const std::shared_ptr<map::MapContext>& mapContext,
                        const QMapLibre::CustomLayerRenderParameters& params)
{
   p->spots_.clear();

   if (!p->stormManager_->window_open() &&
       !p->stormManager_->GetTarget().has_value())
   {
      return;
   }

   p->projection_.Update(params);

   ImGuiFrameStart(mapContext);
   ImDrawList* drawList = ImGui::GetBackgroundDrawList();

   if (p->stormManager_->window_open())
   {
      p->DrawCells(drawList);
   }
   p->DrawTarget(drawList);
   p->DrawIntercept(drawList);

   ImGuiFrameEnd();

   SCWX_GL_CHECK_ERROR();
}

void StormLayer::Impl::DrawLine(ImDrawList*   drawList,
                                const ImVec2& a,
                                const ImVec2& b,
                                ImU32         color)
{
   drawList->AddLine(a, b, kBlack_, 5.0f);
   drawList->AddLine(a, b, color, 2.0f);
}

void StormLayer::Impl::DrawCells(ImDrawList* drawList)
{
   static constexpr float kLabelMargin_ = 60.0f;

   const auto target = stormManager_->GetTarget();

   for (const storm::StormCell& cell : stormManager_->cells())
   {
      const ImVec2 point = projection_.Project(cell.position_);
      if (!projection_.IsOnScreen(point, kLabelMargin_))
      {
         continue;
      }
      spots_.push_back({point, cell.id_});

      // The selected one is drawn where it is now
      if (target.has_value() && target->name_ == cell.id_)
      {
         continue;
      }

      const ImU32 color = cell.rotation_.has_value() ? kRotation_ : kStorm_;
      drawList->AddCircle(point, kCellRadius_, kBlack_, 0, 4.5f);
      drawList->AddCircle(point, kCellRadius_, color, 0, 2.0f);
      DrawShadowedText(drawList,
                       {point.x + kCellRadius_ + 4.0f,
                        point.y - ImGui::GetFontSize() * 0.5f},
                       kWhite_,
                       cell.id_.c_str());
   }
}

void StormLayer::Impl::DrawTarget(ImDrawList* drawList) const
{
   const auto target = stormManager_->GetTarget();
   if (!target.has_value())
   {
      return;
   }

   const ImVec2 point = projection_.Project(target->position_);

   if (target->motion_.has_value())
   {
      // Where it is expected every 15 minutes, for an hour
      static constexpr int   kSteps_       = 4;
      static constexpr float kStepMinutes_ = 15.0f;
      static constexpr float kTick_        = 6.0f;

      const auto [dx, dy] =
         projection_.GetDirection(target->motion_->headingDegrees_);
      ImVec2 last = point;
      for (int step = 1; step <= kSteps_; ++step)
      {
         const double minutes = step * kStepMinutes_;
         const ImVec2 next    = projection_.Project(
            storm::MoveAlong(target->position_, *target->motion_, minutes));
         DrawLine(drawList, last, next, kStorm_);
         DrawLine(drawList,
                  {next.x - dy * kTick_, next.y + dx * kTick_},
                  {next.x + dy * kTick_, next.y - dx * kTick_},
                  kStorm_);

         // Leave out times that would cover each other
         static constexpr float kRoomForText_ = 34.0f;
         if (std::hypot(next.x - last.x, next.y - last.y) > kRoomForText_ ||
             step == kSteps_)
         {
            DrawShadowedText(
               drawList,
               {next.x + dy * kTick_ + 5.0f, next.y - dx * kTick_ + 3.0f},
               kStorm_,
               stormManager_->GetClockText(minutes).toStdString().c_str());
         }
         last = next;
      }
   }

   drawList->AddCircle(point, kSelectedRadius_, kBlack_, 0, 6.0f);
   drawList->AddCircle(point, kSelectedRadius_, kStorm_, 0, 3.0f);
   drawList->AddCircleFilled(point, 2.5f, kStorm_);

   if (!target->atRotation_ && target->cell_.has_value() &&
       target->cell_->rotation_.has_value() && target->motion_.has_value())
   {
      // Moves along with the storm
      const auto&  rotation = *target->cell_->rotation_;
      const ImVec2 now      = projection_.Project(storm::MoveAlong(
         rotation.position_,
         *target->motion_,
         std::chrono::duration<double, std::ratio<60>>(
            stormManager_->GetTime() - rotation.time_)
            .count()));
      drawList->AddCircle(now, 4.0f, kBlack_, 0, 4.5f);
      drawList->AddCircle(now, 4.0f, kRotation_, 0, 2.0f);
   }

   if (!target->name_.empty())
   {
      DrawShadowedText(drawList,
                       {point.x - kSelectedRadius_,
                        point.y - kSelectedRadius_ -
                           ImGui::GetFontSize() - 3.0f},
                       kWhite_,
                       target->name_.c_str());
   }
}

void StormLayer::Impl::DrawIntercept(ImDrawList* drawList) const
{
   const auto start     = stormManager_->GetStart();
   const auto intercept = stormManager_->GetIntercept();
   if (!start.has_value())
   {
      return;
   }

   static constexpr float kSize_ = 8.0f;

   const ImVec2 from     = projection_.Project(start->position_);
   const auto   drawFrom = [&]()
   {
      if (stormManager_->has_start_point())
      {
         drawList->AddCircleFilled(from, 6.5f, kBlack_);
         drawList->AddCircleFilled(from, 5.0f, kIntercept_);
      }
   };
   if (!intercept.has_value())
   {
      drawFrom();
      return;
   }

   const ImVec2 to   = projection_.Project(intercept->point_);

   DrawLine(drawList, from, to, kIntercept_);
   drawFrom();

   const ImVec2 top {to.x, to.y - kSize_};
   const ImVec2 right {to.x + kSize_, to.y};
   const ImVec2 bottom {to.x, to.y + kSize_};
   const ImVec2 left {to.x - kSize_, to.y};
   drawList->AddQuad(top, right, bottom, left, kBlack_, 5.0f);
   drawList->AddQuadFilled(top, right, bottom, left, kIntercept_);

   DrawShadowedText(
      drawList,
      {to.x + kSize_ + 4.0f, to.y - ImGui::GetFontSize() - 2.0f},
      kIntercept_,
      stormManager_->GetClockText(intercept->driveMinutes_)
         .toStdString()
         .c_str());
}

bool StormLayer::RunMousePicking(
   const std::shared_ptr<map::MapContext>& /* mapContext */,
   const QMapLibre::CustomLayerRenderParameters& /* params */,
   const QPointF& mouseLocalPos,
   const QPointF& mouseGlobalPos,
   const glm::vec2& /* mouseCoords */,
   const common::Coordinate&             mouseGeoCoords,
   std::shared_ptr<types::EventHandler>& eventHandler)
{
   const auto isLeftClick = [](QEvent* event)
   {
      return event->type() == QEvent::Type::MouseButtonPress &&
             static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton;
   };

   p->mousePlace_ = mouseGeoCoords;

   if (p->stormManager_->pick_mode() != PickMode::None)
   {
      if (p->pickHandler_ == nullptr)
      {
         p->pickHandler_         = std::make_shared<types::EventHandler>();
         p->pickHandler_->event_ = [this, isLeftClick](QEvent* event)
         {
            if (isLeftClick(event) &&
                p->stormManager_->pick_mode() != PickMode::None)
            {
               p->stormManager_->Pick(p->mousePlace_);
            }
         };
      }
      util::tooltip::Show(p->stormManager_->GetStatusText().toStdString(),
                          mouseGlobalPos);
      eventHandler = p->pickHandler_;
      return true;
   }

   static constexpr float kReach_ = kCellRadius_ + 5.0f;

   const auto it =
      std::ranges::find_if(p->spots_,
                           [&](const StormSpot& spot)
                           {
                              return std::hypot(
                                        mouseLocalPos.x() - spot.position_.x,
                                        mouseLocalPos.y() - spot.position_.y) <=
                                     kReach_;
                           });
   if (it == p->spots_.cend())
   {
      return false;
   }

   const auto& cells = p->stormManager_->cells();
   const auto  cell =
      std::ranges::find(cells, it->id_, &storm::StormCell::id_);
   if (cell == cells.cend())
   {
      return false;
   }

   QString text = QObject::tr("Storm %1").arg(QString::fromStdString(cell->id_));
   text += QLatin1Char {'\n'} + (cell->motion_.has_value() ?
                                    GetStormMotionText(*cell->motion_) :
                                    QObject::tr("New, motion not known yet"));
   if (cell->maxDbz_.has_value())
   {
      text += QObject::tr("\n%1 dBZ max").arg(*cell->maxDbz_);
   }
   if (const QString rotation = GetRotationSummary(*cell); !rotation.isEmpty())
   {
      text += QObject::tr("\nRotation %1").arg(rotation);
   }
   if (const QString hail = GetHailSummary(*cell); !hail.isEmpty())
   {
      text += QObject::tr("\nHail %1").arg(hail);
   }
   util::tooltip::Show(text.toStdString(), mouseGlobalPos);

   if (p->selectHandler_ == nullptr || p->handlerId_ != it->id_)
   {
      p->handlerId_             = it->id_;
      p->selectHandler_         = std::make_shared<types::EventHandler>();
      p->selectHandler_->event_ = [stormManager = p->stormManager_,
                                   id           = it->id_,
                                   isLeftClick](QEvent* event)
      {
         if (isLeftClick(event))
         {
            stormManager->SelectStorm(id);
         }
      };
   }
   eventHandler = p->selectHandler_;
   return true;
}

} // namespace scwx::qt::grui
