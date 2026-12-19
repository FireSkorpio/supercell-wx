#include <scwx/storm/town_list.hpp>
#include <scwx/spotter/spotter_tracker.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <istream>

#include <fmt/format.h>

namespace scwx::storm
{

static constexpr double kMilesPerDegree_ = 69.0;

static double GetMiles(const common::Coordinate& a, const common::Coordinate& b)
{
   return spotter::GetDistanceMiles(
      a.latitude_, a.longitude_, b.latitude_, b.longitude_);
}

template<typename T>
static std::optional<T> Parse(const std::string& text)
{
   T          value {};
   const auto end    = text.data() + text.size();
   const auto result = std::from_chars(text.data(), end, value);
   return (result.ec == std::errc {} && result.ptr == end) ?
             std::optional<T> {value} :
             std::nullopt;
}

/** Quick check that spares the exact math for most of the country. */
static bool
IsNear(const common::Coordinate& a, const common::Coordinate& b, double miles)
{
   const double northSouth =
      std::abs(a.latitude_ - b.latitude_) * kMilesPerDegree_;
   const double eastWest =
      std::abs(a.longitude_ - b.longitude_) * kMilesPerDegree_ *
      std::cos(std::max(std::abs(a.latitude_), std::abs(b.latitude_)) *
               common::kDegreesToRadians);
   return northSouth <= miles + 1.0 && eastWest <= miles + 1.0;
}

void TownList::Load(std::istream& is)
{
   towns_.clear();

   std::string line;
   while (std::getline(is, line))
   {
      if (line.ends_with('\r'))
      {
         line.pop_back();
      }

      // The name comes last because it can hold a comma
      std::array<std::string, 4> fields {};
      std::size_t                start    = 0;
      bool                       complete = true;
      for (std::string& field : fields)
      {
         const std::size_t comma = line.find(',', start);
         if (comma == std::string::npos)
         {
            complete = false;
            break;
         }
         field = line.substr(start, comma - start);
         start = comma + 1;
      }
      if (!complete || start >= line.size())
      {
         continue;
      }

      const auto latitude   = Parse<double>(fields[1]);
      const auto longitude  = Parse<double>(fields[2]);
      const auto population = Parse<std::int64_t>(fields[3]);
      if (latitude.has_value() && longitude.has_value())
      {
         towns_.push_back({.name_       = line.substr(start),
                           .state_      = fields[0],
                           .position_   = {*latitude, *longitude},
                           .population_ = population.value_or(0)});
      }
   }
}

std::size_t TownList::size() const
{
   return towns_.size();
}

std::optional<Town> TownList::FindNearest(const common::Coordinate& place) const
{
   static constexpr double       kSearchMiles_     = 60.0;
   static constexpr std::int64_t kKnownPopulation_ = 250;
   static constexpr double       kKnownMiles_      = 12.0;

   const Town* nearest      = nullptr;
   const Town* known        = nullptr;
   double      nearestMiles = kSearchMiles_;
   double      knownMiles   = kKnownMiles_;

   for (const Town& town : towns_)
   {
      if (!IsNear(place, town.position_, nearestMiles) &&
          !IsNear(place, town.position_, knownMiles))
      {
         continue;
      }

      const double miles = GetMiles(place, town.position_);
      if (miles < nearestMiles)
      {
         nearest      = &town;
         nearestMiles = miles;
      }
      if (town.population_ >= kKnownPopulation_ && miles < knownMiles)
      {
         known      = &town;
         knownMiles = miles;
      }
   }

   if (known != nullptr)
   {
      return *known;
   }
   return nearest != nullptr ? std::optional<Town> {*nearest} : std::nullopt;
}

std::string TownList::Describe(const common::Coordinate& place) const
{
   const auto town = FindNearest(place);
   if (!town.has_value())
   {
      return {};
   }

   const double miles = GetMiles(place, town->position_);
   if (miles < 1.0)
   {
      return fmt::format("{}, {}", town->name_, town->state_);
   }

   return fmt::format(
      "{:.0f} mi {} of {}, {}",
      miles,
      spotter::GetCompassPoint(
         spotter::GetBearingDegrees(town->position_.latitude_,
                                    town->position_.longitude_,
                                    place.latitude_,
                                    place.longitude_)),
      town->name_,
      town->state_);
}

std::vector<TownArrival>
TownList::FindInPath(const common::Coordinate& stormNow,
                     const Motion&             motion,
                     double                    maxMinutes,
                     double                    milesToSide,
                     std::size_t               maxCount) const
{
   static constexpr double kMinutesPerHour_ = 60.0;

   std::vector<TownArrival> arrivals {};

   if (motion.speedMph_ <= 0.0)
   {
      return arrivals;
   }

   const double pathMiles = motion.speedMph_ * maxMinutes / kMinutesPerHour_;

   for (const Town& town : towns_)
   {
      if (!IsNear(stormNow, town.position_, pathMiles + milesToSide))
      {
         continue;
      }

      // Flat math is good to well under a mile at these distances
      const double miles = GetMiles(stormNow, town.position_);
      const double angle =
         (spotter::GetBearingDegrees(stormNow.latitude_,
                                     stormNow.longitude_,
                                     town.position_.latitude_,
                                     town.position_.longitude_) -
          motion.headingDegrees_) *
         common::kDegreesToRadians;
      const double along = miles * std::cos(angle);
      const double side  = std::abs(miles * std::sin(angle));

      if (along >= 0.0 && along <= pathMiles && side <= milesToSide)
      {
         arrivals.push_back(
            {.town_     = town,
             .minutes_  = along / motion.speedMph_ * kMinutesPerHour_,
             .milesOff_ = side});
      }
   }

   if (arrivals.size() > maxCount)
   {
      std::ranges::stable_sort(arrivals,
                               std::ranges::greater {},
                               [](const TownArrival& arrival)
                               { return arrival.town_.population_; });
      arrivals.resize(maxCount);
   }
   std::ranges::stable_sort(arrivals, {}, &TownArrival::minutes_);

   return arrivals;
}

} // namespace scwx::storm
