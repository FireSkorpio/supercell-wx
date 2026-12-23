#include <scwx/storm/custom_product.hpp>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <utility>

#include <fmt/format.h>

namespace scwx::storm
{

static constexpr float kNone_ = std::numeric_limits<float>::quiet_NaN();

static constexpr float kMillimetersPerInch_ = 25.4f;

// A program can only go through the tilts, so it always ends. These keep a
// broken file from taking forever anyway.
static constexpr int         kMostNested_   = 3;  // Enumerations
static constexpr int         kMostDepth_    = 60; // Of brackets and blocks
static constexpr std::size_t kMostText_     = 1024 * 1024;
static constexpr std::size_t kMostNameSize_ = 8;

namespace
{

enum class Op : std::uint8_t
{
   Number,
   Variable,
   // Of the place
   ZeroHeight,
   Minus20Height,
   Range,
   Area,
   RadarHeight,
   NoData,
   // With one or two sides
   Negative,
   Not,
   Add,
   Subtract,
   Multiply,
   Divide,
   Greater,
   GreaterEqual,
   Less,
   LessEqual,
   Equal,
   NotEqual,
   Or,
   And,
   // Functions
   Clamp,
   Lerp,
   Log,
   Log10,
   Pow,
   Weight,
   Trapezoid,
   Max,
   Min,
   Abs,
   Sqrt,
   Exp,
   Floor,
   Ceil,
   ValueFromHeight,
   MaxAboveHeight,
   HeightFromValue,
   TemperatureFromHeight,
   HeightFromTemperature,
   // Tables
   Curve,
   Surface
};

struct Expression
{
   Op                      op_ {Op::Number};
   float                   number_ {};
   std::size_t             index_ {}; // Of a variable, table or moment
   std::vector<Expression> parts_ {};
};

using CurvePoints = std::vector<std::pair<float, float>>;

struct Table
{
   std::vector<std::pair<float, CurvePoints>> rows_ {}; // One for a curve
};

struct Statement
{
   enum class Kind : std::uint8_t
   {
      Assign,
      If,
      Levels,
      Layers,
      Break,
      Return
   };

   Kind        kind_ {Kind::Assign};
   std::size_t variable_ {}; // Or the first one of a level or layer

   // The value, the condition, or from where to where
   std::vector<Expression> expressions_ {};
   std::vector<Statement>  body_ {};
   std::vector<Statement>  other_ {};
};

enum class Flow : std::uint8_t
{
   Next,
   Break,
   Return
};

struct Function
{
   Op           op_ {};
   std::size_t  parts_ {};
   CustomMoment moment_ {};
};

struct Token
{
   enum class Kind : std::uint8_t
   {
      Word, // In lower case. The language does not tell the difference.
      Number,
      Text,
      Sign,
      End
   };

   Kind        kind_ {Kind::End};
   std::string text_ {};
   float       number_ {};
   int         line_ {};
};

class ParseError : public std::runtime_error
{
public:
   explicit ParseError(int line, const std::string& message) :
       std::runtime_error {fmt::format("Line {}: {}", line, message)}
   {
   }
};

} // namespace

static const std::map<std::string, Function, std::less<>>& GetFunctions()
{
   using enum CustomMoment;
   static const std::map<std::string, Function, std::less<>> kFunctions_ {
      {"clamp", {Op::Clamp, 3}},
      {"lerp", {Op::Lerp, 3}},
      {"log", {Op::Log, 1}},
      {"log10", {Op::Log10, 1}},
      {"pow", {Op::Pow, 2}},
      {"weight", {Op::Weight, 3}},
      {"trapezoid", {Op::Trapezoid, 5}},
      {"max", {Op::Max, 2}},
      {"min", {Op::Min, 2}},
      {"abs", {Op::Abs, 1}},
      {"sqrt", {Op::Sqrt, 1}},
      {"exp", {Op::Exp, 1}},
      {"floor", {Op::Floor, 1}},
      {"ceil", {Op::Ceil, 1}},
      {"brfromhgt", {Op::ValueFromHeight, 1, Reflectivity}},
      {"zdrfromhgt", {Op::ValueFromHeight, 1, DifferentialReflectivity}},
      {"ccfromhgt", {Op::ValueFromHeight, 1, CorrelationCoefficient}},
      {"kdpfromhgt", {Op::ValueFromHeight, 1, SpecificPhase}},
      {"bvfromhgt", {Op::ValueFromHeight, 1, Velocity}},
      {"swfromhgt", {Op::ValueFromHeight, 1, SpectrumWidth}},
      {"srvfromhgt", {Op::ValueFromHeight, 1, StormRelativeVelocity}},
      {"nrotfromhgt", {Op::ValueFromHeight, 1, NormalizedRotation}},
      {"maxbrabovehgt", {Op::MaxAboveHeight, 1, Reflectivity}},
      {"maxkdpabovehgt", {Op::MaxAboveHeight, 1, SpecificPhase}},
      {"hgtfrombr", {Op::HeightFromValue, 1, Reflectivity}},
      {"hgtfromkdp", {Op::HeightFromValue, 1, SpecificPhase}},
      {"tempfromhgt", {Op::TemperatureFromHeight, 1}},
      {"hgtfromtemp", {Op::HeightFromTemperature, 1}}};
   return kFunctions_;
}

// The guide does not list the limits, or the units of all of them. MEHS is in
// millimeters in its example.
static const std::vector<CustomCategory>& GetCategories()
{
   static const std::vector<CustomCategory> kCategories_ {
      {"BR", -32.0f, -32.0f, 95.0f, "dBZ"},
      {"BV", 0.0f, -127.0f, 127.0f, "m/s"},
      {"SRV", 0.0f, -127.0f, 127.0f, "m/s"},
      {"SW", 0.0f, 0.0f, 31.0f, "m/s"},
      {"ZDR", 0.0f, -8.0f, 20.0f, "dB"},
      {"CC", 0.0f, 0.0f, 1.05f, ""},
      {"KDP", 0.0f, -2.0f, 10.0f, "\302\260/km"},
      {"ET", 0.0f, 0.0f, 23.0f, "km"},
      {"VIL", 0.0f, 0.0f, 100.0f, "kg/m\302\262"},
      {"VILD", 0.0f, 0.0f, 8.0f, "g/m\302\263"},
      {"POSH", 0.0f, 0.0f, 100.0f, "%"},
      {"MEHS", 0.0f, 0.0f, 5.0f, "in", 1.0f / kMillimetersPerInch_},
      {"NROT", 0.0f, -5.1f, 5.1f, ""}};
   return kCategories_;
}

float GetMissingValue(CustomMoment moment)
{
   static constexpr float kNoReflectivity_ = -32.0f;
   return moment == CustomMoment::Reflectivity ? kNoReflectivity_ : 0.0f;
}

class CustomProduct::Impl
{
public:
   std::string    name_ {};
   CustomCategory category_ {};
   float          leastReflectivity_ {
      GetMissingValue(CustomMoment::Reflectivity)};

