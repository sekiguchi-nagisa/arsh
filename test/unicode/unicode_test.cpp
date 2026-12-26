#include "gtest/gtest.h"

#include <cstring>
#include <utility>

#include <misc/enum_util.hpp>
#include <misc/num_util.hpp>
#include <unicode/grapheme.h>
#include <unicode/property.h>
#include <unicode/word.h>

#include "../test_common.h"

using namespace arsh;

namespace arsh {

#define UNICODE_PROPERTY_RANGE CodePointWithMeta
#define PROPERTY(E) toUnderlying(GraphemeBoundary::BreakProperty::E)
#include <unicode/grapheme_break_property.in>
#undef PROPERTY
#undef UNICODE_PROPERTY_RANGE

#define UNICODE_PROPERTY_RANGE CodePointWithMeta
#define PROPERTY(E) toUnderlying(WordBreakProperty::E)
#include <unicode/word_break_property.in>
#undef PROPERTY
#undef UNICODE_PROPERTY_RANGE

} // namespace arsh

class UnicodeTest : public ::testing::Test {
public:
  UnicodeTest() = default;

  static void toCodePoint(const char *str, int &codePoint) {
    ASSERT_TRUE(str != nullptr);

    int code = 0;
    unsigned int len = strlen(str);

    unsigned int s = UnicodeUtil::utf8ToCodePoint(str, len == 0 ? 1 : len, code);
    ASSERT_NE(0u, s);
    ASSERT_NE(-1, code);

    codePoint = code;
  }

  template <unsigned int N>
  static void assertByteSize(const unsigned int size, const char (&str)[N]) {
    ASSERT_EQ(size, UnicodeUtil::utf8ValidateChar(str, str + N));
  }

  static void assertCodePoint(const int expect, const char *str) {
    int code = 0;
    toCodePoint(str, code);
    ASSERT_EQ(expect, code);
  }

  static void assertWidth(const int width, const char *str, bool ambiguousWidth2 = false) {
    int codePoint = 0;
    toCodePoint(str, codePoint);

    auto e = ambiguousWidth2 ? AmbiguousCharWidth::FULL : AmbiguousCharWidth::HALF;
    ASSERT_EQ(width, UnicodeUtil::width(codePoint, e));
  }

  static void assertIllegal(const char *const buf, unsigned int bufSize) {
    int codePoint = 0;
    ASSERT_EQ(0u, UnicodeUtil::utf8ToCodePoint(buf, bufSize, codePoint));
    ASSERT_EQ(-1, codePoint);

    codePoint = 0;
    UnicodeUtil::utf8ToCodePoint(buf, bufSize, codePoint);
    ASSERT_EQ(-1, codePoint);
  }

  template <unsigned int N>
  static void assertCodePoint2Utf8(const char (&ch)[N]) {
    assertCodePoint2Utf8(ch, N - 1);
  }

  static void assertCodePoint2Utf8(const char *ch, unsigned int byteSize) {
    char buf[4];
    int codePoint = 0;
    UnicodeUtil::utf8ToCodePoint(ch, byteSize, codePoint);
    unsigned int size = UnicodeUtil::codePointToUtf8(codePoint, buf);
    ASSERT_EQ(byteSize, size);
    std::string before(ch, byteSize);
    std::string after(buf, size);
    ASSERT_EQ(before, after);
  }
};

TEST_F(UnicodeTest, size) {
  ASSERT_NO_FATAL_FAILURE(assertByteSize(1, ""));
  ASSERT_NO_FATAL_FAILURE(assertByteSize(1, "1"));
  ASSERT_NO_FATAL_FAILURE(assertByteSize(1, "a"));
  ASSERT_NO_FATAL_FAILURE(assertByteSize(1, "\n"));
  ASSERT_NO_FATAL_FAILURE(assertByteSize(1, "\t"));
  ASSERT_NO_FATAL_FAILURE(assertByteSize(2, "å"));
  ASSERT_NO_FATAL_FAILURE(assertByteSize(2, "¶"));
  ASSERT_NO_FATAL_FAILURE(assertByteSize(2, "Ω"));
  ASSERT_NO_FATAL_FAILURE(assertByteSize(3, "あ"));
  ASSERT_NO_FATAL_FAILURE(assertByteSize(3, "解"));
  ASSERT_NO_FATAL_FAILURE(assertByteSize(3, "墨"));
  ASSERT_NO_FATAL_FAILURE(assertByteSize(3, "ｱ"));
  ASSERT_NO_FATAL_FAILURE(assertByteSize(4, "𪗱"));
  ASSERT_NO_FATAL_FAILURE(assertByteSize(4, "𣏤"));
  ASSERT_NO_FATAL_FAILURE(assertByteSize(4, "𣴀"));
}

TEST_F(UnicodeTest, codepoint2utf8) {
  char buf[4];
  ASSERT_EQ(0, UnicodeUtil::codePointToUtf8(-3, buf));

  ASSERT_NO_FATAL_FAILURE(assertCodePoint2Utf8("\0"));
  ASSERT_NO_FATAL_FAILURE(assertCodePoint2Utf8("a"));
  ASSERT_NO_FATAL_FAILURE(assertCodePoint2Utf8("å"));
  ASSERT_NO_FATAL_FAILURE(assertCodePoint2Utf8("¶"));
  ASSERT_NO_FATAL_FAILURE(assertCodePoint2Utf8("あ"));
  ASSERT_NO_FATAL_FAILURE(assertCodePoint2Utf8("ｱ"));
  ASSERT_NO_FATAL_FAILURE(assertCodePoint2Utf8("𣏤"));
  ASSERT_NO_FATAL_FAILURE(assertCodePoint2Utf8("𣴀"));
  ASSERT_NO_FATAL_FAILURE(assertCodePoint2Utf8("�"));
}

