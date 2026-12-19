#include <scwx/spotter/spotter_tracker.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace scwx::spotter
{

using namespace std::chrono_literals;

static constexpr double kEarthRadiusMiles_ = 3958.7613;
static constexpr double kRadians_          = std::numbers::pi / 180.0;
static constexpr double kFullCircle_       = 360.0;

// Positions closer together than this are too noisy to get a speed from
static constexpr auto kMinimumInterval_ = 45s;
// Positions further apart than this say little about the speed right now
static constexpr auto kMaximumInterval_ = 10min;

// Slower than this, the direction is mostly GPS noise
static constexpr double kMovingMph_ = 5.0;
// Faster than this, the position was corrected rather than driven
static constexpr double kImpossibleMph_ = 150.0;

void SpotterTracker::Update(const std::vector<Position>&    positions,
                            TimePoint                       now,
                            const std::vector<std::string>& keep)
{
   for (const Position& position : positions)
   {
      auto [it, added] = chasers_.try_emplace(position.marker_);
      Chaser& chaser   = it->second;

      // The same position comes back until there is a new one
      if (!added && position.time_ <= chaser.position_.time_)
      {
         continue;
      }

      chaser.position_ = position;
      chaser.track_.push_back(
         {position.latitude_, position.longitude_, position.time_});
      UpdateMotion(chaser);
   }

   const TimePoint oldest = now - kTrackLength_;

   std::erase_if(chasers_,
                 [&](const auto& entry)
                 {
                    return entry.second.position_.time_ < oldest &&
                           std::ranges::find(keep, entry.first) == keep.cend();
                 });

   for (auto& [marker, chaser] : chasers_)
   {
      // Always leaves the newest position
      const auto firstKept =
         std::find_if(chaser.track_.cbegin(),
                      std::prev(chaser.track_.cend()),
                      [&](const TrackPoint& point)
                      { return point.time_ >= oldest; });
      chaser.track_.erase(chaser.track_.cbegin(), firstKept);
   }
}

void SpotterTracker::UpdateMotion(Chaser& chaser)
{
   const TrackPoint& newest = chaser.track_.back();

   chaser.speedMph_.reset();
   chaser.heading_ = chaser.position_.heading_;

   // The latest earlier position that is far enough back in time
   const auto earlier =
      std::find_if(std::next(chaser.track_.crbegin()),
                   chaser.track_.crend(),
                   [&](const TrackPoint& point)
                   { return newest.time_ - point.time_ >= kMinimumInterval_; });

   if (earlier == chaser.track_.crend() ||
       newest.time_ - earlier->time_ > kMaximumInterval_)
   {
      return;
   }

   const double hours =
      std::chrono::duration<double, std::ratio<3600>> {newest.time_ -
                                                       earlier->time_}
         .count();
   const double speed = GetDistanceMiles(earlier->latitude_,
                                         earlier->longitude_,
                                         newest.latitude_,
                                         newest.longitude_) /
                        hours;

   if (speed > kImpossibleMph_)
   {
      return;
   }

   chaser.speedMph_ = speed;

   if (speed >= kMovingMph_)
   {
      chaser.heading_ = GetBearingDegrees(earlier->latitude_,
                                          earlier->longitude_,
                                          newest.latitude_,
                                          newest.longitude_);
   }
}

void SpotterTracker::Clear()
{
   chasers_.clear();
}

const SpotterTracker::ChaserMap& SpotterTracker::chasers() const
{
   return chasers_;
}

const Chaser* SpotterTracker::Find(const std::string& marker) const
{
   const auto it = chasers_.find(marker);
   return (it != chasers_.cend()) ? &it->second : nullptr;
}

double GetDistanceMiles(double latitude1,
                        double longitude1,
                        double latitude2,
                        double longitude2)
{
   const double sinLatitude =
      std::sin((latitude2 - latitude1) * kRadians_ / 2.0);
   const double sinLongitude =
      std::sin((longitude2 - longitude1) * kRadians_ / 2.0);
   const double a = sinLatitude * sinLatitude +
                    std::cos(latitude1 * kRadians_) *
                       std::cos(latitude2 * kRadians_) * sinLongitude *
                       sinLongitude;

   return 2.0 * kEarthRadiusMiles_ * std::asin(std::min(1.0, std::sqrt(a)));
}

double GetBearingDegrees(double latitude1,
                         double longitude1,
                         double latitude2,
                         double longitude2)
{
   const double from  = latitude1 * kRadians_;
   const double to    = latitude2 * kRadians_;
   const double delta = (longitude2 - longitude1) * kRadians_;

   const double degrees =
      std::atan2(std::sin(delta) * std::cos(to),
                 std::cos(from) * std::sin(to) -
                    std::sin(from) * std::cos(to) * std::cos(delta)) /
      kRadians_;

   return std::fmod(degrees + kFullCircle_, kFullCircle_);
}

std::string GetCompassPoint(double degrees)
{
   static const std::array<std::string, 16> kPoints_ {
      "N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE",
      "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW"};

   const auto index = std::lround(degrees * kPoints_.size() / kFullCircle_);
   return kPoints_.at(static_cast<std::size_t>(index) % kPoints_.size());
}

} // namespace scwx::spotter
