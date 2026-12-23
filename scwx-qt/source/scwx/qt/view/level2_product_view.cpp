#include <scwx/qt/view/level2_product_view.hpp>
#include <scwx/qt/grui/gr_custom_products.hpp> // FORK
#include <scwx/qt/grui/gr_freezing_level.hpp> // FORK
#include <scwx/qt/grui/gr_precip_types.hpp>   // FORK
#include <scwx/qt/grui/gr_storm_motion.hpp>   // FORK
#include <scwx/qt/settings/unit_settings.hpp>
#include <scwx/qt/types/unit_types.hpp>
#include <scwx/qt/util/geographic_lib.hpp>
#include <scwx/common/characters.hpp>
#include <scwx/common/constants.hpp>
#include <scwx/storm/column_scan.hpp>   // FORK
#include <scwx/storm/custom_scan.hpp>   // FORK
#include <scwx/storm/precip_type.hpp>   // FORK
#include <scwx/storm/velocity_scan.hpp> // FORK
#include <scwx/util/logger.hpp>
#include <scwx/util/threads.hpp>
#include <scwx/util/time.hpp>

#include <atomic>
#include <mutex>

#include <boost/range/irange.hpp>
#include <boost/timer/timer.hpp>

namespace scwx::qt::view
{

static const std::string logPrefix_ = "scwx::qt::view::level2_product_view";
static const auto        logger_    = scwx::util::Logger::Create(logPrefix_);

static constexpr std::uint32_t kMaxCoordinateGates_ =
   common::MAX_DATA_MOMENT_GATE_COORDINATES;

static constexpr std::uint8_t kDataWordSize8_ = 8u;

static constexpr std::size_t kVerticesPerGate_       = 6u;
static constexpr std::size_t kVerticesPerOriginGate_ = 3u;

static constexpr uint16_t RANGE_FOLDED      = 1u;
static constexpr uint32_t VERTICES_PER_BIN  = 6u;
static constexpr uint32_t VALUES_PER_VERTEX = 2u;

static const std::unordered_map<common::Level2Product,
                                wsr88d::rda::DataBlockType>
   blockTypes_ {
      {common::Level2Product::Reflectivity,
       wsr88d::rda::DataBlockType::MomentRef},
      {common::Level2Product::Velocity, wsr88d::rda::DataBlockType::MomentVel},
      {common::Level2Product::SpectrumWidth,
       wsr88d::rda::DataBlockType::MomentSw},
      {common::Level2Product::DifferentialReflectivity,
       wsr88d::rda::DataBlockType::MomentZdr},
      {common::Level2Product::DifferentialPhase,
       wsr88d::rda::DataBlockType::MomentPhi},
      {common::Level2Product::CorrelationCoefficient,
       wsr88d::rda::DataBlockType::MomentRho},
      {common::Level2Product::ClutterFilterPowerRemoved,
       wsr88d::rda::DataBlockType::MomentCfp},
      {common::Level2Product::StormRelativeVelocity, // FORK
       wsr88d::rda::DataBlockType::MomentVel},
      {common::Level2Product::NormalizedRotation, // FORK
       wsr88d::rda::DataBlockType::MomentVel},
      {common::Level2Product::EchoTops, // FORK
       wsr88d::rda::DataBlockType::MomentRef},
      {common::Level2Product::Vil, // FORK
       wsr88d::rda::DataBlockType::MomentRef},
      {common::Level2Product::VilDensity, // FORK
       wsr88d::rda::DataBlockType::MomentRef},
      {common::Level2Product::SevereHailProbability, // FORK
       wsr88d::rda::DataBlockType::MomentRef},
      {common::Level2Product::HailSize, // FORK
       wsr88d::rda::DataBlockType::MomentRef}};

// FORK: Products worked out from every tilt
static const std::unordered_map<common::Level2Product, storm::ColumnProduct>
   columnProducts_ {{common::Level2Product::EchoTops,
                     storm::ColumnProduct::EchoTop},
                    {common::Level2Product::Vil, storm::ColumnProduct::Vil},
                    {common::Level2Product::VilDensity,
                     storm::ColumnProduct::VilDensity},
                    {common::Level2Product::SevereHailProbability,
                     storm::ColumnProduct::SevereHailPercent},
                    {common::Level2Product::HailSize,
                     storm::ColumnProduct::HailInches}};

static const std::unordered_map<common::Level2Product, float> productScale_ {
   {common::Level2Product::CorrelationCoefficient, 100.0f}};

static const std::unordered_map<common::Level2Product, std::string>
   productUnits_ {{common::Level2Product::Reflectivity, "dBZ"},
                  {common::Level2Product::DifferentialReflectivity, "dB"},
                  {common::Level2Product::DifferentialPhase, "\302\260"},
                  {common::Level2Product::CorrelationCoefficient, "%"},
                  {common::Level2Product::ClutterFilterPowerRemoved, "dB"},
                  {common::Level2Product::Vil, "kg/m\302\262"},          // FORK
                  {common::Level2Product::VilDensity, "g/m\302\263"},    // FORK
                  {common::Level2Product::SevereHailProbability, "%"}, // FORK
                  {common::Level2Product::HailSize, "in"}};            // FORK

// FORK: A custom product in a built-in category has the units of that product
static const std::unordered_map<std::string, common::Level2Product>
   categoryProducts_ {
      {"BV", common::Level2Product::Velocity},
      {"SRV", common::Level2Product::StormRelativeVelocity},
      {"SW", common::Level2Product::SpectrumWidth},
      {"ET", common::Level2Product::EchoTops},
      {"CC", common::Level2Product::CorrelationCoefficient}};

class Level2ProductView::Impl
{
public:
   explicit Impl(Level2ProductView* self, common::Level2Product product) :
       self_ {self},
       product_ {product},
       selectedElevation_ {0.0f},
       elevationScan_ {nullptr},
       momentDataBlock0_ {nullptr},
       latitude_ {},
       longitude_ {},
       elevationCut_ {},
       elevationCuts_ {},
       range_ {},
       vcp_ {},
       sweepTime_ {},
       colorTable_ {},
       colorTableLut_ {},
       colorTableMin_ {2},
       colorTableMax_ {254},
       savedColorTable_ {nullptr},
       savedScale_ {0.0f},
       savedOffset_ {0.0f}
   {
      auto& unitSettings = settings::UnitSettings::Instance();

      SetProduct(product);

      otherUnitsCallbackUuid_ =
         unitSettings.other_units().RegisterValueChangedCallback(
            [this](const std::string& value) { UpdateOtherUnits(value); });
      speedUnitsCallbackUuid_ =
         unitSettings.speed_units().RegisterValueChangedCallback(
            [this](const std::string& value) { UpdateSpeedUnits(value); });

      UpdateOtherUnits(unitSettings.other_units().GetValue());
      UpdateSpeedUnits(unitSettings.speed_units().GetValue());
   }
   ~Impl()
   {
      auto& unitSettings = settings::UnitSettings::Instance();

      unitSettings.other_units().UnregisterValueChangedCallback(
         otherUnitsCallbackUuid_);
      unitSettings.speed_units().UnregisterValueChangedCallback(
         speedUnitsCallbackUuid_);
   };

   Impl(const Impl&)            = delete;
   Impl& operator=(const Impl&) = delete;

   Impl(Impl&&) noexcept            = delete;
   Impl& operator=(Impl&&) noexcept = delete;

   void ComputeCoordinates(
      const std::shared_ptr<wsr88d::rda::ElevationScan>& radarData,
      bool                                               smoothingEnabled);

   void SetProduct(const std::string& productName);
   void SetProduct(common::Level2Product product);
   void UpdateOtherUnits(const std::string& name);
   void UpdateSpeedUnits(const std::string& name);

   void ComputeEdgeValue();
   template<typename T>
   [[nodiscard]] inline T RemapDataMoment(T dataMoment) const;

   [[nodiscard]] std::size_t CoordinateOffset(std::uint32_t radial,
                                              std::uint32_t gate) const;
   static std::int32_t       DataMomentStartGate(
            const std::shared_ptr<wsr88d::rda::GenericRadarData::MomentDataBlock>&
               momentData);
   static bool IsRadarDataIncomplete(
      const std::shared_ptr<const wsr88d::rda::ElevationScan>& radarData);
   static units::degrees<float> NormalizeAngle(units::degrees<float> angle);

   // FORK: Folded velocity corrected, and the storm motion taken out
   [[nodiscard]] std::shared_ptr<wsr88d::rda::ElevationScan>
   GetVelocityScan(
      const std::shared_ptr<wsr88d::rda::ElevationScan>& radarData) const;
   [[nodiscard]] std::uint16_t GetLastVelocityLevel() const;

   // FORK: Every tilt in one sweep
   [[nodiscard]] static types::EchoTopsUnits GetEchoTopsUnits();
   [[nodiscard]] bool                        IsColumnProduct() const;
   [[nodiscard]] std::shared_ptr<wsr88d::rda::ElevationScan>
   GetColumnScan(const std::shared_ptr<wsr88d::rda::ElevationScan>& lowest,
                 const std::vector<float>&                          elevations,
                 std::chrono::system_clock::time_point time) const;

   // FORK: A product the user wrote
   [[nodiscard]] bool IsCustomProduct() const;
   [[nodiscard]] std::shared_ptr<wsr88d::rda::ElevationScan>
   GetCustomScan(std::chrono::system_clock::time_point lowestTime,
                 storm::VolumeScan                     reflectivity,
                 std::chrono::system_clock::time_point time) const;
   [[nodiscard]] storm::VolumeScan
   GetVolume(wsr88d::rda::DataBlockType            type,
             const std::vector<float>&             elevations,
             std::chrono::system_clock::time_point lowestTime,
             std::chrono::system_clock::time_point time) const;
   [[nodiscard]] std::optional<storm::FreezingLevel>
   GetFreezingLevel(std::chrono::system_clock::time_point time) const;
   /** What the units are those of. */
   [[nodiscard]] common::Level2Product GetUnitsProduct() const;

