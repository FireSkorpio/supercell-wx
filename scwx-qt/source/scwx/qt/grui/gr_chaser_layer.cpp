#include <scwx/qt/grui/gr_chaser_layer.hpp>
#include <scwx/qt/grui/gr_chaser_manager.hpp>
#include <scwx/qt/grui/gr_settings.hpp>
#include <scwx/qt/manager/timeline_manager.hpp>
#include <scwx/qt/types/event_types.hpp>
#include <scwx/qt/util/maplibre.hpp>
#include <scwx/qt/util/tooltip.hpp>
#include <scwx/util/logger.hpp>
#include <scwx/util/time.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <unordered_map>

#include <fmt/format.h>
#include <imgui.h>
#include <mbgl/util/constants.hpp>
#include <QMouseEvent>

namespace scwx::qt::grui
{

static const std::string logPrefix_ = "scwx::qt::grui::gr_chaser_layer";
static const auto        logger_    = scwx::util::Logger::Create(logPrefix_);

const std::string ChaserLayer::kLayerId_ {"scwx.fork.chasers"};

static constexpr ImU32 kTeamColor_      = IM_COL32(0, 229, 255, 255);
static constexpr ImU32 kOtherColor_     = IM_COL32(190, 200, 212, 235);
static constexpr ImU32 kOtherDimColor_  = IM_COL32(150, 160, 172, 160);
static constexpr ImU32 kStaleColor_     = IM_COL32(245, 197, 66, 255);
static constexpr ImU32 kOutlineColor_   = IM_COL32(0, 0, 0, 230);
static constexpr ImU32 kDimOutline_     = IM_COL32(0, 0, 0, 130);
static constexpr ImU32 kWhite_          = IM_COL32(255, 255, 255, 255);
static constexpr ImU32 kTrailOutline_   = IM_COL32(0, 0, 0, 225);

static constexpr float kTeamRadius_  = 6.0f;
static constexpr float kOtherRadius_ = 3.5f;

struct ReportStyle
{
   const char* letter_;
   ImU32       color_;
   ImU32       textColor_;
};

static const ReportStyle& GetReportStyle(spotter::ReportType type)
{
   static constexpr ImU32 kBlack_ = IM_COL32(0, 0, 0, 255);

   static const std::unordered_map<spotter::ReportType, ReportStyle> kStyles_ {
      {spotter::ReportType::Tornado, {"T", IM_COL32(255, 64, 64, 255), kWhite_}},
      {spotter::ReportType::FunnelCloud,
       {"F", IM_COL32(255, 122, 217, 255), kBlack_}},
      {spotter::ReportType::WallCloud,
       {"R", IM_COL32(255, 154, 60, 255), kBlack_}},
      {spotter::ReportType::Hail, {"H", IM_COL32(74, 222, 128, 255), kBlack_}},
      {spotter::ReportType::Wind, {"W", IM_COL32(96, 165, 250, 255), kBlack_}},
      {spotter::ReportType::Flood, {"FL", IM_COL32(45, 190, 170, 255), kBlack_}},
      {spotter::ReportType::FlashFlood,
       {"FF", IM_COL32(45, 190, 170, 255), kBlack_}},
      {spotter::ReportType::Other, {"D", IM_COL32(225, 225, 225, 255), kBlack_}}};

   return kStyles_.at(type);
}

/** Something on the screen that can be pointed at. */
struct Target
{
   ImVec2      position_ {};
   float       radius_ {};
   bool        isReport_ {false};
   std::string id_ {}; // Spotter or report number
};

class ChaserLayer::Impl
{
public:
   explicit Impl(ChaserLayer* self) : self_ {self} {}

   void UpdateProjection(const QMapLibre::CustomLayerRenderParameters& params);
   [[nodiscard]] ImVec2 Project(double latitude, double longitude) const;
   [[nodiscard]] bool   IsOnScreen(const ImVec2& point, float margin) const;

