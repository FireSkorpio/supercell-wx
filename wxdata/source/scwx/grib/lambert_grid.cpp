#include <scwx/grib/lambert_grid.hpp>

#include <cmath>
#include <numbers>

namespace scwx::grib
{

static constexpr double kRadians_    = std::numbers::pi / 180.0;
static constexpr double kQuarter_    = std::numbers::pi / 4.0;
static constexpr double kFullCircle_ = 360.0;

LambertGrid::LambertGrid(const Definition& definition) :
    definition_ {definition}
{
   static constexpr double kSame_ = 1e-6;

   // J. P. Snyder, Map Projections: A Working Manual, equations 15-1 to 15-5
   const double latitude1 = definition.parallel1_ * kRadians_;
   const double latitude2 = definition.parallel2_ * kRadians_;
   const double tangent1  = std::tan(kQuarter_ + latitude1 / 2.0);
   const double tangent2  = std::tan(kQuarter_ + latitude2 / 2.0);

   cone_ = std::abs(definition.parallel1_ - definition.parallel2_) < kSame_ ?
              std::sin(latitude1) :
              std::log(std::cos(latitude1) / std::cos(latitude2)) /
                 std::log(tangent2 / tangent1);
   factor_ = definition.earthMeters_ * std::cos(latitude1) *
             std::pow(tangent1, cone_) / cone_;
   first_ = Project(definition.first_);
}

LambertGrid::Point LambertGrid::Project(const common::Coordinate& place) const
{
   const double radius =
      factor_ /
      std::pow(std::tan(kQuarter_ + place.latitude_ * kRadians_ / 2.0), cone_);
   const double angle =
      cone_ * kRadians_ *
      std::remainder(place.longitude_ - definition_.orientation_, kFullCircle_);

   return {.x_ = radius * std::sin(angle), .y_ = -radius * std::cos(angle)};
}

std::optional<std::size_t>
LambertGrid::GetIndex(const common::Coordinate& place) const
{
   const Point  point = Project(place);
   const double column =
      std::round((point.x_ - first_.x_) / definition_.columnMeters_);
   const double row = std::round((point.y_ - first_.y_) / definition_.rowMeters_);

   // Also false for places that are not numbers
   if (!(column >= 0.0 && column < static_cast<double>(definition_.columns_) &&
         row >= 0.0 && row < static_cast<double>(definition_.rows_)))
   {
      return std::nullopt;
   }
   return static_cast<std::size_t>(row) * definition_.columns_ +
          static_cast<std::size_t>(column);
}

} // namespace scwx::grib
