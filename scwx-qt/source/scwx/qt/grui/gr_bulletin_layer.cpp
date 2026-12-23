#include <scwx/qt/grui/gr_bulletin_layer.hpp>
#include <scwx/qt/grui/gr_map_projection.hpp>
#include <scwx/qt/grui/gr_outlook_manager.hpp>
#include <scwx/qt/grui/gr_outlook_map.hpp>
#include <scwx/qt/grui/gr_settings.hpp>
#include <scwx/qt/util/tooltip.hpp>
#include <scwx/util/logger.hpp>
#include <scwx/util/time.hpp>

#include <algorithm>
#include <cmath>

#include <fmt/format.h>
#include <imgui.h>
#include <QColor>

namespace scwx::qt::grui
{

static const std::string logPrefix_ = "scwx::qt::grui::gr_bulletin_layer";
static const auto        logger_    = scwx::util::Logger::Create(logPrefix_);

const std::string BulletinLayer::kLayerId_ {"scwx.fork.bulletins"};

static constexpr float kWidth_      = 2.5f;
static constexpr float kEdgeWidth_  = 5.0f;
static constexpr float kHoverRange_ = 6.0f;

struct Outline
{
   std::vector<ImVec2>                      points_ {};
   std::shared_ptr<const outlook::Bulletin> bulletin_ {};
};

class BulletinLayer::Impl
{
public:
   std::shared_ptr<OutlookManager> manager_ {OutlookManager::Instance()};

   MapProjection        projection_ {};
   std::vector<Outline> outlines_ {};
};

BulletinLayer::BulletinLayer(const std::shared_ptr<gl::GlContext>& glContext) :
    DrawLayer(glContext, "BulletinLayer"), p(std::make_unique<Impl>())
{
   connect(p->manager_.get(),
           &OutlookManager::Changed,
           this,
           [this]() { Q_EMIT NeedsRendering(); });
}

BulletinLayer::~BulletinLayer() = default;

void BulletinLayer::Initialize(
   const std::shared_ptr<map::MapContext>& mapContext)
{
   DrawLayer::Initialize(mapContext);
}

void BulletinLayer::Deinitialize()
{
   p->outlines_.clear();
   DrawLayer::Deinitialize();
}

void BulletinLayer::Render(const std::shared_ptr<map::MapContext>& mapContext,
                           const QMapLibre::CustomLayerRenderParameters& params)
{
   p->outlines_.clear();

   const auto& settings    = GrSettings::Instance();
   const bool  watches     = settings.radar_watches().GetStagedOrValue();
   const bool  discussions = settings.radar_discussions().GetStagedOrValue();
   if (!watches && !discussions)
   {
      return;
   }

   p->projection_.Update(params);
   for (const auto& bulletin : p->manager_->GetBulletins())
   {
      const bool wanted = bulletin->type_ == outlook::BulletinType::Discussion ?
                             discussions :
                             watches;
      if (!wanted)
      {
         continue;
      }
      for (const outlook::Shape& shape : bulletin->shapes_)
      {
         for (const auto& ring : shape.rings_)
         {
            Outline outline {.bulletin_ = bulletin};
            outline.points_.reserve(ring.size());
            std::ranges::transform(ring,
                                   std::back_inserter(outline.points_),
                                   [this](const common::Coordinate& place)
                                   { return p->projection_.Project(place); });
            p->outlines_.push_back(std::move(outline));
         }
      }
   }
   if (p->outlines_.empty())
   {
      return;
   }

   ImGuiFrameStart(mapContext);
   ImDrawList* drawList = ImGui::GetBackgroundDrawList();
   for (const Outline& outline : p->outlines_)
   {
      const QColor color {GetBulletinColor(outline.bulletin_->type_)};
      const auto   count = static_cast<int>(outline.points_.size());
      drawList->AddPolyline(outline.points_.data(),
                            count,
                            IM_COL32(0, 0, 0, 190),
                            kEdgeWidth_,
                            ImDrawFlags_Closed);
      drawList->AddPolyline(
         outline.points_.data(),
         count,
         IM_COL32(color.red(), color.green(), color.blue(), 255),
         kWidth_,
         ImDrawFlags_Closed);
   }
   ImGuiFrameEnd();
   SCWX_GL_CHECK_ERROR();
}

static double
GetDistance(const QPointF& point, const ImVec2& begin, const ImVec2& end)
{
   const double dx     = end.x - begin.x;
   const double dy     = end.y - begin.y;
   const double length = dx * dx + dy * dy;
   const double along =
      length > 0.0 ?
         std::clamp(((point.x() - begin.x) * dx + (point.y() - begin.y) * dy) /
                       length,
                    0.0,
                    1.0) :
         0.0;
   return std::hypot(point.x() - begin.x - along * dx,
                     point.y() - begin.y - along * dy);
}

bool BulletinLayer::RunMousePicking(
   const std::shared_ptr<map::MapContext>& /* mapContext */,
   const QMapLibre::CustomLayerRenderParameters& /* params */,
   const QPointF& mouseLocalPos,
   const QPointF& mouseGlobalPos,
   const glm::vec2& /* mouseCoords */,
   const common::Coordinate& /* mouseGeoCoords */,
   std::shared_ptr<types::EventHandler>& /* eventHandler */)
{
   // Only the line. The inside belongs to what is on the radar.
   for (const Outline& outline : p->outlines_)
   {
      for (std::size_t i = 0; i < outline.points_.size(); ++i)
      {
         if (GetDistance(mouseLocalPos,
                         outline.points_[i],
                         outline.points_[(i + 1) % outline.points_.size()]) >
             kHoverRange_)
         {
            continue;
         }
         const outlook::Bulletin& bulletin = *outline.bulletin_;
         std::string              text =
            fmt::format("{}\nUntil {}",
                        outlook::GetBulletinName(bulletin),
                        scwx::util::TimeString(
                           bulletin.end_,
                           scwx::util::time::default_clock_format(),
                           scwx::util::time::current_time_zone(),
                           false));
         if (!bulletin.concerning_.empty())
         {
            text += "\n" + bulletin.concerning_;
         }
         // Qt could read it as HTML
         std::ranges::replace(text, '<', '(');
         std::ranges::replace(text, '>', ')');
         util::tooltip::Show(text, mouseGlobalPos);
         return true;
      }
   }
   return false;
}

} // namespace scwx::qt::grui
