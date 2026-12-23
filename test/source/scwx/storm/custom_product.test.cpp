#include <scwx/storm/custom_product.hpp>

#include <gtest/gtest.h>

#include <cmath>
#include <string>
#include <vector>

namespace scwx::storm
{

using enum CustomMoment;

static const std::vector<float> kHeights_ {1000.0f, 2000.0f, 4000.0f, 8000.0f};

// Freezing at 3 km and -20 at 6 km
static CustomColumn MakeColumn(const std::vector<float>& dbz)
{
   CustomColumn column {.zeroMeters_           = 3000.0f,
                        .minus20Meters_        = 6000.0f,
                        .rangeKilometers_      = 80.0f,
                        .areaSquareKilometers_ = 0.2f,
                        .radarMeters_          = 400.0f};
   column.moments_[0] = {.heights_ = kHeights_, .values_ = dbz};
   return column;
}

static std::string InProgram(const std::string& program)
{
   return "Product { Name = \"T\" Category { Missing = -999 Minimum = -100000 "
          "Maximum = 100000 Units = \"m\" ColorTable { Color[0] = rgb(1, 2, 3) "
          "} } }\nProgram {\n" +
          program + "\n}\n";
}

static float RunIt(const std::string&        program,
                 const std::vector<float>& dbz = {10.0f, 30.0f, 50.0f, 20.0f})
{
   const auto [product, error] = CustomProduct::Parse(InProgram(program));
   EXPECT_EQ(error, "") << program;
   return product != nullptr ? product->Run(MakeColumn(dbz)) : -12345.0f;
}

static std::string GetError(const std::string& text)
{
   const auto [product, error] = CustomProduct::Parse(text);
   EXPECT_EQ(product, nullptr);
   return error;
}

TEST(CustomProduct, ReadsProduct)
{
   // With the quotes of a document, and names in any case
   const auto [product, error] =
      CustomProduct::Parse("\xef\xbb\xbfproduct\n{\n Name = "
                           "\xe2\x80\x9c"
                           "CR\xe2\x80\x9d // Comment\n Category = \"br\"\n "
                           "Min_BR_Required = -5\n Resolution = high\n}\n"
                           "PROGRAM { Return MaxBRAboveHGT( 0 ); }");
   ASSERT_EQ(error, "");
   EXPECT_EQ(product->name(), "CR");
   EXPECT_EQ(product->category().name_, "BR");
   EXPECT_EQ(product->category().colorTable_, nullptr);
   EXPECT_EQ(product->least_reflectivity(), -5.0f);
   EXPECT_TRUE(product->Uses(Reflectivity));
   EXPECT_FALSE(product->Uses(Velocity));
   EXPECT_FALSE(product->UsesTemperature());

   // The lowest tilt is above zero, where there is no value
   EXPECT_EQ(product->Run(MakeColumn({10.0f, 30.0f, 50.0f, 20.0f})), 50.0f);
}

TEST(CustomProduct, ReadsOwnCategory)
{
   const auto [product, error] = CustomProduct::Parse(R"(
Product
{
   Name = "PCT"
   Category
   {
      Missing = 0
      Minimum = -10
      Maximum = 100
      Units   = "%"
      ColorTable
      {
         Units = "%"
         Step  = 10
         Color[100] = rgb( 128, 128, 128 )
         Color[ 50] = gradient( rgb( 200, 0, 0 ), rgb( 100, 0, 0 ) )
         Color[  0] = solid( rgb( 0, 0, 255, 0 ) )
      }
   }
}
Program { return 0; })");
   ASSERT_EQ(error, "");
   const auto& category = product->category();
   EXPECT_EQ(category.name_, "PCT");
   EXPECT_EQ(category.units_, "%");
   EXPECT_EQ(category.minimum_, -10.0f);
   ASSERT_NE(category.colorTable_, nullptr);
   EXPECT_EQ(category.colorTable_->Color(75.0f)[0], 150);
   EXPECT_EQ(category.colorTable_->Color(25.0f)[2], 255);
   EXPECT_EQ(category.colorTable_->Color(25.0f)[3], 0);

   // The missing value is no data
   EXPECT_TRUE(std::isnan(product->Run(MakeColumn({}))));
}

TEST(CustomProduct, Arithmetic)
{
   EXPECT_FLOAT_EQ(RunIt("return 1 + 2 * 3 - 8 / 4;"), 5.0f);
   EXPECT_FLOAT_EQ(RunIt("return -(1 + 2) * -3.0f;"), 9.0f);
   EXPECT_FLOAT_EQ(RunIt("return pow(10, 4 / 7);"), 3.7275937f);
   EXPECT_FLOAT_EQ(RunIt("return 5.0e-1 + .25;"), 0.75f);
   EXPECT_FLOAT_EQ(
      RunIt("float a, b = 2; a = 3; a += b; a *= 4; a -= 2; a /= 9; return a;"),
      2.0f);
   EXPECT_FLOAT_EQ(RunIt("return clamp(0, 5, 3) + clamp(0, -1, 3);"), 3.0f);
   EXPECT_FLOAT_EQ(RunIt("return lerp(10, 0.25, 20);"), 12.5f);
   EXPECT_FLOAT_EQ(RunIt("return weight(40, 42.5, 50);"), 0.25f);
   EXPECT_FLOAT_EQ(RunIt("return trapezoid(0, 10, 5, 20, 30);"), 0.5f);
   EXPECT_FLOAT_EQ(RunIt("return trapezoid(0, 10, 15, 20, 30);"), 1.0f);
   EXPECT_FLOAT_EQ(RunIt("return trapezoid(0, 10, 28, 20, 30);"), 0.2f);
   EXPECT_FLOAT_EQ(RunIt("return log10(1000) + log(1);"), 3.0f);
   EXPECT_FLOAT_EQ(RunIt("return constants.range_km + constants.area_km + "
                       "constants.hgt_radar_msl;"),
                   480.2f);

   // Neither of these is a value to show
   EXPECT_TRUE(std::isnan(RunIt("return 1 / 0;")));
   EXPECT_TRUE(std::isnan(RunIt("return Constants.ND;")));
   EXPECT_TRUE(std::isnan(RunIt("float a;")));
}

TEST(CustomProduct, Decisions)
{
   const std::string program = "float x; x = MaxBRaboveHGT(0);"
                               "if (x >= 50 && !(x == 60)) { return 3; }"
                               "elseif (x > 40 || x < 0) { return 2; }"
                               "else if (x != 30) { return 1; }"
                               "else { boolean b; b = true; if (b) return 9; }";
   const auto run = [&](float dbz)
   { return RunIt(program, {dbz, dbz, dbz, dbz}); };
   EXPECT_EQ(run(55.0f), 3.0f);
   EXPECT_EQ(run(60.0f), 2.0f);
   EXPECT_EQ(run(45.0f), 2.0f);
   EXPECT_EQ(run(20.0f), 1.0f);
   EXPECT_EQ(run(30.0f), 9.0f);
}

TEST(CustomProduct, ValuesAndHeights)
{
   EXPECT_FLOAT_EQ(RunIt("return BRfromHGT(3000);"), 40.0f);
   EXPECT_FLOAT_EQ(RunIt("return BRfromHGT(8000);"), 20.0f);
   EXPECT_FLOAT_EQ(RunIt("return BRfromHGT(999);"), -32.0f);
   EXPECT_FLOAT_EQ(RunIt("return BRfromHGT(8001);"), -32.0f);
   EXPECT_FLOAT_EQ(RunIt("return MaxBRaboveHGT(6000);"), 35.0f);

   // From the top down, between 50 and 20 dBZ
   EXPECT_FLOAT_EQ(RunIt("return HGTfromBR(35);"), 6000.0f);
   EXPECT_FLOAT_EQ(RunIt("return HGTfromBR(20);"), 8000.0f);
   EXPECT_FLOAT_EQ(RunIt("return HGTfromBR(51);"), 0.0f);
   EXPECT_FLOAT_EQ(RunIt("return HGTfromBR(5);"), 8000.0f);

   EXPECT_FLOAT_EQ(RunIt("return HGTfromTEMP(-10);"), 4500.0f);
   EXPECT_FLOAT_EQ(RunIt("return HGTfromTEMP(10);"), 1500.0f);
   EXPECT_FLOAT_EQ(RunIt("return TEMPfromHGT(9000);"), -40.0f);
   EXPECT_FLOAT_EQ(RunIt("return constants.hgt_0c + constants.hgt_m20c;"),
                   9000.0f);

   // Not in this column
   EXPECT_FLOAT_EQ(RunIt("return CCfromHGT(3000);"), 0.0f);
}

TEST(CustomProduct, Levels)
{
   const auto list = [](const std::string& range)
   {
      return RunIt("float n, h, d; enumerate levels " + range +
                 "{ n += 1; h = h * 10 + level.height / 1000; d = d * 10 + "
                 "level.depth / 1000; } return n * 10000 + h + d / 100000;");
   };
   const auto count = [](const std::string& range)
   {
      return RunIt("float n; enumerate levels " + range +
                 "{ n += 1; } return n;");
   };

   // Heights 1, 2, 4 and 8 with depths 1, 1.5, 3 and 4
   EXPECT_NEAR(list(""), 40000.0f + 1248.0f + 0.01184f, 0.01f);
   EXPECT_EQ(RunIt("float d; enumerate levels { d += level.depth; } return d;"),
             9500.0f);
   // The ends are 3 and 6, with 4 between them
   EXPECT_EQ(count("from 3000 to 6000"), 3.0f);
   EXPECT_EQ(RunIt("float d; enumerate levels from constants.hgt_0c to "
                 "constants.hgt_m20c { d += level.depth; } return d;"),
             1000.0f + 1500.0f + 2000.0f);
   EXPECT_EQ(count("from 2000 to 4000"), 2.0f);
   EXPECT_EQ(count("from 0 to 90000"), 4.0f);
   EXPECT_EQ(count("from 6000 to 3000"), 0.0f);
   EXPECT_EQ(count("from 9000"), 0.0f);
   EXPECT_EQ(count("from 8000"), 1.0f);

   EXPECT_EQ(RunIt("float n; enumerate levels { n += 1; if (level.height > 1500) "
                 "{ break; } } return n;"),
             2.0f);
   EXPECT_EQ(RunIt("enumerate levels { if (level.height > 3000) { return "
                 "level.height; } } return 1;"),
             4000.0f);
   // Set to zero again each time
   EXPECT_EQ(RunIt("float n; enumerate levels { float a; a += 1; n = a; } "
                 "return n;"),
             1.0f);
}

TEST(CustomProduct, Layers)
{
   EXPECT_EQ(RunIt("float d; enumerate layers { d += layer.depth; } return d;"),
             7000.0f);
   EXPECT_EQ(RunIt("float n; enumerate layers from 3000 to 6000 { n += 1; if "
                 "(layer.bottom == 4000 && layer.top == 6000) { n += 10; } } "
                 "return n;"),
             12.0f);
   EXPECT_EQ(RunIt("float n; enumerate layers from 8000 { n += 1; } return n;"),
             0.0f);
}

TEST(CustomProduct, Tables)
{
   const std::string curve = "Curve c = { { 3, 0 }, { 6, 9 }, { 9, 30 } };";
   EXPECT_FLOAT_EQ(RunIt(curve + "return c[4];"), 3.0f);
   EXPECT_FLOAT_EQ(RunIt(curve + "return c[6];"), 9.0f);
   EXPECT_FLOAT_EQ(RunIt(curve + "return c[1];"), 0.0f);
   EXPECT_FLOAT_EQ(RunIt(curve + "return c[10];"), 30.0f);

   const std::string surface =
      "Surface s = { { 0, { { 0, 0 }, { 10, 10 } } },"
      "              { 2, { { 0, 100 }, { 10, 200 } } } };";
   EXPECT_FLOAT_EQ(RunIt(surface + "return s[5][0];"), 5.0f);
   EXPECT_FLOAT_EQ(RunIt(surface + "return s[5][1];"), 77.5f);
   EXPECT_FLOAT_EQ(RunIt(surface + "return s[20][9];"), 200.0f);
}

TEST(CustomProduct, HailInTheUnitsOfTheApp)
{
   // The hail index by layers, which gives millimeters
   const auto [product, error] = CustomProduct::Parse(R"(
Product { Name = "HAIL" Category = "MEHS" min_br_required = 40 }
Program
{
   float sum;
   enumerate layers from constants.hgt_0c
   {
      float dbz, middle;
      dbz    = ( BRfromHGT( layer.bottom ) + BRfromHGT( layer.top ) ) / 2;
      middle = ( layer.bottom + layer.top ) / 2;
      sum += 5.0e-6 * pow( 10, 0.084 * dbz ) * weight( 40, dbz, 50 )
             * weight( constants.hgt_0c, middle, constants.hgt_m20c )
             * layer.depth;
   }
   return 2.54 * pow( 0.1 * sum, 0.5 );
})");
   ASSERT_EQ(error, "");
   EXPECT_TRUE(product->UsesTemperature());

   // Layers of 1 and 4 km with weights of 1/6 and 1, at 0.5482 J/m2/s
   const double index = 0.1 * 0.5482 * (1000.0 / 6.0 + 4000.0);
   EXPECT_NEAR(product->Run(MakeColumn({60.0f, 60.0f, 60.0f, 60.0f})),
               0.1 * std::sqrt(index),
               0.002);
   EXPECT_TRUE(
      std::isnan(product->Run(MakeColumn({30.0f, 30.0f, 30.0f, 30.0f}))));
}

TEST(CustomProduct, TellsWhatIsWrong)
{
   const auto inProgram = [](const std::string& program)
   { return GetError(InProgram(program)); };

   EXPECT_EQ(GetError(""), "Line 1: The Product part is missing");
   EXPECT_EQ(GetError("Product { Name = \"A\" Category = \"XX\" }"),
             "Line 1: There is no category \"XX\"");
   EXPECT_EQ(GetError("Product { Name = \"A\" Category = \"BR\" }"),
             "Line 1: The Program part is missing");
   EXPECT_EQ(inProgram("float a;\nreturn b;"),
             "Line 4: There is no variable \"b\"");
   EXPECT_EQ(inProgram("return foo(1);"),
             "Line 3: There is no function \"foo\"");
   EXPECT_EQ(inProgram("return pow(1);"), "Line 3: \"pow\" takes 2 numbers");
   EXPECT_EQ(inProgram("return 1"),
             "Line 4: \";\" should be before \"}\"");
   EXPECT_EQ(inProgram("return level.height;"),
             "Line 3: There is no variable \"level\"");
   EXPECT_EQ(inProgram("break;"),
             "Line 3: A break only works inside of an enumerate");
   EXPECT_EQ(inProgram("float a; float a;"),
             "Line 3: There is already a \"a\"");
   EXPECT_EQ(inProgram("Curve c = { { 2, 0 }, { 1, 0 } };"),
             "Line 3: The first numbers in a table should go up");

   // Cut off anywhere, or without end, it still gives an answer
   const std::string whole = InProgram(
      "Curve c = { { 1, 2 } }; enumerate levels from 1 to 2 { if (1 > 2) { "
      "return c[level.height]; } } return \"x\";");
   for (std::size_t i = 0; i < whole.size(); ++i)
   {
      EXPECT_FALSE(GetError(whole.substr(0, i)).empty());
   }
   EXPECT_FALSE(inProgram("return " + std::string(100000, '(')).empty());
   EXPECT_FALSE(inProgram("return " + std::string(100000, '-')).empty());
   EXPECT_FALSE(inProgram(std::string(100000, '{')).empty());
   std::string nested {};
   for (int i = 0; i < 10; ++i)
   {
      nested += "enumerate levels { ";
   }
   EXPECT_FALSE(inProgram(nested).empty());
}

} // namespace scwx::storm