   // FORK: Colored by precipitation type
   [[nodiscard]] std::shared_ptr<wsr88d::rda::ElevationScan>
   GetPrecipScan(
      const std::shared_ptr<wsr88d::rda::ElevationScan>& radarData) const;
   [[nodiscard]] bool                      HasPrecipTypes() const;
   [[nodiscard]] boost::gil::rgba8_pixel_t GetPrecipColor(
      std::uint16_t level, const std::optional<float>& threshold) const;
   [[nodiscard]] std::uint16_t RemapPrecip(std::uint16_t dataMoment,
                                           std::uint16_t typeOffset) const;

   Level2ProductView* self_;

   std::shared_ptr<grui::PrecipTypes> precipTypes_ {
      grui::PrecipTypes::Instance()}; // FORK
   std::shared_ptr<grui::StormMotion> stormMotion_ {
      grui::StormMotion::Instance()}; // FORK
   std::shared_ptr<grui::FreezingLevels> freezingLevels_ {
      grui::FreezingLevels::Instance()}; // FORK
   std::shared_ptr<grui::CustomProducts> customProducts_ {
      grui::CustomProducts::Instance()}; // FORK
   // FORK: The one on the map. Null for any other product.
   std::atomic<std::shared_ptr<const storm::CustomProduct>> customProduct_ {};

   boost::asio::thread_pool threadPool_ {1u};

   common::Level2Product      product_;
   wsr88d::rda::DataBlockType dataBlockType_ {
      wsr88d::rda::DataBlockType::Unknown};

   float selectedElevation_;

   std::shared_ptr<wsr88d::rda::ElevationScan> elevationScan_;
   std::shared_ptr<wsr88d::rda::GenericRadarData::MomentDataBlock>
      momentDataBlock0_;

   bool lastShowSmoothedRangeFolding_ {false};
   bool lastSmoothingEnabled_ {false};

   std::vector<float>    coordinates_ {};
   std::uint32_t         coordinateGateStride_ {0};
   std::vector<float>    vertices_ {};
   std::vector<uint8_t>  dataMoments8_ {};
   std::vector<uint16_t> dataMoments16_ {};
   std::vector<uint8_t>  cfpMoments_ {};
   std::uint16_t         edgeValue_ {};

   bool showSmoothedRangeFolding_ {false};

   float                    latitude_;
   float                    longitude_;
   std::atomic<float>       elevationCut_;
   std::vector<float>       elevationCuts_;
   units::kilometers<float> range_;
   uint16_t                 vcp_;

   std::mutex elevationCutsMutex_ {};

   std::chrono::system_clock::time_point sweepTime_;

   std::shared_ptr<common::ColorTable>    colorTable_;
   std::vector<boost::gil::rgba8_pixel_t> colorTableLut_;
   uint16_t                               colorTableMin_;
   uint16_t                               colorTableMax_;

   std::shared_ptr<common::ColorTable> savedColorTable_;
   float                               savedScale_;
   float                               savedOffset_;
   std::optional<float>                savedThreshold_ {};
   bool                                savedPrecipTypes_ {false}; // FORK