TEST_F(UnicodeTest, base) {
  ASSERT_EQ(0, UnicodeUtil::width(0));
  ASSERT_EQ(-1, UnicodeUtil::width('\n'));
  ASSERT_EQ(-1, UnicodeUtil::width('\t'));
  ASSERT_EQ(1, UnicodeUtil::width('1'));
  ASSERT_EQ(1, UnicodeUtil::width(' '));
  ASSERT_EQ(1, UnicodeUtil::width('\\'));
  ASSERT_EQ(1, UnicodeUtil::width('~'));
}

TEST_F(UnicodeTest, codePoint) {
  ASSERT_NO_FATAL_FAILURE(this->assertCodePoint(0, ""));
  ASSERT_NO_FATAL_FAILURE(this->assertCodePoint(0x40, "@"));
  ASSERT_NO_FATAL_FAILURE(this->assertCodePoint(0x7E, "~"));
  ASSERT_NO_FATAL_FAILURE(this->assertCodePoint(0x0150, "Ő"));
  ASSERT_NO_FATAL_FAILURE(this->assertCodePoint(0x305F, "た"));
  ASSERT_NO_FATAL_FAILURE(this->assertCodePoint(0x25E56, "𥹖"));
  ASSERT_NO_FATAL_FAILURE(this->assertCodePoint(UnicodeUtil::REPLACEMENT_CHAR_CODE,
                                                UnicodeUtil::REPLACEMENT_CHAR_UTF8));
}

TEST_F(UnicodeTest, surrogate) {
  {
    const char *str = "\xEd\xA0\x80"; // 0xD800
    ASSERT_FALSE(UnicodeUtil::utf8ValidateChar(str, str + strlen(str)));
    ASSERT_TRUE(UnicodeUtil::utf8ValidateChar(str, str + strlen(str), true));
    int codePoint = 0;
    unsigned int s = UnicodeUtil::utf8ToCodePoint(str, str + strlen(str), codePoint);
    ASSERT_FALSE(s);
    ASSERT_EQ(-1, codePoint);
    codePoint = 0;
    s = UnicodeUtil::utf8ToCodePoint(str, str + strlen(str), codePoint, true);
    ASSERT_TRUE(s);
    ASSERT_EQ(0xD800, codePoint);
  }

  {
    const char *str = "\xED\xBF\xBF"; // 0xDFFF
    ASSERT_FALSE(UnicodeUtil::utf8ValidateChar(str, str + strlen(str)));
    ASSERT_TRUE(UnicodeUtil::utf8ValidateChar(str, str + strlen(str), true));
    int codePoint = 0;
    unsigned int s = UnicodeUtil::utf8ToCodePoint(str, str + strlen(str), codePoint);
    ASSERT_FALSE(s);
    ASSERT_EQ(-1, codePoint);
    codePoint = 0;
    s = UnicodeUtil::utf8ToCodePoint(str, str + strlen(str), codePoint, true);
    ASSERT_TRUE(s);
    ASSERT_EQ(0xDFFF, codePoint);
  }
}

TEST_F(UnicodeTest, multi) {
  ASSERT_NO_FATAL_FAILURE(this->assertWidth(-1, "\n"));
  ASSERT_NO_FATAL_FAILURE(this->assertWidth(-1, "\n", true));
  ASSERT_NO_FATAL_FAILURE(this->assertWidth(-1, "\r"));
  ASSERT_NO_FATAL_FAILURE(this->assertWidth(-1, "\r", true));
  ASSERT_NO_FATAL_FAILURE(this->assertWidth(0, ""));
  ASSERT_NO_FATAL_FAILURE(this->assertWidth(0, "", true));
  ASSERT_NO_FATAL_FAILURE(this->assertWidth(1, "a"));
  ASSERT_NO_FATAL_FAILURE(this->assertWidth(1, "a", true));
  ASSERT_NO_FATAL_FAILURE(this->assertWidth(1, "å"));
  ASSERT_NO_FATAL_FAILURE(this->assertWidth(1, "å", true));
  ASSERT_NO_FATAL_FAILURE(this->assertWidth(1, "◯"));
  ASSERT_NO_FATAL_FAILURE(this->assertWidth(2, "◯", true));
  ASSERT_NO_FATAL_FAILURE(this->assertWidth(1, "■"));
  ASSERT_NO_FATAL_FAILURE(this->assertWidth(2, "■", true));
  ASSERT_NO_FATAL_FAILURE(this->assertWidth(2, "ま"));
  ASSERT_NO_FATAL_FAILURE(this->assertWidth(2, "ま", true));

  unsigned char b[] = {0xCC, 0x88, 0}; // combining character
  ASSERT_NO_FATAL_FAILURE(this->assertWidth(-2, (char *)b));
  ASSERT_NO_FATAL_FAILURE(this->assertWidth(-2, (char *)b, true));

  ASSERT_NO_FATAL_FAILURE(this->assertWidth(1, "ｱ"));
  ASSERT_NO_FATAL_FAILURE(this->assertWidth(1, "ｱ", true));

  // emoji (regional indicator)
  char buf1[5] = {0};
  ASSERT_EQ(4, UnicodeUtil::codePointToUtf8(0x1F1E6, buf1));
  buf1[4] = '\0';
  ASSERT_NO_FATAL_FAILURE(this->assertWidth(1, buf1));
  ASSERT_NO_FATAL_FAILURE(this->assertWidth(1, buf1, true));

  // emoji
  char buf2[5] = {0};
  ASSERT_EQ(4, UnicodeUtil::codePointToUtf8(0x1F970, buf2));
  buf2[4] = '\0';
  ASSERT_NO_FATAL_FAILURE(this->assertWidth(2, buf2));
  ASSERT_NO_FATAL_FAILURE(this->assertWidth(2, buf2, true));
}

