#include <scwx/storm/velocity.hpp>
#include <scwx/wsr88d/rda/digital_radar_data.hpp>
#include <scwx/wsr88d/rda/digital_radar_data_generic.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <queue>
#include <unordered_map>

namespace scwx::storm
{

static constexpr float kNone_ = std::numeric_limits<float>::quiet_NaN();

// Regions on both sides of a gap without data are still compared, up to here
static constexpr std::size_t kGateGap_   = 60;
static constexpr std::size_t kRadialGap_ = 20;

static constexpr double kDegreesToRadians_ = std::numbers::pi / 180.0;

/** Zero when it is not in the data. */
static float GetNyquist(const wsr88d::rda::GenericRadarData& radial)
{
   static constexpr float kScale_ = 0.01f;

   if (const auto* generic =
          dynamic_cast<const wsr88d::rda::DigitalRadarDataGeneric*>(&radial);
       generic != nullptr)
   {
      const auto block = generic->radial_data_block();
      return block != nullptr ? block->nyquist_velocity() : 0.0f;
   }
   if (const auto* old =
          dynamic_cast<const wsr88d::rda::DigitalRadarData*>(&radial);
       old != nullptr)
   {
      return static_cast<float>(old->nyquist_velocity()) * kScale_;
   }
   return 0.0f;
}

std::optional<VelocitySweep>
GetVelocitySweep(const wsr88d::rda::ElevationScan& scan)
{
   static constexpr auto kVelocity_ = wsr88d::rda::DataBlockType::MomentVel;
   static constexpr std::uint8_t kFirstValue_ = 2; // After range folded
   static constexpr std::uint8_t kWordSize_   = 8;

   VelocitySweep sweep {};

   if (scan.empty())
   {
      return std::nullopt;
   }

   sweep.radials_ = static_cast<std::size_t>(scan.crbegin()->first) + 1;
   for (const auto& [index, radial] : scan)
   {
      const auto moment =
         radial != nullptr ? radial->moment_data_block(kVelocity_) : nullptr;
      if (moment != nullptr)
      {
         sweep.gates_ = std::max<std::size_t>(
            sweep.gates_, moment->number_of_data_moment_gates());
      }
   }
   if (sweep.gates_ == 0)
   {
      return std::nullopt;
   }

   sweep.values_.assign(sweep.radials_ * sweep.gates_, kNone_);
   sweep.nyquist_.assign(sweep.radials_, 0.0f);
   sweep.azimuths_.assign(sweep.radials_, 0.0f);

   for (const auto& [index, radial] : scan)
   {
      const auto moment =
         radial != nullptr ? radial->moment_data_block(kVelocity_) : nullptr;
      if (moment == nullptr || moment->data_word_size() != kWordSize_ ||
          moment->scale() == 0.0f)
      {
         continue;
      }

      if (sweep.gateMeters_ == 0.0f)
      {
         static constexpr float kMetersPerKilometer_ = 1000.0f;
         sweep.firstGateMeters_ =
            moment->data_moment_range().value() * kMetersPerKilometer_;
         sweep.gateMeters_ =
            moment->data_moment_range_sample_interval().value() *
            kMetersPerKilometer_;
      }

      sweep.nyquist_[index]  = GetNyquist(*radial);
      sweep.azimuths_[index] = radial->azimuth_angle().value();

      const auto* levels =
         static_cast<const std::uint8_t*>(moment->data_moments());
      const float scale  = moment->scale();
      const float offset = moment->offset();

      for (std::size_t gate = 0; gate < moment->number_of_data_moment_gates();
           ++gate)
      {
         // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic)
         const std::uint8_t level = levels[gate];
         if (level >= kFirstValue_)
         {
            sweep.at(index, gate) =
               (static_cast<float>(level) - offset) / scale;
         }
      }
   }

   return sweep;
}

namespace
{

/** What two regions have in common. */
struct Border
{
   int    count_ {};
   double difference_ {}; // Sum of (other one - this one)
};

struct Region
{
   std::int32_t size_ {};
   float        nyquist_ {};
   float        shift_ {}; // Added to its velocity, whole wraps
};

struct Candidate
{
   int          count_ {};
   std::int32_t first_ {};
   std::int32_t second_ {};

   bool operator<(const Candidate& other) const
   {
      return count_ < other.count_;
   }
};

class Dealiaser
{
public:
   explicit Dealiaser(VelocitySweep& sweep) :
       sweep_ {sweep}, labels_(sweep.values_.size(), -1)
   {
   }

