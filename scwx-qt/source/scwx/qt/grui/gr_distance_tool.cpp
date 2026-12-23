#include <scwx/qt/grui/gr_distance_tool.hpp>
#include <scwx/spotter/spotter_tracker.hpp>

#include <cmath>

#include <fmt/format.h>

namespace scwx::qt::grui
{

static constexpr double kKilometersPerMile_ = 1.609344;
static constexpr double kFullCircle_        = 360.0;

std::string GetDistanceText(const DistanceLine& line, bool metric)
{
   static constexpr double kShort_ = 0.995;
   static constexpr double kLong_  = 99.95;

   const double distance =
      spotter::GetDistanceMiles(line.start_.latitude_,
                                line.start_.longitude_,
                                line.end_.latitude_,
                                line.end_.longitude_) *
      (metric ? kKilometersPerMile_ : 1.0);
   const double direction = spotter::GetBearingDegrees(line.start_.latitude_,
                                                       line.start_.longitude_,
                                                       line.end_.latitude_,
                                                       line.end_.longitude_);

   int decimals = 1;
   if (distance < kShort_)
   {
      decimals = 2;
   }
   else if (distance >= kLong_)
   {
      decimals = 0;
   }

   return fmt::format("{:.{}f} {}, {:.0f}\u00b0 {}",
                      distance,
                      decimals,
                      metric ? "km" : "mi",
                      std::fmod(std::round(direction), kFullCircle_),
                      spotter::GetCompassPoint(direction));
}

DistanceTool::DistanceTool()  = default;
DistanceTool::~DistanceTool() = default;

bool DistanceTool::enabled() const
{
   return enabled_;
}

void DistanceTool::SetEnabled(bool enabled)
{
   if (enabled_ == enabled)
   {
      return;
   }
   enabled_ = enabled;
   start_.reset();
   line_.reset();
   Q_EMIT Changed();
}

void DistanceTool::Start(const common::Coordinate& place)
{
   if (!enabled_)
   {
      return;
   }
   start_ = place;
   line_.reset();
   Q_EMIT Changed();
}

void DistanceTool::Drag(const common::Coordinate& place)
{
   if (start_.has_value())
   {
      line_ = DistanceLine {*start_, place};
      Q_EMIT Changed();
   }
}

void DistanceTool::Finish()
{
   start_.reset();
}

bool DistanceTool::dragging() const
{
   return start_.has_value();
}

std::optional<DistanceLine> DistanceTool::line() const
{
   return line_;
}

std::shared_ptr<DistanceTool> DistanceTool::Instance()
{
   static std::weak_ptr<DistanceTool> reference {};

   std::shared_ptr<DistanceTool> instance = reference.lock();
   if (instance == nullptr)
   {
      instance  = std::make_shared<DistanceTool>();
      reference = instance;
   }
   return instance;
}

} // namespace scwx::qt::grui
