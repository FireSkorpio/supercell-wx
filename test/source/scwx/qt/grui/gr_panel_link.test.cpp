#include <scwx/qt/grui/gr_panel_link.hpp>

#include <gtest/gtest.h>

namespace scwx::qt::grui
{

TEST(GrPanelLink, AnglesComeFromTheName)
{
   EXPECT_FLOAT_EQ(GetLevel3TiltAngle("N0B").value(), 0.5f);
   EXPECT_FLOAT_EQ(GetLevel3TiltAngle("NAG").value(), 0.9f);
   EXPECT_FLOAT_EQ(GetLevel3TiltAngle("N3K").value(), 3.1f);

   // No tilts, or a terminal radar
   EXPECT_FALSE(GetLevel3TiltAngle("EET").has_value());
   EXPECT_FALSE(GetLevel3TiltAngle("NCR").has_value());
   EXPECT_FALSE(GetLevel3TiltAngle("N1P").has_value());
   EXPECT_FALSE(GetLevel3TiltAngle("TZ1").has_value());
   EXPECT_FALSE(GetLevel3TiltAngle("").has_value());
}

TEST(GrPanelLink, ClosestTilt)
{
   const std::vector<Tilt> level3 {
      {.awipsId_ = "N0K"}, {.awipsId_ = "NAK"}, {.awipsId_ = "N2K"}};

   EXPECT_EQ(FindClosestTilt(level3, {.elevation_ = 0.88f}), &level3.at(1));
   EXPECT_EQ(FindClosestTilt(level3, {.elevation_ = 19.5f}), &level3.at(2));
   EXPECT_EQ(FindClosestTilt(level3, {.awipsId_ = "N2C"}), &level3.at(2));
   EXPECT_EQ(FindClosestTilt({}, {.elevation_ = 0.5f}), nullptr);

   const std::vector<Tilt> level2 {{.elevation_ = 0.48f}, {.elevation_ = 1.32f}};
   EXPECT_EQ(FindClosestTilt(level2, {.awipsId_ = "N1C"}), &level2.at(1));
}

TEST(GrPanelLink, TerminalRadarTiltsMatchByNumber)
{
   const std::vector<Tilt> velocity {{.awipsId_ = "TV0"}, {.awipsId_ = "TV1"}};

   EXPECT_EQ(FindClosestTilt(velocity, {.awipsId_ = "TZ1"}), &velocity.at(1));
   EXPECT_EQ(FindClosestTilt(velocity, {.awipsId_ = "TZ2"}), nullptr);
   EXPECT_EQ(FindClosestTilt(velocity, {.awipsId_ = "EET"}), nullptr);
}

TEST(GrPanelLink, VelocityTiltsComeFromTwoProducts)
{
   const std::vector<std::string> tilts =
      MergeLevel3Tilts(common::Level3ProductCategory::Velocity,
                       {{"SDV", {"N0G", "NAG", "N1G"}},
                        {"DV", {"N0U", "NAU", "N1U", "NBU", "N2U", "N3U"}}});

   EXPECT_EQ(tilts,
             (std::vector<std::string> {
                "N0G", "NAG", "N1G", "NBU", "N2U", "N3U"}));
}

TEST(GrPanelLink, StormRelativeVelocityHasOneTilt)
{
   const std::vector<std::string> tilts =
      MergeLevel3Tilts(common::Level3ProductCategory::StormRelativeVelocity,
                       {{"SRM", {"N0S", "N1S", "N2S", "N3S"}}});

   EXPECT_EQ(tilts, (std::vector<std::string> {"N0S"}));
}

} // namespace scwx::qt::grui