   std::array<bool, kCustomMoments_> uses_ {};
   bool                              usesTemperature_ {};

   std::vector<Statement> program_ {};
   std::vector<Table>     tables_ {};
   std::size_t            variables_ {};
};

namespace
{

/** One run of a program. */
class Runner
{
public:
   explicit Runner(const std::vector<Table>& tables,
                   const CustomColumn&       column,
                   std::span<float>          variables,
                   float                     missing) :
       tables_ {tables},
       column_ {column},
       variables_ {variables},
       result_ {missing}
   {
   }

   Flow Run(const std::vector<Statement>& statements);

   [[nodiscard]] float result() const { return result_; }

private:
   [[nodiscard]] float Get(const Expression& expression) const;
   [[nodiscard]] float GetValue(CustomMoment moment, float height) const;
   [[nodiscard]] float GetMaximumAbove(CustomMoment moment, float height) const;
   [[nodiscard]] float GetHeight(CustomMoment moment, float value) const;

   Flow RunLevels(const Statement& statement);

   const std::vector<Table>& tables_;
   const CustomColumn&       column_;
   std::span<float>          variables_;
   float                     result_;
};

} // namespace

/** Zero up to the first number and one from the second one on. */
static float GetWeight(float lower, float value, float upper)
{
   if (value <= lower)
   {
      return 0.0f;
   }
   return value >= upper ? 1.0f : (value - lower) / (upper - lower);
}

/** Two values around a number, and how far it is between them. */
template<typename Values>
static std::pair<std::size_t, float> FindPlace(const Values& values, float x)
{
   if (!(x > values.front().first))
   {
      return {0, 0.0f};
   }
   for (std::size_t i = 1; i < values.size(); ++i)
   {
      if (x < values[i].first)
      {
         return {i - 1,
                 (x - values[i - 1].first) /
                    (values[i].first - values[i - 1].first)};
      }
   }
   return {values.size() - 1, 0.0f};
}

static float GetFromCurve(const CurvePoints& points, float x)
{
   const auto [i, part] = FindPlace(points, x);
   return part > 0.0f ? std::lerp(points[i].second, points[i + 1].second, part) :
                        points[i].second;
}

float Runner::GetValue(CustomMoment moment, float height) const
{
   const auto& levels =
      column_.moments_[static_cast<std::size_t>(moment)]; // NOLINT
   const auto& heights = levels.heights_;
   const auto& values  = levels.values_;

   if (heights.empty() || !(height >= heights.front()) ||
       height > heights.back())
   {
      return GetMissingValue(moment);
   }
   std::size_t i = 0;
   while (i + 1 < heights.size() && heights[i + 1] <= height)
   {
      ++i;
   }
   if (heights[i] == height || i + 1 == heights.size())
   {
      return values[i];
   }
   return std::lerp(values[i],
                    values[i + 1],
                    (height - heights[i]) / (heights[i + 1] - heights[i]));
}

float Runner::GetMaximumAbove(CustomMoment moment, float height) const
{
   const auto& levels =
      column_.moments_[static_cast<std::size_t>(moment)]; // NOLINT

   float maximum = GetValue(moment, height);
   for (std::size_t i = 0; i < levels.values_.size(); ++i)
   {
      if (levels.heights_[i] >= height)
      {
         maximum = std::max(maximum, levels.values_[i]);
      }
   }
   return maximum;
}

// From the top down
float Runner::GetHeight(CustomMoment moment, float value) const
{
   const auto& levels =
      column_.moments_[static_cast<std::size_t>(moment)]; // NOLINT
   const auto& heights = levels.heights_;
   const auto& values  = levels.values_;

   for (std::size_t i = values.size(); i-- > 0;)
   {
      if (values[i] >= value)
      {
         if (i + 1 == values.size() || values[i] == value)
         {
            return heights[i];
         }
         return std::lerp(heights[i],
                          heights[i + 1],
                          (values[i] - value) / (values[i] - values[i + 1]));
      }
   }
   return 0.0f;
}

float Runner::Get(const Expression& expression) const
{
   static constexpr float kCold_ = -20.0f;

   const auto part = [&](std::size_t i) { return Get(expression.parts_[i]); };
   const auto moment = [&]()
   { return static_cast<CustomMoment>(expression.index_); };
   const auto answer = [](bool value) { return value ? 1.0f : 0.0f; };

   switch (expression.op_)
   {
   case Op::Number:
      return expression.number_;
   case Op::Variable:
      return variables_[expression.index_];
   case Op::ZeroHeight:
      return column_.zeroMeters_;
   case Op::Minus20Height:
      return column_.minus20Meters_;
   case Op::Range:
      return column_.rangeKilometers_;
   case Op::Area:
      return column_.areaSquareKilometers_;
   case Op::RadarHeight:
      return column_.radarMeters_;
   case Op::NoData:
      return result_; // Until the program returns something

   case Op::Negative:
      return -part(0);
   case Op::Not:
      return answer(part(0) == 0.0f);
   case Op::Add:
      return part(0) + part(1);
   case Op::Subtract:
      return part(0) - part(1);
   case Op::Multiply:
      return part(0) * part(1);
   case Op::Divide:
      return part(0) / part(1);
   case Op::Greater:
      return answer(part(0) > part(1));
   case Op::GreaterEqual:
      return answer(part(0) >= part(1));
   case Op::Less:
      return answer(part(0) < part(1));
   case Op::LessEqual:
      return answer(part(0) <= part(1));
   case Op::Equal:
      return answer(part(0) == part(1));
   case Op::NotEqual:
      return answer(part(0) != part(1));
   case Op::Or:
      return answer(part(0) != 0.0f || part(1) != 0.0f);
   case Op::And:
      return answer(part(0) != 0.0f && part(1) != 0.0f);

   case Op::Clamp:
      return std::min(std::max(part(1), part(0)), part(2));
   case Op::Lerp:
      return std::lerp(part(0), part(2), std::clamp(part(1), 0.0f, 1.0f));
   case Op::Log:
      return std::log(part(0));
   case Op::Log10:
      return std::log10(part(0));
   case Op::Pow:
      return std::pow(part(0), part(1));
   case Op::Weight:
      return GetWeight(part(0), part(1), part(2));
   case Op::Trapezoid:
   {
      const float value = part(2);
      return std::min(GetWeight(part(0), value, part(1)),
                      1.0f - GetWeight(part(3), value, part(4)));
   }
   case Op::Max:
      return std::max(part(0), part(1));
   case Op::Min:
      return std::min(part(0), part(1));
   case Op::Abs:
      return std::abs(part(0));
   case Op::Sqrt:
      return std::sqrt(part(0));
   case Op::Exp:
      return std::exp(part(0));
   case Op::Floor:
      return std::floor(part(0));
   case Op::Ceil:
      return std::ceil(part(0));

   case Op::ValueFromHeight:
      return GetValue(moment(), part(0));
   case Op::MaxAboveHeight:
      return GetMaximumAbove(moment(), part(0));
   case Op::HeightFromValue:
      return GetHeight(moment(), part(0));

   // Two heights are known. The air gets colder at the same rate beyond them.
   case Op::TemperatureFromHeight:
      return (part(0) - column_.zeroMeters_) /
             (column_.minus20Meters_ - column_.zeroMeters_) * kCold_;
   case Op::HeightFromTemperature:
      return column_.zeroMeters_ +
             part(0) / kCold_ * (column_.minus20Meters_ - column_.zeroMeters_);

   case Op::Curve:
      return GetFromCurve(tables_[expression.index_].rows_.front().second,
                          part(0));
   case Op::Surface:
   {
      const auto& rows     = tables_[expression.index_].rows_;
      const float x        = part(0);
      const auto [i, near] = FindPlace(rows, part(1));
      const float value    = GetFromCurve(rows[i].second, x);
      return near > 0.0f ?
                std::lerp(value, GetFromCurve(rows[i + 1].second, x), near) :
                value;
   }
   }
   return 0.0f;
}

Flow Runner::RunLevels(const Statement& statement)
{
   const auto& heights =
      column_.moments_[static_cast<std::size_t>(CustomMoment::Reflectivity)]
         .heights_;
   if (heights.empty())
   {
      return Flow::Next;
   }

   float bottom = heights.front();
   float top    = heights.back();
   if (!statement.expressions_.empty())
   {
      bottom = std::max(bottom, Get(statement.expressions_[0]));
   }
   if (statement.expressions_.size() > 1)
   {
      top = std::min(top, Get(statement.expressions_[1]));
   }
   if (!(bottom <= top))
   {
      return Flow::Next;
   }

   // Both ends, and the tilts between them
   auto next = heights.begin();
   while (next != heights.end() && *next <= bottom)
   {
      ++next;
   }
   const auto getNext = [&](float height)
   {
      if (next != heights.end() && *next < top)
      {
         return *next++;
      }
      return height < top ? top : height;
   };

   float below   = bottom;
   float current = bottom;
   while (true)
   {
      const float above = getNext(current);

      if (statement.kind_ == Statement::Kind::Levels)
      {
         variables_[statement.variable_] = current;
         // Halfway to both neighbors. The ends have the whole way to their one.
         const bool isEnd = below == current || above == current;
         variables_[statement.variable_ + 1] =
            isEnd ? above - below : (above - below) / 2.0f;
      }
      else if (above == current)
      {
         return Flow::Next;
      }
      else
      {
         variables_[statement.variable_]     = current;
         variables_[statement.variable_ + 1] = above;
         variables_[statement.variable_ + 2] = above - current;
      }

      const Flow flow = Run(statement.body_);
      if (flow == Flow::Return)
      {
         return flow;
      }
      if (flow == Flow::Break || above == current)
      {
         return Flow::Next;
      }
      below   = current;
      current = above;
   }
}

Flow Runner::Run(const std::vector<Statement>& statements)
{
   for (const Statement& statement : statements)
   {
      Flow flow = Flow::Next;
      switch (statement.kind_)
      {
      case Statement::Kind::Assign:
         variables_[statement.variable_] = Get(statement.expressions_.front());
         break;
      case Statement::Kind::If:
         flow = Run(Get(statement.expressions_.front()) != 0.0f ?
                       statement.body_ :
                       statement.other_);
         break;
      case Statement::Kind::Levels:
      case Statement::Kind::Layers:
         flow = RunLevels(statement);
         break;
      case Statement::Kind::Break:
         return Flow::Break;
      case Statement::Kind::Return:
         result_ = Get(statement.expressions_.front());
         return Flow::Return;
      }
      if (flow != Flow::Next)
      {
         return flow;
      }
   }
   return Flow::Next;
}

static std::string ToLower(std::string_view text)
{
   std::string lower {text};
   std::ranges::transform(lower,
                          lower.begin(),
                          [](unsigned char c)
                          { return static_cast<char>(std::tolower(c)); });
   return lower;
}

static std::vector<Token> GetTokens(std::string_view original)
{
   // Text copied from a document has curved quotes and long dashes
   std::string text {original};
   for (const auto& [from, to] :
        std::initializer_list<std::pair<std::string_view, std::string_view>> {
           {"\xef\xbb\xbf", ""}, // Mark at the start of a file
           {"\xe2\x80\x9c", "\""},
           {"\xe2\x80\x9d", "\""},
           {"\xe2\x80\x93", "-"},
           {"\xc2\xa0", " "}})
   {
      for (std::size_t at = text.find(from); at != std::string::npos;
           at             = text.find(from, at + to.size()))
      {
         text.replace(at, from.size(), to);
      }
   }

   const auto isDigit = [&](std::size_t i)
   {
      return i < text.size() &&
             std::isdigit(static_cast<unsigned char>(text[i])) != 0;
   };
   const auto isLetter = [&](std::size_t i)
   {
      return i < text.size() &&
             (text[i] == '_' ||
              std::isalpha(static_cast<unsigned char>(text[i])) != 0);
   };

   std::vector<Token> tokens {};
   int                line = 1;
   std::size_t        i    = 0;
   while (i < text.size())
   {
      const std::string_view rest = std::string_view {text}.substr(i);
      if (text[i] == '\n')
      {
         ++line;
         ++i;
      }
      else if (std::isspace(static_cast<unsigned char>(text[i])) != 0)
      {
         ++i;
      }
      else if (rest.starts_with("//"))
      {
         i = std::min(text.find('\n', i), text.size());
      }
      else if (rest.starts_with("/*"))
      {
         const std::size_t end = text.find("*/", i + 2);
         if (end == std::string::npos)
         {
            throw ParseError {line, "This comment has no end"};
         }
         line += static_cast<int>(std::count(
            text.begin() + static_cast<std::ptrdiff_t>(i),
            text.begin() + static_cast<std::ptrdiff_t>(end),
            '\n'));
         i = end + 2;
      }
      else if (text[i] == '"')
      {
         const std::size_t end = text.find_first_of("\"\n", i + 1);
         if (end == std::string::npos || text[end] == '\n')
         {
            throw ParseError {line, "A quote is missing"};
         }
         tokens.push_back({.kind_ = Token::Kind::Text,
                           .text_ = text.substr(i + 1, end - i - 1),
                           .line_ = line});
         i = end + 1;
      }
      else if (isDigit(i) || (text[i] == '.' && isDigit(i + 1)))
      {
         float       number = 0.0f;
         const char* begin  = text.data() + i; // NOLINT
         const auto [end, error] =
            std::from_chars(begin, text.data() + text.size(), number); // NOLINT
         if (error != std::errc {})
         {
            throw ParseError {line, "This number is too large or too small"};
         }
         const auto size = static_cast<std::size_t>(end - begin);
         tokens.push_back({.kind_   = Token::Kind::Number,
                           .text_   = text.substr(i, size),
                           .number_ = number,
                           .line_   = line});
         i += size;
         // Like in 1.0f
         if (i < text.size() && (text[i] == 'f' || text[i] == 'F') &&
             !isLetter(i + 1) && !isDigit(i + 1))
         {
            ++i;
         }
      }
      else if (isLetter(i))
      {
         std::size_t end = i;
         while (isLetter(end) || isDigit(end))
         {
            ++end;
         }
         tokens.push_back(
            {.kind_ = Token::Kind::Word,
             .text_ = ToLower(std::string_view {text}.substr(i, end - i)),
             .line_ = line});
         i = end;
      }
      else
      {
         std::size_t size = 1;
         for (const char* sign :
              {"+=", "-=", "*=", "/=", "==", "!=", ">=", "<=", "||", "&&"})
         {
            if (rest.starts_with(sign))
            {
               size = 2;
            }
         }
         if (size == 1 &&
             std::string_view {"+-*/=<>!(){}[],;."}.find(text[i]) ==
                std::string_view::npos)
         {
            throw ParseError {line, "There is a character that is not allowed"};
         }
         tokens.push_back({.kind_ = Token::Kind::Sign,
                           .text_ = text.substr(i, size),
                           .line_ = line});
         i += size;
      }
   }
   tokens.push_back({.kind_ = Token::Kind::End, .line_ = line});
   return tokens;
}

class CustomParser
{
public:
   explicit CustomParser(std::string_view text) : tokens_ {GetTokens(text)} {}