TEST_F(UnicodeTest, multi2) {
  int code = 0;
  toCodePoint("◯", code);

  // C
  const char *r = setlocale(LC_CTYPE, "C");
  ASSERT_TRUE(r != nullptr);
  ASSERT_EQ(1, UnicodeUtil::localeAwareWidth(code));

  // ja
  r = setlocale(LC_CTYPE, "ja_JP.UTF-8");
  if (r != nullptr) {
    ASSERT_EQ(2, UnicodeUtil::localeAwareWidth(code));
  }

  // zh
  r = setlocale(LC_CTYPE, "zh_CN.UTF-8");
  if (r != nullptr) {
    ASSERT_EQ(2, UnicodeUtil::localeAwareWidth(code));
  }

  // ko
  r = setlocale(LC_CTYPE, "ko_KR.UTF-8");
  if (r != nullptr) {
    ASSERT_EQ(2, UnicodeUtil::localeAwareWidth(code));
  }

  // reset locale
  setlocale(LC_ALL, "");
}

TEST_F(UnicodeTest, illegal) {
  // 2byte
  {
    char b[] = {static_cast<char>(200)};
    ASSERT_NO_FATAL_FAILURE(this->assertIllegal(b, 1));
  }

  // 3byte
  {
    char b[] = {static_cast<char>(238), 32};
    ASSERT_NO_FATAL_FAILURE(this->assertIllegal(b, 1));
  }

  // 4byte
  {
    char b[] = {static_cast<char>(243), 32};
    ASSERT_NO_FATAL_FAILURE(this->assertIllegal(b, 1));
  }

  // illegal byte
  {
    char b[] = {static_cast<char>(144)};
    ASSERT_NO_FATAL_FAILURE(this->assertIllegal(b, 1));
  }

  {
    char b[] = {static_cast<char>(253)};
    ASSERT_NO_FATAL_FAILURE(this->assertIllegal(b, 1));
  }

  // illegal code point
  ASSERT_EQ(-3, UnicodeUtil::width(-1, AmbiguousCharWidth::HALF));
}

TEST_F(UnicodeTest, utf16) {
  const char16_t high = 0xD867;
  const char16_t low = 0xDE3D;

  ASSERT_TRUE(UnicodeUtil::isHighSurrogate(high));
  ASSERT_FALSE(UnicodeUtil::isHighSurrogate(low));

  ASSERT_TRUE(UnicodeUtil::isLowSurrogate(low));
  ASSERT_FALSE(UnicodeUtil::isLowSurrogate(high));

  ASSERT_TRUE(UnicodeUtil::isSurrogate(high));
  ASSERT_TRUE(UnicodeUtil::isSurrogate(low));

  ASSERT_TRUE(UnicodeUtil::isBmpCodePoint(high));
  ASSERT_TRUE(UnicodeUtil::isBmpCodePoint(low));

  int code = UnicodeUtil::utf16ToCodePoint(high, low);
  ASSERT_TRUE(UnicodeUtil::isSupplementaryCodePoint(code));
  ASSERT_FALSE(UnicodeUtil::isBmpCodePoint(code));
  ASSERT_EQ(0x29E3D, code);

  auto ret = UnicodeUtil::codePointToUtf16(0x1234);
  ASSERT_EQ(ret.first, ret.second);
  ASSERT_EQ(0x1234, ret.first);

  ret = UnicodeUtil::codePointToUtf16(high);
  ASSERT_EQ(ret.first, ret.second);
  ASSERT_EQ(high, ret.first);

  ret = UnicodeUtil::codePointToUtf16(low);
  ASSERT_EQ(ret.first, ret.second);
  ASSERT_EQ(low, ret.first);

  ret = UnicodeUtil::codePointToUtf16(0x29E3D);
  ASSERT_EQ(high, ret.first);
  ASSERT_EQ(low, ret.second);
}

