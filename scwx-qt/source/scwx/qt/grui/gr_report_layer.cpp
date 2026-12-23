#include <scwx/qt/grui/gr_report_layer.hpp>
#include <scwx/qt/grui/gr_map_projection.hpp>
#include <scwx/qt/grui/gr_report_manager.hpp>
#include <scwx/qt/util/tooltip.hpp>
#include <scwx/util/logger.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>

#include <fmt/format.h>
#include <imgui.h>

namespace scwx::qt::grui
{

static const std::string logPrefix_ = "scwx::qt::grui::gr_report_layer";
static const auto        logger_    = scwx::util::Logger::Create(logPrefix_);

const std::string ReportLayer::kLayerId_ {"scwx.fork.reports"};

static constexpr float kRadius_ = 9.0f;

struct ReportStyle
{
   const char* letter_;
   ImU32       color_;
   ImU32       textColor_;
};

// Same letters and colors as the reports from Spotter Network, which are square
static ReportStyle GetStyle(storm::StormReportType type)
{
   static constexpr ImU32 kBlack_ = IM_COL32(0, 0, 0, 255);
   static constexpr ImU32 kWhite_ = IM_COL32(255, 255, 255, 255);

   switch (type)
   {
   case storm::StormReportType::Tornado:
      return {"T", IM_COL32(255, 64, 64, 255), kWhite_};
   case storm::StormReportType::Funnel:
      return {"F", IM_COL32(255, 122, 217, 255), kBlack_};
   case storm::StormReportType::Hail:
      return {"H", IM_COL32(74, 222, 128, 255), kBlack_};
   case storm::StormReportType::Wind:
      return {"W", IM_COL32(96, 165, 250, 255), kBlack_};
   case storm::StormReportType::WindDamage:
      return {"D", IM_COL32(96, 165, 250, 255), kBlack_};
   case storm::StormReportType::Flood:
      return {"FL", IM_COL32(45, 190, 170, 255), kBlack_};
   default:
      return {"O", IM_COL32(225, 225, 225, 255), kBlack_};
   }
}

struct ReportSpot
{
   ImVec2             position_ {};
   storm::StormReport report_ {};
};

class ReportLayer::Impl
{
public:
   [[nodiscard]] std::string GetHoverText(const storm::StormReport& report) const;

   std::shared_ptr<ReportManager> reportManager_ {ReportManager::Instance()};

   MapProjection           projection_ {};
   std::vector<ReportSpot> spots_ {}; // In drawing order
};

ReportLayer::ReportLayer(const std::shared_ptr<gl::GlContext>& glContext) :
    DrawLayer(glContext, "ReportLayer"), p(std::make_unique<Impl>())
{
   connect(p->reportManager_.get(),
           &ReportManager::Updated,
           this,
           [this]() { Q_EMIT NeedsRendering(); });
}

ReportLayer::~ReportLayer() = default;

void ReportLayer::Initialize(const std::shared_ptr<map::MapContext>& mapContext)
{
   DrawLayer::Initialize(mapContext);
}

void ReportLayer::Deinitialize()
{
   p->spots_.clear();
   DrawLayer::Deinitialize();
}

void ReportLayer::Render(const std::shared_ptr<map::MapContext>& mapContext,
                         const QMapLibre::CustomLayerRenderParameters& params)
{
   p->spots_.clear();

   auto reports = p->reportManager_->GetReports();
   if (reports.empty())
   {
      return;
   }

   // The most serious on top. They are sorted that way, and by time.
   std::ranges::stable_sort(
      reports, std::ranges::greater {}, &storm::StormReport::type_);

   p->projection_.Update(params);
   ImGuiFrameStart(mapContext);
   ImDrawList* drawList = ImGui::GetBackgroundDrawList();

   for (storm::StormReport& report : reports)
   {
      const ImVec2 point = p->projection_.Project(report.position_);
      if (!p->projection_.IsOnScreen(point, kRadius_))
      {
         continue;
      }

      const ReportStyle style = GetStyle(report.type_);
      const ImVec2      size  = ImGui::CalcTextSize(style.letter_);
      drawList->AddCircleFilled(point, kRadius_, style.color_);
      drawList->AddCircle(point, kRadius_, IM_COL32(0, 0, 0, 230), 0, 1.5f);
      drawList->AddText({point.x - size.x * 0.5f, point.y - size.y * 0.5f},
                        style.textColor_,
                        style.letter_);
      p->spots_.push_back({point, std::move(report)});
   }

   ImGuiFrameEnd();
   SCWX_GL_CHECK_ERROR();
}

std::string
ReportLayer::Impl::GetHoverText(const storm::StormReport& report) const
{
   const auto minutes = std::chrono::duration_cast<std::chrono::minutes>(
                           reportManager_->GetTime() - report.time_)
                           .count();

   std::string text = fmt::format("{}, {} min ago",
                                  storm::GetStormReportSummary(report),
                                  std::max<std::int64_t>(minutes, 0));
   text += fmt::format(
      "\n{}, {} County, {}", report.place_, report.county_, report.state_);
   if (!report.remark_.empty())
   {
      text += "\n" + report.remark_;
   }
   text += fmt::format("\n{}, by NWS {}", report.source_, report.office_);

   // People write these themselves. Without this, Qt could read it as HTML.
   std::ranges::replace(text, '<', '(');
   std::ranges::replace(text, '>', ')');
   return text;
}

bool ReportLayer::RunMousePicking(
   const std::shared_ptr<map::MapContext>& /* mapContext */,
   const QMapLibre::CustomLayerRenderParameters& /* params */,
   const QPointF& mouseLocalPos,
   const QPointF& mouseGlobalPos,
   const glm::vec2& /* mouseCoords */,
   const common::Coordinate& /* mouseGeoCoords */,
   std::shared_ptr<types::EventHandler>& /* eventHandler */)
{
   // The last one drawn is on top
   const auto it = std::find_if(
      p->spots_.crbegin(),
      p->spots_.crend(),
      [&](const ReportSpot& spot)
      {
         return std::hypot(mouseLocalPos.x() - spot.position_.x,
                           mouseLocalPos.y() - spot.position_.y) <=
                kRadius_ + 2.0f;
      });
   if (it == p->spots_.crend())
   {
      return false;
   }
   util::tooltip::Show(p->GetHoverText(it->report_), mouseGlobalPos);
   return true;
}

} // namespace scwx::qt::grui
