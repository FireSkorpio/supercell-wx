#pragma once

#include <scwx/outlook/geo_shapes.hpp>

namespace scwx::outlook
{

/**
 * Reads the polygons and the table of a shapefile in a zip file. Everything in
 * the table comes as text. Empty optional when it is not a zip file with one.
 */
std::optional<std::vector<Feature>> ReadZippedShapefile(const std::string& zip);

} // namespace scwx::outlook
