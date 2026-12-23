#pragma once

#include <scwx/outlook/outlook.hpp>

#include <boost/json/object.hpp>
#include <boost/json/value.hpp>

namespace scwx::outlook
{

/** Reads a GeoJSON geometry. Leaves out what is not a place on Earth. */
std::vector<Shape> ParseGeometry(const boost::json::value& geometry);

/** Reads a FeatureCollection. Empty optional when the text is not one. */
struct Feature
{
   boost::json::object properties_ {};
   std::vector<Shape>  shapes_ {};
};
std::optional<std::vector<Feature>> ParseFeatures(std::string_view text);

/** Text of a property. Empty when there is none, numbers as they are. */
std::string GetText(const boost::json::object& properties,
                    std::string_view           key);

/**
 * Downloads a page. Empty optional when it did not work. missing is set when the
 * server says that there is no such page, which is not a failure.
 */
std::optional<std::string>
Download(const std::string&                                      url,
         const std::vector<std::pair<std::string, std::string>>& parameters,
         const std::atomic<bool>&                                running,
         bool* missing = nullptr);

} // namespace scwx::outlook
