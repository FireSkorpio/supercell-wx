#include <scwx/qt/grui/gr_distance_tool.hpp>

#include <gtest/gtest.h>

namespace scwx::qt::grui
{

TEST(GrDistanceTool, Text)
{
   // One degree of latitude is 69 miles or 111 km
   EXPECT_EQ(GetDistanceText({{35.0, -97.0}, {36.0, -97.0}}, false),
             "69.1 mi, 0\u00b0 N");
   EXPECT_EQ(GetDistanceText({{36.0, -97.0}, {35.0, -97.0}}, true),
             "111 km, 180\u00b0 S");
   EXPECT_EQ(GetDistanceText({{0.0, -97.0}, {0.0, -97.01}}, false),
             "0.69 mi, 270\u00b0 W");

   // Not 360
   EXPECT_EQ(GetDistanceText({{35.0, -97.0}, {36.0, -97.001}}, false),
             "69.1 mi, 0\u00b0 N");
}

TEST(GrDistanceTool, OneLineAtATime)
{
   DistanceTool tool {};
   int          changes = 0;
   QObject::connect(
      &tool, &DistanceTool::Changed, &tool, [&changes]() { ++changes; });

   // Does nothing until it is turned on
   tool.Start({35.0, -97.0});
   EXPECT_FALSE(tool.dragging());
   EXPECT_EQ(changes, 0);

   tool.SetEnabled(true);
   tool.Start({35.0, -97.0});
   EXPECT_TRUE(tool.dragging());
   EXPECT_FALSE(tool.line().has_value());

   tool.Drag({35.5, -97.0});
   tool.Drag({36.0, -97.0});
   tool.Finish();
   EXPECT_FALSE(tool.dragging());
   ASSERT_TRUE(tool.line().has_value());
   EXPECT_DOUBLE_EQ(tool.line()->start_.latitude_, 35.0);
   EXPECT_DOUBLE_EQ(tool.line()->end_.latitude_, 36.0);

   // Moving the mouse later does not change it
   tool.Drag({40.0, -97.0});
   EXPECT_DOUBLE_EQ(tool.line()->end_.latitude_, 36.0);

   // A click removes it
   tool.Start({35.0, -97.0});
   tool.Finish();
   EXPECT_FALSE(tool.line().has_value());

   tool.Start({35.0, -97.0});
   tool.Drag({36.0, -97.0});
   tool.SetEnabled(false);
   EXPECT_FALSE(tool.dragging());
   EXPECT_FALSE(tool.line().has_value());
}

} // namespace scwx::qt::grui