TEST_F(UnicodeTest, graphemeBreakProperty) {
  int code = 0;
  toCodePoint("1", code);
  auto p = GraphemeBoundary::getBreakProperty(code);
  ASSERT_EQ(GraphemeBoundary::BreakProperty::Any, p);

  toCodePoint("灘", code);
  p = GraphemeBoundary::getBreakProperty(code);
  ASSERT_EQ(GraphemeBoundary::BreakProperty::Any, p);

  toCodePoint("\r", code);
  p = GraphemeBoundary::getBreakProperty(code);
  ASSERT_EQ(GraphemeBoundary::BreakProperty::CR, p);

  toCodePoint("\n", code);
  p = GraphemeBoundary::getBreakProperty(code);
  ASSERT_EQ(GraphemeBoundary::BreakProperty::LF, p);

  toCodePoint("\a", code);
  p = GraphemeBoundary::getBreakProperty(code);
  ASSERT_EQ(GraphemeBoundary::BreakProperty::Control, p);

  p = GraphemeBoundary::getBreakProperty(0x200C); // ZERO WIDTH NON-JOINER
  ASSERT_EQ(GraphemeBoundary::BreakProperty::Extend, p);

  p = GraphemeBoundary::getBreakProperty(0x200D); // ZERO WIDTH JOINER
  ASSERT_EQ(GraphemeBoundary::BreakProperty::ZWJ, p);

  p = GraphemeBoundary::getBreakProperty(0x1F1E6); // REGIONAL INDICATOR SYMBOL LETTER A
  ASSERT_EQ(GraphemeBoundary::BreakProperty::Regional_Indicator, p);

  p = GraphemeBoundary::getBreakProperty(0x1F1FF); // REGIONAL INDICATOR SYMBOL LETTER Z
  ASSERT_EQ(GraphemeBoundary::BreakProperty::Regional_Indicator, p);

  p = GraphemeBoundary::getBreakProperty(0x0602);
  ASSERT_EQ(GraphemeBoundary::BreakProperty::Prepend, p);

  p = GraphemeBoundary::getBreakProperty(0x102B); // exclude
  ASSERT_NE(GraphemeBoundary::BreakProperty::SpacingMark, p);

  p = GraphemeBoundary::getBreakProperty(0x0E33); // exclude
  ASSERT_EQ(GraphemeBoundary::BreakProperty::SpacingMark, p);

  p = GraphemeBoundary::getBreakProperty(0xA960);
  ASSERT_EQ(GraphemeBoundary::BreakProperty::L, p);

  p = GraphemeBoundary::getBreakProperty(0x11A2);
  ASSERT_EQ(GraphemeBoundary::BreakProperty::V, p);

  p = GraphemeBoundary::getBreakProperty(0xD7FB);
  ASSERT_EQ(GraphemeBoundary::BreakProperty::T, p);

  p = GraphemeBoundary::getBreakProperty(0xAC1C);
  ASSERT_EQ(GraphemeBoundary::BreakProperty::LV, p);

  p = GraphemeBoundary::getBreakProperty(0xAC03);
  ASSERT_EQ(GraphemeBoundary::BreakProperty::LVT, p);

  p = GraphemeBoundary::getBreakProperty(0x1F6B9); // Emoji/Extended_Pictographic
  ASSERT_EQ(GraphemeBoundary::BreakProperty::Extended_Pictographic, p);

  p = GraphemeBoundary::getBreakProperty(UnicodeUtil::REPLACEMENT_CHAR_CODE); // placement char
  ASSERT_EQ(GraphemeBoundary::BreakProperty::Any, p);

  p = GraphemeBoundary::getBreakProperty(0xD800); // surrogate
  ASSERT_EQ(GraphemeBoundary::BreakProperty::Any, p);

  p = GraphemeBoundary::getBreakProperty(0xDBFF); // surrogate
  ASSERT_EQ(GraphemeBoundary::BreakProperty::Any, p);

  p = GraphemeBoundary::getBreakProperty(0xDC00); // surrogate
  ASSERT_EQ(GraphemeBoundary::BreakProperty::Any, p);

  p = GraphemeBoundary::getBreakProperty(0xDFFF); // surrogate
  ASSERT_EQ(GraphemeBoundary::BreakProperty::Any, p);

  // InCB=Consonant
  p = GraphemeBoundary::getBreakProperty(0x0915);
  ASSERT_EQ(GraphemeBoundary::BreakProperty::InCB_Consonant, p);

  p = GraphemeBoundary::getBreakProperty(0x0924);
  ASSERT_EQ(GraphemeBoundary::BreakProperty::InCB_Consonant, p);

  // InCB=Linker
  p = GraphemeBoundary::getBreakProperty(0x094D);
  ASSERT_EQ(GraphemeBoundary::BreakProperty::Extend, p);
  p = GraphemeBoundary::getInCBExtendOrLinker(0x094D);
  ASSERT_EQ(GraphemeBoundary::BreakProperty::InCB_Linker, p);

  // dummy property for broken code points (`Control` is always grapheme boundary)
  p = GraphemeBoundary::getBreakProperty(-1);
  ASSERT_EQ(GraphemeBoundary::BreakProperty::Control, p);
}

static GraphemeBoundary::BreakProperty resolveGraphemeBreakProperty(const unsigned char meta,
                                                                    const int codePoint) {
  const auto property = static_cast<GraphemeBoundary::BreakProperty>(meta);
  if (property != GraphemeBoundary::BreakProperty::Any) {
    return property;
  }
  if (ucp::hasPrimeLoneProperty(codePoint, ucp::Lone::InCB_Consonant)) {
    return GraphemeBoundary::BreakProperty::InCB_Consonant;
  }
  if (ucp::isExtendedPictographic(codePoint)) {
    return GraphemeBoundary::BreakProperty::Extended_Pictographic;
  }
  return property;
}

static WordBreakProperty resolveWordBreakProperty(const unsigned char meta, const int codePoint) {
  const auto property = static_cast<WordBreakProperty>(meta);
  if (property != WordBreakProperty::Any) {
    return property;
  }
  if (ucp::hasPrimeLoneProperty(codePoint, ucp::Lone::MidLetter)) {
    return WordBreakProperty::MidLetter;
  }
  if (ucp::hasPrimeLoneProperty(codePoint, ucp::Lone::MidNumLet)) {
    return WordBreakProperty::MidNumLet;
  }
  if (ucp::hasPrimeLoneProperty(codePoint, ucp::Lone::Single_Quote)) {
    return WordBreakProperty::Single_Quote;
  }
  return property;
}

TEST_F(UnicodeTest, graphemeBreakPropertyTail) {
  constexpr size_t size = std::size(grapheme_break_property_table);
  ASSERT_GT(size, 2u);

  // sentinel entry: code points after the last range are resolved as Any
  const auto &sentinel = grapheme_break_property_table[size - 1];
  ASSERT_EQ(toUnderlying(GraphemeBoundary::BreakProperty::Any), sentinel.getMeta());
  auto p = GraphemeBoundary::getBreakProperty(sentinel.codePoint());
  ASSERT_EQ(GraphemeBoundary::BreakProperty::Any, p);
  p = GraphemeBoundary::getBreakProperty(UnicodeUtil::CODE_POINT_MAX);
  ASSERT_EQ(GraphemeBoundary::BreakProperty::Any, p);

  // last real range must be looked up correctly
  const auto &last = grapheme_break_property_table[size - 2];
  const auto &prev = grapheme_break_property_table[size - 3];
  ASSERT_LT(prev.codePoint(), last.codePoint());
  ASSERT_LT(last.codePoint(), sentinel.codePoint());

  p = GraphemeBoundary::getBreakProperty(last.codePoint());
  ASSERT_EQ(resolveGraphemeBreakProperty(last.getMeta(), last.codePoint()), p);
  p = GraphemeBoundary::getBreakProperty(sentinel.codePoint() - 1);
  ASSERT_EQ(resolveGraphemeBreakProperty(last.getMeta(), sentinel.codePoint() - 1), p);
  if (prev.codePoint() + 1 < last.codePoint()) {
    p = GraphemeBoundary::getBreakProperty(prev.codePoint() + 1);
    ASSERT_EQ(resolveGraphemeBreakProperty(prev.getMeta(), prev.codePoint() + 1), p);
  }

  // last Control entry must break a grapheme cluster
  const CodePointWithMeta *control = nullptr;
  for (size_t i = size; i > 0; i--) {
    auto &entry = grapheme_break_property_table[i - 1];
    if (entry.getMeta() == toUnderlying(GraphemeBoundary::BreakProperty::Control)) {
      control = &entry;
      break;
    }
  }
  ASSERT_NE(nullptr, control);

  std::string input;
  char buf[4];
  unsigned int len = UnicodeUtil::codePointToUtf8(control->codePoint(), buf);
  ASSERT_NE(0u, len);
  input.append(buf, len);
  input.append("\xCC\x80"); // U+0308 COMBINING DIAERESIS
  size_t count = iterateGrapheme(input, [](const GraphemeCluster &) {});
  ASSERT_EQ(2u, count);
}

