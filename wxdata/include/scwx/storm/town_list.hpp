#pragma once

#include <scwx/common/geographic.hpp>
#include <scwx/storm/storm_math.hpp>

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <optional>
#include <string>
#include <vector>

namespace scwx::storm
{

struct Town
{
   std::string        name_ {};
   std::string        state_ {};
   common::Coordinate position_ {}; // Middle of the town
   std::int64_t       population_ {}; // Zero when not known
};

struct TownArrival
{
   Town   town_ {};
   double minutes_ {};
   double milesOff_ {}; // How far to the side the storm passes
};

/** Towns of the United States. Made by tools/fork/make_towns.py. */
class TownList
{
public:
   /** Reads lines of state, latitude, longitude, population and name. */
   void Load(std::istream& is);

   [[nodiscard]] std::size_t size() const;

   /**
    * The town to name a place after. The nearest one, unless that is a tiny
    * place and a known town is close too.
    */
   [[nodiscard]] std::optional<Town>
   FindNearest(const common::Coordinate& place) const;

   /** Such as "4 mi SW of Barnsdall, OK", or empty far from any town. */
   [[nodiscard]] std::string Describe(const common::Coordinate& place) const;

   /**
    * Towns in the path of a storm, in the order it reaches them.
    *
    * @param [in] stormNow Where the storm is now
    * @param [in] motion Motion of the storm
    * @param [in] maxMinutes How far ahead to look
    * @param [in] milesToSide How far to the side of the path still counts
    * @param [in] maxCount Keeps the largest towns when there are more
    */
   [[nodiscard]] std::vector<TownArrival>
   FindInPath(const common::Coordinate& stormNow,
              const Motion&             motion,
              double                    maxMinutes,
              double                    milesToSide,
              std::size_t               maxCount) const;

private:
   std::vector<Town> towns_ {};
};

} // namespace scwx::storm
