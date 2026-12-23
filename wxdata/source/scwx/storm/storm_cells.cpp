#include <scwx/storm/storm_cells.hpp>
#include <scwx/spotter/spotter_tracker.hpp>
#include <scwx/util/time.hpp>
#include <scwx/wsr88d/rpg/graphic_product_message.hpp>
#include <scwx/wsr88d/rpg/rpg_types.hpp>
#include <scwx/wsr88d/rpg/storm_id_symbol_packet.hpp>
#include <scwx/wsr88d/rpg/storm_tracking_information_message.hpp>

#include <algorithm>
#include <cmath>
#include <regex>
#include <tuple>

namespace scwx::storm
{

static constexpr double kMilesPerNauticalMile_ = 1.150779448;
static constexpr double kMilesPerKilometer_    = 0.621371192;
static constexpr double kFullCircle_           = 360.0;
static constexpr double kHalfCircle_           = 180.0;

static StormCell* Find(std::vector<StormCell>& cells, const std::string& id)
{
   const auto it = std::ranges::find(cells, id, &StormCell::id_);
   return it != cells.end() ? &*it : nullptr;
}

template<typename Handler>
static void
ForEachTableLine(const wsr88d::rpg::GraphicProductMessage& message,
                 Handler                                   handler)
{
   const auto table = message.tabular_block();
   if (table == nullptr)
   {
      return;
   }
   for (const auto& page : table->page_list())
   {
      for (const std::string& line : page)
      {
         handler(line);
      }
   }
}

std::vector<StormCell>
GetStormCells(const wsr88d::rpg::StormTrackingInformationMessage& message,
              const common::Coordinate&                          radar)
{
   std::vector<StormCell> cells {};

   const auto symbology = message.symbology_block();
   const auto time      = message.date_time();
   if (symbology == nullptr || !time.has_value())
   {
      return cells;
   }

   for (std::uint16_t layer = 0; layer < symbology->number_of_layers(); ++layer)
   {
      for (const auto& packet : symbology->packet_list(layer))
      {
         const auto symbol =
            std::dynamic_pointer_cast<wsr88d::rpg::StormIdSymbolPacket>(packet);
         if (symbol == nullptr)
         {
            continue;
         }

         for (std::size_t i = 0; i < symbol->RecordCount(); ++i)
         {
            const std::string id     = symbol->storm_id(i);
            const auto        record = message.sti_record(id);
            if (record == nullptr || Find(cells, id) != nullptr)
            {
               continue;
            }

            StormCell cell {};
            cell.id_   = id;
            cell.time_ = *time;

            // Quarter kilometers east and north of the radar. The table has the
            // same position, rounded to a degree and a nautical mile.
            static constexpr double kPerKilometer_ = 4.0;
            const double east  = symbol->i_position(i) / kPerKilometer_;
            const double north = symbol->j_position(i) / kPerKilometer_;
            cell.position_     = MoveAlong(
               radar,
               std::atan2(east, north) / common::kDegreesToRadians,
               std::hypot(east, north) * kMilesPerKilometer_);

            if (record->direction_.has_value() && record->speed_.has_value())
            {
               // The radar gives the direction the storm comes from
               cell.motion_ = Motion {
                  std::fmod(record->direction_->value() + kHalfCircle_,
                            kFullCircle_),
                  record->speed_->value() * kMilesPerNauticalMile_};
            }
            if (record->maxDbz_.has_value())
            {
               cell.maxDbz_ = *record->maxDbz_;
            }
            if (record->maxDbzHeight_.has_value())
            {
               cell.maxDbzFeet_ =
                  static_cast<int>(record->maxDbzHeight_->value());
            }
            cells.push_back(std::move(cell));
         }
      }
   }

   return cells;
}

// The table is stamped with the start of the scan, but shows where the rotation
// was at the last low sweep. That one is near three quarters of the scan. Against
// the velocity data of KINX on 2024-05-07 and KDGX on 2023-03-25 this put it within
// 1 to 2 miles, where the start of the scan put it 3 to 4 miles ahead.
static TimePoint GetRotationTime(const wsr88d::rpg::GraphicProductMessage& message)
{
   const auto description = message.description_block();
   if (description == nullptr)
   {
      return {};
   }

   static constexpr double kPartOfScan_ = 0.75;
   static constexpr auto   kLongestScan_ = std::chrono::minutes {15};

   const TimePoint start =
      util::TimePoint(description->volume_scan_date(),
                      description->volume_scan_start_time() * 1000);
   const TimePoint end =
      util::TimePoint(description->generation_date_of_product(),
                      description->generation_time_of_product() * 1000);
   if (end <= start || end - start > kLongestScan_)
   {
      return start;
   }
   return start + std::chrono::duration_cast<TimePoint::duration>(
                     (end - start) * kPartOfScan_);
}

std::vector<Rotation>
GetRotations(const wsr88d::rpg::GraphicProductMessage& message,
             const common::Coordinate&                 radar)
{
   // CIRC  AZRAN   SR STM |-LOW LEVEL-|  |--DEPTH--|  |-MAX RV-| TVS
   //  ID   deg/nm     ID  RV   DV  BASE  kft STMREL%  kft    kts
   //  709  321/ 37 14L J3  75  138  < 3   >18   26       5     81  N
   static const std::regex kLine_ {
      R"(^\s*\d+\s+(\d+)/\s*(\d+)\s+(\d+)([A-Z]?)\s+([A-Z]\d)\s+(\d+)\s+\d+)"
      R"(\s+[<>]?\s*\d+\s+[<>]?\s*\d+\s+\d+\s+[<>]?\s*\d+\s+(\d+)\s+([YN])\b.*)"};

   std::vector<Rotation> rotations {};
   const TimePoint       time = GetRotationTime(message);

   ForEachTableLine(
      message,
      [&](const std::string& line)
      {
         std::smatch match;
         if (!std::regex_match(line, match, kLine_))
         {
            return;
         }

         Rotation rotation {};
         rotation.stormId_       = match[5];
         rotation.rank_          = std::stoi(match[3]);
         rotation.rankText_      = match[3].str() + match[4].str();
         rotation.lowLevelKnots_ = std::stoi(match[6]);
         rotation.maxKnots_      = std::stoi(match[7]);
         rotation.tvs_           = match[8] == "Y";
         rotation.time_          = time;
         rotation.position_      = MoveAlong(
            radar,
            std::stod(match[1]),
            std::stod(match[2]) * kMilesPerNauticalMile_);
         rotations.push_back(std::move(rotation));
      });

   return rotations;
}

std::vector<TornadoSignature>
GetTornadoSignatures(const wsr88d::rpg::GraphicProductMessage& message,
                     const common::Coordinate&                 radar)
{
   // Feat  Storm   AZ/RAN  AVGDV  LLDV  MXDV/Hgt   Depth    Base/Top
   // Type    ID   (deg,nm)  (kt)  (kt)  (kt,kft)   (kft)     (kft)
   //  TVS    M9    76/ 40    38    40    78/ 9.1   >16.8  < 3.0/ 19.8
   static const std::regex kLine_ {
      R"(^\s*(E?TVS)\s+(\S+)\s+(\d+)/\s*(\d+)\s+(\d+)\s+(\d+)\s+(\d+)/.*)"};

   std::vector<TornadoSignature> signatures {};
   const TimePoint               time = GetRotationTime(message);

   ForEachTableLine(message,
                    [&](const std::string& line)
                    {
                       std::smatch match;
                       if (!std::regex_match(line, match, kLine_))
                       {
                          return;
                       }
                       signatures.push_back(
                          {.stormId_       = match[2],
                           .elevated_      = match[1] == "ETVS",
                           .averageKnots_  = std::stoi(match[5]),
                           .lowLevelKnots_ = std::stoi(match[6]),
                           .maxKnots_      = std::stoi(match[7]),
                           .position_      = MoveAlong(
                              radar,
                              std::stod(match[3]),
                              std::stod(match[4]) * kMilesPerNauticalMile_),
                           .time_ = time});
                    });

   return signatures;
}

void AddRotation(std::vector<StormCell>&                   cells,
                 const wsr88d::rpg::GraphicProductMessage& message,
                 const common::Coordinate&                 radar)
{
   // The radar names the nearest storm, however far that is
   static constexpr double kFarthestMiles_ = 12.0;

   for (Rotation& rotation : GetRotations(message, radar))
   {
      StormCell* cell = Find(cells, rotation.stormId_);
      if (cell == nullptr ||
          spotter::GetDistanceMiles(cell->position_.latitude_,
                                    cell->position_.longitude_,
                                    rotation.position_.latitude_,
                                    rotation.position_.longitude_) >
             kFarthestMiles_)
      {
         continue;
      }

      const auto strength = [](const Rotation& r)
      { return std::make_tuple(r.tvs_, r.rank_, r.lowLevelKnots_); };

      if (!cell->rotation_.has_value() ||
          strength(rotation) > strength(*cell->rotation_))
      {
         cell->rotation_ = std::move(rotation);
      }
   }
}

void AddHail(std::vector<StormCell>&                   cells,
             const wsr88d::rpg::GraphicProductMessage& message)
{
   // STORM  PROBABILITY OF   PROBABILITY OF  MAX EXPECTED
   //   ID   SEVERE HAIL (%)     HAIL (%)     HAIL SIZE (IN)
   //   U5         50               100            1.25
   static const std::regex kLine_ {
      R"(^\s*([A-Z]\d)\s+(\d+)\s+(\d+)\s+([<>]?)\s*(\d*\.\d+)\s*$)"};

   ForEachTableLine(message,
                    [&](const std::string& line)
                    {
                       std::smatch match;
                       if (std::regex_match(line, match, kLine_))
                       {
                          if (StormCell* cell = Find(cells, match[1]);
                              cell != nullptr)
                          {
                             cell->hail_ =
                                Hail {.severePercent_ = std::stoi(match[2]),
                                      .anyPercent_    = std::stoi(match[3]),
                                      .inches_        = std::stod(match[5]),
                                      .lessThan_      = match[4] == "<"};
                          }
                       }
                    });
}

} // namespace scwx::storm