TEST_F(UnicodeTest, wordBreakProperty) {
  int code = 0;
  toCodePoint("1", code);
  auto p = getWordBreakProperty(code);
  ASSERT_EQ(WordBreakProperty::Numeric, p);

  toCodePoint(".", code);
  p = getWordBreakProperty(code);
  ASSERT_EQ(WordBreakProperty::MidNumLet, p);

  p = getWordBreakProperty(0x0E33);
  ASSERT_EQ(WordBreakProperty::Any, p);

  p = getWordBreakProperty(UnicodeUtil::REPLACEMENT_CHAR_CODE);
  ASSERT_EQ(WordBreakProperty::Any, p);

  // dummy property for broken code points (`Newline` is always word boundary)
  p = getWordBreakProperty(-1);
  ASSERT_EQ(WordBreakProperty::Newline, p);
}

TEST_F(UnicodeTest, wordBreakPropertyTail) {
  constexpr size_t size = std::size(word_break_property_table);
  ASSERT_GT(size, 2u);

  // sentinel entry: code points after the last range are resolved as Any
  const auto &sentinel = word_break_property_table[size - 1];
  ASSERT_EQ(toUnderlying(WordBreakProperty::Any), sentinel.getMeta());
  auto p = getWordBreakProperty(sentinel.codePoint());
  ASSERT_EQ(WordBreakProperty::Any, p);
  p = getWordBreakProperty(UnicodeUtil::CODE_POINT_MAX);
  ASSERT_EQ(WordBreakProperty::Any, p);

  // last real range must be looked up correctly
  const auto &last = word_break_property_table[size - 2];
  const auto &prev = word_break_property_table[size - 3];
  ASSERT_LT(prev.codePoint(), last.codePoint());
  ASSERT_LT(last.codePoint(), sentinel.codePoint());

  p = getWordBreakProperty(last.codePoint());
  ASSERT_EQ(resolveWordBreakProperty(last.getMeta(), last.codePoint()), p);
  p = getWordBreakProperty(sentinel.codePoint() - 1);
  ASSERT_EQ(resolveWordBreakProperty(last.getMeta(), sentinel.codePoint() - 1), p);
  if (prev.codePoint() + 1 < last.codePoint()) {
    p = getWordBreakProperty(prev.codePoint() + 1);
    ASSERT_EQ(resolveWordBreakProperty(prev.getMeta(), prev.codePoint() + 1), p);
  }

  // last Extend entry must not split a word
  const CodePointWithMeta *extend = nullptr;
  for (size_t i = size; i > 0; i--) {
    auto &entry = word_break_property_table[i - 1];
    if (entry.getMeta() == toUnderlying(WordBreakProperty::Extend)) {
      extend = &entry;
      break;
    }
  }
  ASSERT_NE(nullptr, extend);

  std::string input = "A";
  char buf[4];
  unsigned int len = UnicodeUtil::codePointToUtf8(extend->codePoint(), buf);
  ASSERT_NE(0u, len);
  input.append(buf, len);
  size_t count = iterateWord(input, [](StringRef) {});
  ASSERT_EQ(1u, count);
}

static std::vector<int> getInput(const std::string &param) {
  auto values = split(param, ' ');
  auto iter = std::remove_if(values.begin(), values.end(),
                             [](const std::string &v) { return v == "÷" || v == "×"; });
  values.erase(iter, values.end());

  std::vector<int> ret;
  for (auto &v : values) {
    StringRef ref = v;
    auto pair = convertToNum<int>(ref.begin(), ref.end(), 16);
    if (!pair) {
      fatal("broken format: %s\n", v.c_str());
    }
    ret.push_back(pair.value);
  }
  return ret;
}

static std::vector<std::vector<int>> getExpected(const std::string &param) {
  auto values = split(param, ' ');
  std::vector<std::vector<int>> ret;
  ret.emplace_back();
  for (auto &v : values) {
    if (v == "÷") {
      ret.emplace_back();
    } else if (v == "×") {
      continue;
    } else {
      StringRef ref = v;
      auto pair = convertToNum<int>(ref.begin(), ref.end(), 16);
      if (!pair) {
        fatal("broken format: %s\n", v.c_str());
      }
      ret.back().push_back(pair.value);
    }
  }

  // remove empty grapheme
  auto iter =
      std::remove_if(ret.begin(), ret.end(), [](const std::vector<int> &v) { return v.empty(); });
  ret.erase(iter, ret.end());
  return ret;
}

static std::string toUTF8(const std::vector<int> &codes) {
  std::string ret;
  for (auto &c : codes) {
    char buf[8];
    unsigned int size = UnicodeUtil::codePointToUtf8(c, buf);
    assert(size > 0);
    ret.append(buf, size);
  }
  return ret;
}

class CodePointStream {
private:
  std::reference_wrapper<const std::vector<int>> codePoints;
  unsigned int index{0};

public:
  explicit CodePointStream(const std::vector<int> &codePoints)
      : codePoints(std::cref(codePoints)) {}

  explicit operator bool() const { return this->index < this->codePoints.get().size(); }

  unsigned int saveState() const { return this->index; }

  void restoreState(unsigned int i) { this->index = i; }

  int nextCodePoint() {
    if (this->index == this->codePoints.get().size()) {
      return -1;
    }
    return this->codePoints.get()[this->index++];
  }
};

