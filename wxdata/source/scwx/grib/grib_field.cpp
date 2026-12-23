#include <scwx/grib/grib_field.hpp>
#include <scwx/util/logger.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>

namespace scwx::grib
{

static const std::string logPrefix_ = "scwx::grib::grib_field";
static const auto        logger_    = util::Logger::Create(logPrefix_);

static constexpr std::size_t kBitsPerByte_ = 8;

// Far more than any model for the United States has
static constexpr std::size_t kMostValues_ = 20'000'000;

namespace
{

class GribError : public std::runtime_error
{
   using std::runtime_error::runtime_error;
};

/** A section, with bytes counted from 1 like in the documentation. */
class Section
{
public:
   explicit Section(std::string_view data) : data_ {data} {}

   [[nodiscard]] std::uint64_t Get(std::size_t octet, std::size_t count) const
   {
      if (octet == 0 || octet - 1 + count > data_.size())
      {
         throw GribError("Section too short");
      }
      std::uint64_t value = 0;
      for (const char byte : data_.substr(octet - 1, count))
      {
         value = value << kBitsPerByte_ | static_cast<std::uint8_t>(byte);
      }
      return value;
   }

   /** The first bit is the sign, and not a two's complement. */
   [[nodiscard]] std::int64_t GetSigned(std::size_t octet,
                                        std::size_t count) const
   {
      const std::uint64_t value = Get(octet, count);
      const std::uint64_t sign  = std::uint64_t {1}
                                 << (count * kBitsPerByte_ - 1);
      const auto size = static_cast<std::int64_t>(value & (sign - 1));
      return (value & sign) != 0 ? -size : size;
   }

   [[nodiscard]] std::string_view From(std::size_t octet) const
   {
      return data_.substr(std::min(octet - 1, data_.size()));
   }

private:
   std::string_view data_;
};

class BitReader
{
public:
   explicit BitReader(std::string_view data) : data_ {data} {}

   [[nodiscard]] std::uint32_t Read(std::size_t bits)
   {
      static constexpr std::size_t kMostBits_ = 32;
      if (bits > kMostBits_ ||
          position_ + bits > data_.size() * kBitsPerByte_)
      {
         throw GribError("Not enough data");
      }

      std::uint64_t     value = 0;
      const std::size_t first = position_ / kBitsPerByte_;
      const std::size_t end =
         (position_ + bits + kBitsPerByte_ - 1) / kBitsPerByte_;
      for (std::size_t i = first; i < end; ++i)
      {
         value = value << kBitsPerByte_ | static_cast<std::uint8_t>(data_[i]);
      }
      position_ += bits;

      return static_cast<std::uint32_t>(
         value >> (end * kBitsPerByte_ - position_) &
         ((std::uint64_t {1} << bits) - 1));
   }