   std::unique_ptr<CustomProduct::Impl> Parse();

private:
   struct Name
   {
      enum class Kind : std::uint8_t
      {
         Variable,
         Curve,
         Surface,
         Level,
         Layer
      };
      Kind        kind_ {};
      std::size_t index_ {};
   };

   /** Counts how deep it is, for as long as it lives. */
   class Deeper
   {
   public:
      explicit Deeper(CustomParser& parser) : parser_ {parser}
      {
         if (++parser_.depth_ > kMostDepth_)
         {
            parser_.Fail("There are too many brackets inside of each other");
         }
      }
      ~Deeper() { --parser_.depth_; }
      Deeper(const Deeper&)            = delete;
      Deeper& operator=(const Deeper&) = delete;
      Deeper(Deeper&&)                 = delete;
      Deeper& operator=(Deeper&&)      = delete;

   private:
      CustomParser& parser_;
   };

   [[noreturn]] void Fail(const std::string& message) const
   {
      throw ParseError {Now().line_, message};
   }

   [[nodiscard]] const Token& Now() const { return tokens_[position_]; }
   [[nodiscard]] bool         Is(std::string_view text) const
   {
      return (Now().kind_ == Token::Kind::Sign ||
              Now().kind_ == Token::Kind::Word) &&
             Now().text_ == text;
   }
   bool Accept(std::string_view text)
   {
      const bool is = Is(text);
      position_ += is ? 1 : 0;
      return is;
   }
   void Expect(std::string_view text)
   {
      if (!Accept(text))
      {
         Fail(Now().kind_ == Token::Kind::End ?
                 fmt::format("The file ends where \"{}\" should be", text) :
                 fmt::format(
                    "\"{}\" should be before \"{}\"", text, Now().text_));
      }
   }
   std::string ExpectWord();
   std::string ExpectText();
   float       ExpectNumber();

