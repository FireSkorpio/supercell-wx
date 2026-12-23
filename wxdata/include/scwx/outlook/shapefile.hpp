#pragma once

#include <scwx/outlook/geo_shapes.hpp>

#include <map>

namespace scwx::outlook
{

/**
 * Reads the shapes and the table of a shapefile in a zip file. Everything in
 * the table comes as text. Empty optional when it is not a zip file with one.
 */
std::optional<std::vector<Feature>> ReadZippedShapefile(const std::string& zip);

/** The same for a zip file with several, by their names without ".shp". */
std::optional<std::map<std::string, std::vector<Feature>>>
ReadZippedShapefiles(const std::string& zip);

} // namespace scwx::outlook