class CodePoints {
private:
  std::vector<int> codes;

public:
  CodePoints() = default;

  explicit CodePoints(const GraphemeCluster &g) : CodePoints(g.getRef()) {}

  explicit CodePoints(StringRef ref) {
    Utf8Stream stream(ref.begin(), ref.end());
    while (stream) {
      this->codes.push_back(stream.nextCodePoint());
    }
  }

  unsigned int getCodePointCount() const { return this->codes.size(); }

  int getCodePointAt(unsigned int i) const { return this->codes[i]; }
};

struct GraphemeBreakTest : public ::testing::TestWithParam<std::string> {
  static void doTest() {
    auto input = getInput(GetParam());
    auto expected = getExpected(GetParam());

    ASSERT_FALSE(input.empty());
    ASSERT_FALSE(expected.empty());
    for (auto &e : expected) {
      ASSERT_FALSE(e.empty());
    }

    std::vector<std::vector<int>> output;
    output.emplace_back();
    GraphemeScanner<CodePointStream> scanner((CodePointStream(input)));
    for (unsigned int count = 0; scanner.getStream(); count++) {
      auto codePoint = input[count];
      if (scanner.scanBoundary()) {
        output.emplace_back();
      }
      output.back().push_back(codePoint);
    }

    ASSERT_EQ(expected, output);
  }

  static void doTest2() {
    auto input = getInput(GetParam());
    auto expected = getExpected(GetParam());

    std::string inputStr = toUTF8(input);
    std::vector<std::string> expectedList;
    for (auto &e : expected) {
      expectedList.push_back(toUTF8(e));
    }

    Utf8GraphemeScanner scanner(inputStr);
    std::vector<std::string> outputList;
    while (scanner.hasNext()) {
      GraphemeCluster ret = scanner.next();
      outputList.push_back(ret.getRef().toString());
    }
    ASSERT_FALSE(scanner.hasNext());
    ASSERT_EQ(expectedList, outputList);
  }
};

TEST(GraphemeBreakTestBase, input) {
  auto input = getInput("÷ 034F × 0308 × 034F ÷");
  std::vector<int> expect = {0x034F, 0x0308, 0x034F};
  ASSERT_EQ(expect, input);

  input = getInput("÷ 034F ÷ 000A ÷");
  expect = {0x034F, 0x000A};
  ASSERT_EQ(expect, input);
}

TEST(GraphemeBreakTestBase, expect) {
  auto input = getExpected("÷ 034F × 0308 × 034F ÷");
  std::vector<std::vector<int>> expect = {{0x034F, 0x0308, 0x034F}};
  ASSERT_EQ(expect, input);

  input = getExpected("÷ 034F ÷ 000A ÷");
  expect = {{0x034F}, {0x000A}};
  ASSERT_EQ(expect, input);
}

TEST(GraphemeBreakTestBase, scan1) {
  Utf8GraphemeScanner scanner("abc");
  ASSERT_TRUE(scanner.hasNext());
  GraphemeCluster ret;
  CodePoints codes;

  ret = scanner.next();
  codes = CodePoints(ret);
  ASSERT_EQ("a", ret.getRef());
  ASSERT_EQ('a', codes.getCodePointAt(0));
  ASSERT_EQ(1, codes.getCodePointCount());
  ASSERT_TRUE(scanner.hasNext());

  ret = scanner.next();
  codes = CodePoints(ret);
  ASSERT_EQ("b", ret.getRef());
  ASSERT_EQ('b', codes.getCodePointAt(0));
  ASSERT_EQ(1, codes.getCodePointCount());
  ASSERT_TRUE(scanner.hasNext());

  ret = scanner.next();
  codes = CodePoints(ret);
  ASSERT_EQ("c", ret.getRef());
  ASSERT_EQ('c', codes.getCodePointAt(0));
  ASSERT_EQ(1, codes.getCodePointCount());
  ASSERT_FALSE(scanner.hasNext());

  ret = scanner.next();
  codes = CodePoints(ret);
  ASSERT_EQ(0, ret.getRef().size());
  ASSERT_EQ(0, codes.getCodePointCount());
  ASSERT_FALSE(scanner.hasNext());

  scanner = Utf8GraphemeScanner("🇯🇵");
  ret = scanner.next();
  codes = CodePoints(ret);
  ASSERT_EQ("🇯🇵", ret.getRef());
  ASSERT_EQ(0x1F1E6 + ('j' - 'a'), codes.getCodePointAt(0));
  ASSERT_EQ(0x1F1E6 + ('p' - 'a'), codes.getCodePointAt(1));
  ASSERT_EQ(2, codes.getCodePointCount());
  ASSERT_FALSE(scanner.hasNext());

  ret = scanner.next();
  codes = CodePoints(ret);
  ASSERT_EQ(0, codes.getCodePointCount());
  ASSERT_FALSE(scanner.hasNext());

  scanner = Utf8GraphemeScanner("");
  ASSERT_FALSE(scanner.hasNext());
  ret = scanner.next();
  codes = CodePoints(ret);
  ASSERT_FALSE(scanner.hasNext());
  ASSERT_EQ(0, codes.getCodePointCount());

  scanner = Utf8GraphemeScanner(StringRef("\0", 1));
  ASSERT_TRUE(scanner.hasNext());
  ret = scanner.next();
  codes = CodePoints(ret);
  ASSERT_EQ('\0', codes.getCodePointAt(0));
  ASSERT_EQ(1, codes.getCodePointCount());
  ASSERT_FALSE(scanner.hasNext());
}

