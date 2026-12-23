#pragma once

#include <scwx/common/color_table.hpp>
#include <scwx/storm/precip_type.hpp>

#include <chrono>
#include <memory>
#include <optional>

#include <QObject>

namespace scwx::qt::grui
{

/**
 * Whether rain, ice and snow have their own colors, and where each of them
 * falls. The same for every panel.
 */
class PrecipTypes : public QObject
{
   Q_OBJECT
   Q_DISABLE_COPY_MOVE(PrecipTypes)

public:
   using Hour = std::chrono::sys_time<std::chrono::hours>;

   struct Current
   {
      Hour                                        hour_ {};
      std::shared_ptr<const storm::PrecipTypeMap> map_ {};
   };

   explicit PrecipTypes();
   ~PrecipTypes() override;

   void Shutdown();

   [[nodiscard]] bool enabled() const;
   void               SetEnabled(bool enabled);

   /**
    * Can be called from any thread. Starts to load what is missing, and Changed
    * follows. Until then this gives the closest hour within two hours.
    *
    * @return Empty while it is off or not known
    */
   [[nodiscard]] std::optional<Current>
   Get(std::chrono::system_clock::time_point time);

   /** Null for rain, which has the usual colors. */
   static std::shared_ptr<common::ColorTable>
   GetColorTable(storm::PrecipType type);

   static std::shared_ptr<PrecipTypes> Instance();

signals:
   void Changed();

private:
   class Impl;
   std::unique_ptr<Impl> p;
};

} // namespace scwx::qt::grui
