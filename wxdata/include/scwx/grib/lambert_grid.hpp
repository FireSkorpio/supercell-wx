#pragma once

#include <scwx/common/geographic.hpp>

#include <cstddef>
#include <optional>

namespace scwx::grib
{

/**
 * A grid of a Lambert conformal map, as NOAA's forecast models for the
 * contiguous United States use. Rows go north and columns go east.
 */
class LambertGrid
{
public:
   struct Definition
   {
      std::size_t        columns_ {};
      std::size_t        rows_ {};
      common::Coordinate first_ {};         // Of the southwest corner
      double             orientation_ {};   // Longitude where north is up
      double             parallel1_ {};     // Latitudes where the map is true
      double             parallel2_ {};
      double             columnMeters_ {};
      double             rowMeters_ {};
      double             earthMeters_ {};   // Radius

      bool operator==(const Definition&) const = default;
   };

   explicit LambertGrid(const Definition& definition);

   [[nodiscard]] const Definition& definition() const { return definition_; }
   [[nodiscard]] std::size_t       size() const
   {
      return definition_.columns_ * definition_.rows_;
   }

   /** Of the closest point, or empty outside of the grid. */
   [[nodiscard]] std::optional<std::size_t>
   GetIndex(const common::Coordinate& place) const;

private:
   struct Point
   {
      double x_ {};
      double y_ {};
   };

   [[nodiscard]] Point Project(const common::Coordinate& place) const;

   Definition definition_ {};
   double     cone_ {};
   double     factor_ {};
   Point      first_ {};
};

} // namespace scwx::grib