   boost::uuids::uuid otherUnitsCallbackUuid_ {};
   boost::uuids::uuid speedUnitsCallbackUuid_ {};
   types::OtherUnits  otherUnits_ {types::OtherUnits::Unknown};
   types::SpeedUnits  speedUnits_ {types::SpeedUnits::Unknown};
};

Level2ProductView::Level2ProductView(
   common::Level2Product                         product,
   std::shared_ptr<manager::RadarProductManager> radarProductManager) :
    RadarProductView(radarProductManager),
    p(std::make_unique<Impl>(this, product))
{
   ConnectRadarProductManager();
}

Level2ProductView::~Level2ProductView()
{
   // Stop callbacks that can post ComputeSweep, then join while Impl is still
   // alive. Do not hold sweep_mutex across join: a worker blocked on that lock
   // would deadlock.
   DisconnectProductSettings();
   Level2ProductView::DisconnectRadarProductManager();

   p->threadPool_.stop();
   p->threadPool_.join();
}

void Level2ProductView::ConnectRadarProductManager()
{
   connect(radar_product_manager().get(),
           &manager::RadarProductManager::DataReloaded,
           this,
           [this](std::shared_ptr<types::RadarProductRecord> record)
           {
              if (record->radar_product_group() ==
                  common::RadarProductGroup::Level2)
              {
                 // If level 2 data associated was reloaded, update the view
                 Update();
              }
           });

   connect(radar_product_manager().get(),
           &manager::RadarProductManager::ProductTimesPopulated,
           this,
           [this](common::RadarProductGroup group,
                  const std::string& /* product */,
                  std::chrono::system_clock::time_point queryTime)
           {
              if (group == common::RadarProductGroup::Level2 &&
                  queryTime == selected_time())
              {
                 // If the data associated with the currently selected time is
                 // reloaded, update the view
                 Update();
              }
           });

   // FORK
   connect(p->stormMotion_.get(),
           &grui::StormMotion::Changed,
           this,
           [this]()
           {
              if (p->dataBlockType_ == wsr88d::rda::DataBlockType::MomentVel ||
                  p->IsCustomProduct())
              {
                 Update();
              }
           });
   connect(p->precipTypes_.get(),
           &grui::PrecipTypes::Changed,
           this,
           [this]()
           {
              if (p->product_ == common::Level2Product::Reflectivity)
              {
                 Update();
              }
           });
   connect(p->freezingLevels_.get(),
           &grui::FreezingLevels::Changed,
           this,
           [this]()
           {
              if (p->product_ ==
                     common::Level2Product::SevereHailProbability ||
                  p->product_ == common::Level2Product::HailSize ||
                  p->IsCustomProduct())
              {
                 Update();
              }
           });
   connect(p->customProducts_.get(),
           &grui::CustomProducts::Changed,
           this,
           [this]()
           {
              if (p->IsCustomProduct())
              {
                 Update();
              }
           });
}

void Level2ProductView::DisconnectRadarProductManager()
{
   disconnect(p->stormMotion_.get(), nullptr, this, nullptr);    // FORK
   disconnect(p->freezingLevels_.get(), nullptr, this, nullptr); // FORK
   disconnect(p->precipTypes_.get(), nullptr, this, nullptr);    // FORK
   disconnect(p->customProducts_.get(), nullptr, this, nullptr); // FORK
   disconnect(radar_product_manager().get(),
              &manager::RadarProductManager::DataReloaded,
              this,
              nullptr);
   disconnect(radar_product_manager().get(),
              &manager::RadarProductManager::ProductTimesPopulated,
              this,
              nullptr);
}

boost::asio::thread_pool& Level2ProductView::thread_pool()
{
   return p->threadPool_;
}

std::shared_ptr<common::ColorTable> Level2ProductView::color_table() const
{
   return p->colorTable_;
}

const std::vector<boost::gil::rgba8_pixel_t>&
Level2ProductView::color_table_lut() const
{
   if (p->colorTableLut_.size() == 0)
   {
      return RadarProductView::color_table_lut();
   }
   else
   {
      return p->colorTableLut_;
   }
}

// FORK: Corrected velocity has room for more than ever happens. Show the part
// that has colors, as wide as it is without the correction.
static constexpr std::uint16_t kFirstVelocityShown_ = 384;
static constexpr std::uint16_t kLastVelocityShown_  = 640;

std::vector<boost::gil::rgba8_pixel_t>
Level2ProductView::color_table_legend() const
{
   const auto& lut = color_table_lut();

   // The same for hail, where higher levels are only there to be safe
   if (p->IsColumnProduct() && p->momentDataBlock0_ != nullptr)
   {
      const auto last = static_cast<std::size_t>(
         std::lround(GetColorTableRange().second *
                        p->momentDataBlock0_->scale() +
                     p->momentDataBlock0_->offset()));
      return last < lut.size() ?
                std::vector(lut.cbegin(),
                            lut.cbegin() + static_cast<std::ptrdiff_t>(last)) :
                lut;
   }

   if ((p->product_ != common::Level2Product::Velocity &&
        p->product_ != common::Level2Product::StormRelativeVelocity) ||
       color_table_max() <= kLastVelocityShown_ ||
       lut.size() <= kLastVelocityShown_)
   {
      return lut;
   }
   return {lut.cbegin() + (kFirstVelocityShown_ - color_table_min()),
           lut.cbegin() + (kLastVelocityShown_ - color_table_min() + 1)};
}

uint16_t Level2ProductView::color_table_min() const
{
   if (p->colorTableLut_.size() == 0)
   {
      return RadarProductView::color_table_min();
   }
   else
   {
      return p->colorTableMin_;
   }
}

uint16_t Level2ProductView::color_table_max() const
{
   if (p->colorTableLut_.size() == 0)
   {
      return RadarProductView::color_table_max();
   }
   else
   {
      return p->colorTableMax_;
   }
}

std::optional<float> Level2ProductView::elevation() const
{
   if (p->IsColumnProduct()) // FORK
   {
      return std::nullopt;
   }
   return p->elevationCut_;
}

float Level2ProductView::range() const
{
   return p->range_.value();
}

std::chrono::system_clock::time_point Level2ProductView::sweep_time() const
{
   return p->sweepTime_;
}

float Level2ProductView::unit_scale() const
{
   const common::Level2Product product = p->GetUnitsProduct(); // FORK
   switch (product)
   {
   case common::Level2Product::Velocity:
   case common::Level2Product::StormRelativeVelocity: // FORK
   case common::Level2Product::SpectrumWidth:
      return types::GetSpeedUnitsScale(p->speedUnits_);

   case common::Level2Product::EchoTops: // FORK
      return types::GetEchoTopsUnitsScale(p->GetEchoTopsUnits());

   default:
      break;
   }

   if (p->otherUnits_ == types::OtherUnits::Default)
   {
      auto it = productScale_.find(product);
      if (it != productScale_.cend())
      {
         return it->second;
      }
   }

   return 1.0f;
}

std::string Level2ProductView::units() const
{
   const common::Level2Product product = p->GetUnitsProduct(); // FORK
   switch (product)
   {
   case common::Level2Product::Velocity:
   case common::Level2Product::StormRelativeVelocity: // FORK
   case common::Level2Product::SpectrumWidth:
      return types::GetSpeedUnitsAbbreviation(p->speedUnits_);

   case common::Level2Product::EchoTops: // FORK
      return types::GetEchoTopsUnitsAbbreviation(p->GetEchoTopsUnits());

   default:
      break;
   }

   // FORK
   if (const auto custom = p->customProduct_.load();
       custom != nullptr && product == p->product_)
   {
      return custom->category().units_;
   }

   if (p->otherUnits_ == types::OtherUnits::Default)
   {
      auto it = productUnits_.find(product);
      if (it != productUnits_.cend())
      {
         return it->second;
      }
   }

   return {};
}

uint16_t Level2ProductView::vcp() const
{
   return p->vcp_;
}

const std::vector<float>& Level2ProductView::vertices() const
{
   return p->vertices_;
}

common::RadarProductGroup Level2ProductView::GetRadarProductGroup() const
{
   return common::RadarProductGroup::Level2;
}

std::string Level2ProductView::GetRadarProductName() const
{
   return common::GetLevel2Name(p->product_);
}

std::vector<float> Level2ProductView::GetElevationCuts() const
{
   if (p->IsColumnProduct()) // FORK
   {
      return {};
   }
   const std::unique_lock lock {p->elevationCutsMutex_};
   return p->elevationCuts_;
}

std::tuple<const void*, size_t, size_t> Level2ProductView::GetMomentData() const
{
   const void* data;
   size_t      dataSize;
   size_t      componentSize;

   if (p->dataMoments8_.size() > 0)
   {
      data          = p->dataMoments8_.data();
      dataSize      = p->dataMoments8_.size() * sizeof(uint8_t);
      componentSize = 1;
   }
   else
   {
      data          = p->dataMoments16_.data();
      dataSize      = p->dataMoments16_.size() * sizeof(uint16_t);
      componentSize = 2;
   }

   return std::tie(data, dataSize, componentSize);
}

std::tuple<const void*, size_t, size_t>
Level2ProductView::GetCfpMomentData() const
{
   const void* data          = nullptr;
   size_t      dataSize      = 0;
   size_t      componentSize = 1;

   if (p->cfpMoments_.size() > 0)
   {
      data     = p->cfpMoments_.data();
      dataSize = p->cfpMoments_.size() * sizeof(uint8_t);
   }

   return std::tie(data, dataSize, componentSize);
}

void Level2ProductView::LoadColorTable(
   std::shared_ptr<common::ColorTable> colorTable)
{
   if (p->IsCustomProduct()) // FORK: It has its own
   {
      return;
   }
   p->colorTable_ = colorTable;
   UpdateColorTableLut();
}

std::pair<float, float> Level2ProductView::GetColorTableRange() const
{
   if (p->momentDataBlock0_ == nullptr)
   {
      return RadarProductView::GetColorTableRange();
   }

   // FORK
   if (const auto custom = p->customProduct_.load(); custom != nullptr)
   {
      return {custom->category().minimum_, custom->category().maximum_};
   }

   const float offset = p->momentDataBlock0_->offset();
   const float scale  = p->momentDataBlock0_->scale();

   // NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers)

   std::uint16_t dataThreshold = 2;
   std::uint16_t rangeMax      = 255;

   switch (p->product_)
   {
   case common::Level2Product::Velocity: // FORK
   case common::Level2Product::StormRelativeVelocity:
      if (p->GetLastVelocityLevel() > kLastVelocityShown_)
      {
         dataThreshold = kFirstVelocityShown_;
         rangeMax      = kLastVelocityShown_;
      }
      break;

   case common::Level2Product::NormalizedRotation: // FORK
      dataThreshold = 2;
      rangeMax      = 1022;
      break;

   case common::Level2Product::EchoTops: // FORK: 23 km, like the color table
      dataThreshold = 2;
      rangeMax      = 922;
      break;

   case common::Level2Product::Vil: // FORK: 80 kg/m2
      dataThreshold = 2;
      rangeMax      = 402;
      break;

   case common::Level2Product::VilDensity: // FORK: 8 g/m3
      dataThreshold = 2;
      rangeMax      = 802;
      break;

   case common::Level2Product::SevereHailProbability: // FORK: 100%
      dataThreshold = 2;
      rangeMax      = 1002;
      break;

   case common::Level2Product::HailSize: // FORK: 5 in
      dataThreshold = 2;
      rangeMax      = 502;
      break;

   case common::Level2Product::Reflectivity:
   case common::Level2Product::SpectrumWidth:
   case common::Level2Product::CorrelationCoefficient:
   default:
      dataThreshold = 2;
      rangeMax      = 255;
      break;

   case common::Level2Product::DifferentialReflectivity:
      dataThreshold = 2;
      rangeMax      = 1058;
      break;

   case common::Level2Product::DifferentialPhase:
      dataThreshold = 2;
      rangeMax      = 1023;
      break;

   case common::Level2Product::ClutterFilterPowerRemoved:
      dataThreshold = 8;
      rangeMax      = 81;
      break;
   }

   // NOLINTEND(cppcoreguidelines-avoid-magic-numbers)

   const float physicalMin =
      (static_cast<float>(dataThreshold) - offset) / scale;
   const float physicalMax = (static_cast<float>(rangeMax) - offset) / scale;

   return {physicalMin, physicalMax};
}

void Level2ProductView::SelectElevation(float elevation)
{
   p->selectedElevation_ = elevation;
}

void Level2ProductView::SelectProduct(const std::string& productName)
{
   p->SetProduct(productName);
}

void Level2ProductView::Impl::SetProduct(const std::string& productName)
{
   SetProduct(common::GetLevel2Product(productName));
}

void Level2ProductView::Impl::SetProduct(common::Level2Product product)
{
   product_ = product;

   auto it = blockTypes_.find(product);

   if (IsCustomProduct()) // FORK
   {
      dataBlockType_ = wsr88d::rda::DataBlockType::MomentRef;
   }
   else if (it != blockTypes_.end())
   {
      dataBlockType_ = it->second;
   }
   else
   {
      logger_->warn("Unknown product: \"{}\"", common::GetLevel2Name(product));
      dataBlockType_ = wsr88d::rda::DataBlockType::Unknown;
   }
}

void Level2ProductView::Impl::UpdateOtherUnits(const std::string& name)
{
   otherUnits_ = types::GetOtherUnitsFromName(name);
}

void Level2ProductView::Impl::UpdateSpeedUnits(const std::string& name)
{
   speedUnits_ = types::GetSpeedUnitsFromName(name);
}

void Level2ProductView::UpdateColorTableLut()
{
   if (p->momentDataBlock0_ == nullptr || //
       p->colorTable_ == nullptr ||       //
       !p->colorTable_->IsValid())
   {
      // Nothing to update
      return;
   }

   float offset = p->momentDataBlock0_->offset();
   float scale  = p->momentDataBlock0_->scale();

   const std::optional<float> threshold = color_table_threshold();

   if (p->savedColorTable_ == p->colorTable_ && //
       p->savedOffset_ == offset &&             //
       p->savedScale_ == scale &&               //
       p->savedThreshold_ == threshold &&       //
       p->savedPrecipTypes_ == p->HasPrecipTypes()) // FORK
   {
      // The color table LUT does not need updated
      return;
   }

   uint16_t rangeMin;
   uint16_t rangeMax;

   switch (p->product_)
   {
   case common::Level2Product::Velocity: // FORK
   case common::Level2Product::StormRelativeVelocity:
   case common::Level2Product::NormalizedRotation:
   case common::Level2Product::EchoTops:
   case common::Level2Product::Vil:
   case common::Level2Product::VilDensity:
   case common::Level2Product::SevereHailProbability:
   case common::Level2Product::HailSize:
      rangeMin = 1;
      rangeMax = p->GetLastVelocityLevel();
      break;

   case common::Level2Product::Reflectivity:
   case common::Level2Product::SpectrumWidth:
   case common::Level2Product::CorrelationCoefficient:
   default:
      rangeMin = 1;
      rangeMax = p->IsCustomProduct() ? p->GetLastVelocityLevel() : 255; // FORK
      break;

   case common::Level2Product::DifferentialReflectivity:
      rangeMin = 1;
      rangeMax = 1058;
      break;

   case common::Level2Product::DifferentialPhase:
      rangeMin = 1;
      rangeMax = 1023;
      break;

   case common::Level2Product::ClutterFilterPowerRemoved:
      rangeMin = 1;
      rangeMax = 81;
      break;
   }

   const bool precipTypes = p->HasPrecipTypes(); // FORK
   if (precipTypes)
   {
      rangeMax = storm::kPrecipLevels_ * storm::kPrecipTypeCount_ - 1;
   }

   boost::integer_range<uint16_t> dataRange =
      boost::irange<uint16_t>(rangeMin, rangeMax + 1);

   std::vector<boost::gil::rgba8_pixel_t>& lut = p->colorTableLut_;
   lut.resize(rangeMax - rangeMin + 1);
   lut.shrink_to_fit();

   std::for_each(std::execution::par_unseq,
                 dataRange.begin(),
                 dataRange.end(),
                 [&](uint16_t i)
                 {
                    if (i == RANGE_FOLDED)
                    {
                       lut[i - *dataRange.begin()] = p->colorTable_->rf_color();
                    }
                    else if (precipTypes) // FORK
                    {
                       lut[i - *dataRange.begin()] =
                          p->GetPrecipColor(i, threshold);
                    }
                    else
                    {
                       const float f = (static_cast<float>(i) - offset) / scale;

                       boost::gil::rgba8_pixel_t color =
                          p->colorTable_->Color(f);

                       if (threshold.has_value() && f < *threshold)
                       {
                          color[3] = 0;
                       }

                       lut[i - *dataRange.begin()] = color;
                    }
                 });

   p->colorTableMin_ = rangeMin;
   p->colorTableMax_ = rangeMax;

   p->savedColorTable_ = p->colorTable_;
   p->savedOffset_     = offset;
   p->savedScale_      = scale;
   p->savedThreshold_  = threshold;

   p->savedPrecipTypes_ = precipTypes; // FORK

   Q_EMIT ColorTableLutUpdated();
}

void Level2ProductView::ComputeSweep()
{
   logger_->trace("ComputeSweep()");

   boost::timer::cpu_timer timer;

   if (p->dataBlockType_ == wsr88d::rda::DataBlockType::Unknown)
   {
      Q_EMIT SweepNotComputed(types::NoUpdateReason::InvalidProduct);
      return;
   }

   std::scoped_lock sweepLock(sweep_mutex());

   std::shared_ptr<manager::RadarProductManager> radarProductManager =
      radar_product_manager();
   const bool smoothingEnabled          = smoothing_enabled();
   p->showSmoothedRangeFolding_         = show_smoothed_range_folding();
   const bool& showSmoothedRangeFolding = p->showSmoothedRangeFolding_;

   std::shared_ptr<wsr88d::rda::ElevationScan> radarData;
   std::chrono::system_clock::time_point       requestedTime {selected_time()};
   types::RadarProductLoadStatus               loadStatus {};

   // FORK
   if (p->IsCustomProduct())
   {
      const auto custom = p->customProducts_->Get(p->product_);
      p->customProduct_ = custom;

      const auto colorTable =
         custom != nullptr ? p->customProducts_->GetColorTable(*custom) :
                             nullptr;
      if (p->colorTable_ != colorTable)
      {
         p->colorTable_ = colorTable;
      }
      if (colorTable == nullptr)
      {
         set_load_status(types::RadarProductLoadStatus::ProductNotAvailable);
         Q_EMIT SweepNotComputed(types::NoUpdateReason::NotAvailable);
         return;
      }
   }

   std::vector<float> newElevationCuts {};
   std::tie(
      radarData, p->elevationCut_, newElevationCuts, std::ignore, loadStatus) =
      radarProductManager->GetLevel2Data(
         p->dataBlockType_,
         p->IsColumnProduct() ? 0.0f : p->selectedElevation_, // FORK
         requestedTime);

   std::unique_lock elevationCutsLock {p->elevationCutsMutex_};
   p->elevationCuts_ = newElevationCuts;
   elevationCutsLock.unlock();

   set_load_status(loadStatus);

   if (radarData == nullptr)
   {
      Q_EMIT SweepNotComputed(
         loadStatus == types::RadarProductLoadStatus::ProductNotAvailable ?
            types::NoUpdateReason::NotAvailable :
            types::NoUpdateReason::NotLoaded);
      return;
   }

   // FORK: The same sweep comes back when nothing changed
   radarData = p->IsColumnProduct() ?
                  p->GetColumnScan(radarData, newElevationCuts, requestedTime) :
                  p->GetVelocityScan(radarData);
   if (radarData == nullptr)
   {
      // Without a storm motion this would be plain velocity, and without the
      // freezing level there is no telling hail from rain
      set_load_status(types::RadarProductLoadStatus::ProductNotAvailable);
      Q_EMIT SweepNotComputed(types::NoUpdateReason::NotAvailable);
      return;
   }

   if ((radarData == p->elevationScan_) &&
       smoothingEnabled == p->lastSmoothingEnabled_ &&
       (showSmoothedRangeFolding == p->lastShowSmoothedRangeFolding_ ||
        !smoothingEnabled))
   {
      UpdateColorTableLut(); // FORK: The colors of a custom product
      Q_EMIT SweepNotComputed(types::NoUpdateReason::NoChange);
      return;
   }

   p->lastShowSmoothedRangeFolding_ = showSmoothedRangeFolding;
   p->lastSmoothingEnabled_         = smoothingEnabled;

   logger_->debug("Computing Sweep");

   std::size_t radials       = radarData->crbegin()->first + 1;
   std::size_t vertexRadials = radials;

   // When there is missing data, insert another empty vertex radial at the end
   // to avoid stretching
   const bool isRadarDataIncomplete = Impl::IsRadarDataIncomplete(radarData);
   if (isRadarDataIncomplete)
   {
      ++vertexRadials;
   }

   // Limit radials
   radials       = std::min<std::size_t>(radials, common::MAX_RADIALS);
   vertexRadials = std::min<std::size_t>(vertexRadials, common::MAX_RADIALS);

   const auto radarData0It = radarData->find(0);
   if (radarData0It == radarData->cend() || radarData0It->second == nullptr)
   {
      logger_->warn("Empty radial data for {}",
                    common::GetLevel2Name(p->product_));
      Q_EMIT SweepNotComputed(types::NoUpdateReason::InvalidData);
      return;
   }

   const auto& radarData0  = radarData0It->second;
   const auto  momentData0 = radarData0->moment_data_block(p->dataBlockType_);
   p->elevationScan_       = radarData;
   p->momentDataBlock0_    = momentData0;

   if (momentData0 == nullptr)
   {
      logger_->warn("No moment data for {}",
                    common::GetLevel2Name(p->product_));
      Q_EMIT SweepNotComputed(types::NoUpdateReason::InvalidData);
      return;
   }

   p->ComputeCoordinates(radarData, smoothingEnabled);

   const std::vector<float>& coordinates = p->coordinates_;

   const uint32_t gates = momentData0->number_of_data_moment_gates();

   auto radarSite = radarProductManager->radar_site();
   p->latitude_   = radarSite->latitude();
   p->longitude_  = radarSite->longitude();
   p->range_ =
      momentData0->data_moment_range() +
      momentData0->data_moment_range_sample_interval() * (gates - 0.5f);
   p->sweepTime_ = scwx::util::TimePoint(radarData0->modified_julian_date(),
                                         radarData0->collection_time());
   p->vcp_       = radarData0->volume_coverage_pattern_number();

   // Calculate vertices
   timer.start();

   // Setup vertex vector
   std::vector<float>& vertices = p->vertices_;
   size_t              vIndex   = 0;
   vertices.clear();
   vertices.resize(vertexRadials * gates * VERTICES_PER_BIN *
                   VALUES_PER_VERTEX);

   // Setup data moment vector
   std::vector<uint8_t>&  dataMoments8  = p->dataMoments8_;
   std::vector<uint16_t>& dataMoments16 = p->dataMoments16_;
   std::vector<uint8_t>&  cfpMoments    = p->cfpMoments_;
   size_t                 mIndex        = 0;

   if (momentData0->data_word_size() == 8)
   {
      dataMoments16.resize(0);
      dataMoments16.shrink_to_fit();

      dataMoments8.resize(radials * gates * VERTICES_PER_BIN);
   }
   else
   {
      dataMoments8.resize(0);
      dataMoments8.shrink_to_fit();

      dataMoments16.resize(radials * gates * VERTICES_PER_BIN);
   }

   if (p->dataBlockType_ == wsr88d::rda::DataBlockType::MomentRef &&
       radarData0->moment_data_block(wsr88d::rda::DataBlockType::MomentCfp) !=
          nullptr)
   {
      cfpMoments.resize(radials * gates * VERTICES_PER_BIN);
   }
   else
   {
      cfpMoments.resize(0);
      cfpMoments.shrink_to_fit();
   }

   // Compute threshold at which to display an individual bin (minimum of 2)
   const std::uint16_t snrThreshold =
      std::max<std::int16_t>(2, momentData0->snr_threshold_raw());

   // Start radial is always 0, as coordinates are calculated for each sweep
   constexpr std::uint16_t startRadial = 0u;

   // For most products other than reflectivity, the edge should not go to the
   // bottom of the color table
   if (smoothingEnabled)
   {
      p->ComputeEdgeValue();
   }

   for (auto it = radarData->cbegin(); it != radarData->cend(); ++it)
   {
      const auto&   radialPair = *it;
      std::uint16_t radial     = radialPair.first;
      const auto&   radialData = radialPair.second;
      if (radialData == nullptr)
      {
         logger_->warn("Radial {} has no data", radial);
         continue;
      }

      const std::shared_ptr<wsr88d::rda::GenericRadarData::MomentDataBlock>
         momentData = radialData->moment_data_block(p->dataBlockType_);

      if (momentData == nullptr)
      {
         logger_->warn("Radial {} has no moment data", radial);
         continue;
      }

      if (momentData0->data_word_size() != momentData->data_word_size())
      {
         logger_->warn("Radial {} has different word size", radial);
         continue;
      }

      // Number of gates per bin is 1 for level 2 data
      constexpr std::int32_t gatesPerBin = 1;

      // Compute gate range [startGate, endGate)
      std::int32_t       startGate = Impl::DataMomentStartGate(momentData);
      const std::int32_t numberOfDataMomentGates =
         std::min<std::int32_t>(momentData->number_of_data_moment_gates(),
                                static_cast<std::int32_t>(gates));
      const auto endGate = std::min<std::int32_t>(
         {startGate + numberOfDataMomentGates * gatesPerBin,
          static_cast<std::int32_t>(common::MAX_DATA_MOMENT_GATES),
          static_cast<std::int32_t>(p->coordinateGateStride_)});

      if (smoothingEnabled)
      {
         // If smoothing is enabled, the start gate is incremented by one, as we
         // are skipping the radar site origin. The end gate is unaffected, as
         // we need to draw one less data point.
         ++startGate;
      }

      const std::uint8_t*  dataMomentsArray8      = nullptr;
      const std::uint16_t* dataMomentsArray16     = nullptr;
      const std::uint8_t*  nextDataMomentsArray8  = nullptr;
      const std::uint16_t* nextDataMomentsArray16 = nullptr;
      const std::uint8_t*  cfpMomentsArray        = nullptr;

      if (momentData->data_word_size() == 8)
      {
         dataMomentsArray8 =
            reinterpret_cast<const std::uint8_t*>(momentData->data_moments());
      }
      else
      {
         dataMomentsArray16 =
            reinterpret_cast<const std::uint16_t*>(momentData->data_moments());
      }

      if (cfpMoments.size() > 0)
      {
         const auto cfpMomentData = radialData->moment_data_block(
            wsr88d::rda::DataBlockType::MomentCfp);
         if (cfpMomentData != nullptr)
         {
            cfpMomentsArray = reinterpret_cast<const std::uint8_t*>(
               cfpMomentData->data_moments());
         }
      }

      std::shared_ptr<wsr88d::rda::GenericRadarData::MomentDataBlock>
                   nextMomentData              = nullptr;
      std::int32_t numberOfNextDataMomentGates = 0;
      if (smoothingEnabled)
      {
         // Smoothing requires the next radial pair as well
         auto nextIt = std::next(it);
         if (nextIt == radarData->cend())
         {
            nextIt = radarData->cbegin();
         }

         const auto& nextRadialPair = *(nextIt);
         const auto& nextRadialData = nextRadialPair.second;
         if (nextRadialData == nullptr)
         {
            logger_->warn("Next radial has no data");
            continue;
         }

         nextMomentData = nextRadialData->moment_data_block(p->dataBlockType_);
         if (nextMomentData == nullptr)
         {
            logger_->warn("Next radial has no moment data");
            continue;
         }

         if (momentData->data_word_size() != nextMomentData->data_word_size())
         {
            // Data should be consistent between radials
            logger_->warn("Invalid data moment size");
            continue;
         }

         if (nextMomentData->data_word_size() == kDataWordSize8_)
         {
            nextDataMomentsArray8 = reinterpret_cast<const std::uint8_t*>(
               nextMomentData->data_moments());
         }
         else
         {
            nextDataMomentsArray16 = reinterpret_cast<const std::uint16_t*>(
               nextMomentData->data_moments());
         }

         numberOfNextDataMomentGates = std::min<std::int32_t>(
            nextMomentData->number_of_data_moment_gates(),
            static_cast<std::int32_t>(gates));
      }

      for (std::int32_t gate = startGate, i = 0; gate + gatesPerBin <= endGate;
           gate += gatesPerBin, ++i)
      {
         if (gate < 0)
         {
            continue;
         }

         const std::size_t vertexCount =
            (gate > 0) ? kVerticesPerGate_ : kVerticesPerOriginGate_;

         // Allow pointer arithmetic here, as bounds have already been checked
         // NOLINTBEGIN(cppcoreguidelines-pro-bounds-pointer-arithmetic)

         // Store data moment value
         if (dataMomentsArray8 != nullptr)
         {
            if (!smoothingEnabled)
            {
               const std::uint8_t& dataValue = dataMomentsArray8[i];
               if (dataValue < snrThreshold && dataValue != RANGE_FOLDED)
               {
                  continue;
               }

               for (std::size_t m = 0; m < vertexCount; m++)
               {
                  dataMoments8[mIndex++] = dataValue;

                  if (cfpMomentsArray != nullptr)
                  {
                     cfpMoments[mIndex - 1] = cfpMomentsArray[i];
                  }
               }
            }
            else if (gate > 0)
            {
               // Validate indices are all in range
               if (i + 1 >= numberOfDataMomentGates ||
                   i + 1 >= numberOfNextDataMomentGates)
               {
                  continue;
               }

               const std::uint8_t& dm1 = dataMomentsArray8[i];
               const std::uint8_t& dm2 = dataMomentsArray8[i + 1];
               const std::uint8_t& dm3 = nextDataMomentsArray8[i];
               const std::uint8_t& dm4 = nextDataMomentsArray8[i + 1];

               if ((!showSmoothedRangeFolding && //
                    (dm1 < snrThreshold || dm1 == RANGE_FOLDED) &&
                    (dm2 < snrThreshold || dm2 == RANGE_FOLDED) &&
                    (dm3 < snrThreshold || dm3 == RANGE_FOLDED) &&
                    (dm4 < snrThreshold || dm4 == RANGE_FOLDED)) ||
                   (showSmoothedRangeFolding && //
                    dm1 < snrThreshold && dm1 != RANGE_FOLDED &&
                    dm2 < snrThreshold && dm2 != RANGE_FOLDED &&
                    dm3 < snrThreshold && dm3 != RANGE_FOLDED &&
                    dm4 < snrThreshold && dm4 != RANGE_FOLDED))
               {
                  // Skip only if all data moments are hidden
                  continue;
               }

               // The order must match the store vertices section below
               dataMoments8[mIndex++] = p->RemapDataMoment(dm1);
               dataMoments8[mIndex++] = p->RemapDataMoment(dm2);
               dataMoments8[mIndex++] = p->RemapDataMoment(dm4);
               dataMoments8[mIndex++] = p->RemapDataMoment(dm1);
               dataMoments8[mIndex++] = p->RemapDataMoment(dm3);
               dataMoments8[mIndex++] = p->RemapDataMoment(dm4);

               // cfpMoments is unused, so not populated here
            }
            else
            {
               // If smoothing is enabled, gate should never start at zero
               // (radar site origin)
               logger_->error(
                  "Smoothing enabled, gate should not start at zero");
               continue;
            }
         }
         else
         {
            if (!smoothingEnabled)
            {
               const std::uint16_t& dataValue = dataMomentsArray16[i];
               if (dataValue < snrThreshold && dataValue != RANGE_FOLDED)
               {
                  continue;
               }

               for (std::size_t m = 0; m < vertexCount; m++)
               {
                  dataMoments16[mIndex++] = dataValue;
               }
            }
            else if (gate > 0)
            {
               // Validate indices are all in range
               if (i + 1 >= numberOfDataMomentGates ||
                   i + 1 >= numberOfNextDataMomentGates)
               {
                  continue;
               }

               const std::uint16_t& dm1 = dataMomentsArray16[i];
               const std::uint16_t& dm2 = dataMomentsArray16[i + 1];
               const std::uint16_t& dm3 = nextDataMomentsArray16[i];
               const std::uint16_t& dm4 = nextDataMomentsArray16[i + 1];

               if ((!showSmoothedRangeFolding && //
                    (dm1 < snrThreshold || dm1 == RANGE_FOLDED) &&
                    (dm2 < snrThreshold || dm2 == RANGE_FOLDED) &&
                    (dm3 < snrThreshold || dm3 == RANGE_FOLDED) &&
                    (dm4 < snrThreshold || dm4 == RANGE_FOLDED)) ||
                   (showSmoothedRangeFolding && //
                    dm1 < snrThreshold && dm1 != RANGE_FOLDED &&
                    dm2 < snrThreshold && dm2 != RANGE_FOLDED &&
                    dm3 < snrThreshold && dm3 != RANGE_FOLDED &&
                    dm4 < snrThreshold && dm4 != RANGE_FOLDED))
               {
                  // Skip only if all data moments are hidden
                  continue;
               }

               // FORK: Blend within one type. There is nothing between two.
               if (p->HasPrecipTypes())
               {
                  const std::uint16_t first =
                     dm1 >= 2 ? dm1 : dm2 >= 2 ? dm2 : dm3 >= 2 ? dm3 : dm4;
                  const std::uint16_t type = first - p->RemapPrecip(first, 0);

                  for (const std::uint16_t dm : {dm1, dm2, dm4, dm1, dm3, dm4})
                  {
                     dataMoments16[mIndex++] = p->RemapPrecip(dm, type);
                  }
               }
               else
               {
               // The order must match the store vertices section below
               dataMoments16[mIndex++] = p->RemapDataMoment(dm1);
               dataMoments16[mIndex++] = p->RemapDataMoment(dm2);
               dataMoments16[mIndex++] = p->RemapDataMoment(dm4);
               dataMoments16[mIndex++] = p->RemapDataMoment(dm1);
               dataMoments16[mIndex++] = p->RemapDataMoment(dm3);
               dataMoments16[mIndex++] = p->RemapDataMoment(dm4);
               }

               // cfpMoments is unused, so not populated here
            }
            else
            {
               // If smoothing is enabled, gate should never start at zero
               // (radar site origin)
               continue;
            }
         }

         // NOLINTEND(cppcoreguidelines-pro-bounds-pointer-arithmetic)

         // Store vertices
         if (gate > 0)
         {
            // Draw two triangles per gate
            //
            // 2 +---+ 4
            //   |  /|
            //   | / |
            //   |/  |
            // 1 +---+ 3

            const std::uint16_t baseCoord = gate - 1;

            const std::size_t offset1 = p->CoordinateOffset(
               (startRadial + radial) % vertexRadials, baseCoord);
            const std::size_t offset2 =
               offset1 + static_cast<std::size_t>(gatesPerBin) * 2;
            const std::size_t offset3 = p->CoordinateOffset(
               (startRadial + radial + 1) % vertexRadials, baseCoord);
            const std::size_t offset4 =
               offset3 + static_cast<std::size_t>(gatesPerBin) * 2;

            vertices[vIndex++] = coordinates[offset1];
            vertices[vIndex++] = coordinates[offset1 + 1];

            vertices[vIndex++] = coordinates[offset2];
            vertices[vIndex++] = coordinates[offset2 + 1];

            vertices[vIndex++] = coordinates[offset4];
            vertices[vIndex++] = coordinates[offset4 + 1];

            vertices[vIndex++] = coordinates[offset1];
            vertices[vIndex++] = coordinates[offset1 + 1];

            vertices[vIndex++] = coordinates[offset3];
            vertices[vIndex++] = coordinates[offset3 + 1];

            vertices[vIndex++] = coordinates[offset4];
            vertices[vIndex++] = coordinates[offset4 + 1];
         }
         else
         {
            const std::uint16_t baseCoord = gate;

            const std::size_t offset1 = p->CoordinateOffset(
               (startRadial + radial) % vertexRadials, baseCoord);
            const std::size_t offset2 = p->CoordinateOffset(
               (startRadial + radial + 1) % vertexRadials, baseCoord);

            vertices[vIndex++] = p->latitude_;
            vertices[vIndex++] = p->longitude_;

            vertices[vIndex++] = coordinates[offset1];
            vertices[vIndex++] = coordinates[offset1 + 1];

            vertices[vIndex++] = coordinates[offset2];
            vertices[vIndex++] = coordinates[offset2 + 1];
         }
      }
   }
   vertices.resize(vIndex);
   vertices.shrink_to_fit();

   if (momentData0->data_word_size() == 8)
   {
      dataMoments8.resize(mIndex);
      dataMoments8.shrink_to_fit();
   }
   else
   {
      dataMoments16.resize(mIndex);
      dataMoments16.shrink_to_fit();
   }

   if (cfpMoments.size() > 0)
   {
      cfpMoments.resize(mIndex);
      cfpMoments.shrink_to_fit();
   }

   timer.stop();
   logger_->debug("Vertices calculated in {}", timer.format(6, "%ws"));

   UpdateColorTableLut();

   Q_EMIT SweepComputed();
}

// FORK
std::shared_ptr<wsr88d::rda::ElevationScan>
Level2ProductView::Impl::GetVelocityScan(
   const std::shared_ptr<wsr88d::rda::ElevationScan>& radarData) const
{
   if (product_ == common::Level2Product::NormalizedRotation)
   {
      return storm::GetRotationScan(radarData);
   }

   const bool relative =
      product_ == common::Level2Product::StormRelativeVelocity;

   if (!relative && product_ != common::Level2Product::Velocity)
   {
      return GetPrecipScan(radarData);
   }

   std::optional<storm::Motion> motion {};
   if (relative)
   {
      const auto radial = radarData->cbegin();
      if (radial == radarData->cend() || radial->second == nullptr)
      {
         return radarData;
      }

      const auto current = stormMotion_->Get(
         self_->radar_product_manager()->radar_site()->id(),
         scwx::util::TimePoint(radial->second->modified_julian_date(),
                               radial->second->collection_time()));
      if (!current.has_value())
      {
         return nullptr;
      }
      motion = current->motion_;
   }

   return storm::GetVelocityScan(
      radarData, stormMotion_->dealias(), motion, elevationCut_);
}

// FORK
std::shared_ptr<wsr88d::rda::ElevationScan>
Level2ProductView::Impl::GetPrecipScan(
   const std::shared_ptr<wsr88d::rda::ElevationScan>& radarData) const
{
   const auto radial = radarData->cbegin();
   if (product_ != common::Level2Product::Reflectivity ||
       radial == radarData->cend() || radial->second == nullptr)
   {
      return radarData;
   }

   const auto current = precipTypes_->Get(
      scwx::util::TimePoint(radial->second->modified_julian_date(),
                            radial->second->collection_time()));
   if (!current.has_value())
   {
      return radarData;
   }

   const auto site = self_->radar_product_manager()->radar_site();
   return storm::GetPrecipScan(radarData,
                               current->map_,
                               {site->latitude(), site->longitude()},
                               elevationCut_);
}

// FORK: Reflectivity only has 16 bits when it was given types
bool Level2ProductView::Impl::HasPrecipTypes() const
{
   return product_ == common::Level2Product::Reflectivity &&
          momentDataBlock0_ != nullptr &&
          momentDataBlock0_->data_word_size() != kDataWordSize8_;
}

// FORK
boost::gil::rgba8_pixel_t Level2ProductView::Impl::GetPrecipColor(
   std::uint16_t level, const std::optional<float>& threshold) const
{
   const auto type =
      static_cast<storm::PrecipType>(level / storm::kPrecipLevels_);
   const std::uint16_t original = level % storm::kPrecipLevels_;
   const float         dbz =
      (static_cast<float>(original) - momentDataBlock0_->offset()) /
      momentDataBlock0_->scale();

   const auto table = grui::PrecipTypes::GetColorTable(type);
   auto       color = (table != nullptr ? table : colorTable_)->Color(dbz);

   // Smoothing passes through levels 0 and 1, and rounding can reach the last
   // one of the type before. It would be 94.5 dBZ, which never happens.
   if (original <= RANGE_FOLDED || original == storm::kPrecipLevels_ - 1 ||
       (threshold.has_value() && dbz < *threshold))
   {
      color[3] = 0;
   }
   return color;
}

// FORK: The type of a level is what is left of it without a type
std::uint16_t
Level2ProductView::Impl::RemapPrecip(std::uint16_t dataMoment,
                                     std::uint16_t typeOffset) const
{
   const std::uint16_t level = dataMoment % storm::kPrecipLevels_;
   return level == RANGE_FOLDED && showSmoothedRangeFolding_ ?
             level :
             static_cast<std::uint16_t>(RemapDataMoment(level) + typeOffset);
}

// FORK
std::string Level2ProductView::GetLevelNote(std::uint16_t level) const
{
   return p->HasPrecipTypes() && level > RANGE_FOLDED ?
             storm::GetPrecipTypeName(
                static_cast<storm::PrecipType>(level / storm::kPrecipLevels_)) :
             std::string {};
}

// FORK
types::EchoTopsUnits Level2ProductView::Impl::GetEchoTopsUnits()
{
   return types::GetEchoTopsUnitsFromName(
      settings::UnitSettings::Instance().echo_tops_units().GetValue());
}

// FORK
bool Level2ProductView::Impl::IsColumnProduct() const
{
   return columnProducts_.contains(product_) || IsCustomProduct();
}

// FORK
std::shared_ptr<wsr88d::rda::ElevationScan>
Level2ProductView::Impl::GetColumnScan(
   const std::shared_ptr<wsr88d::rda::ElevationScan>& lowest,
   const std::vector<float>&                          elevations,
   std::chrono::system_clock::time_point              time) const
{
   const auto first = lowest->cbegin();
   if (first == lowest->cend() || first->second == nullptr)
   {
      return nullptr;
   }
   const auto lowestTime = scwx::util::TimePoint(
      first->second->modified_julian_date(), first->second->collection_time());

   auto volume = GetVolume(dataBlockType_, elevations, lowestTime, time);
   if (IsCustomProduct())
   {
      return GetCustomScan(lowestTime, std::move(volume), time);
   }

   const storm::ColumnProduct product = columnProducts_.at(product_);

   std::optional<storm::FreezingLevel> freezingLevel {};
   if (storm::NeedsFreezingLevel(product))
   {
      freezingLevel = GetFreezingLevel(lowestTime);
      if (!freezingLevel.has_value())
      {
         return nullptr;
      }
   }

   return storm::GetColumnScan(
      volume,
      product,
      units::length::meters<double> {
         self_->radar_product_manager()->radar_site()->altitude()}
         .value(),
      freezingLevel);
}

// FORK
storm::VolumeScan Level2ProductView::Impl::GetVolume(
   wsr88d::rda::DataBlockType            type,
   const std::vector<float>&             elevations,
   std::chrono::system_clock::time_point lowestTime,
   std::chrono::system_clock::time_point time) const
{
   // In a scan that is still going on, high tilts are from the one before. Older
   // ones are from before the radar changed its set of tilts.
   static constexpr auto kOldest_ = std::chrono::minutes {12};

   const auto        products = self_->radar_product_manager();
   storm::VolumeScan volume {};
   for (const float elevation : elevations)
   {
      const auto [scan, found, cuts, scanTime, status] =
         products->GetLevel2Data(type, elevation, time);
      if (scan != nullptr && found == elevation &&
          std::chrono::abs(scanTime - lowestTime) <= kOldest_)
      {
         volume.emplace_back(elevation, scan);
      }
   }
   return volume;
}

// FORK
std::optional<storm::FreezingLevel> Level2ProductView::Impl::GetFreezingLevel(
   std::chrono::system_clock::time_point time) const
{
   const auto site    = self_->radar_product_manager()->radar_site();
   const auto current = freezingLevels_->Get(
      site->id(), {site->latitude(), site->longitude()}, time);
   return current.has_value() ? std::make_optional(current->level_) :
                                std::nullopt;
}

// FORK
bool Level2ProductView::Impl::IsCustomProduct() const
{
   return common::GetCustomSlot(product_).has_value();
}

// FORK
std::shared_ptr<wsr88d::rda::ElevationScan>
Level2ProductView::Impl::GetCustomScan(
   std::chrono::system_clock::time_point lowestTime,
   storm::VolumeScan                     reflectivity,
   std::chrono::system_clock::time_point time) const
{
   const auto products = self_->radar_product_manager();
   const auto site     = products->radar_site();
   const auto custom   = customProduct_.load();

   storm::CustomInputs inputs {};
   inputs.radarMeters_ =
      units::length::meters<double> {site->altitude()}.value();

   for (std::size_t i = 0; i < storm::kCustomMoments_; ++i)
   {
      const auto moment = static_cast<storm::CustomMoment>(i);
      auto&      volume = inputs.volumes_.at(i);
      if (moment == storm::CustomMoment::Reflectivity)
      {
         volume = reflectivity;
      }
      else if (custom->Uses(moment))
      {
         // Low tilts are done twice, once for velocity, at slightly other angles
         const auto type = storm::GetDataBlockType(moment);
         const auto [scan, found, cuts, scanTime, status] =
            products->GetLevel2Data(type, 0.0f, time);
         volume = GetVolume(type, cuts, lowestTime, time);
      }
   }

   if (custom->UsesTemperature())
   {
      inputs.freezingLevel_ = GetFreezingLevel(lowestTime);
   }
   if (custom->Uses(storm::CustomMoment::StormRelativeVelocity))
   {
      const auto motion = stormMotion_->Get(site->id(), lowestTime);
      if (motion.has_value())
      {
         inputs.motion_ = motion->motion_;
      }
   }
   return storm::GetCustomScan(custom, inputs);
}

// FORK
common::Level2Product Level2ProductView::Impl::GetUnitsProduct() const
{
   const auto custom = customProduct_.load();
   if (custom != nullptr && custom->category().colorTable_ == nullptr)
   {
      const auto it = categoryProducts_.find(custom->category().name_);
      if (it != categoryProducts_.cend())
      {
         return it->second;
      }
   }
   return product_;
}

// FORK
std::string Level2ProductView::GetRadarProductLabel() const
{
   const auto custom = p->customProducts_->Get(p->product_);
   return custom != nullptr ? custom->name() : GetRadarProductName();
}

// FORK: Corrected velocity needs more than 8 bits
std::uint16_t Level2ProductView::Impl::GetLastVelocityLevel() const
{
   static constexpr std::uint16_t kLast8_  = 255;
   static constexpr std::uint16_t kLast16_ = 1023;
   return momentDataBlock0_->data_word_size() == kDataWordSize8_ ? kLast8_ :
                                                                   kLast16_;
}

void Level2ProductView::Impl::ComputeEdgeValue()
{
   const float offset = momentDataBlock0_->offset();

   switch (dataBlockType_)
   {
   case wsr88d::rda::DataBlockType::MomentVel:
   case wsr88d::rda::DataBlockType::MomentZdr:
      edgeValue_ = static_cast<std::uint16_t>(offset);
      break;

   case wsr88d::rda::DataBlockType::MomentSw:
   case wsr88d::rda::DataBlockType::MomentPhi:
      edgeValue_ = 2;
      break;

   case wsr88d::rda::DataBlockType::MomentRho:
      edgeValue_ = std::numeric_limits<std::uint8_t>::max();
      break;

   case wsr88d::rda::DataBlockType::MomentRef:
   default:
      edgeValue_ = 0;
      break;
   }
}

template<typename T>
T Level2ProductView::Impl::RemapDataMoment(T dataMoment) const
{
   if (dataMoment != 0 &&
       (dataMoment != RANGE_FOLDED || showSmoothedRangeFolding_))
   {
      return dataMoment;
   }
   else
   {
      return edgeValue_;
   }
}

void Level2ProductView::Impl::ComputeCoordinates(
   const std::shared_ptr<wsr88d::rda::ElevationScan>& radarData,
   bool                                               smoothingEnabled)
{
   logger_->debug("ComputeCoordinates()");

   boost::timer::cpu_timer timer;

   const GeographicLib::Geodesic& geodesic(
      util::GeographicLib::DefaultGeodesic());

   auto         radarProductManager = self_->radar_product_manager();
   auto         radarSite           = radarProductManager->radar_site();
   const double radarLatitude       = radarSite->latitude();
   const double radarLongitude      = radarSite->longitude();

   // Calculate azimuth coordinates
   timer.start();

   const auto radarData0It = radarData->find(0);
   if (radarData0It == radarData->cend() || radarData0It->second == nullptr)
   {
      logger_->warn("Empty radial data");
      return;
   }

   const auto& radarData0  = radarData0It->second;
   const auto  momentData0 = radarData0->moment_data_block(dataBlockType_);
   if (momentData0 == nullptr)
   {
      logger_->warn("No moment data");
      return;
   }

   const auto gateSize = momentData0->data_moment_range_sample_interval();

   std::uint16_t numRadials =
      static_cast<std::uint16_t>(radarData->crbegin()->first + 1);
   // Vertices index absolute gate numbers, which start at startGate (8 for
   // WSR-88D super-res reflectivity) rather than 0. Filling only gates+1
   // leaves the last bins at the default (0, 0) coordinate.
   const std::uint32_t startGate = static_cast<std::uint32_t>(
      std::max<std::int32_t>(0, DataMomentStartGate(momentData0)));
   const std::uint16_t numRangeBins = static_cast<std::uint16_t>(
      std::min(startGate + momentData0->number_of_data_moment_gates() + 1u,
               kMaxCoordinateGates_));

   // Add an extra radial when incomplete data exists
   if (IsRadarDataIncomplete(radarData))
   {
      ++numRadials;
   }

   // Limit radials
   numRadials = std::min<std::uint16_t>(numRadials, common::MAX_RADIALS);

   // Pack coordinates to this sweep's radial and gate counts so WSR-88D
   // volumes do not pay a larger than necessary allocation.
   coordinateGateStride_ = numRangeBins;
   coordinates_.resize(static_cast<std::size_t>(numRadials) *
                       static_cast<std::size_t>(coordinateGateStride_) * 2u);
   coordinates_.shrink_to_fit();

   auto radials = boost::irange<std::uint32_t>(0u, numRadials);
   auto gates   = boost::irange<std::uint32_t>(0u, numRangeBins);

   const float gateRangeOffset = (smoothingEnabled) ?
                                    // Center of the first gate is half the gate
                                    // size distance from the radar site
                                    0.5f :
                                    // Far end of the first gate is the gate
                                    // size distance from the radar site
                                    1.0f;

   std::for_each(
      std::execution::par_unseq,
      radials.begin(),
      radials.end(),
      [&](std::uint32_t radial)
      {
         units::degrees<float> angle {};

         const auto radialData = radarData->find(radial);
         if (radialData != radarData->cend() && radialData->second != nullptr &&
             smoothingEnabled)
         {
            angle = radialData->second->azimuth_angle();
         }
         else
         {
            auto prevRadial1 = radarData->find(
               (radial >= 1) ? radial - 1 : numRadials - (1 - radial));
            auto prevRadial2 = radarData->find(
               (radial >= 2) ? radial - 2 : numRadials - (2 - radial));

            if (radialData != radarData->cend() &&
                radialData->second != nullptr &&
                prevRadial1 != radarData->cend() &&
                prevRadial1->second != nullptr && !smoothingEnabled)
            {
               const units::degrees<float> currentAngle =
                  radialData->second->azimuth_angle();
               const units::degrees<float> prevAngle =
                  prevRadial1->second->azimuth_angle();

               // Calculate delta angle
               const units::degrees<float> deltaAngle =
                  NormalizeAngle(currentAngle - prevAngle);

               // Delta scale is half the delta angle to reach the end of the
               // bin, because smoothing is not enabled
               constexpr float deltaScale = 0.5f;

               angle = currentAngle - deltaAngle * deltaScale;
            }
            else if (radialData != radarData->cend() &&
                     radialData->second != nullptr && !smoothingEnabled)
            {
               const units::degrees<float> currentAngle =
                  radialData->second->azimuth_angle();

               // Assume a half degree delta if there aren't enough angles
               // to determine a delta angle
               constexpr units::degrees<float> deltaAngle {0.5f};

               // Delta scale is half the delta angle to reach the edge of the
               // bin, because smoothing is enabled
               constexpr float deltaScale = 0.5f;

               angle = currentAngle - deltaAngle * deltaScale;
            }
            else if (prevRadial1 != radarData->cend() &&
                     prevRadial1->second != nullptr &&
                     prevRadial2 != radarData->cend() &&
                     prevRadial2->second != nullptr)
            {
               const units::degrees<float> prevAngle1 =
                  prevRadial1->second->azimuth_angle();
               const units::degrees<float> prevAngle2 =
                  prevRadial2->second->azimuth_angle();

               // Calculate delta angle
               const units::degrees<float> deltaAngle =
                  NormalizeAngle(prevAngle1 - prevAngle2);

               const float deltaScale =
                  (smoothingEnabled) ?
                     // Delta scale is 1.0x the delta angle to reach the center
                     // of the next bin, because smoothing is enabled
                     1.0f :
                     // Delta scale is 0.5x the delta angle to reach the edge of
                     // the next bin
                     0.5f;

               angle = prevAngle1 + deltaAngle * deltaScale;
            }
            else if (prevRadial1 != radarData->cend() &&
                     prevRadial1->second != nullptr)
            {
               const units::degrees<float> prevAngle1 =
                  prevRadial1->second->azimuth_angle();

               // Assume a half degree delta if there aren't enough angles
               // to determine a delta angle
               constexpr units::degrees<float> deltaAngle {0.5f};

               const float deltaScale =
                  (smoothingEnabled) ?
                     // Delta scale is 1.0x the delta angle to reach the center
                     // of the next bin, because smoothing is enabled
                     1.0f :
                     // Delta scale is 0.5x the delta angle to reach the edge of
                     // the next bin
                     0.5f;

               angle = prevAngle1 + deltaAngle * deltaScale;
            }
            else
            {
               // Not enough angles present to determine an angle
               return;
            }
         }

         std::for_each(
            std::execution::par_unseq,
            gates.begin(),
            gates.end(),
            [&](std::uint32_t gate)
            {
               const std::size_t offset = CoordinateOffset(radial, gate);
               if (offset + 1 >= coordinates_.size())
               {
                  return;
               }

               const units::length::meters<float> range =
                  (static_cast<float>(gate) + gateRangeOffset) * gateSize;

               double latitude  = 0.0;
               double longitude = 0.0;

               geodesic.Direct(radarLatitude,
                               radarLongitude,
                               angle.value(),
                               range.value(),
                               latitude,
                               longitude);

               coordinates_[offset]     = static_cast<float>(latitude);
               coordinates_[offset + 1] = static_cast<float>(longitude);
            });
      });
   timer.stop();
   logger_->debug("Coordinates calculated in {}", timer.format(6, "%ws"));
}

std::size_t Level2ProductView::Impl::CoordinateOffset(std::uint32_t radial,
                                                      std::uint32_t gate) const
{
   return (static_cast<std::size_t>(radial) * coordinateGateStride_ + gate) *
          2u;
}

std::int32_t Level2ProductView::Impl::DataMomentStartGate(
   const std::shared_ptr<wsr88d::rda::GenericRadarData::MomentDataBlock>&
      momentData)
{
   if (momentData == nullptr)
   {
      return 0;
   }

   const std::int32_t dataMomentInterval =
      momentData->data_moment_range_sample_interval_raw();
   const std::int32_t dataMomentIntervalH = dataMomentInterval / 2;
   const std::int32_t dataMomentRange     = std::max<std::int32_t>(
      momentData->data_moment_range_raw(), dataMomentIntervalH);
   const units::length::meters<float> gateSize =
      momentData->data_moment_range_sample_interval();
   const auto gateSizeMeters = static_cast<std::int32_t>(gateSize.value());

   if (gateSizeMeters <= 0)
   {
      return 0;
   }

   return (dataMomentRange - dataMomentIntervalH) / gateSizeMeters;
}

bool Level2ProductView::Impl::IsRadarDataIncomplete(
   const std::shared_ptr<const wsr88d::rda::ElevationScan>& radarData)
{
   // Assume the data is incomplete when the delta between the first and last
   // angles is greater than 2.5 degrees.
   constexpr units::degrees<float> kIncompleteDataAngleThreshold_ {2.5};

   if (radarData == nullptr || radarData->empty() ||
       radarData->cbegin()->second == nullptr ||
       radarData->crbegin()->second == nullptr)
   {
      return false;
   }

   const units::degrees<float> firstAngle =
      radarData->cbegin()->second->azimuth_angle();
   const units::degrees<float> lastAngle =
      radarData->crbegin()->second->azimuth_angle();
   const units::degrees<float> angleDelta =
      common::GetAngleDelta(firstAngle, lastAngle);

   return angleDelta > kIncompleteDataAngleThreshold_;
}

units::degrees<float>
Level2ProductView::Impl::NormalizeAngle(units::degrees<float> angle)
{
   constexpr auto angleLimit = units::degrees<float> {180.0f};
   constexpr auto fullAngle  = units::degrees<float> {360.0f};

   // Normalize angle to [-180, 180)
   while (angle < -angleLimit)
   {
      angle += fullAngle;
   }
   while (angle >= angleLimit)
   {
      angle -= fullAngle;
   }

   return angle;
}

std::optional<std::uint16_t>
Level2ProductView::GetBinLevel(const common::Coordinate& coordinate) const
{
   auto radarData     = p->elevationScan_;
   auto dataBlockType = p->dataBlockType_;

   if (radarData == nullptr)
   {
      return std::nullopt;
   }

   auto         radarProductManager = radar_product_manager();
   auto         radarSite           = radarProductManager->radar_site();
   const double radarLatitude       = radarSite->latitude();
   const double radarLongitude      = radarSite->longitude();

   // Determine distance and azimuth of coordinate relative to radar location
   double s12;  // Distance (meters)
   double azi1; // Azimuth (degrees)
   double azi2; // Unused
   util::GeographicLib::DefaultGeodesic().Inverse(radarLatitude,
                                                  radarLongitude,
                                                  coordinate.latitude_,
                                                  coordinate.longitude_,
                                                  s12,
                                                  azi1,
                                                  azi2);

   if (std::isnan(azi1))
   {
      // If a problem occurred with the geodesic inverse calculation
      return std::nullopt;
   }

   // Azimuth is returned as [-180, 180) from the geodesic inverse, we need a
   // range of [0, 360)
   while (azi1 < 0.0)
   {
      azi1 += 360.0;
   }

   // Find Radial
   std::uint16_t numRadials =
      static_cast<std::uint16_t>(radarData->crbegin()->first + 1);

   // Add an extra radial when incomplete data exists
   if (Impl::IsRadarDataIncomplete(radarData))
   {
      ++numRadials;
   }

   // Limit radials
   numRadials = std::min<std::uint16_t>(numRadials, common::MAX_RADIALS);

   auto radials = boost::irange<std::uint32_t>(0u, numRadials);

   auto radial = std::find_if( //
      std::execution::par_unseq,
      radials.begin(),
      radials.end(),
      [&](std::uint32_t i)
      {
         bool hasNextAngle = false;
         bool found        = false;

         units::degrees<float> startAngle {};
         units::degrees<float> nextAngle {};

         const auto radialData = radarData->find(i);
         if (radialData != radarData->cend() && radialData->second != nullptr)
         {
            startAngle = radialData->second->azimuth_angle();

            const auto nextRadial = radarData->find((i + 1) % numRadials);
            if (nextRadial != radarData->cend() &&
                nextRadial->second != nullptr)
            {
               nextAngle = nextRadial->second->azimuth_angle();

               // Level 2 angles are the center of the bins.
               const units::degrees<float> deltaAngle =
                  common::GetAngleDelta(startAngle, nextAngle);
               startAngle -= deltaAngle / 2;
               nextAngle -= deltaAngle / 2;

               hasNextAngle = true;
            }
            else
            {
               // Next angle is not available, interpolate
               auto prevRadial =
                  radarData->find((i >= 1) ? i - 1 : numRadials - (1 - i));

               if (prevRadial != radarData->cend() &&
                   prevRadial->second != nullptr)
               {
                  const units::degrees<float> prevAngle =
                     prevRadial->second->azimuth_angle();

                  const units::degrees<float> deltaAngle =
                     common::GetAngleDelta(startAngle, prevAngle);

                  // Level 2 angles are the center of the bins.
                  nextAngle = startAngle + deltaAngle / 2;
                  startAngle -= deltaAngle / 2;
                  hasNextAngle = true;
               }
            }
         }

         if (hasNextAngle)
         {
            if (startAngle < nextAngle)
            {
               if (startAngle.value() <= azi1 && azi1 < nextAngle.value())
               {
                  found = true;
               }
            }
            else
            {
               // If the bin crosses 0/360 degrees, special handling is needed
               if (startAngle.value() <= azi1 || azi1 < nextAngle.value())
               {
                  found = true;
               }
            }
         }

         return found;
      });

   if (radial == radials.end())
   {
      // No radial was found (not likely to happen without a gap in data)
      return std::nullopt;
   }

   const auto radialData = radarData->find(*radial);
   if (radialData == radarData->cend() || radialData->second == nullptr)
   {
      return std::nullopt;
   }

   const auto momentData = radialData->second->moment_data_block(dataBlockType);
   if (momentData == nullptr)
   {
      return std::nullopt;
   }

   // Compute gate interval
   const std::int32_t dataMomentInterval =
      momentData->data_moment_range_sample_interval_raw();

   // Compute gate range [startGate, endGate)
   const std::int32_t startGate = Impl::DataMomentStartGate(momentData);
   const std::int32_t numberOfDataMomentGates =
      momentData->number_of_data_moment_gates();

   const std::int32_t gate = s12 / dataMomentInterval - startGate;

   if (gate < 0 || gate > numberOfDataMomentGates ||
       gate > static_cast<std::int32_t>(common::MAX_DATA_MOMENT_GATES))
   {
      // Coordinate is beyond radar range
      return std::nullopt;
   }

   // Compute threshold at which to display an individual bin (minimum of 2)
   const std::uint16_t snrThreshold =
      std::max<std::int16_t>(2, momentData->snr_threshold_raw());
   std::uint16_t level;

   if (momentData->data_word_size() == 8)
   {
      level =
         reinterpret_cast<const uint8_t*>(momentData->data_moments())[gate];
   }
   else
   {
      level =
         reinterpret_cast<const uint16_t*>(momentData->data_moments())[gate];
   }

   if (level < snrThreshold && level != RANGE_FOLDED)
   {
      return std::nullopt;
   }

   return level;
}

std::optional<wsr88d::DataLevelCode>
Level2ProductView::GetDataLevelCode(std::uint16_t level) const
{
   switch (p->product_)
   {
   case common::Level2Product::Reflectivity:
   case common::Level2Product::Velocity:
   case common::Level2Product::StormRelativeVelocity: // FORK
   case common::Level2Product::NormalizedRotation:    // FORK
   case common::Level2Product::EchoTops:              // FORK
   case common::Level2Product::Vil:                   // FORK
   case common::Level2Product::VilDensity:            // FORK
   case common::Level2Product::SevereHailProbability: // FORK
   case common::Level2Product::HailSize:              // FORK
   case common::Level2Product::SpectrumWidth:
   case common::Level2Product::DifferentialReflectivity:
   case common::Level2Product::DifferentialPhase:
   case common::Level2Product::CorrelationCoefficient:
      if (level == RANGE_FOLDED)
      {
         return wsr88d::DataLevelCode::RangeFolded;
      }
      break;

   case common::Level2Product::ClutterFilterPowerRemoved:
      switch (level)
      {
      case 0:
         return wsr88d::DataLevelCode::ClutterFilterNotApplied;
      case 1:
         return wsr88d::DataLevelCode::ClutterFilterApplied;
      case 2:
         return wsr88d::DataLevelCode::DualPolVariablesFiltered;
      case 3:
      case 4:
      case 5:
      case 6:
      case 7:
         return wsr88d::DataLevelCode::Reserved;
      default:
         break;
      }
      break;

   default:
      if (p->IsCustomProduct() && level == RANGE_FOLDED) // FORK
      {
         return wsr88d::DataLevelCode::RangeFolded;
      }
      break;
   }

   return std::nullopt;
}

std::optional<float> Level2ProductView::GetDataValue(std::uint16_t level) const
{
   if (p->momentDataBlock0_ == nullptr)
   {
      return std::nullopt;
   }

   const float   offset    = p->momentDataBlock0_->offset();
   const float   scale     = p->momentDataBlock0_->scale();
   std::uint16_t threshold = std::numeric_limits<std::uint16_t>::max();

   switch (p->product_)
   {
   case common::Level2Product::Reflectivity:
   case common::Level2Product::Velocity:
   case common::Level2Product::StormRelativeVelocity: // FORK
   case common::Level2Product::NormalizedRotation:    // FORK
   case common::Level2Product::EchoTops:              // FORK
   case common::Level2Product::Vil:                   // FORK
   case common::Level2Product::VilDensity:            // FORK
   case common::Level2Product::SevereHailProbability: // FORK
   case common::Level2Product::HailSize:              // FORK
   case common::Level2Product::SpectrumWidth:
   case common::Level2Product::DifferentialReflectivity:
   case common::Level2Product::DifferentialPhase:
   case common::Level2Product::CorrelationCoefficient:
      threshold = 2;
      break;

   case common::Level2Product::ClutterFilterPowerRemoved:
      threshold = 8;
      break;

   default:
      threshold = p->IsCustomProduct() ? 2 : threshold; // FORK
      break;
   }

   if (level < threshold)
   {
      return std::nullopt;
   }

   if (p->HasPrecipTypes()) // FORK
   {
      level %= storm::kPrecipLevels_;
   }

   return (level - offset) / scale;
}

std::shared_ptr<Level2ProductView> Level2ProductView::Create(
   common::Level2Product                         product,
   std::shared_ptr<manager::RadarProductManager> radarProductManager)
{
   return std::make_shared<Level2ProductView>(product, radarProductManager);
}

} // namespace scwx::qt::view