   void        ParseProduct();
   void        ParseCategory();
   std::string ParseColorTable();
   std::string ParseColor(int& colors);
   void        SkipValue();

   std::vector<Statement> ParseBlock();
   void                   ParseStatement(std::vector<Statement>& statements);
   void       ParseDeclaration(std::vector<Statement>& statements);
   void       ParseTable(Name::Kind kind);
   CurvePoints ParseCurvePoints();
   Statement  ParseIf();
   Statement  ParseEnumerate();
   Statement  ParseAssignment();

   Expression ParseExpression() { return ParseOr(); }
   Expression ParseOr();
   Expression ParseAnd();
   Expression ParseEqual();
   Expression ParseCompare();
   Expression ParseSum();
   Expression ParseProductOf();
   Expression ParseSigned();
   Expression ParseValue();
   Expression ParseFunction(const std::string& name);
   Expression ParseConstant();

   void Declare(const std::string& name, Name value);
   [[nodiscard]] const Name* Find(const std::string& name) const;

   std::vector<Token> tokens_;
   std::size_t        position_ {};
   int                depth_ {};
   int                enumerations_ {};

   std::unique_ptr<CustomProduct::Impl> p {
      std::make_unique<CustomProduct::Impl>()};
   std::vector<std::map<std::string, Name>> scopes_ {};
};

std::string CustomParser::ExpectWord()
{
   if (Now().kind_ != Token::Kind::Word)
   {
      Fail(fmt::format("There should be a name, not \"{}\"", Now().text_));
   }
   return tokens_[position_++].text_;
}

std::string CustomParser::ExpectText()
{
   if (Now().kind_ != Token::Kind::Text)
   {
      Fail("There should be a text in quotes");
   }
   return tokens_[position_++].text_;
}

float CustomParser::ExpectNumber()
{
   const bool negative = Accept("-");
   if (!negative)
   {
      Accept("+");
   }
   if (Now().kind_ != Token::Kind::Number)
   {
      Fail("There should be a number");
   }
   const float number = tokens_[position_++].number_;
   return negative ? -number : number;
}

std::unique_ptr<CustomProduct::Impl> CustomParser::Parse()
{
   bool product = false;
   bool program = false;
   while (Now().kind_ != Token::Kind::End)
   {
      if (!product && Accept("product"))
      {
         ParseProduct();
         product = true;
      }
      else if (!program && Accept("program"))
      {
         p->program_ = ParseBlock();
         program     = true;
      }
      else
      {
         Fail(fmt::format("There should be one Product and one Program, not "
                          "\"{}\"",
                          Now().text_));
      }
   }
   if (!product || !program)
   {
      Fail(product ? "The Program part is missing" :
                     "The Product part is missing");
   }

   // It is also what decides whether the program runs, and gives the levels
   p->uses_[static_cast<std::size_t>(CustomMoment::Reflectivity)] = true;
   return std::move(p);
}

void CustomParser::ParseProduct()
{
   Expect("{");
   bool category = false;
   while (!Accept("}"))
   {
      const std::string key = ExpectWord();
      if (key == "category")
      {
         category = true;
         if (!Accept("="))
         {
            ParseCategory();
            continue;
         }
         const std::string name = ToLower(ExpectText());
         const auto&       all  = GetCategories();
         const auto        it   = std::ranges::find_if(
            all,
            [&](const CustomCategory& candidate)
            { return ToLower(candidate.name_) == name; });
         if (it == all.cend())
         {
            --position_;
            Fail(fmt::format("There is no category \"{}\"", Now().text_));
         }
         p->category_ = *it;
         continue;
      }

      Expect("=");
      if (key == "name")
      {
         p->name_ = ExpectText();
         if (p->name_.empty() || p->name_.size() > kMostNameSize_)
         {
            --position_;
            Fail("The name should have up to four characters");
         }
      }
      else if (key == "min_br_required")
      {
         p->leastReflectivity_ = ExpectNumber();
      }
      else
      {
         // Such as the resolution. Here it is always high.
         SkipValue();
      }
   }
   if (p->name_.empty())
   {
      Fail("The product has no name");
   }
   if (!category)
   {
      Fail("The product has no category");
   }
   if (p->category_.colorTable_ != nullptr)
   {
      p->category_.name_ = p->name_;
   }
}

void CustomParser::ParseCategory()
{
   std::array<bool, 4> found {};
   std::string         colors {};

   Expect("{");
   while (!Accept("}"))
   {
      const std::string key = ExpectWord();
      if (key == "colortable")
      {
         Accept("=");
         colors = ParseColorTable();
         continue;
      }
      Expect("=");
      if (key == "missing")
      {
         p->category_.missing_ = ExpectNumber();
         found[0]              = true;
      }
      else if (key == "minimum")
      {
         p->category_.minimum_ = ExpectNumber();
         found[1]              = true;
      }
      else if (key == "maximum")
      {
         p->category_.maximum_ = ExpectNumber();
         found[2]              = true;
      }
      else if (key == "units")
      {
         p->category_.units_ = ExpectText();
         found[3]            = true;
      }
      else
      {
         SkipValue();
      }
   }

   if (std::ranges::find(found, false) != found.cend())
   {
      Fail("The category needs Missing, Minimum, Maximum and Units");
   }
   if (p->category_.maximum_ <= p->category_.minimum_)
   {
      Fail("The Maximum of the category should be more than the Minimum");
   }

   std::istringstream stream {colors};
   p->category_.colorTable_ = common::ColorTable::Load(stream);
   if (!p->category_.colorTable_->IsValid())
   {
      Fail("The category has no ColorTable with colors");
   }
}

/** The older format of color tables, which the app already reads. */
std::string CustomParser::ParseColorTable()
{
   std::string lines {};
   Expect("{");
   while (!Accept("}"))
   {
      const std::string key = ExpectWord();
      if (key == "color")
      {
         Expect("[");
         const float value = ExpectNumber();
         Expect("]");
         Expect("=");

         const bool  solid   = Is("solid");
         int         count   = 0;
         std::string colors  = ParseColor(count);
         lines += fmt::format("{}: {}{}\n",
                              solid ? "SolidColor4" : "Color4",
                              value,
                              colors);
      }
      else
      {
         if (Accept("["))
         {
            ExpectNumber();
            Expect("]");
         }
         Expect("=");
         if (key == "scale" || key == "offset")
         {
            lines += fmt::format(
               "{}: {}\n", key == "scale" ? "Scale" : "Offset", ExpectNumber());
         }
         else
         {
            SkipValue();
         }
      }
   }
   return lines;
}

std::string CustomParser::ParseColor(int& colors)
{
   const Deeper      deeper {*this};
   const std::string kind = ExpectWord();
   std::string       text {};

   Expect("(");
   if (kind == "rgb" || kind == "rgba")
   {
      static constexpr float kOpaque_ = 255.0f;

      std::vector<float> parts {ExpectNumber()};
      while (Accept(","))
      {
         parts.push_back(ExpectNumber());
      }
      if (parts.size() == 3)
      {
         parts.push_back(kOpaque_);
      }
      if (parts.size() != 4)
      {
         Fail("A color has three or four numbers");
      }
      for (const float part : parts)
      {
         text += fmt::format(
            " {}", static_cast<int>(std::clamp(part, 0.0f, kOpaque_)));
      }
      ++colors;
   }
   else if (kind == "gradient" || kind == "solid")
   {
      text = ParseColor(colors);
      if (kind == "gradient" && Accept(","))
      {
         text += ParseColor(colors);
      }
      static constexpr int kMostColors_ = 2;
      if (colors > kMostColors_)
      {
         Fail("There are too many colors");
      }
   }
   else
   {
      Fail(fmt::format("Only rgb, solid and gradient work, not \"{}\"", kind));
   }
   Expect(")");
   return text;
}

void CustomParser::SkipValue()
{
   if (Now().kind_ == Token::Kind::Text)
   {
      ++position_;
   }
   else if (Now().kind_ == Token::Kind::Word)
   {
      ++position_;
      if (Accept("("))
      {
         for (int open = 1; open > 0; ++position_)
         {
            if (Now().kind_ == Token::Kind::End)
            {
               Fail("A bracket is missing");
            }
            open += Is("(") ? 1 : (Is(")") ? -1 : 0);
         }
      }
   }
   else
   {
      ExpectNumber();
   }
}

void CustomParser::Declare(const std::string& name, Name value)
{
   if (!scopes_.back().emplace(name, value).second)
   {
      Fail(fmt::format("There is already a \"{}\"", name));
   }
}

const CustomParser::Name* CustomParser::Find(const std::string& name) const
{
   for (std::size_t i = scopes_.size(); i-- > 0;)
   {
      if (const auto it = scopes_[i].find(name); it != scopes_[i].cend())
      {
         return &it->second;
      }
   }
   return nullptr;
}

std::vector<Statement> CustomParser::ParseBlock()
{
   const Deeper           deeper {*this};
   std::vector<Statement> statements {};

   scopes_.emplace_back();
   Expect("{");
   while (!Accept("}"))
   {
      if (Now().kind_ == Token::Kind::End)
      {
         Fail("The file ends inside of the program. A } is missing.");
      }
      ParseStatement(statements);
   }
   scopes_.pop_back();
   return statements;
}

void CustomParser::ParseStatement(std::vector<Statement>& statements)
{
   if (Accept(";"))
   {
      return;
   }
   if (Is("{"))
   {
      std::ranges::move(ParseBlock(), std::back_inserter(statements));
   }
   else if (Accept("float") || Accept("boolean") || Accept("bool"))
   {
      ParseDeclaration(statements);
   }
   else if (Accept("curve"))
   {
      ParseTable(Name::Kind::Curve);
   }
   else if (Accept("surface"))
   {
      ParseTable(Name::Kind::Surface);
   }
   else if (Accept("if"))
   {
      statements.push_back(ParseIf());
   }
   else if (Accept("enumerate"))
   {
      statements.push_back(ParseEnumerate());
   }
   else if (Accept("return"))
   {
      Statement statement {.kind_ = Statement::Kind::Return};
      statement.expressions_.push_back(ParseExpression());
      Expect(";");
      statements.push_back(std::move(statement));
   }
   else if (Is("break"))
   {
      if (enumerations_ == 0)
      {
         Fail("A break only works inside of an enumerate");
      }
      ++position_;
      Expect(";");
      statements.push_back({.kind_ = Statement::Kind::Break});
   }
   else
   {
      statements.push_back(ParseAssignment());
   }
}

void CustomParser::ParseDeclaration(std::vector<Statement>& statements)
{
   do
   {
      const std::string name = ExpectWord();

      // Starts as zero, also in the next round of an enumeration
      Statement statement {.kind_     = Statement::Kind::Assign,
                           .variable_ = p->variables_};
      statement.expressions_.push_back(Accept("=") ? ParseExpression() :
                                                     Expression {});
      Declare(name, {.kind_ = Name::Kind::Variable, .index_ = p->variables_});
      ++p->variables_;
      statements.push_back(std::move(statement));
   } while (Accept(","));
   Expect(";");
}

CurvePoints CustomParser::ParseCurvePoints()
{
   CurvePoints points {};
   Expect("{");
   do
   {
      if (Is("}"))
      {
         break; // After a comma at the end
      }
      Expect("{");
      const float x = ExpectNumber();
      Expect(",");
      const float value = ExpectNumber();
      Expect("}");
      if (!points.empty() && x <= points.back().first)
      {
         Fail("The first numbers in a table should go up");
      }
      points.emplace_back(x, value);
   } while (Accept(","));
   Expect("}");
   if (points.empty())
   {
      Fail("This table is empty");
   }
   return points;
}

void CustomParser::ParseTable(Name::Kind kind)
{
   const std::string name = ExpectWord();
   Table             table {};

   Expect("=");
   if (kind == Name::Kind::Curve)
   {
      table.rows_.emplace_back(0.0f, ParseCurvePoints());
   }
   else
   {
      Expect("{");
      do
      {
         if (Is("}"))
         {
            break;
         }
         Expect("{");
         const float y = ExpectNumber();
         Expect(",");
         if (!table.rows_.empty() && y <= table.rows_.back().first)
         {
            Fail("The first numbers in a table should go up");
         }
         table.rows_.emplace_back(y, ParseCurvePoints());
         Expect("}");
      } while (Accept(","));
      Expect("}");
      if (table.rows_.empty())
      {
         Fail("This table is empty");
      }
   }
   Expect(";");

   Declare(name, {.kind_ = kind, .index_ = p->tables_.size()});
   p->tables_.push_back(std::move(table));
}

Statement CustomParser::ParseIf()
{
   const Deeper deeper {*this};

   // A single statement does not need the brackets of a block
   const auto parseBody = [this]()
   {
      if (Is("{"))
      {
         return ParseBlock();
      }
      std::vector<Statement> body {};
      scopes_.emplace_back();
      ParseStatement(body);
      scopes_.pop_back();
      return body;
   };

   Statement statement {.kind_ = Statement::Kind::If};
   Expect("(");
   statement.expressions_.push_back(ParseExpression());
   Expect(")");
   statement.body_ = parseBody();

   if (Accept("elseif"))
   {
      statement.other_.push_back(ParseIf());
   }
   else if (Accept("else"))
   {
      if (Accept("if"))
      {
         statement.other_.push_back(ParseIf());
      }
      else
      {
         statement.other_ = parseBody();
      }
   }
   return statement;
}

Statement CustomParser::ParseEnumerate()
{
   const bool layers = Is("layers");
   if (!layers && !Is("levels"))
   {
      Fail("Only levels and layers can be enumerated");
   }
   ++position_;

   Statement statement {.kind_     = layers ? Statement::Kind::Layers :
                                              Statement::Kind::Levels,
                        .variable_ = p->variables_};
   if (Accept("from"))
   {
      statement.expressions_.push_back(ParseExpression());
      if (Accept("to"))
      {
         statement.expressions_.push_back(ParseExpression());
      }
   }

   if (++enumerations_ > kMostNested_)
   {
      Fail("There are too many enumerations inside of each other");
   }
   scopes_.emplace_back();
   Declare(layers ? "layer" : "level",
           {.kind_  = layers ? Name::Kind::Layer : Name::Kind::Level,
            .index_ = p->variables_});
   p->variables_ += layers ? 3 : 2;
   statement.body_ = ParseBlock();
   scopes_.pop_back();
   --enumerations_;
   return statement;
}

Statement CustomParser::ParseAssignment()
{
   const std::string name     = ExpectWord();
   const Name*       variable = Find(name);
   if (variable == nullptr || variable->kind_ != Name::Kind::Variable)
   {
      --position_;
      Fail(fmt::format("There is no variable \"{}\"", name));
   }

   Statement statement {.kind_     = Statement::Kind::Assign,
                        .variable_ = variable->index_};
   if (Accept("="))
   {
      statement.expressions_.push_back(ParseExpression());
   }
   else
   {
      static const std::map<std::string, Op> kSigns_ {{"+=", Op::Add},
                                                      {"-=", Op::Subtract},
                                                      {"*=", Op::Multiply},
                                                      {"/=", Op::Divide}};
      const auto it = Now().kind_ == Token::Kind::Sign ?
                         kSigns_.find(Now().text_) :
                         kSigns_.cend();
      if (it == kSigns_.cend())
      {
         Fail(fmt::format("There should be a \"=\" after \"{}\"", name));
      }
      ++position_;

      Expression change {.op_ = it->second};
      change.parts_.push_back(
         {.op_ = Op::Variable, .index_ = statement.variable_});
      change.parts_.push_back(ParseExpression());
      statement.expressions_.push_back(std::move(change));
   }
   Expect(";");
   return statement;
}

static Expression Join(Op op, Expression left, Expression right)
{
   Expression joined {.op_ = op};
   joined.parts_.push_back(std::move(left));
   joined.parts_.push_back(std::move(right));
   return joined;
}

Expression CustomParser::ParseOr()
{
   const Deeper deeper {*this};
   Expression   left = ParseAnd();
   while (Accept("||"))
   {
      left = Join(Op::Or, std::move(left), ParseAnd());
   }
   return left;
}

Expression CustomParser::ParseAnd()
{
   Expression left = ParseEqual();
   while (Accept("&&"))
   {
      left = Join(Op::And, std::move(left), ParseEqual());
   }
   return left;
}

Expression CustomParser::ParseEqual()
{
   Expression left = ParseCompare();
   while (Is("==") || Is("!="))
   {
      const Op op = Is("==") ? Op::Equal : Op::NotEqual;
      ++position_;
      left = Join(op, std::move(left), ParseCompare());
   }
   return left;
}

Expression CustomParser::ParseCompare()
{
   Expression left = ParseSum();
   while (true)
   {
      Op op {};
      if (Accept(">"))
      {
         op = Op::Greater;
      }
      else if (Accept(">="))
      {
         op = Op::GreaterEqual;
      }
      else if (Accept("<"))
      {
         op = Op::Less;
      }
      else if (Accept("<="))
      {
         op = Op::LessEqual;
      }
      else
      {
         return left;
      }
      left = Join(op, std::move(left), ParseSum());
   }
}

Expression CustomParser::ParseSum()
{
   Expression left = ParseProductOf();
   while (Is("+") || Is("-"))
   {
      const Op op = Is("+") ? Op::Add : Op::Subtract;
      ++position_;
      left = Join(op, std::move(left), ParseProductOf());
   }
   return left;
}

Expression CustomParser::ParseProductOf()
{
   Expression left = ParseSigned();
   while (Is("*") || Is("/"))
   {
      const Op op = Is("*") ? Op::Multiply : Op::Divide;
      ++position_;
      left = Join(op, std::move(left), ParseSigned());
   }
   return left;
}

Expression CustomParser::ParseSigned()
{
   const Deeper deeper {*this};
   if (Accept("+"))
   {
      return ParseSigned();
   }
   if (Is("-") || Is("!"))
   {
      Expression expression {.op_ = Is("-") ? Op::Negative : Op::Not};
      ++position_;
      expression.parts_.push_back(ParseSigned());
      return expression;
   }
   return ParseValue();
}

Expression CustomParser::ParseValue()
{
   if (Now().kind_ == Token::Kind::Number)
   {
      return {.op_ = Op::Number, .number_ = tokens_[position_++].number_};
   }
   if (Accept("("))
   {
      Expression inside = ParseExpression();
      Expect(")");
      return inside;
   }

   const std::string name = ExpectWord();
   if (name == "true" || name == "false")
   {
      return {.op_ = Op::Number, .number_ = name == "true" ? 1.0f : 0.0f};
   }
   if (Accept("("))
   {
      return ParseFunction(name);
   }

   const Name* found = Find(name);
   if (found == nullptr)
   {
      if (name == "constants")
      {
         return ParseConstant();
      }
      --position_;
      Fail(fmt::format("There is no variable \"{}\"", name));
   }

   Expression expression {.op_ = Op::Variable, .index_ = found->index_};
   switch (found->kind_)
   {
   case Name::Kind::Variable:
      break;

   case Name::Kind::Curve:
   case Name::Kind::Surface:
   {
      const bool surface = found->kind_ == Name::Kind::Surface;
      expression.op_     = surface ? Op::Surface : Op::Curve;
      for (int i = 0; i < (surface ? 2 : 1); ++i)
      {
         Expect("[");
         expression.parts_.push_back(ParseExpression());
         Expect("]");
      }
      break;
   }

   case Name::Kind::Level:
   case Name::Kind::Layer:
   {
      // In the order in which they are set
      static const std::vector<std::string> kLevel_ {"height", "depth"};
      static const std::vector<std::string> kLayer_ {"bottom", "top", "depth"};

      const auto& fields =
         found->kind_ == Name::Kind::Level ? kLevel_ : kLayer_;
      Expect(".");
      const std::string field = ExpectWord();
      const auto        it    = std::ranges::find(fields, field);
      if (it == fields.cend())
      {
         --position_;
         Fail(fmt::format("There is no \"{}\" in \"{}\"", field, name));
      }
      expression.index_ += static_cast<std::size_t>(it - fields.cbegin());
      break;
   }
   }
   return expression;
}

Expression CustomParser::ParseFunction(const std::string& name)
{
   const auto it = GetFunctions().find(name);
   if (it == GetFunctions().cend())
   {
      --position_;
      Fail(fmt::format("There is no function \"{}\"", name));
   }

   const Function& function = it->second;
   Expression      expression {
           .op_    = function.op_,
           .index_ = static_cast<std::size_t>(function.moment_)};
   if (!Is(")"))
   {
      do
      {
         expression.parts_.push_back(ParseExpression());
      } while (Accept(","));
   }
   if (expression.parts_.size() != function.parts_)
   {
      Fail(fmt::format("\"{}\" takes {} number{}",
                       name,
                       function.parts_,
                       function.parts_ == 1 ? "" : "s"));
   }
   Expect(")");

   switch (function.op_)
   {
   case Op::ValueFromHeight:
   case Op::MaxAboveHeight:
   case Op::HeightFromValue:
      p->uses_[expression.index_] = true;
      break;
   case Op::TemperatureFromHeight:
   case Op::HeightFromTemperature:
      p->usesTemperature_ = true;
      break;
   default:
      break;
   }
   return expression;
}

Expression CustomParser::ParseConstant()
{
   Expect(".");
   const std::string field = ExpectWord();
   static const std::map<std::string, Op> kConstants_ {
      {"hgt_0c", Op::ZeroHeight},
      {"hgt_m20c", Op::Minus20Height},
      {"range_km", Op::Range},
      {"area_km", Op::Area},
      {"hgt_radar_msl", Op::RadarHeight},
      {"nd", Op::NoData}};
   const auto it = kConstants_.find(field);
   if (it == kConstants_.cend())
   {
      --position_;
      Fail(fmt::format("There is no constant \"{}\"", field));
   }
   if (it->second == Op::ZeroHeight || it->second == Op::Minus20Height)
   {
      p->usesTemperature_ = true;
   }
   return {.op_ = it->second};
}

CustomProduct::CustomProduct(std::unique_ptr<Impl> impl) : p {std::move(impl)}
{
}
CustomProduct::~CustomProduct() = default;

CustomProduct::Result CustomProduct::Parse(std::string_view text)
{
   if (text.size() > kMostText_)
   {
      return {.error_ = "The file is too large"};
   }
   try
   {
      CustomParser parser {text};
      return {.product_ = std::shared_ptr<const CustomProduct> {
                 new CustomProduct(parser.Parse())}}; // NOLINT
   }
   catch (const ParseError& error)
   {
      return {.error_ = error.what()};
   }
}

const std::string& CustomProduct::name() const
{
   return p->name_;
}

const CustomCategory& CustomProduct::category() const
{
   return p->category_;
}

float CustomProduct::least_reflectivity() const
{
   return p->leastReflectivity_;
}

bool CustomProduct::Uses(CustomMoment moment) const
{
   return p->uses_[static_cast<std::size_t>(moment)]; // NOLINT
}

bool CustomProduct::UsesTemperature() const
{
   return p->usesTemperature_;
}

float CustomProduct::Run(const CustomColumn& column) const
{
   // One for each thread, because this runs for hundreds of thousands of places
   static thread_local std::vector<float> variables {};
   variables.assign(p->variables_, 0.0f);

   const CustomCategory& category = p->category_;
   Runner runner {p->tables_, column, variables, category.missing_};
   runner.Run(p->program_);

   const float result = runner.result();
   return !std::isfinite(result) || result == category.missing_ ?
             kNone_ :
             std::clamp(result * category.factor_,
                        category.minimum_,
                        category.maximum_);
}

} // namespace scwx::storm
