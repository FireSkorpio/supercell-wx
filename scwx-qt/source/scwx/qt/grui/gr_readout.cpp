#include <scwx/qt/grui/gr_readout.hpp>
#include <scwx/common/color_table.hpp>
#include <scwx/qt/config/radar_site.hpp>
#include <scwx/qt/manager/timeline_manager.hpp>
#include <scwx/qt/map/map_widget.hpp>
#include <scwx/qt/settings/unit_settings.hpp>
#include <scwx/qt/types/unit_types.hpp>
#include <scwx/qt/util/geographic_lib.hpp>
#include <scwx/qt/view/radar_product_view.hpp>
#include <scwx/util/time.hpp>
#include <scwx/wsr88d/wsr88d_types.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <mutex>
#include <numbers>
#include <span>
#include <vector>

#include <boost/algorithm/string.hpp>
#include <QLocale>

namespace scwx::qt::grui
{

static QString FormatValue(const view::RadarProductView& view, float value)
{
   // Same scaling as the tooltip in RadarProductLayer::RunMousePicking
   std::string units = view.units();

   if (!units.empty())
   {
      value *= view.unit_scale();
   }
   else if (const auto colorTable = view.color_table(); colorTable != nullptr)
   {
      value = value * colorTable->scale() + colorTable->offset();
      units = colorTable->units();
   }

   // Correlation coefficient needs the second decimal place
   const int     precision = (std::abs(value) < 2.0f) ? 2 : 1;
   const QString number    = QString::number(value, 'f', precision);

   if (units.empty() || units.starts_with("?") ||
       boost::iequals(units, "NONE") || boost::iequals(units, "UNITLESS") ||
       view.IgnoreUnits())
   {
      return number;
   }

   const bool isWord =
      std::isalpha(static_cast<unsigned char>(units.at(0))) != 0;

   return number + (isWord ? QStringLiteral(" ") : QString {}) +
          QString::fromStdString(units);
}

static QString FormatLevel(const view::RadarProductView& view,
                           std::uint16_t                 level)
{
   const auto code = view.GetDataLevelCode(level);

   if (code.has_value() && *code != wsr88d::DataLevelCode::Blank &&
       *code != wsr88d::DataLevelCode::NoData &&
       *code != wsr88d::DataLevelCode::Topped)
   {
      const std::string& shortName = wsr88d::GetDataLevelCodeShortName(*code);
      return QString::fromStdString(
         shortName.empty() ? wsr88d::GetDataLevelCodeName(*code) : shortName);
   }

   const auto value = view.GetDataValue(level);

   return value.has_value() ? FormatValue(view, *value) : QString {};
}

Readout GetReadout(const map::MapWidget&     map,
                   const common::Coordinate& coordinate)
{
   Readout    readout {};
   const auto radarSite = map.GetRadarSite();

   if (radarSite == nullptr)
   {
      return readout;
   }

   const auto& unitSettings = settings::UnitSettings::Instance();

   const auto distance =
      util::GeographicLib::GetDistance(radarSite->latitude(),
                                       radarSite->longitude(),
                                       coordinate.latitude_,
                                       coordinate.longitude_);

   static constexpr double kFullCircle_ = 360.0;

   const double angle = util::GeographicLib::GetAngle(radarSite->latitude(),
                                                      radarSite->longitude(),
                                                      coordinate.latitude_,
                                                      coordinate.longitude_)
                           .value();
   const int azimuth =
      static_cast<int>(std::lround(angle < 0.0 ? angle + kFullCircle_ : angle)) %
      static_cast<int>(kFullCircle_);

   readout.azimuth_ =
      QStringLiteral("%1\u00b0").arg(azimuth, 3, 10, QLatin1Char {'0'});

   const auto distanceUnits = types::GetDistanceUnitsFromName(
      unitSettings.distance_units().GetValue());
   readout.range_ =
      QStringLiteral("%1 %2")
         .arg(distance.value() * common::kKilometersPerMeter *
                 types::GetDistanceUnitsScale(distanceUnits),
              0,
              'f',
              1)
         .arg(QString::fromStdString(
            types::GetDistanceUnitsAbbreviation(distanceUnits)))
         .trimmed();

   if (!HasSweep(map))
   {
      return readout;
   }

   const auto view = map.radar_product_view();

   const std::optional<float> elevation = view->elevation();
   if (elevation.has_value())
   {
      const units::length::meters<double> radarAltitude = radarSite->altitude();
      auto altitude = util::GeographicLib::GetRadarBeamAltititude(
         distance, units::angle::degrees<double>(*elevation), radarAltitude);

      const auto heightReference = types::GetRadarBeamHeightReferenceFromName(
         unitSettings.radar_beam_height_reference().GetValue());
      if (heightReference == types::RadarBeamHeightReference::AboveRadarLevel)
      {
         altitude -= radarAltitude;
      }

      const auto heightUnits = types::GetEchoTopsUnitsFromName(
         unitSettings.echo_tops_units().GetValue());
      const double height = altitude.value() * common::kKilometersPerMeter *
                            types::GetEchoTopsUnitsScale(heightUnits);

      if (heightUnits == types::EchoTopsUnits::Kilofeet)
      {
         static constexpr double kFeetPerKilofoot_ = 1000.0;
         readout.height_ =
            QLocale {QLocale::English}.toString(
               static_cast<qlonglong>(std::lround(height * kFeetPerKilofoot_))) +
            QStringLiteral(" ft");
      }
      else
      {
         readout.height_ =
            QStringLiteral("%1 %2")
               .arg(height, 0, 'f', 2)
               .arg(QString::fromStdString(
                  types::GetEchoTopsUnitsAbbreviation(heightUnits)))
               .trimmed();
      }

      readout.height_ +=
         QStringLiteral(" ") +
         QString::fromStdString(
            types::GetRadarBeamHeightReferenceAbbreviation(heightReference));
   }

   const std::optional<std::uint16_t> level = view->GetBinLevel(coordinate);
   if (level.has_value())
   {
      readout.value_ = FormatLevel(*view, *level);

      if (const std::string note = view->GetLevelNote(*level); !note.empty())
      {
         readout.value_ +=
            QStringLiteral(" ") + QString::fromStdString(note);
      }
   }

   return readout;
}

template<typename T>
static std::vector<bool> FindLevels(const void* data, std::size_t size)
{
   std::vector<bool> levels(std::size_t {std::numeric_limits<T>::max()} + 1u);
   const std::span   values {static_cast<const T*>(data), size / sizeof(T)};

   for (const T value : values)
   {
      levels[value] = true;
   }

   return levels;
}

bool HasSweep(const map::MapWidget& map)
{
   const auto view = map.radar_product_view();
   return view != nullptr &&
          view->load_status() !=
             types::RadarProductLoadStatus::ProductNotAvailable;
}

std::pair<QString, QString> GetSweepRange(const map::MapWidget& map)
{
   if (!HasSweep(map))
   {
      return {};
   }

   const auto view = map.radar_product_view();

   std::vector<bool> levels {};

   {
      // The sweep is rewritten on a worker thread. Never wait for it here.
      const std::unique_lock lock {view->sweep_mutex(), std::try_to_lock};
      if (!lock.owns_lock())
      {
         return {};
      }

      const auto [data, dataSize, componentSize] = view->GetMomentData();
      if (data == nullptr || dataSize == 0)
      {
         return {};
      }

      levels = (componentSize == 1) ? FindLevels<std::uint8_t>(data, dataSize) :
                                      FindLevels<std::uint16_t>(data, dataSize);
   }

   std::optional<float> minimum {};
   std::optional<float> maximum {};

   for (std::size_t i = 0; i < levels.size(); ++i)
   {
      if (!levels[i])
      {
         continue;
      }

      const auto level = static_cast<std::uint16_t>(i);
      const auto code  = view->GetDataLevelCode(level);

      // Skip range folded, missing and other marker levels
      if (code.has_value() && *code != wsr88d::DataLevelCode::Topped)
      {
         continue;
      }

      const std::optional<float> value = view->GetDataValue(level);
      if (value.has_value() && std::isfinite(*value))
      {
         minimum = std::min(minimum.value_or(*value), *value);
         maximum = std::max(maximum.value_or(*value), *value);
      }
   }

   if (!minimum.has_value() || !maximum.has_value())
   {
      return {};
   }

   return {FormatValue(*view, *maximum), FormatValue(*view, *minimum)};
}

std::chrono::system_clock::time_point GetSweepTime(const map::MapWidget& map)
{
   static constexpr std::chrono::system_clock::time_point kNone_ {};

   if (const auto view = map.radar_product_view();
       HasSweep(map) && view->sweep_time() != kNone_)
   {
      return view->sweep_time();
   }

   const auto selected =
      manager::TimelineManager::Instance()->GetSelectedTime();
   return selected != kNone_ ? selected : scwx::util::time::now();
}

QString GetMapScale(double latitude, double zoom)
{
   // Web Mercator with 512 pixel tiles, as used by MapLibre
   static constexpr double kEarthCircumferenceMeters_ = 40075016.686;
   static constexpr double kTileSize_                 = 512.0;
   static constexpr double kMetersPerKilometer_       = 1000.0;
   static constexpr double kRadiansPerDegree_ = std::numbers::pi / 180.0;

   const double metersPerPixel = kEarthCircumferenceMeters_ *
                                 std::cos(latitude * kRadiansPerDegree_) /
                                 (kTileSize_ * std::exp2(zoom));

   if (metersPerPixel >= kMetersPerKilometer_)
   {
      return QStringLiteral("%1 km/px").arg(
         metersPerPixel / kMetersPerKilometer_, 0, 'f', 1);
   }

   return QStringLiteral("%1 m/px").arg(std::lround(metersPerPixel));
}

} // namespace scwx::qt::grui
