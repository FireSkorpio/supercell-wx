#include <scwx/spotter/spotter_types.hpp>

#include <unordered_map>

#include <fmt/format.h>

namespace scwx::spotter
{

const std::string& GetReportTypeName(ReportType type)
{
   static const std::unordered_map<ReportType, std::string> kNames_ {
      {ReportType::Tornado, "Tornado"},
      {ReportType::FunnelCloud, "Funnel cloud"},
      {ReportType::WallCloud, "Rotating wall cloud"},
      {ReportType::Hail, "Hail"},
      {ReportType::Wind, "Wind"},
      {ReportType::Flood, "Flood"},
      {ReportType::FlashFlood, "Flash flood"},
      {ReportType::Other, "Damage"}};

   return kNames_.at(type);
}

std::string GetReportSummary(const Report& report)
{
   std::string summary = GetReportTypeName(report.type_);

   if (report.type_ == ReportType::Hail && report.hailInches_.has_value())
   {
      summary += (*report.hailInches_ < 0.0) ?
                    std::string {" over 4.5 in"} :
                    fmt::format(" {:.2f} in", *report.hailInches_);
   }
   else if (report.type_ == ReportType::Wind && report.windMph_.has_value())
   {
      summary += fmt::format(" {:.0f} mph{}",
                             *report.windMph_,
                             report.windMeasured_ ? " measured" : "");
   }

   return summary;
}

} // namespace scwx::spotter