   void Run()
   {
      FindRegions();
      FindBorders();
      Join();
      Center();
      Apply();
   }

private:
   [[nodiscard]] std::size_t Index(std::size_t radial, std::size_t gate) const
   {
      return radial * sweep_.gates_ + gate;
   }

   /** Which part of the measurable range a value is in. */
   [[nodiscard]] static int GetPart(float value, float nyquist)
   {
      static constexpr float kThird_ = 1.0f / 3.0f;
      return (value < -nyquist * kThird_) ? 0 :
             (value <= nyquist * kThird_) ? 1 :
                                            2;
   }

   void FindRegions()
   {
      std::vector<std::size_t> stack {};

      for (std::size_t radial = 0; radial < sweep_.radials_; ++radial)
      {
         const float nyquist = sweep_.nyquist_[radial];
         if (nyquist <= 0.0f)
         {
            continue;
         }
         for (std::size_t gate = 0; gate < sweep_.gates_; ++gate)
         {
            const std::size_t start = Index(radial, gate);
            if (labels_[start] >= 0 || std::isnan(sweep_.values_[start]))
            {
               continue;
            }

            const auto label = static_cast<std::int32_t>(regions_.size());
            const int  part  = GetPart(sweep_.values_[start], nyquist);
            Region     region {.nyquist_ = nyquist};

            labels_[start] = label;
            stack.push_back(start);
            while (!stack.empty())
            {
               const std::size_t index = stack.back();
               stack.pop_back();
               ++region.size_;

               const std::size_t r = index / sweep_.gates_;
               const std::size_t g = index % sweep_.gates_;

               const auto visit = [&](std::size_t nextR, std::size_t nextG)
               {
                  const std::size_t next = Index(nextR, nextG);
                  if (labels_[next] < 0 && !std::isnan(sweep_.values_[next]) &&
                      sweep_.nyquist_[nextR] == nyquist &&
                      GetPart(sweep_.values_[next], nyquist) == part)
                  {
                     labels_[next] = label;
                     stack.push_back(next);
                  }
               };

               if (g > 0)
               {
                  visit(r, g - 1);
               }
               if (g + 1 < sweep_.gates_)
               {
                  visit(r, g + 1);
               }
               visit((r + 1) % sweep_.radials_, g);
               visit((r + sweep_.radials_ - 1) % sweep_.radials_, g);
            }
            regions_.push_back(region);
         }
      }
      borders_.resize(regions_.size());
   }

   void AddBorder(std::size_t a, std::size_t b)
   {
      const std::int32_t first  = labels_[a];
      const std::int32_t second = labels_[b];
      if (first == second)
      {
         return;
      }
      const double difference = static_cast<double>(sweep_.values_[b]) -
                                static_cast<double>(sweep_.values_[a]);

      auto& there = borders_[first][second];
      ++there.count_;
      there.difference_ += difference;
      auto& back = borders_[second][first];
      ++back.count_;
      back.difference_ -= difference;
   }

   void FindBorders()
   {
      for (std::size_t radial = 0; radial < sweep_.radials_; ++radial)
      {
         for (std::size_t gate = 0; gate < sweep_.gates_; ++gate)
         {
            const std::size_t index = Index(radial, gate);
            if (labels_[index] < 0)
            {
               continue;
            }
            for (std::size_t step = 1;
                 step <= kGateGap_ && gate + step < sweep_.gates_;
                 ++step)
            {
               if (labels_[index + step] >= 0)
               {
                  AddBorder(index, index + step);
                  break;
               }
            }
            for (std::size_t step = 1;
                 step <= kRadialGap_ && step < sweep_.radials_;
                 ++step)
            {
               const std::size_t next =
                  Index((radial + step) % sweep_.radials_, gate);
               if (labels_[next] >= 0)
               {
                  AddBorder(index, next);
                  break;
               }
            }
         }
      }
   }