TEST(GraphemeBreakTestBase, scan2) {
  Utf8GraphemeScanner scanner("\xC2\x24\xE0\xA4\xC2\xE0\xB8\xB3");
  ASSERT_TRUE(scanner.hasNext());

  GraphemeCluster ret = scanner.next();
  CodePoints codes = CodePoints(ret);
  ASSERT_EQ("\xC2", ret.getRef());
  ASSERT_EQ(-1, codes.getCodePointAt(0));
  ASSERT_EQ(1, codes.getCodePointCount());
  ASSERT_TRUE(scanner.hasNext());

  ret = scanner.next();
  codes = CodePoints(ret);
  ASSERT_EQ("\x24", ret.getRef());
  ASSERT_EQ(0x24, codes.getCodePointAt(0));
  ASSERT_EQ(1, codes.getCodePointCount());
  ASSERT_TRUE(scanner.hasNext());

  ret = scanner.next();
  codes = CodePoints(ret);
  ASSERT_EQ("\xE0", ret.getRef());
  ASSERT_EQ(-1, codes.getCodePointAt(0));
  ASSERT_EQ(1, codes.getCodePointCount());
  ASSERT_TRUE(scanner.hasNext());

  ret = scanner.next();
  codes = CodePoints(ret);
  ASSERT_EQ("\xA4", ret.getRef());
  ASSERT_EQ(-1, codes.getCodePointAt(0));
  ASSERT_EQ(1, codes.getCodePointCount());
  ASSERT_TRUE(scanner.hasNext());

  // break before spacing mark U+0E33(E0 B8 B3), if broken code point
  ret = scanner.next();
  codes = CodePoints(ret);
  ASSERT_EQ("\xC2", ret.getRef());
  ASSERT_EQ(-1, codes.getCodePointAt(0));
  ASSERT_EQ(1, codes.getCodePointCount());
  ASSERT_TRUE(scanner.hasNext());

  ret = scanner.next();
  codes = CodePoints(ret);
  ASSERT_EQ("\xE0\xB8\xB3", ret.getRef());
  ASSERT_EQ(0x0E33, codes.getCodePointAt(0));
  ASSERT_EQ(1, codes.getCodePointCount());
  ASSERT_FALSE(scanner.hasNext());

  ret = scanner.next();
  ASSERT_FALSE(scanner.hasNext());
}

TEST(GraphemeBreakTestBase, scan3) { // surrogate
  const char *str = "\xED\xA0\x80 \xED\xBF\xBF";
  {
    Utf8GraphemeScanner scanner(str);
    ASSERT_TRUE(scanner.hasNext());

    GraphemeCluster ret = scanner.next();
    ASSERT_EQ("\xED", ret.getRef());
    ASSERT_TRUE(scanner.hasNext());

    ret = scanner.next();
    ASSERT_EQ("\xA0", ret.getRef());
    ASSERT_TRUE(scanner.hasNext());

    ret = scanner.next();
    ASSERT_EQ("\x80", ret.getRef());
    ASSERT_TRUE(scanner.hasNext());

    ret = scanner.next();
    ASSERT_EQ(" ", ret.getRef());
    ASSERT_TRUE(scanner.hasNext());

    ret = scanner.next();
    ASSERT_EQ("\xED", ret.getRef());
    ASSERT_TRUE(scanner.hasNext());

    ret = scanner.next();
    ASSERT_EQ("\xBF", ret.getRef());
    ASSERT_TRUE(scanner.hasNext());

    ret = scanner.next();
    ASSERT_EQ("\xBF", ret.getRef());
    ASSERT_FALSE(scanner.hasNext());
  }

  // allow surrogate
  {
    Utf8GraphemeScanner scanner(str, true);
    ASSERT_TRUE(scanner.hasNext());

    GraphemeCluster ret = scanner.next();
    ASSERT_EQ("\xED\xA0\x80", ret.getRef());
    ASSERT_TRUE(scanner.hasNext());

    ret = scanner.next();
    ASSERT_EQ(" ", ret.getRef());
    ASSERT_TRUE(scanner.hasNext());

    ret = scanner.next();
    ASSERT_EQ("\xED\xBF\xBF", ret.getRef());
    ASSERT_FALSE(scanner.hasNext());
  }
}

TEST(GraphemeBreakTestBase, InCB) {
  std::vector<int> codes = {0x0915, 0x094D, 0x094D, 0x0924};
  GraphemeScanner<CodePointStream> scanner((CodePointStream(codes)));

  while (scanner.getStream()) {
    scanner.scanBoundary();
  }
}

TEST_P(GraphemeBreakTest, base) {
  ASSERT_NO_FATAL_FAILURE(doTest());
  ASSERT_NO_FATAL_FAILURE(doTest2());
}

static std::vector<std::string> getGraphemeTargets() {
#include GRAPHEME_BREAK_TEST_H

  std::vector<std::string> ret;
  for (auto &e : grapheme_break_tests) {
    ret.emplace_back(e);
  }
  return ret;
}

INSTANTIATE_TEST_SUITE_P(GraphemeBreakTest, GraphemeBreakTest,
                         ::testing::ValuesIn(getGraphemeTargets()));

struct GRAPHEME_BREAK_TEST_ENTRY {
  int codePoint;
  GraphemeBoundary::BreakProperty property;
  bool found;

  bool isInCBExtendOrLinker() const {
    return this->property == GraphemeBoundary::BreakProperty::InCB_Extend ||
           this->property == GraphemeBoundary::BreakProperty::InCB_Linker;
  }
};

// for error message
static std::ostream &operator<<(std::ostream &stream, const GRAPHEME_BREAK_TEST_ENTRY &e) {
  char buf[32];
  snprintf(buf, std::size(buf), "0x%04X", e.codePoint);
  return stream << buf << (e.found ? " in " : " not in ")
                << static_cast<unsigned int>(toUnderlying(e.property));
}

struct WORD_BREAK_TEST_ENTRY {
  int codePoint;
  WordBreakProperty property;
  bool found;
};

static std::ostream &operator<<(std::ostream &stream, const WORD_BREAK_TEST_ENTRY &e) {
  char buf[32];
  snprintf(buf, std::size(buf), "0x%04X", e.codePoint);
  return stream << buf << (e.found ? " in " : " not in ")
                << static_cast<unsigned int>(toUnderlying(e.property));
}

#include "./break_property_test.in"

