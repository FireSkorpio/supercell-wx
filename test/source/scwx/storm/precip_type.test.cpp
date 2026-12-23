#include <scwx/storm/precip_type.hpp>

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace scwx::storm
{

using wsr88d::rda::DataBlockType;
using wsr88d::rda::ElevationScan;
using wsr88d::rda::GenericRadarData;

// The grid of the HRRR model
static const grib::LambertGrid::Definition kHrrr_ {.columns_      = 1799,
                                                   .rows_         = 1059,
                                                   .first_        = {21.138123, 237.280472},
                                                   .orientation_  = 262.5,
                                                   .parallel1_    = 38.5,
                                                   .parallel2_    = 38.5,
                                                   .columnMeters_ = 3000.0,
                                                   .rowMeters_    = 3000.0,
                                                   .earthMeters_  = 6371229.0};

static void Append(std::string& text, std::uint64_t value, std::size_t octets)
{
   for (std::size_t i = octets; i > 0; --i)
   {
      text.push_back(static_cast<char>(value >> ((i - 1) * 8) & 0xffu));
   }
}

static void AppendSection(std::string& text, std::uint8_t number, const std::string& body)
{
   Append(text, body.size() + 5, 4);
   Append(text, number, 1);
   text += body;
}

/** A message for a grid of 4 by 2 with the packing and data of the test. */
static std::string MakeMessage(const std::string& packing, const std::string& data)
{
   std::string grid {};
   Append(grid, 0, 1);
   Append(grid, 8, 4);
   Append(grid, 0, 2);
   Append(grid, 30, 2);
   Append(grid, 6, 1);
   grid.append(15, '\0');
   Append(grid, 4, 4);
   Append(grid, 2, 4);
   Append(grid, 38000000, 4);
   Append(grid, 262500000, 4);
   Append(grid, 8, 1);
   Append(grid, 38500000, 4);
   Append(grid, 262500000, 4);
   Append(grid, 3000000, 4);
   Append(grid, 3000000, 4);
   Append(grid, 0, 1);
   Append(grid, 0x40, 1);
   Append(grid, 38500000, 4);
   Append(grid, 38500000, 4);
   grid.append(8, '\0');

   std::string sections {};
   AppendSection(sections, 3, grid);
   AppendSection(sections, 4, std::string("\0\0\0\0\1\x24", 6));
   AppendSection(sections, 5, packing);
   AppendSection(sections, 6, "\xff");
   AppendSection(sections, 7, data);

   std::string message {"GRIB"};
   Append(message, 0, 3);
   Append(message, 2, 1);
   Append(message, 16 + sections.size() + 4, 8);
   return message + sections + "7777";
}

static std::string MakePacking(std::uint16_t kind, std::uint8_t bits)
{
   std::string packing {};
   Append(packing, 8, 4);
   Append(packing, kind, 2);
   Append(packing, 0x3f800000, 4); // 1.0
   Append(packing, 1, 2);          // Times two
   Append(packing, 0x8001, 2);     // Minus one: times ten
   Append(packing, bits, 1);
   Append(packing, 0, 1);
   return packing;
}

/** Groups of 3 and 5 values, with differences of the second order. */
static std::string MakeGroupedMessage()
{
   // 5 7 6 6 9 15 20 20. Second differences: -3 1 3 3 -1 -5. The smallest is
   // -5, so 2 6 8 8 4 0. The first two do not count.
   std::string packing = MakePacking(3, 4);
   Append(packing, 1, 1);
   Append(packing, 0, 1);
   Append(packing, 0, 8);
   Append(packing, 2, 4); // Groups
   Append(packing, 1, 1); // Width: 1 +
   Append(packing, 4, 1);
   Append(packing, 1, 4); // Length: 1 + 2 *
   Append(packing, 2, 1);
   Append(packing, 5, 4); // Last one
   Append(packing, 4, 1);
   Append(packing, 2, 1); // Order
   Append(packing, 2, 1);

   std::string data {};
   Append(data, 5, 2);
   Append(data, 7, 2);
   Append(data, 0x8005, 2);
   Append(data, 0x00, 1); // References 0 and 0
   Append(data, 0x13, 1); // Widths 2 and 4
   Append(data, 0x10, 1); // Lengths 3 and 5
   // 00 00 10, 0110 1000 1000 0100 0000
   Append(data, 0b00001001'10100010'00010000'00000000, 4);
   return MakeMessage(packing, data);
}

TEST(PrecipType, Grid)
{
   const grib::LambertGrid grid {kHrrr_};

   EXPECT_EQ(grid.GetIndex({21.138123, -122.719528}), 0u);
   // The other corner, from NOAA's description of the model
   EXPECT_EQ(grid.GetIndex({47.842195, -60.917193}), grid.size() - 1);
   EXPECT_FALSE(grid.GetIndex({61.2, -149.9}).has_value());
   EXPECT_FALSE(grid.GetIndex({18.4, -66.1}).has_value());
   EXPECT_FALSE(grid.GetIndex({NAN, NAN}).has_value());
}

TEST(PrecipType, SimplePacking)
{
   std::string data {};
   Append(data, 0x01234567, 4);

   const auto fields = grib::ParseGrib(MakeMessage(MakePacking(0, 4), data));
   ASSERT_TRUE(fields.has_value());
   ASSERT_EQ(fields->size(), 1u);
   EXPECT_EQ(fields->front().category_, 1);
   EXPECT_EQ(fields->front().number_, 36);
   EXPECT_EQ(fields->front().grid_.definition().columns_, 4u);
   EXPECT_EQ(fields->front().values_,
             (std::vector<float> {10, 30, 50, 70, 90, 110, 130, 150}));
}

TEST(PrecipType, GroupedPacking)
{
   const std::string message = MakeGroupedMessage();
   const auto        fields  = grib::ParseGrib(message + message);
   ASSERT_TRUE(fields.has_value());
   ASSERT_EQ(fields->size(), 2u);
   EXPECT_EQ(fields->back().values_,
             (std::vector<float> {110, 150, 130, 130, 190, 310, 410, 410}));
}

TEST(PrecipType, DamagedData)
{
   const std::string message = MakeGroupedMessage();

   for (std::size_t size = 1; size < message.size(); ++size)
   {
      EXPECT_FALSE(grib::ParseGrib(message.substr(0, size)).has_value());
   }
   // Nothing to expect, other than that it comes back
   for (std::size_t i = 0; i < message.size(); ++i)
   {
      for (const char value : {'\0', '\x7f', '\xff'})
      {
         std::string damaged = message;
         damaged[i]          = value;
         const auto fields   = grib::ParseGrib(damaged);
         if (fields.has_value() && !fields->empty())
         {
            EXPECT_EQ(fields->front().values_.size(),
                      fields->front().grid_.size());
         }
      }
   }
}

TEST(PrecipType, WetBulb)
{
   EXPECT_NEAR(GetWetBulb(20.0, 20.0), 20.0, 0.01);
   // 50% humidity, from the usual tables
   EXPECT_NEAR(GetWetBulb(20.0, 9.3), 13.8, 0.3);
   EXPECT_NEAR(GetWetBulb(3.0, -5.0), 0.0, 0.4);
}

TEST(PrecipType, Index)
{
   const std::string index =
      "1:0:d=2021021512:REFC:entire atmosphere:1 hour fcst:\n"
      "2:100:d=2021021512:TMP:2 m above ground:1 hour fcst:\n"
      "3:200:d=2021021512:POT:2 m above ground:1 hour fcst:\n"
      "4:300:d=2021021512:DPT:2 m above ground:1 hour fcst:\n"
      "5:400:d=2021021512:RH:2 m above ground:1 hour fcst:\n"
      "6:500:d=2021021512:CSNOW:surface:1 hour fcst:\n"
      "7:600:d=2021021512:CICEP:surface:1 hour fcst:\n"
      "8:700:d=2021021512:CFRZR:surface:1 hour fcst:\n"
      "9:800:d=2021021512:CRAIN:surface:1 hour fcst:\n";

   EXPECT_EQ(FindPrecipFields(index + "10:900:d=2021021512:SFCR:surface:\n"),
             (std::vector<ByteRange> {{100, 199}, {300, 399}, {500, 899}}));
   EXPECT_EQ(FindPrecipFields(index),
             (std::vector<ByteRange> {{100, 199}, {300, 399}, {500, {}}}));
   EXPECT_TRUE(FindPrecipFields("").empty());
   EXPECT_TRUE(FindPrecipFields("<html>\nnot found\n").empty());
   EXPECT_TRUE(FindPrecipFields(index.substr(0, index.find("9:800"))).empty());
}

/** Fields without precipitation, 5 degrees with a dew point of 4. */
static std::vector<grib::GribField> MakeFields(const grib::LambertGrid& grid)
{
   std::vector<grib::GribField> fields {};
   for (const std::uint8_t number : {33, 34, 35, 36})
   {
      fields.push_back({1, number, grid, std::vector<float>(grid.size(), 0.0f)});
   }
   fields.push_back({0, 0, grid, std::vector<float>(grid.size(), 278.15f)});
   fields.push_back({0, 6, grid, std::vector<float>(grid.size(), 277.15f)});
   return fields;
}

TEST(PrecipType, Map)
{
   auto definition     = kHrrr_;
   definition.columns_ = 100;
   definition.rows_    = 21;
   definition.first_   = {38.23, 262.5};
   const grib::LambertGrid grid {definition};

   auto fields = MakeFields(grid);
   for (std::size_t i = 0; i < grid.size(); ++i)
   {
      const std::size_t column = i % definition.columns_;
      if (column >= 50)
      {
         fields[4].values_[i] = 270.15f; // -3
         fields[5].values_[i] = 269.15f;
      }
      fields[0].values_[i] = column == 0 || column == 60 ? 1.0f : 0.0f;
      fields[3].values_[i] = column == 5 ? 1.0f : 0.0f; // In the warm part
      fields[1].values_[i] = column == 60 ? 1.0f : 0.0f;
      fields[2].values_[i] = column == 90 ? 1.0f : 0.0f;
   }

   const auto map = MakePrecipTypeMap(fields);
   ASSERT_NE(map, nullptr);

   const auto get = [&](int cell)
   {
      // Along the grid, where a degree of longitude is about 87 km
      const double longitude = -97.5 + cell * 3.0 / 87.09;
      return map->Get({38.5, longitude});
   };
   EXPECT_EQ(get(0), PrecipType::Rain);
   EXPECT_EQ(get(5), PrecipType::Snow);
   EXPECT_EQ(get(8), PrecipType::Rain); // Close to it, but too warm
   EXPECT_EQ(get(60), PrecipType::FreezingRain);
   EXPECT_EQ(get(65), PrecipType::FreezingRain);
   EXPECT_EQ(get(75), PrecipType::Snow); // Only cold
   EXPECT_EQ(get(90), PrecipType::Mix);
   EXPECT_EQ(get(-5), std::nullopt);

   fields.pop_back();
   EXPECT_EQ(MakePrecipTypeMap(fields), nullptr);
}

// Private to this file, as other tests have classes of the same name
namespace
{

class FakeReflectivity : public GenericRadarData::MomentDataBlock
{
public:
   std::uint16_t number_of_data_moment_gates() const override
   {
      return static_cast<std::uint16_t>(levels_.size());
   }
   units::kilometers<float> data_moment_range() const override
   {
      return units::kilometers<float> {2.0f};
   }
   std::int16_t             data_moment_range_raw() const override { return 2000; }
   units::kilometers<float> data_moment_range_sample_interval() const override
   {
      return units::kilometers<float> {10.0f};
   }
   std::uint16_t data_moment_range_sample_interval_raw() const override
   {
      return 10000;
   }
   std::int16_t snr_threshold_raw() const override { return 16; }
   std::uint8_t data_word_size() const override { return 8; }
   float        scale() const override { return 2.0f; }
   float        offset() const override { return 66.0f; }
   const void*  data_moments() const override { return levels_.data(); }

private:
   std::vector<std::uint8_t> levels_ {0, 1, 10, 100, 100, 100};
};

class FakeReflectivityRadial : public GenericRadarData
{
public:
   explicit FakeReflectivityRadial(float azimuth) : azimuth_ {azimuth} {}

   std::uint32_t         collection_time() const override { return 1234; }
   std::uint16_t         modified_julian_date() const override { return 20000; }
   units::degrees<float> azimuth_angle() const override
   {
      return units::degrees<float> {azimuth_};
   }
   std::uint16_t azimuth_number() const override { return 1; }
   std::uint16_t elevation_number() const override { return 1; }
   std::uint16_t volume_coverage_pattern_number() const override { return 212; }
   std::shared_ptr<MomentDataBlock>
   moment_data_block(DataBlockType type) const override
   {
      return type == DataBlockType::MomentRef ||
                   type == DataBlockType::MomentCfp ?
                block_ :
                nullptr;
   }
   bool Parse(std::istream& /*is*/) override { return false; }

private:
   float                             azimuth_;
   std::shared_ptr<FakeReflectivity> block_ {
      std::make_shared<FakeReflectivity>()};
};

} // namespace

TEST(PrecipType, Scan)
{
   auto definition     = kHrrr_;
   definition.columns_ = 101;
   definition.rows_    = 101;
   definition.first_   = {37.127, 260.8}; // About 150 km to the southwest
   const grib::LambertGrid grid {definition};

   // Snow from 35 km east of the radar on
   const common::Coordinate radar {38.5, -97.5};
   const std::size_t        middle = grid.GetIndex(radar).value() % 101;
   auto                     fields = MakeFields(grid);
   for (std::size_t i = 0; i < grid.size(); ++i)
   {
      fields[i % 101 >= middle + 12 ? 3 : 0].values_[i] = 1.0f;
   }
   const auto map = MakePrecipTypeMap(fields);
   ASSERT_NE(map, nullptr);

   auto scan = std::make_shared<ElevationScan>();
   scan->emplace(0, std::make_shared<FakeReflectivityRadial>(90.0f));
   scan->emplace(1, std::make_shared<FakeReflectivityRadial>(270.0f));

   EXPECT_EQ(GetPrecipScan(scan, nullptr, radar, 0.5f), scan);

   const auto result = GetPrecipScan(scan, map, radar, 0.5f);
   ASSERT_NE(result, scan);
   EXPECT_EQ(GetPrecipScan(scan, map, radar, 0.5f), result);

   const auto getLevels = [&](std::uint16_t radial)
   {
      const auto block =
         result->at(radial)->moment_data_block(DataBlockType::MomentRef);
      EXPECT_EQ(block->data_word_size(), 16);
      EXPECT_EQ(block->offset(), 66.0f);
      const auto* levels =
         static_cast<const std::uint16_t*>(block->data_moments());
      return std::vector<std::uint16_t> {levels, levels + 6};
   };
   // Gates at 2, 12, 22, 32, 42 and 52 km. The third is below the noise.
   EXPECT_EQ(getLevels(0),
             (std::vector<std::uint16_t> {0, 1, 0, 100, 868, 868}));
   EXPECT_EQ(getLevels(1),
             (std::vector<std::uint16_t> {0, 1, 0, 100, 100, 100}));
   EXPECT_EQ(result->at(0)->moment_data_block(DataBlockType::MomentCfp),
             nullptr);
}

} // namespace scwx::storm