   void Join()
   {
      std::priority_queue<Candidate> queue {};
      members_.resize(regions_.size());

      for (std::size_t i = 0; i < regions_.size(); ++i)
      {
         const auto label = static_cast<std::int32_t>(i);
         members_[i]      = {label};
         for (const auto& [other, border] : borders_[i])
         {
            if (label < other)
            {
               queue.push({border.count_, label, other});
            }
         }
      }

      while (!queue.empty())
      {
         const Candidate candidate = queue.top();
         queue.pop();

         const auto it = borders_[candidate.first_].find(candidate.second_);
         if (it == borders_[candidate.first_].cend() ||
             it->second.count_ != candidate.count_)
         {
            // Joined, or changed since
            continue;
         }

         const Border border = it->second;
         const double mean   = border.difference_ / border.count_;
         const bool   keepFirst =
            regions_[candidate.first_].size_ >=
            regions_[candidate.second_].size_;
         const std::int32_t kept  = keepFirst ? candidate.first_ :
                                                candidate.second_;
         const std::int32_t moved = keepFirst ? candidate.second_ :
                                                candidate.first_;

         // How much the moved one is above the kept one
         const double above = keepFirst ? mean : -mean;
         const double wrap  = 2.0 * regions_[moved].nyquist_;
         const double shift = -std::round(above / wrap) * wrap;

         Move(moved, shift);

         borders_[kept].erase(moved);
         borders_[moved].erase(kept);
         for (const auto& [other, old] : borders_[moved])
         {
            Border& forward = borders_[kept][other];
            forward.count_ += old.count_;
            forward.difference_ += old.difference_;

            borders_[other].erase(moved);
            borders_[other][kept] = {forward.count_, -forward.difference_};
            queue.push({forward.count_, kept, other});
         }
         borders_[moved].clear();

         regions_[kept].size_ += regions_[moved].size_;
         members_[kept].insert(members_[kept].end(),
                               members_[moved].cbegin(),
                               members_[moved].cend());
         members_[moved].clear();
      }
   }

   void Move(std::int32_t label, double shift)
   {
      if (shift == 0.0)
      {
         return;
      }
      for (const std::int32_t member : members_[label])
      {
         regions_[member].shift_ += static_cast<float>(shift);
      }
      for (auto& [other, border] : borders_[label])
      {
         border.difference_ -= shift * border.count_;
         borders_[other][label].difference_ += shift * border.count_;
      }
   }

   /**
    * Only differences are known so far. Over a whole sweep there is about as
    * much wind toward the radar as away from it, so few wraps are likely.
    */
   void Center()
   {
      std::vector<std::int32_t> sizes(regions_.size(), 0);
      for (const std::int32_t label : labels_)
      {
         if (label >= 0)
         {
            ++sizes[label];
         }
      }

      for (const auto& members : members_)
      {
         double wraps = 0.0;
         double total = 0.0;
         for (const std::int32_t member : members)
         {
            wraps += sizes[member] * static_cast<double>(
                                        regions_[member].shift_ /
                                        (2.0f * regions_[member].nyquist_));
            total += sizes[member];
         }
         if (total <= 0.0)
         {
            continue;
         }
         const double extra = std::round(wraps / total);
         for (const std::int32_t member : members)
         {
            regions_[member].shift_ -= static_cast<float>(
               extra * 2.0 * regions_[member].nyquist_);
         }
      }
   }

   void Apply()
   {
      for (std::size_t i = 0; i < labels_.size(); ++i)
      {
         if (labels_[i] >= 0)
         {
            sweep_.values_[i] += regions_[labels_[i]].shift_;
         }
      }
   }

   VelocitySweep&                                        sweep_;
   std::vector<std::int32_t>                             labels_;
   std::vector<Region>                                   regions_ {};
   std::vector<std::unordered_map<std::int32_t, Border>> borders_ {};
   std::vector<std::vector<std::int32_t>>                members_ {};
};

} // namespace

void Dealias(VelocitySweep& sweep)
{
   if (sweep.radials_ > 0 && sweep.gates_ > 0)
   {
      Dealiaser {sweep}.Run();
   }
}

void MakeStormRelative(VelocitySweep& sweep,
                       const Motion&  motion,
                       float          elevationDegrees)
{
   static constexpr double kMetersPerSecondPerMph_ = 0.44704;

   const double speed = motion.speedMph_ * kMetersPerSecondPerMph_ *
                        std::cos(elevationDegrees * kDegreesToRadians_);

   for (std::size_t radial = 0; radial < sweep.radials_; ++radial)
   {
      // The part of the motion that is away from the radar
      const auto away = static_cast<float>(
         speed *
         std::cos((motion.headingDegrees_ -
                   static_cast<double>(sweep.azimuths_[radial])) *
                  kDegreesToRadians_));
      for (std::size_t gate = 0; gate < sweep.gates_; ++gate)
      {
         sweep.at(radial, gate) -= away; // NaN stays NaN
      }
   }
}

} // namespace scwx::storm