   void DrawChaser(ImDrawList*            drawList,
                   const spotter::Chaser& chaser,
                   bool                   onTeam,
                   bool                   dim);
   void DrawTrail(ImDrawList* drawList, const spotter::Chaser& chaser) const;
   void DrawReport(ImDrawList* drawList, const spotter::Report& report);

   static void DrawShadowedText(ImDrawList*        drawList,
                                const ImVec2&      position,
                                ImU32              color,
                                const std::string& text);

   [[nodiscard]] std::string GetHoverText(const Target& target) const;
   [[nodiscard]] bool        IsArchive() const;

   ChaserLayer* self_;

   std::shared_ptr<ChaserManager> chaserManager_ {ChaserManager::Instance()};
   std::shared_ptr<manager::TimelineManager> timelineManager_ {
      manager::TimelineManager::Instance()};

   glm::vec2 mapCenter_ {};
   double    mapScale_ {1.0};
   double    bearingCos_ {1.0};
   double    bearingSin_ {0.0};
   float     halfWidth_ {};
   float     halfHeight_ {};

   std::vector<Target> targets_ {}; // In drawing order

   // The map keeps only a weak reference to the one in use
   std::string                          handlerMarker_ {};
   std::shared_ptr<types::EventHandler> handler_ {};
};

ChaserLayer::ChaserLayer(const std::shared_ptr<gl::GlContext>& glContext) :
    DrawLayer(glContext, "ChaserLayer"), p(std::make_unique<Impl>(this))
{
   connect(p->chaserManager_.get(),
           &ChaserManager::Updated,
           this,
           [this]() { Q_EMIT NeedsRendering(); });
}

ChaserLayer::~ChaserLayer() = default;

void ChaserLayer::Initialize(const std::shared_ptr<map::MapContext>& mapContext)
{
   logger_->debug("Initialize()");
   DrawLayer::Initialize(mapContext);
}

void ChaserLayer::Deinitialize()
{
   logger_->debug("Deinitialize()");
   p->targets_.clear();
   DrawLayer::Deinitialize();
}

void ChaserLayer::Impl::UpdateProjection(
   const QMapLibre::CustomLayerRenderParameters& params)
{
   static constexpr double kRadians_ = std::numbers::pi / 180.0;

   mapCenter_ = util::maplibre::LatLongToScreenCoordinate(
      {params.latitude, params.longitude});
   mapScale_ = std::pow(2.0, params.zoom) * mbgl::util::tileSize_D /
               mbgl::util::DEGREES_MAX;
   bearingCos_ = std::cos(params.bearing * kRadians_);
   bearingSin_ = std::sin(params.bearing * kRadians_);
   halfWidth_  = static_cast<float>(params.width / 2.0);
   halfHeight_ = static_cast<float>(params.height / 2.0);
}

ImVec2 ChaserLayer::Impl::Project(double latitude, double longitude) const
{
   const glm::vec2 point =
      util::maplibre::LatLongToScreenCoordinate({latitude, longitude}) -
      mapCenter_;
   const double x = point.x * mapScale_;
   const double y = point.y * mapScale_;

   // The map counts up from the bottom, the screen down from the top
   return {halfWidth_ + static_cast<float>(x * bearingCos_ - y * bearingSin_),
           halfHeight_ - static_cast<float>(x * bearingSin_ + y * bearingCos_)};
}

bool ChaserLayer::Impl::IsOnScreen(const ImVec2& point, float margin) const
{
   return point.x > -margin && point.x < halfWidth_ * 2.0f + margin &&
          point.y > -margin && point.y < halfHeight_ * 2.0f + margin;
}

bool ChaserLayer::Impl::IsArchive() const
{
   // Where chasers are now says nothing about an old event
   const auto selectedTime = timelineManager_->GetSelectedTime();

   return selectedTime != std::chrono::system_clock::time_point {} &&
          scwx::util::time::now() - selectedTime >
             spotter::SpotterTracker::kTrackLength_;
}

void ChaserLayer::Render(const std::shared_ptr<map::MapContext>& mapContext,
                         const QMapLibre::CustomLayerRenderParameters& params)
{
   const auto& grSettings = GrSettings::Instance();

   p->targets_.clear();

   if (!grSettings.chasers_enabled().GetStagedOrValue() || p->IsArchive())
   {
      return;
   }

   p->UpdateProjection(params);

   ImGuiFrameStart(mapContext);

   ImDrawList* drawList = ImGui::GetBackgroundDrawList();

   if (grSettings.chaser_reports().GetStagedOrValue())
   {
      for (const spotter::Report& report : p->chaserManager_->reports())
      {
         p->DrawReport(drawList, report);
      }
   }

   const OtherChasers others   = ChaserManager::GetOtherChasers();
   const std::string& followed = p->chaserManager_->followed();
   const std::string& selected = p->chaserManager_->selected();

   const spotter::Chaser*              followedChaser = nullptr;
   std::vector<const spotter::Chaser*> team {};

   for (const auto& [marker, chaser] : p->chaserManager_->chasers())
   {
      if (marker == followed)
      {
         followedChaser = &chaser;
      }
      else if (p->chaserManager_->IsOnTeam(marker))
      {
         team.push_back(&chaser);
      }
      else if (marker == selected)
      {
         p->DrawChaser(drawList, chaser, false, false);
      }
      else if (others != OtherChasers::Hide)
      {
         p->DrawChaser(drawList, chaser, false, others == OtherChasers::Dim);
      }
   }

   // The team goes on top, and the followed chaser on top of that
   if (followedChaser != nullptr)
   {
      team.push_back(followedChaser);
   }
   if (grSettings.chaser_trails().GetStagedOrValue())
   {
      for (const spotter::Chaser* chaser : team)
      {
         p->DrawTrail(drawList, *chaser);
      }
   }
   for (const spotter::Chaser* chaser : team)
   {
      p->DrawChaser(drawList, *chaser, true, false);
   }

   ImGuiFrameEnd();

   SCWX_GL_CHECK_ERROR();
}

void ChaserLayer::Impl::DrawTrail(ImDrawList*            drawList,
                                  const spotter::Chaser& chaser) const
{
   const std::chrono::minutes length {
      GrSettings::Instance().chaser_trail_minutes().GetStagedOrValue()};
   const auto oldest = scwx::util::time::now() - length;

   std::vector<ImVec2> points {};
   for (const spotter::TrackPoint& point : chaser.track_)
   {
      if (point.time_ >= oldest)
      {
         points.push_back(Project(point.latitude_, point.longitude_));
      }
   }

   if (points.size() < 2)
   {
      return;
   }

   static constexpr float kOuterWidth_ = 6.0f;
   static constexpr float kInnerWidth_ = 2.5f;
   static constexpr float kDotRadius_  = 2.2f;
   static constexpr ImU32 kTrailColor_ = IM_COL32(0, 229, 255, 255);

   const auto count = static_cast<int>(points.size());
   drawList->AddPolyline(
      points.data(), count, kTrailOutline_, kOuterWidth_);
   drawList->AddPolyline(
      points.data(), count, kTrailColor_, kInnerWidth_);
   for (const ImVec2& point : points)
   {
      drawList->AddCircleFilled(point, kDotRadius_, kTrailColor_);
   }
}

void ChaserLayer::Impl::DrawChaser(ImDrawList*            drawList,
                                   const spotter::Chaser& chaser,
                                   bool                   onTeam,
                                   bool                   dim)
{
   static constexpr float kLabelMargin_ = 200.0f;

   const spotter::Position& position = chaser.position_;
   const ImVec2 point = Project(position.latitude_, position.longitude_);

   if (!IsOnScreen(point, kLabelMargin_))
   {
      return;
   }

   const bool  stale  = chaserManager_->IsStale(chaser);
   const float radius = onTeam ? kTeamRadius_ : kOtherRadius_;
   const ImU32 color  = onTeam ? kTeamColor_ :
                        dim    ? kOtherDimColor_ :
                                 kOtherColor_;
   const ImU32 outline = dim ? kDimOutline_ : kOutlineColor_;

   float labelOffset = radius + 7.0f;

   // Direction of travel, for anyone who is moving
   static constexpr double kMovingMph_ = 5.0;
   if (!stale && chaser.heading_.has_value() &&
       chaser.speedMph_.value_or(0.0) >= kMovingMph_)
   {
      static constexpr double kRadians_ = std::numbers::pi / 180.0;

      // Past the ring around the selected chaser
      const float base      = radius + (onTeam ? 6.5f : 1.0f);
      const float tipLength = base + (onTeam ? 11.0f : 6.0f);
      const float halfWidth = onTeam ? 5.5f : 3.0f;

      const double angle = *chaser.heading_ * kRadians_;
      // Turned with the map
      const double east  = std::sin(angle);
      const double north = std::cos(angle);
      const auto   dx =
         static_cast<float>(east * bearingCos_ - north * bearingSin_);
      const auto dy =
         static_cast<float>(-(east * bearingSin_ + north * bearingCos_));

      const ImVec2 tip {point.x + dx * tipLength, point.y + dy * tipLength};
      const ImVec2 left {point.x + dx * base - dy * halfWidth,
                         point.y + dy * base + dx * halfWidth};
      const ImVec2 right {point.x + dx * base + dy * halfWidth,
                          point.y + dy * base - dx * halfWidth};

      // Makes room for an arrow that points at the name
      labelOffset = std::max(labelOffset, dx * tipLength + 6.0f);

      drawList->AddTriangle(tip, left, right, outline, 4.0f);
      drawList->AddTriangleFilled(tip, left, right, onTeam ? kWhite_ : color);
   }

   if (stale)
   {
      // Hollow, so it can't be mistaken for where they are now
      drawList->AddCircle(point, radius, outline, 0, 4.0f);
      drawList->AddCircle(
         point, radius, onTeam ? kStaleColor_ : color, 0, 2.0f);
   }
   else
   {
      drawList->AddCircleFilled(point, radius + 1.5f, outline);
      drawList->AddCircleFilled(point, radius, color);
   }

   const bool followed = position.marker_ == chaserManager_->followed();
   if (followed || position.marker_ == chaserManager_->selected())
   {
      drawList->AddCircle(point, radius + 5.0f, kOutlineColor_, 0, 4.0f);
      drawList->AddCircle(
         point, radius + 5.0f, kWhite_, 0, followed ? 2.0f : 1.2f);
   }

   if (onTeam && GrSettings::Instance().chaser_names().GetStagedOrValue())
   {
      std::string label = GetChaserName(chaser).toStdString();
      if (stale)
      {
         label +=
            fmt::format(" ({} old)", GetAgeText(position.time_).toStdString());
      }

      DrawShadowedText(drawList,
                       {point.x + labelOffset,
                        point.y - ImGui::GetFontSize() * 0.5f},
                       stale ? kStaleColor_ : kWhite_,
                       label);
   }

   targets_.push_back({.position_ = point,
                       .radius_   = radius + 4.0f,
                       .isReport_ = false,
                       .id_       = position.marker_});
}

void ChaserLayer::Impl::DrawReport(ImDrawList*            drawList,
                                   const spotter::Report& report)
{
   static constexpr float kHalfSize_ = 8.0f;

   const ImVec2 point = Project(report.latitude_, report.longitude_);
   if (!IsOnScreen(point, kHalfSize_))
   {
      return;
   }

   const ReportStyle& style = GetReportStyle(report.type_);
   const ImVec2       topLeft {point.x - kHalfSize_, point.y - kHalfSize_};
   const ImVec2       bottomRight {point.x + kHalfSize_, point.y + kHalfSize_};
   const ImVec2       textSize = ImGui::CalcTextSize(style.letter_);

   drawList->AddRectFilled(topLeft, bottomRight, style.color_, 3.0f);
   drawList->AddRect(topLeft, bottomRight, kOutlineColor_, 3.0f, 1.5f);
   drawList->AddText(
      {point.x - textSize.x * 0.5f, point.y - textSize.y * 0.5f},
      style.textColor_,
      style.letter_);

   targets_.push_back({.position_ = point,
                       .radius_   = kHalfSize_ + 2.0f,
                       .isReport_ = true,
                       .id_       = report.id_});
}

void ChaserLayer::Impl::DrawShadowedText(ImDrawList*        drawList,
                                         const ImVec2&      position,
                                         ImU32              color,
                                         const std::string& text)
{
   for (const ImVec2& offset : {ImVec2 {-1.0f, 0.0f},
                                ImVec2 {1.0f, 0.0f},
                                ImVec2 {0.0f, -1.0f},
                                ImVec2 {0.0f, 1.0f}})
   {
      drawList->AddText({position.x + offset.x, position.y + offset.y},
                        kOutlineColor_,
                        text.c_str());
   }
   drawList->AddText(position, color, text.c_str());
}

std::string ChaserLayer::Impl::GetHoverText(const Target& target) const
{
   std::string text {};

   if (target.isReport_)
   {
      const auto& reports = chaserManager_->reports();
      const auto  it      = std::ranges::find(
         reports, target.id_, &spotter::Report::id_);
      if (it == reports.cend())
      {
         return {};
      }

      text = fmt::format("{}, {} ago",
                         spotter::GetReportSummary(*it),
                         GetAgeText(it->time_).toStdString());
      for (const std::string& line : {it->place_, it->narrative_, it->name_})
      {
         if (!line.empty())
         {
            text += "\n" + line;
         }
      }
   }
   else if (const spotter::Chaser* chaser = chaserManager_->Find(target.id_);
            chaser != nullptr)
   {
      text = fmt::format("{}\n{}\nUpdated {} ago{}",
                         GetChaserName(*chaser).toStdString(),
                         GetMotionText(*chaser).toStdString(),
                         GetAgeText(chaser->position_.time_).toStdString(),
                         chaserManager_->IsStale(*chaser) ? ", may be gone" :
                                                            "");
   }

   // People write these themselves. Without this, Qt could read it as HTML.
   std::ranges::replace(text, '<', '(');
   std::ranges::replace(text, '>', ')');
   return text;
}

bool ChaserLayer::RunMousePicking(
   const std::shared_ptr<map::MapContext>& /* mapContext */,
   const QMapLibre::CustomLayerRenderParameters& /* params */,
   const QPointF& mouseLocalPos,
   const QPointF& mouseGlobalPos,
   const glm::vec2& /* mouseCoords */,
   const common::Coordinate& /* mouseGeoCoords */,
   std::shared_ptr<types::EventHandler>& eventHandler)
{
   // The last one drawn is on top
   const auto it = std::find_if(
      p->targets_.crbegin(),
      p->targets_.crend(),
      [&](const Target& target)
      {
         return std::hypot(mouseLocalPos.x() - target.position_.x,
                           mouseLocalPos.y() - target.position_.y) <=
                target.radius_;
      });

   if (it == p->targets_.crend())
   {
      return false;
   }

   util::tooltip::Show(p->GetHoverText(*it), mouseGlobalPos);

   if (!it->isReport_)
   {
      if (p->handler_ == nullptr || p->handlerMarker_ != it->id_)
      {
         p->handlerMarker_    = it->id_;
         p->handler_          = std::make_shared<types::EventHandler>();
         p->handler_->event_ = [chaserManager = p->chaserManager_,
                                marker        = it->id_](QEvent* event)
         {
            if (event->type() == QEvent::Type::MouseButtonPress &&
                static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton)
            {
               chaserManager->Select(marker);
            }
         };
      }
      eventHandler = p->handler_;
   }

   return true;
}

} // namespace scwx::qt::grui
