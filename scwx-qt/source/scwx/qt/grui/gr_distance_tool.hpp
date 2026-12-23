#pragma once

#include <scwx/common/geographic.hpp>

#include <memory>
#include <optional>
#include <string>

#include <QObject>

namespace scwx::qt::grui
{

struct DistanceLine
{
   common::Coordinate start_ {};
   common::Coordinate end_ {};
};

/** Such as "42.3 mi, 245° WSW". The direction is from start to end. */
std::string GetDistanceText(const DistanceLine& line, bool metric);

/**
 * The line that is dragged over the map to measure. There is one, and every
 * panel shows it.
 */
class DistanceTool : public QObject
{
   Q_OBJECT
   Q_DISABLE_COPY_MOVE(DistanceTool)

public:
   explicit DistanceTool();
   ~DistanceTool() override;

   /** The left mouse button measures instead of moving the map. */
   [[nodiscard]] bool enabled() const;
   /** Turning it off also removes the line. */
   void SetEnabled(bool enabled);

   /** Removes the last line. The new one shows from the first Drag. */
   void Start(const common::Coordinate& place);
   void Drag(const common::Coordinate& place);
   void Finish();

   [[nodiscard]] bool                        dragging() const;
   [[nodiscard]] std::optional<DistanceLine> line() const;

   static std::shared_ptr<DistanceTool> Instance();

signals:
   void Changed();

private:
   bool                              enabled_ {false};
   std::optional<common::Coordinate> start_ {};
   std::optional<DistanceLine>       line_ {};
};

} // namespace scwx::qt::grui
