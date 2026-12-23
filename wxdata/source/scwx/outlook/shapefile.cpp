#include <scwx/outlook/shapefile.hpp>
#include <scwx/util/logger.hpp>
#include <scwx/zip/zip_stream_reader.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <span>
#include <sstream>

#include <boost/algorithm/string/trim.hpp>

namespace scwx::outlook
{

static const std::string logPrefix_ = "scwx::outlook::shapefile";
static const auto        logger_    = util::Logger::Create(logPrefix_);

using Bytes = std::span<const std::uint8_t>;
using Ring  = std::vector<common::Coordinate>;

/** The number at this place, or zero past the end. */
template<typename T>
static T Read(Bytes bytes, std::size_t offset, std::endian order)
{
   std::array<std::uint8_t, sizeof(T)> raw {};
   if (offset > bytes.size() || bytes.size() - offset < sizeof(T))
   {
      return {};
   }
   std::ranges::copy(bytes.subspan(offset, sizeof(T)), raw.begin());
   if (order != std::endian::native)
   {
      std::ranges::reverse(raw);
   }
   return std::bit_cast<T>(raw);
}

/** The outside goes clockwise in a shapefile, holes the other way. */
static bool IsHole(const Ring& ring)
{
   double area = 0.0;
   for (std::size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++)
   {
      area += (ring[i].longitude_ - ring[j].longitude_) *
              (ring[i].latitude_ + ring[j].latitude_);
   }
   return area < 0.0;
}

static bool IsOnEarth(double latitude, double longitude)
{
   return std::abs(latitude) <= 90.0 && std::abs(longitude) <= 360.0;
}

static std::vector<Shape> ReadPoint(Bytes record)
{
   const auto longitude = Read<double>(record, 4, std::endian::little);
   const auto latitude  = Read<double>(record, 12, std::endian::little);
   if (record.size() < 20 || !IsOnEarth(latitude, longitude))
   {
      return {};
   }
   return {{.type_ = ShapeType::Point, .rings_ = {{{latitude, longitude}}}}};
}

static std::vector<Shape> ReadShape(Bytes record)
{
   static constexpr std::int32_t kPoint_      = 1;
   static constexpr std::int32_t kLine_       = 3;
   static constexpr std::int32_t kPolygon_    = 5;
   static constexpr std::size_t  kPartCount_  = 36;
   static constexpr std::size_t  kPointCount_ = 40;
   static constexpr std::size_t  kParts_      = 44;
   static constexpr std::size_t  kPointSize_  = 16;
   static constexpr std::size_t  kFewest_     = 4;

   std::vector<Shape> shapes {};
   const auto type = Read<std::int32_t>(record, 0, std::endian::little);
   if (type == kPoint_)
   {
      return ReadPoint(record);
   }
   if (type != kLine_ && type != kPolygon_)
   {
      return shapes; // Nothing at all, for a map without a risk
   }

   const std::size_t parts =
      Read<std::uint32_t>(record, kPartCount_, std::endian::little);
   const std::size_t points =
      Read<std::uint32_t>(record, kPointCount_, std::endian::little);
   const std::size_t first = kParts_ + parts * sizeof(std::uint32_t);
   if (first > record.size() || points > (record.size() - first) / kPointSize_)
   {
      logger_->warn("A shape that is cut off");
      return shapes;
   }

   std::vector<Ring> holes {};
   for (std::size_t part = 0; part < parts; ++part)
   {
      const auto start = [&](std::size_t index) -> std::size_t
      {
         return index < parts ?
                   Read<std::uint32_t>(record,
                                       kParts_ + index * sizeof(std::uint32_t),
                                       std::endian::little) :
                   points;
      };

      Ring ring {};
      for (std::size_t i = start(part); i < std::min(start(part + 1), points);
           ++i)
      {
         const std::size_t offset = first + i * kPointSize_;
         const auto longitude =
            Read<double>(record, offset, std::endian::little);
         const auto latitude =
            Read<double>(record, offset + sizeof(double), std::endian::little);
         if (IsOnEarth(latitude, longitude))
         {
            ring.emplace_back(latitude, longitude);
         }
      }
      if (type == kLine_)
      {
         if (ring.size() > 1)
         {
            shapes.push_back(
               {.type_ = ShapeType::Line, .rings_ = {std::move(ring)}});
         }
         continue;
      }
      if (ring.size() < kFewest_)
      {
         continue;
      }
      if (IsHole(ring))
      {
         holes.push_back(std::move(ring));
      }
      else
      {
         shapes.push_back(
            {.type_ = ShapeType::Polygon, .rings_ = {std::move(ring)}});
      }
   }

   for (Ring& hole : holes)
   {
      const auto outside =
         std::ranges::find_if(shapes,
                              [&](const Shape& shape)
                              { return IsInside(shape, hole.front()); });
      if (outside != shapes.end())
      {
         outside->rings_.push_back(std::move(hole));
      }
      else
      {
         // Not a hole then. The hurricane center does not mind the direction.
         shapes.push_back(
            {.type_ = ShapeType::Polygon, .rings_ = {std::move(hole)}});
      }
   }
   return shapes;
}

static std::vector<std::vector<Shape>> ReadShapes(Bytes file)
{
   static constexpr std::size_t kHeader_       = 100;
   static constexpr std::size_t kRecordHeader_ = 8;

   std::vector<std::vector<Shape>> shapes {};
   std::size_t                     offset = kHeader_;
   while (offset + kRecordHeader_ <= file.size())
   {
      // Counted in words of two bytes
      const std::size_t length =
         std::size_t {Read<std::uint32_t>(
            file, offset + sizeof(std::uint32_t), std::endian::big)} *
         2;
      offset += kRecordHeader_;
      shapes.push_back(
         ReadShape(file.subspan(offset, std::min(length, file.size() - offset))));
      offset += length;
   }
   return shapes;
}

static std::vector<boost::json::object> ReadTable(Bytes file)
{
   static constexpr std::size_t  kFieldSize_ = 32;
   static constexpr std::size_t  kNameSize_  = 11;
   static constexpr std::size_t  kWidth_     = 16;
   static constexpr std::uint8_t kEnd_       = 0x0D;

   struct Field
   {
      std::string name_ {};
      std::size_t width_ {};
   };

   const auto getText = [&](std::size_t offset, std::size_t size)
   {
      std::string text {};
      for (const std::uint8_t byte : file.subspan(offset, size))
      {
         if (byte == 0)
         {
            break;
         }
         text.push_back(static_cast<char>(byte));
      }
      return boost::algorithm::trim_copy(text);
   };

   std::vector<Field> fields {};
   for (std::size_t offset = kFieldSize_;
        offset + kFieldSize_ <= file.size() && file[offset] != kEnd_;
        offset += kFieldSize_)
   {
      fields.push_back({.name_  = getText(offset, kNameSize_),
                        .width_ = file[offset + kWidth_]});
   }

   const std::size_t count  = Read<std::uint32_t>(file, 4, std::endian::little);
   const std::size_t header = Read<std::uint16_t>(file, 8, std::endian::little);
   const std::size_t size  = Read<std::uint16_t>(file, 10, std::endian::little);
   std::size_t       width = 1; // One byte says whether a row is deleted
   for (const Field& field : fields)
   {
      width += field.width_;
   }

   std::vector<boost::json::object> rows {};
   if (size < width)
   {
      return rows;
   }
   for (std::size_t row = 0;
        row < count && header + (row + 1) * size <= file.size();
        ++row)
   {
      boost::json::object values {};
      std::size_t         offset = header + row * size + 1;
      for (const Field& field : fields)
      {
         values.insert_or_assign(field.name_, getText(offset, field.width_));
         offset += field.width_;
      }
      rows.push_back(std::move(values));
   }
   return rows;
}

std::optional<std::map<std::string, std::vector<Feature>>>
ReadZippedShapefiles(const std::string& zip)
{
   static const std::string kShapes_ {".shp"};

   std::istringstream   stream {zip};
   zip::ZipStreamReader reader {stream};
   if (!reader.IsOpen())
   {
      return std::nullopt;
   }

   std::map<std::string, std::vector<Feature>> files {};
   for (const std::string& name : reader.ListFiles())
   {
      if (!name.ends_with(kShapes_))
      {
         continue;
      }
      const std::string base = name.substr(0, name.size() - kShapes_.size());

      std::vector<std::uint8_t> shapeFile {};
      std::vector<std::uint8_t> tableFile {};
      reader.ReadFile(name, shapeFile);
      reader.ReadFile(base + ".dbf", tableFile);

      auto shapes = ReadShapes(shapeFile);
      auto rows   = ReadTable(tableFile);
      if (shapes.size() != rows.size())
      {
         logger_->warn("{} shapes and {} rows", shapes.size(), rows.size());
         return std::nullopt;
      }

      std::vector<Feature>& features = files[base];
      for (std::size_t i = 0; i < rows.size(); ++i)
      {
         features.push_back({.properties_ = std::move(rows[i]),
                             .shapes_     = std::move(shapes[i])});
      }
   }
   return files;
}

std::optional<std::vector<Feature>> ReadZippedShapefile(const std::string& zip)
{
   auto files = ReadZippedShapefiles(zip);
   if (!files.has_value() || files->empty() || files->begin()->second.empty())
   {
      return std::nullopt;
   }
   return std::move(files->begin()->second);
}

} // namespace scwx::outlook