struct GraphemeBreakLookupTest : public ::testing::TestWithParam<GRAPHEME_BREAK_TEST_ENTRY> {
  static void doTest() {
    auto &param = GetParam();
    const auto property = param.isInCBExtendOrLinker()
                              ? GraphemeBoundary::getInCBExtendOrLinker(param.codePoint)
                              : GraphemeBoundary::getBreakProperty(param.codePoint);
    if (param.found) {
      ASSERT_EQ(param.property, property);
    } else {
      ASSERT_NE(param.property, property);
    }
  }
};

TEST_P(GraphemeBreakLookupTest, base) { ASSERT_NO_FATAL_FAILURE(doTest()); }

INSTANTIATE_TEST_SUITE_P(GraphemeBreakLookupTest, GraphemeBreakLookupTest,
                         ::testing::ValuesIn(grapheme_break_test_table));

struct WordBreakTest : public ::testing::TestWithParam<std::string> {
  static void doTest() {
    auto input = getInput(GetParam());
    auto expected = getExpected(GetParam());

    ASSERT_FALSE(input.empty());
    ASSERT_FALSE(expected.empty());
    for (auto &e : expected) {
      ASSERT_FALSE(e.empty());
    }

    std::vector<std::vector<int>> output;
    output.emplace_back();
    CodePointStream stream(input);
    WordScanner scanner(stream);
    for (unsigned int count = 0; stream; count++) {
      auto codePoint = input[count];
      if (scanner.scanBoundary()) {
        output.emplace_back();
      }
      output.back().push_back(codePoint);
    }

    ASSERT_EQ(expected, output);
  }

  static void doTest2() {
    auto input = getInput(GetParam());
    auto expected = getExpected(GetParam());

    ASSERT_FALSE(input.empty());
    ASSERT_FALSE(expected.empty());
    for (auto &e : expected) {
      ASSERT_FALSE(e.empty());
    }

    std::string inputStr = toUTF8(input);
    std::vector<std::string> expectedList;
    for (auto &e : expected) {
      expectedList.push_back(toUTF8(e));
    }

    Utf8Stream stream(inputStr.c_str(), inputStr.c_str() + inputStr.size());
    Utf8WordScanner scanner(stream);
    std::vector<std::string> outputList;
    while (scanner.hasNext()) {
      outputList.push_back(scanner.next().toString());
    }
    ASSERT_EQ(expectedList, outputList);
  }
};

TEST(WordBreakTestBase, base1) {
  StringRef ref = "\n1234";
  Utf8Stream stream(ref.begin(), ref.end());
  WordScanner<Utf8Stream> scanner(stream);

  // newline
  auto old1 = stream.iter;
  auto old2 = old1;
  while (true) {
    old2 = stream.iter;
    if (scanner.scanBoundary()) {
      break;
    }
  }
  auto consumed = StringRef(old1, old2 - old1).toString();
  ASSERT_EQ("\n", consumed);
  ASSERT_TRUE(stream);

  // 1234 i word
  old1 = old2;
  while (true) {
    old2 = stream.iter;
    if (scanner.scanBoundary()) {
      break;
    }
  }
  consumed = StringRef(old1, old2 - old1).toString();
  ASSERT_EQ("1234", consumed);
  ASSERT_FALSE(stream);

  // reach end
  old1 = old2;
  while (true) {
    old2 = stream.iter;
    if (scanner.scanBoundary()) {
      break;
    }
  }
  consumed = StringRef(old1, old2 - old1).toString();
  ASSERT_EQ("", consumed);
  ASSERT_FALSE(stream);
}

TEST(WordBreakTestBase, base2) {
  StringRef ref = "\r1234\n🇯🇵3.14";
  Utf8Stream stream(ref.begin(), ref.end());
  Utf8WordScanner scanner(stream);

  ASSERT_TRUE(scanner.hasNext());

  // \r
  auto consumed = scanner.next().toString();
  ASSERT_EQ("\r", consumed);
  ASSERT_TRUE(scanner.hasNext());

  // 1234
  consumed = scanner.next().toString();
  ASSERT_EQ("1234", consumed);
  ASSERT_TRUE(scanner.hasNext());

  // \n
  consumed = scanner.next().toString();
  ASSERT_EQ("\n", consumed);
  ASSERT_TRUE(scanner.hasNext());

  // 🇯🇵
  consumed = scanner.next().toString();
  ASSERT_EQ("🇯🇵", consumed);
  ASSERT_TRUE(scanner.hasNext());

  //  3.14
  consumed = scanner.next().toString();
  ASSERT_EQ("3.14", consumed);
  ASSERT_FALSE(scanner.hasNext());

  //
  consumed = scanner.next().toString();
  ASSERT_EQ("", consumed);
  ASSERT_FALSE(scanner.hasNext());
}

TEST_P(WordBreakTest, base) {
  ASSERT_NO_FATAL_FAILURE(doTest());
  ASSERT_NO_FATAL_FAILURE(doTest2());
}

static std::vector<std::string> getWordTargets() {
#include WORD_BREAK_TEST_H

  std::vector<std::string> ret;
  for (auto &e : word_break_tests) {
    ret.emplace_back(e);
  }
  return ret;
}

INSTANTIATE_TEST_SUITE_P(WordBreakTest, WordBreakTest, ::testing::ValuesIn(getWordTargets()));

struct WordBreakLookupTest : public ::testing::TestWithParam<WORD_BREAK_TEST_ENTRY> {
  static void doTest() {
    auto &param = GetParam();
    const auto property = getWordBreakProperty(param.codePoint);
    if (param.found) {
      ASSERT_EQ(param.property, property);
    } else {
      ASSERT_NE(param.property, property);
    }
  }
};

TEST_P(WordBreakLookupTest, base) { ASSERT_NO_FATAL_FAILURE(doTest()); }

INSTANTIATE_TEST_SUITE_P(WordBreakLookupTest, WordBreakLookupTest,
                         ::testing::ValuesIn(word_break_test_table));

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}