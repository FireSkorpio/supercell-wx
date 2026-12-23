#include "column_sweep.hpp"

#include <scwx/storm/custom_scan.hpp>
#include <scwx/storm/moment_sweep.hpp>
#include <scwx/storm/rotation.hpp>
#include <scwx/storm/velocity.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <list>
#include <mutex>
#include <numbers>
#include <thread>
#include <utility>
#include <vector>

namespace scwx::storm
{

using wsr88d::rda::DataBlockType;
using wsr88d::rda::ElevationScan;

static constexpr std::size_t kGates_   = 920; // 230 km, like GR2Analyst
static constexpr std::size_t kThreads_ = 4;

// Levels 0 and 1 mean no data and range folded
static constexpr float kFirstLevel_ = 2.0f;
static constexpr float kLastLevel_  = 1022.0f;

// 2.6 MB each. A new tilt then only needs one more of each kind.
static constexpr std::size_t kSavedGrids_ = 64;

namespace
{

using Grid = std::shared_ptr<const std::vector<float>>;

struct SavedGrid
{
   std::weak_ptr<ElevationScan> scan_ {};
   CustomMoment                 moment_ {};
   std::optional<Motion>        motion_ {};
   Grid                         grid_ {};
};

using WeakVolume = std::vector<std::pair<float, std::weak_ptr<ElevationScan>>>;

struct SavedResult
{
   std::weak_ptr<const CustomProduct>      product_ {};
   std::array<WeakVolume, kCustomMoments_> volumes_ {};
   std::optional<FreezingLevel>            freezingLevel_ {};
   std::optional<Motion>                   motion_ {};
   std::weak_ptr<ElevationScan>            result_ {};
};

/** One kind of data on every tilt. */
struct Tilts
{
   std::vector<Grid>  grids_ {};
   std::vector<float> heights_ {}; // By gate, then tilt
};

} // namespace

static bool IsSame(const std::optional<Motion>& a,
                   const std::optional<Motion>& b)
{
   return a.has_value() == b.has_value() &&
          (!a.has_value() || (a->headingDegrees_ == b->headingDegrees_ &&
                              a->speedMph_ == b->speedMph_));
}

static bool IsSame(const WeakVolume& saved, const VolumeScan& volume)
{
   return std::ranges::equal(saved,
                             volume,
                             [](const auto& a, const auto& b)
                             {
                                return a.first == b.first &&
                                       a.second.lock() == b.second;
                             });
}

DataBlockType GetDataBlockType(CustomMoment moment)
{
   switch (moment)
   {
   case CustomMoment::DifferentialReflectivity:
      return DataBlockType::MomentZdr;
   case CustomMoment::CorrelationCoefficient:
      return DataBlockType::MomentRho;
   case CustomMoment::SpecificPhase:
      return DataBlockType::MomentPhi;
   case CustomMoment::Velocity:
   case CustomMoment::StormRelativeVelocity:
   case CustomMoment::NormalizedRotation:
      return DataBlockType::MomentVel;
   case CustomMoment::SpectrumWidth:
      return DataBlockType::MomentSw;
   case CustomMoment::Reflectivity:
   default:
      return DataBlockType::MomentRef;
   }
}

static Grid MakeGrid(const ElevationScan&         scan,
                     float                        elevation,
                     CustomMoment                 moment,
                     const std::optional<Motion>& motion)
{
   const DataBlockType        type = GetDataBlockType(moment);
   std::optional<MomentSweep> sweep {};

   if (type == DataBlockType::MomentVel)
   {
      sweep = GetVelocitySweep(scan);
      if (sweep.has_value())
      {
         Dealias(*sweep);
         if (moment == CustomMoment::NormalizedRotation)
         {
            MakeNormalizedRotation(*sweep);
         }
         else if (moment == CustomMoment::StormRelativeVelocity &&
                  motion.has_value())
         {
            MakeStormRelative(*sweep, *motion, elevation);
         }
      }
   }
   else
   {
      sweep = GetMomentSweep(scan, type);
      if (sweep.has_value() && moment == CustomMoment::SpecificPhase)
      {
         const auto correlation =
            GetMomentSweep(scan, DataBlockType::MomentRho);
         const auto dbz = GetMomentSweep(scan, DataBlockType::MomentRef);
         sweep          = correlation.has_value() ?
                             std::make_optional(GetSpecificPhase(
                       *sweep, *correlation, dbz.value_or(MomentSweep {}))) :
                             std::nullopt;
      }
   }

   return sweep.has_value() ? std::make_shared<const std::vector<float>>(
                                 GetGroundGrid(*sweep, elevation, kGates_)) :
                              nullptr;
}

/** Runs work with 0, 1, 2 and so on, on several threads. */
template<typename Work>
static void RunAll(std::size_t count, const Work& work)
{
   std::atomic<std::size_t>  next {0};
   std::vector<std::jthread> threads {};
   for (std::size_t i = 0; i < std::min(kThreads_, count); ++i)
   {
      threads.emplace_back(
         [&]()
         {
            for (std::size_t job = next++; job < count; job = next++)
            {
               work(job);
            }
         });
   }
}

static std::array<Tilts, kCustomMoments_>
GetTilts(const CustomProduct&  product,
         const CustomInputs&   inputs,
         std::list<SavedGrid>& savedGrids)
{
   struct Job
   {
      CustomMoment                                          moment_ {};
      const std::pair<float, std::shared_ptr<ElevationScan>>* tilt_ {};
      std::optional<Motion>                                 motion_ {};
      Grid                                                  grid_ {};
      bool                                                  isNew_ {false};
   };

   std::vector<Job> jobs {};
   for (std::size_t i = 0; i < kCustomMoments_; ++i)
   {
      const auto moment = static_cast<CustomMoment>(i);
      if (!product.Uses(moment))
      {
         continue;
      }
      for (const auto& tilt : inputs.volumes_[i]) // NOLINT
      {
         Job job {.moment_ = moment, .tilt_ = &tilt};
         if (moment == CustomMoment::StormRelativeVelocity)
         {
            job.motion_ = inputs.motion_;
         }
         const auto saved = std::ranges::find_if(
            savedGrids,
            [&](const SavedGrid& candidate)
            {
               return candidate.moment_ == moment &&
                      candidate.scan_.lock() == tilt.second &&
                      IsSame(candidate.motion_, job.motion_);
            });
         job.isNew_ = saved == savedGrids.end();
         if (!job.isNew_)
         {
            job.grid_ = saved->grid_;
            savedGrids.splice(savedGrids.begin(), savedGrids, saved);
         }
         jobs.push_back(std::move(job));
      }
   }

   RunAll(jobs.size(),
          [&](std::size_t i)
          {
             Job& job = jobs[i];
             if (job.isNew_)
             {
                job.grid_ = MakeGrid(*job.tilt_->second,
                                     job.tilt_->first,
                                     job.moment_,
                                     job.motion_);
             }
          });

   std::array<Tilts, kCustomMoments_>  tilts {};
   std::array<std::vector<float>, kCustomMoments_> elevations {};
   for (const Job& job : jobs)
   {
      if (job.isNew_)
      {
         savedGrids.push_front(
            {job.tilt_->second, job.moment_, job.motion_, job.grid_});
      }
      if (job.grid_ != nullptr)
      {
         const auto i = static_cast<std::size_t>(job.moment_);
         tilts[i].grids_.push_back(job.grid_);      // NOLINT
         elevations[i].push_back(job.tilt_->first); // NOLINT
      }
   }
   while (savedGrids.size() > kSavedGrids_)
   {
      savedGrids.pop_back();
   }

   for (std::size_t i = 0; i < kCustomMoments_; ++i)
   {
      for (std::size_t gate = 0; gate < kGates_; ++gate)
      {
         static constexpr double kHalf_ = 0.5;
         for (const float elevation : elevations[i]) // NOLINT
         {
            tilts[i].heights_.push_back( // NOLINT
               static_cast<float>(GetBeamHeight(
                  (static_cast<double>(gate) + kHalf_) * TiltGrid::kGateMeters_,
                  elevation)));
         }
      }
   }
   return tilts;
}

static std::shared_ptr<ElevationScan>
MakeScan(const CustomProduct&                      product,
         const CustomInputs&                       inputs,
         const std::array<Tilts, kCustomMoments_>& tilts)
{
   static constexpr double kMetersPerKilometer_ = 1000.0;
   static constexpr double kDegreesToRadians_   = std::numbers::pi / 180.0;
   static constexpr auto   kReflectivity_ =
      static_cast<std::size_t>(CustomMoment::Reflectivity);

   const CustomCategory& category = product.category();
   const float           scale    = (kLastLevel_ - kFirstLevel_) /
                       (category.maximum_ - category.minimum_);
   const float offset = kFirstLevel_ - category.minimum_ * scale;

   CustomColumn start {};
   start.radarMeters_ = static_cast<float>(inputs.radarMeters_);
   if (inputs.freezingLevel_.has_value())
   {
      start.zeroMeters_ = static_cast<float>(
         inputs.freezingLevel_->zeroMeters_ - inputs.radarMeters_);
      start.minus20Meters_ = static_cast<float>(
         inputs.freezingLevel_->minus20Meters_ - inputs.radarMeters_);
   }
   for (std::size_t i = 0; i < kCustomMoments_; ++i)
   {
      start.moments_[i].values_.resize(tilts[i].grids_.size()); // NOLINT
   }

   std::vector<std::vector<std::uint16_t>> levels(TiltGrid::kRadials_);

   RunAll(
      levels.size(),
      [&](std::size_t radial)
      {
         CustomColumn column = start;
         auto&        output = levels[radial];
         output.assign(kGates_, 0);

         for (std::size_t gate = 0; gate < kGates_; ++gate)
         {
            const std::size_t cell = radial * kGates_ + gate;
            if (std::ranges::none_of(tilts[kReflectivity_].grids_,
                                     [&](const Grid& grid)
                                     {
                                        return (*grid)[cell] >
                                               product.least_reflectivity();
                                     }))
            {
               continue;
            }

            for (std::size_t i = 0; i < kCustomMoments_; ++i)
            {
               // NOLINTBEGIN(cppcoreguidelines-pro-bounds-constant-array-index)
               const auto& grids  = tilts[i].grids_;
               auto&       levelsOf = column.moments_[i];
               levelsOf.heights_ = std::span {tilts[i].heights_}.subspan(
                  gate * grids.size(), grids.size());
               for (std::size_t tilt = 0; tilt < grids.size(); ++tilt)
               {
                  const float value       = (*grids[tilt])[cell];
                  levelsOf.values_[tilt] = std::isnan(value) ?
                                              GetMissingValue(
                                                 static_cast<CustomMoment>(i)) :
                                              value;
               }
               // NOLINTEND(cppcoreguidelines-pro-bounds-constant-array-index)
            }

            static constexpr double kHalf_ = 0.5;
            const double            range  = (static_cast<double>(gate) + kHalf_) *
                                 TiltGrid::kGateMeters_ / kMetersPerKilometer_;
            column.rangeKilometers_ = static_cast<float>(range);
            column.areaSquareKilometers_ = static_cast<float>(
               range * kDegreesToRadians_ / TiltGrid::kRadialsDegree_ *
               TiltGrid::kGateMeters_ / kMetersPerKilometer_);

            const float value = product.Run(column);
            if (!std::isnan(value))
            {
               output[gate] = static_cast<std::uint16_t>(
                  std::clamp(std::round(value * scale + offset),
                             kFirstLevel_,
                             kLastLevel_));
            }
         }
      });

   const auto& first =
      *inputs.volumes_[kReflectivity_].front().second->cbegin()->second;
   auto result = std::make_shared<ElevationScan>();
   for (std::size_t radial = 0; radial < levels.size(); ++radial)
   {
      const auto number = static_cast<std::uint16_t>(radial);
      result->emplace(number,
                      std::make_shared<ColumnRadial>(
                         first,
                         number,
                         std::make_shared<ColumnBlock>(
                            std::move(levels[radial]), scale, offset)));
   }
   return result;
}

std::shared_ptr<ElevationScan>
GetCustomScan(const std::shared_ptr<const CustomProduct>& product,
              const CustomInputs&                         inputs)
{
   static std::mutex             mutex {};
   static std::list<SavedGrid>   grids {}; // Last used first
   static std::list<SavedResult> results {};

   const auto& lowest =
      inputs.volumes_[static_cast<std::size_t>(CustomMoment::Reflectivity)];
   if (product == nullptr || lowest.empty() ||
       (product->UsesTemperature() &&
        (!inputs.freezingLevel_.has_value() ||
         inputs.freezingLevel_->minus20Meters_ <=
            inputs.freezingLevel_->zeroMeters_)) ||
       (product->Uses(CustomMoment::StormRelativeVelocity) &&
        !inputs.motion_.has_value()))
   {
      return nullptr;
   }
   for (std::size_t i = 0; i < kCustomMoments_; ++i)
   {
      // Old radar data has no dual polarization
      if (product->Uses(static_cast<CustomMoment>(i)) &&
          (inputs.volumes_[i].empty() || // NOLINT
           std::ranges::any_of(
              inputs.volumes_[i], // NOLINT
              [](const auto& tilt)
              {
                 return tilt.second == nullptr || tilt.second->empty() ||
                        tilt.second->cbegin()->second == nullptr;
              })))
      {
         return nullptr;
      }
   }

   // Leave out what does not change the result
   const auto freezingLevel =
      product->UsesTemperature() ? inputs.freezingLevel_ : std::nullopt;
   const auto motion = product->Uses(CustomMoment::StormRelativeVelocity) ?
                          inputs.motion_ :
                          std::nullopt;

   // Panels that ask at the same time wait here, and then share the result
   const std::scoped_lock lock {mutex};

   std::erase_if(
      results,
      [](const SavedResult& saved)
      { return saved.result_.expired() || saved.product_.expired(); });
   std::erase_if(grids,
                 [](const SavedGrid& saved) { return saved.scan_.expired(); });

   for (const SavedResult& saved : results)
   {
      if (saved.product_.lock() == product &&
          saved.freezingLevel_ == freezingLevel &&
          IsSame(saved.motion_, motion) &&
          std::ranges::equal(saved.volumes_,
                             inputs.volumes_,
                             [](const WeakVolume& a, const VolumeScan& b)
                             { return IsSame(a, b); }))
      {
         if (auto result = saved.result_.lock(); result != nullptr)
         {
            return result;
         }
      }
   }

   const auto tilts = GetTilts(*product, inputs, grids);
   if (tilts[static_cast<std::size_t>(CustomMoment::Reflectivity)]
          .grids_.empty())
   {
      return nullptr;
   }
   auto result = MakeScan(*product, inputs, tilts);

   SavedResult saved {.product_       = product,
                      .freezingLevel_ = freezingLevel,
                      .motion_        = motion,
                      .result_        = result};
   for (std::size_t i = 0; i < kCustomMoments_; ++i)
   {
      for (const auto& [elevation, scan] : inputs.volumes_[i]) // NOLINT
      {
         saved.volumes_[i].emplace_back(elevation, scan); // NOLINT
      }
   }
   results.push_back(std::move(saved));
   return result;
}

} // namespace scwx::storm
