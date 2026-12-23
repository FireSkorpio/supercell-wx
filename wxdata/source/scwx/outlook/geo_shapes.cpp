#include <scwx/outlook/geo_shapes.hpp>
#include <scwx/network/cpr.hpp>
#include <scwx/util/json.hpp>
#include <scwx/util/logger.hpp>

#include <cmath>

#include <boost/algorithm/string/trim.hpp>
#include <boost/json.hpp>
#include <cpr/cpr.h>
#include <fmt/format.h>

namespace scwx::outlook
{

static const std::string logPrefix_ = "scwx::outlook::geo_shapes";
static const auto        logger_    = util::Logger::Create(logPrefix_);

using Ring = std::vector<common::Coordinate>;

static std::optional<common::Coordinate>
ParsePosition(const boost::json::value& value)
{
   static constexpr double kMaxLatitude_ = 90.0;
   // The Pacific can go on past the date line
   static constexpr double kMaxLongitude_ = 360.0;

   const auto* list = value.if_array();
   if (list == nullptr || list->size() < 2 || !(*list)[0].is_number() ||
       !(*list)[1].is_number())
   {
      return std::nullopt;
   }

   const auto longitude = (*list)[0].to_number<double>();
   const auto latitude  = (*list)[1].to_number<double>();
   if (!(std::abs(latitude) <= kMaxLatitude_) ||
       !(std::abs(longitude) <= kMaxLongitude_))
   {
      return std::nullopt;
   }
   return common::Coordinate {latitude, longitude};
}

static Ring ParseRing(const boost::json::value& value)
{
   Ring ring {};
   if (const auto* list = value.if_array(); list != nullptr)
   {
      ring.reserve(list->size());
      for (const auto& item : *list)
      {
         if (const auto position = ParsePosition(item); position.has_value())
         {
            ring.push_back(*position);
         }
      }
   }
   return ring;
}

static void AddPolygon(const boost::json::value& value,
                       std::vector<Shape>&       shapes)
{
   static constexpr std::size_t kFewest_ = 4; // A triangle, closed

   const auto* list = value.if_array();
   if (list == nullptr)
   {
      return;
   }

   Shape shape {.type_ = ShapeType::Polygon, .rings_ = {}};
   for (const auto& item : *list)
   {
      Ring ring = ParseRing(item);
      if (ring.size() >= kFewest_)
      {
         shape.rings_.push_back(std::move(ring));
      }
      else if (shape.rings_.empty())
      {
         return; // Holes without an outside
      }
   }
   if (!shape.rings_.empty())
   {
      shapes.push_back(std::move(shape));
   }
}

static void AddLine(const boost::json::value& value, std::vector<Shape>& shapes)
{
   Ring ring = ParseRing(value);
   if (ring.size() >= 2)
   {
      shapes.push_back({.type_ = ShapeType::Line, .rings_ = {std::move(ring)}});
   }
}

static void AddPoint(const boost::json::value& value,
                     std::vector<Shape>&       shapes)
{
   if (const auto position = ParsePosition(value); position.has_value())
   {
      shapes.push_back({.type_ = ShapeType::Point, .rings_ = {{*position}}});
   }
}

std::vector<Shape> ParseGeometry(const boost::json::value& geometry)
{
   std::vector<Shape> shapes {};

   // Maps without any area have a collection with nothing in it, or null
   const auto* object = geometry.if_object();
   const auto* type = object != nullptr ? object->if_contains("type") : nullptr;
   const auto* places =
      object != nullptr ? object->if_contains("coordinates") : nullptr;
   if (type == nullptr || !type->is_string() || places == nullptr)
   {
      return shapes;
   }

   const std::string_view name {type->get_string()};
   const auto             forEach = [&](auto add)
   {
      if (const auto* list = places->if_array(); list != nullptr)
      {
         for (const auto& item : *list)
         {
            add(item, shapes);
         }
      }
   };

   if (name == "Polygon")
   {
      AddPolygon(*places, shapes);
   }
   else if (name == "MultiPolygon")
   {
      forEach(AddPolygon);
   }
   else if (name == "LineString")
   {
      AddLine(*places, shapes);
   }
   else if (name == "MultiLineString")
   {
      forEach(AddLine);
   }
   else if (name == "Point")
   {
      AddPoint(*places, shapes);
   }
   else if (name == "MultiPoint")
   {
      forEach(AddPoint);
   }
   return shapes;
}

std::optional<std::vector<Feature>> ParseFeatures(std::string_view text)
{
   const boost::json::value json   = util::json::ReadJsonString(text);
   const auto*              object = json.if_object();
   const auto*              value =
      object != nullptr ? object->if_contains("features") : nullptr;
   const auto* list = value != nullptr ? value->if_array() : nullptr;
   if (list == nullptr)
   {
      logger_->warn("Unexpected answer, no list of shapes");
      return std::nullopt;
   }

   std::vector<Feature> features {};
   features.reserve(list->size());
   for (const auto& item : *list)
   {
      const auto* outer = item.if_object();
      const auto* properties =
         outer != nullptr ? outer->if_contains("properties") : nullptr;
      if (properties == nullptr || !properties->is_object())
      {
         continue;
      }
      const auto* geometry = outer->if_contains("geometry");
      features.push_back({.properties_ = properties->get_object(),
                          .shapes_     = geometry != nullptr ?
                                            ParseGeometry(*geometry) :
                                            std::vector<Shape> {}});
   }
   return features;
}

std::string GetText(const boost::json::object& properties,
                    std::string_view           key)
{
   const auto* value = properties.if_contains(key);
   if (value == nullptr || value->is_null())
   {
      return {};
   }
   if (const auto* string = value->if_string(); string != nullptr)
   {
      return boost::algorithm::trim_copy(
         std::string {string->data(), string->size()});
   }
   if (value->is_double())
   {
      return fmt::format("{}", value->get_double());
   }
   return value->is_number() ? boost::json::serialize(*value) : std::string {};
}

bool IsInside(const Shape& polygon, const common::Coordinate& position)
{
   if (polygon.type_ != ShapeType::Polygon)
   {
      return false;
   }

   bool inside = false;
   for (const Ring& ring : polygon.rings_)
   {
      for (std::size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++)
      {
         const auto& a = ring[i];
         const auto& b = ring[j];
         if ((a.latitude_ > position.latitude_) !=
                (b.latitude_ > position.latitude_) &&
             position.longitude_ <
                (b.longitude_ - a.longitude_) *
                      (position.latitude_ - a.latitude_) /
                      (b.latitude_ - a.latitude_) +
                   a.longitude_)
         {
            inside = !inside; // Holes turn it off again
         }
      }
   }
   return inside;
}

std::optional<std::string>
Download(const std::string&                                      url,
         const std::vector<std::pair<std::string, std::string>>& parameters,
         const std::atomic<bool>&                                running,
         bool*                                                   missing)
{
   ::cpr::Parameters query {};
   for (const auto& [key, value] : parameters)
   {
      query.Add({key, value});
   }

   const auto response =
      ::cpr::Get(::cpr::Url {url},
                 query,
                 network::cpr::GetHeader(),
                 network::cpr::GetDefaultTimeout(),
                 network::cpr::GetDefaultConnectTimeout(),
                 network::cpr::GetDefaultLowSpeed(),
                 network::cpr::GetDefaultProgressCallback(running));

   if (missing != nullptr)
   {
      *missing = response.status_code == ::cpr::status::HTTP_NOT_FOUND;
      if (*missing)
      {
         return std::nullopt;
      }
   }
   if (response.status_code != ::cpr::status::HTTP_OK)
   {
      if (running)
      {
         logger_->warn("{} failed: {} ({})",
                       url,
                       response.status_code == 0 ? response.error.message :
                                                   response.status_line,
                       response.status_code);
      }
      return std::nullopt;
   }
   return response.text;
}

} // namespace scwx::outlook