   /** Lists are filled up to whole bytes. */
   void SkipToByte()
   {
      position_ =
         (position_ + kBitsPerByte_ - 1) / kBitsPerByte_ * kBitsPerByte_;
   }

private:
   std::string_view data_;
   std::size_t      position_ {0};
};

} // namespace

// Octet numbers are from the WMO Manual on Codes, volume I.2, FM 92 GRIB
// NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers)

static LambertGrid ReadGrid(const Section& section)
{
   if (section.Get(13, 2) != 30)
   {
      throw GribError("Not a Lambert conformal grid");
   }
   // A sphere with this radius
   if (section.Get(15, 1) != 6)
   {
      throw GribError("Unknown shape of the earth");
   }
   // Eastward, northward, one row after the other
   if (section.Get(65, 1) != 0x40 || section.Get(64, 1) != 0)
   {
      throw GribError("Unknown order of the grid");
   }

   static constexpr double kMillionths_  = 1e-6;
   static constexpr double kThousandths_ = 1e-3;
   static constexpr double kEarthMeters_ = 6371229.0;

   const auto getDegrees = [&](std::size_t octet)
   {
      return static_cast<double>(section.GetSigned(octet, 4)) * kMillionths_;
   };

   const LambertGrid::Definition definition {
      .columns_      = section.Get(31, 4),
      .rows_         = section.Get(35, 4),
      .first_        = {getDegrees(39), getDegrees(43)},
      .orientation_  = getDegrees(52),
      .parallel1_    = getDegrees(66),
      .parallel2_    = getDegrees(70),
      .columnMeters_ = static_cast<double>(section.Get(56, 4)) * kThousandths_,
      .rowMeters_    = static_cast<double>(section.Get(60, 4)) * kThousandths_,
      .earthMeters_  = kEarthMeters_};

   if (definition.columns_ == 0 || definition.rows_ == 0 ||
       definition.columns_ > kMostValues_ ||
       definition.rows_ > kMostValues_ / definition.columns_ ||
       definition.columnMeters_ <= 0.0 || definition.rowMeters_ <= 0.0 ||
       definition.parallel1_ <= 0.0 || definition.parallel2_ <= 0.0 ||
       definition.parallel1_ >= 90.0 || definition.parallel2_ >= 90.0)
   {
      throw GribError("Unusable grid");
   }
   return LambertGrid {definition};
}

/** Numbers of template 5.2 or 5.3, before scaling. */
static std::vector<std::int64_t> ReadGroups(const Section&   packing,
                                            std::string_view data,
                                            std::size_t      size,
                                            bool             differences)
{
   if (packing.Get(22, 1) != 1 || packing.Get(23, 1) != 0)
   {
      throw GribError("Missing values are not supported");
   }

   const std::size_t referenceBits  = packing.Get(20, 1);
   const std::size_t groups         = packing.Get(32, 4);
   const std::size_t widthReference = packing.Get(36, 1);
   const std::size_t widthBits      = packing.Get(37, 1);
   const std::size_t lengthBase     = packing.Get(38, 4);
   const std::size_t lengthStep     = packing.Get(42, 1);
   const std::size_t lastLength     = packing.Get(43, 4);
   const std::size_t lengthBits     = packing.Get(47, 1);
   const std::size_t order          = differences ? packing.Get(48, 1) : 0;
   const std::size_t extraOctets    = differences ? packing.Get(49, 1) : 0;

   if (groups == 0 || groups > size || order > 2 || order > size ||
       (order > 0 && (extraOctets == 0 || extraOctets > 4)))
   {
      throw GribError("Unusable packing");
   }

   // The first values as they are, and the smallest difference
   std::vector<std::int64_t> firstValues {};
   std::int64_t              smallest = 0;
   if (order > 0)
   {
      const Section extra {data};
      for (std::size_t i = 0; i < order; ++i)
      {
         firstValues.push_back(
            extra.GetSigned(1 + i * extraOctets, extraOctets));
      }
      smallest = extra.GetSigned(1 + order * extraOctets, extraOctets);
      data.remove_prefix((order + 1) * extraOctets);
   }

   BitReader  bits {data};
   const auto readList = [&](std::size_t width)
   {
      std::vector<std::size_t> list(groups);
      for (std::size_t& value : list)
      {
         value = bits.Read(width);
      }
      bits.SkipToByte();
      return list;
   };
   const auto references = readList(referenceBits);
   const auto widths     = readList(widthBits);
   const auto lengths    = readList(lengthBits);

   std::vector<std::int64_t> values {};
   values.reserve(size);
   for (std::size_t group = 0; group < groups; ++group)
   {
      const std::size_t width = widthReference + widths[group];
      const std::size_t length =
         group + 1 == groups ? lastLength :
                               lengthBase + lengths[group] * lengthStep;
      if (length > size - values.size())
      {
         throw GribError("Too many values");
      }
      for (std::size_t i = 0; i < length; ++i)
      {
         values.push_back(
            static_cast<std::int64_t>(references[group] + bits.Read(width)));
      }
   }
   if (values.size() != size)
   {
      throw GribError("Too few values");
   }

   for (std::size_t i = 0; i < order; ++i)
   {
      values[i] = firstValues[i];
   }
   for (std::size_t i = order; order > 0 && i < size; ++i)
   {
      // Wraps around instead of overflowing when the data is damaged
      const auto last = static_cast<std::uint64_t>(values[i - 1]);
      auto       sum  = static_cast<std::uint64_t>(values[i]) +
                 static_cast<std::uint64_t>(smallest) + last;
      if (order == 2)
      {
         sum += last - static_cast<std::uint64_t>(values[i - 2]);
      }
      values[i] = static_cast<std::int64_t>(sum);
   }
   return values;
}

static std::vector<float>
ReadValues(const Section& packing, std::string_view data, std::size_t size)
{
   if (packing.Get(6, 4) != size)
   {
      throw GribError("Not every place has a value");
   }

   const auto        kind = packing.Get(10, 2);
   const std::size_t bits = packing.Get(20, 1);
   const auto        reference =
      std::bit_cast<float>(static_cast<std::uint32_t>(packing.Get(12, 4)));
   const double binary =
      std::exp2(static_cast<double>(packing.GetSigned(16, 2)));
   const double decimal =
      std::pow(10.0, -static_cast<double>(packing.GetSigned(18, 2)));

   const auto scale = [&](auto value)
   {
      return static_cast<float>(
         (reference + static_cast<double>(value) * binary) * decimal);
   };

   std::vector<float> values(size);
   if (kind == 0)
   {
      BitReader reader {data};
      for (float& value : values)
      {
         value = scale(reader.Read(bits));
      }
   }
   else if (kind == 2 || kind == 3)
   {
      const auto numbers = ReadGroups(packing, data, size, kind == 3);
      for (std::size_t i = 0; i < size; ++i)
      {
         values[i] = scale(numbers[i]);
      }
   }
   else
   {
      throw GribError("Unknown packing");
   }
   return values;
}

/** @return How long the message is */
static std::size_t ReadMessage(std::string_view        data,
                               std::vector<GribField>& fields)
{
   static constexpr std::size_t kIndicatorSize_ = 16;
   static constexpr std::size_t kEndSize_       = 4;

   const Section indicator {data.substr(0, kIndicatorSize_)};
   if (!data.starts_with("GRIB") || indicator.Get(8, 1) != 2)
   {
      throw GribError("Not GRIB edition 2");
   }
   const std::size_t size = indicator.Get(9, 8);
   if (size > data.size() || size < kIndicatorSize_ + kEndSize_ ||
       data.substr(size - kEndSize_, kEndSize_) != "7777")
   {
      throw GribError("Message cut off");
   }

   std::optional<LambertGrid> grid {};
   std::optional<Section>     product {};
   std::optional<Section>     packing {};

   std::string_view rest =
      data.substr(kIndicatorSize_, size - kIndicatorSize_ - kEndSize_);
   while (!rest.empty())
   {
      const Section     start {rest};
      const std::size_t length = start.Get(1, 4);
      const auto        number = start.Get(5, 1);
      if (length < 5 || length > rest.size())
      {
         throw GribError("Section cut off");
      }
      const Section section {rest.substr(0, length)};
      rest.remove_prefix(length);

      switch (number)
      {
      case 3:
         grid = ReadGrid(section);
         break;

      case 4:
         product = section;
         break;

      case 5:
         packing = section;
         break;

      case 6:
         if (section.Get(6, 1) != 255)
         {
            throw GribError("Missing values are not supported");
         }
         break;

      case 7:
         if (!grid.has_value() || !product.has_value() || !packing.has_value())
         {
            throw GribError("Data without a description");
         }
         fields.push_back(
            {.category_ = static_cast<std::uint8_t>(product->Get(10, 1)),
             .number_   = static_cast<std::uint8_t>(product->Get(11, 1)),
             .grid_     = *grid,
             .values_ = ReadValues(*packing, section.From(6), grid->size())});
         break;

      default:
         break;
      }
   }
   return size;
}

// NOLINTEND(cppcoreguidelines-avoid-magic-numbers)

std::optional<std::vector<GribField>> ParseGrib(std::string_view data)
{
   std::vector<GribField> fields {};
   try
   {
      while (!data.empty())
      {
         data.remove_prefix(ReadMessage(data, fields));
      }
   }
   catch (const GribError& ex)
   {
      logger_->warn("Unusable GRIB data: {}", ex.what());
      return std::nullopt;
   }
   return fields;
}

} // namespace scwx::grib
