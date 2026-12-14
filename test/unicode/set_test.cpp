#include "../test_common.h"

#include <misc/codepoint_set.hpp>
#include <misc/unicode.hpp>
#include <unicode/property.h>
#include <unicode/set_builder.h>

using namespace arsh;

TEST(CodePointSetRefTest, base) {
  // unicode17, `cat:Nl`
  static constexpr std::pair<uint16_t, uint16_t> orgBMP[] = {
      {0x16EE, 0x16F0}, {0x2160, 0x2182}, {0x2185, 0x2188}, {0x3007, 0x3007},
      {0x3021, 0x3029}, {0x3038, 0x303A}, {0xA6E6, 0xA6EF},
  };
  static constexpr std::pair<int, int> orgNonBMP[] = {
      {0x10140, 0x10174}, {0x10341, 0x10341}, {0x1034A, 0x1034A},
      {0x103D1, 0x103D5}, {0x12400, 0x1246E},
  };

  static constexpr BMPCodePointRange table[] = {
      // clang-format off
      // BMP
      {0x16EE, 0x16F0},
      {0x2160, 0x2182},
      {0x2185, 0x2188},
      {0x3007, 0x3007},
      {0x3021, 0x3029},
      {0x3038, 0x303A},
      {0xA6E6, 0xA6EF},
      // packed NON-BMP
      PackedNonBMPCodePointRange::pack(0x10140,0x10174),
      PackedNonBMPCodePointRange::pack(0x10341,0x10341),
      // NON-BMP
      // {0x10140},{0x10174},
      // {0x10341},{0x10341},
      {0x1034A},{0x1034A},
      {0x103D1},{0x103D5},
      {0x12400},{0x1246E},
      // clang-format on
  };
  CodePointSetRef setRef(0, 7, 2, table, std::size(table));

  // BMP
  const auto bmpRanges = setRef.getBMPRanges();
  ASSERT_EQ(std::size(orgBMP), bmpRanges.size());
  for (size_t i = 0; i < std::size(orgBMP); i++) {
    SCOPED_TRACE("index=" + std::to_string(i));
    ASSERT_EQ(orgBMP[i].first, bmpRanges[i].firstBMP());
    ASSERT_EQ(orgBMP[i].second, bmpRanges[i].lastBMP());
  }

  // packed-NonBMP
  const auto packedRanges = setRef.getPackedNonBMPRanges();
  ASSERT_EQ(2, packedRanges.size());
  for (size_t i = 0; i < 2; i++) {
    SCOPED_TRACE("index=" + std::to_string(i));
    ASSERT_EQ(orgNonBMP[i].first, packedRanges[i].firstNonBMP());
    ASSERT_EQ(orgNonBMP[i].second, packedRanges[i].lastNonBMP());
  }

  // NonBMP
  const auto nonBmpRanges = setRef.getNonBMPRanges();
  ASSERT_EQ(std::size(orgNonBMP) - 2, nonBmpRanges.size());
  for (size_t i = 2; i < std::size(orgNonBMP); i++) {
    SCOPED_TRACE("index=" + std::to_string(i));
    ASSERT_EQ(orgNonBMP[i].first, nonBmpRanges[i - 2].firstNonBMP());
    ASSERT_EQ(orgNonBMP[i].second, nonBmpRanges[i - 2].lastNonBMP());
  }

  // lookup
  for (unsigned int i = 0; i < std::size(orgBMP); i++) {
    SCOPED_TRACE("index=" + std::to_string(i));
    auto [first, last] = orgBMP[i];
    for (; first <= last; first++) {
      SCOPED_TRACE("codePoint=" + std::to_string(first));
      ASSERT_TRUE(setRef.contains(first));
    }
  }
  for (unsigned int i = 0; i < std::size(orgNonBMP); i++) {
    SCOPED_TRACE("index=" + std::to_string(i));
    auto [first, last] = orgNonBMP[i];
    for (; first <= last; first++) {
      SCOPED_TRACE("codePoint=" + std::to_string(first));
      ASSERT_TRUE(setRef.contains(first));
    }
  }

  static constexpr int notfound[] = {
      // clang-format off
      0, -1, -2,-3, 1, 2,3, 0xFF, 0xFFF,
      0x16EE - 1, 0x16F0 + 1, 0x2160 - 14, 0x2182 + 1, 0x2182 + 2,
      0x96E6, 0xFFFF, 0xBBB, 0x10139, 0x10175,
      0x10341 + 1, 0x10341 + 2, 0x10341 + 3, 0x103D1 - 1,
      0x12400 - 1, 0x12400 - 2, 0x12400 - 33, 0x1246E + 1,
      0x1246E + 2, 0x1246E + 999,
      // clang-format on
  };
  for (auto &e : notfound) {
    ASSERT_FALSE(setRef.contains(e));
  }
}

TEST(CodePointSetRefTest, bmpOnly) {
  // unicode17, `cat:Me`
  static constexpr std::pair<uint16_t, uint16_t> orgBMP[] = {
      {0x0488, 0x0489}, {0x1ABE, 0x1ABE}, {0x20DD, 0x20E0}, {0x20E2, 0x20E4}, {0xA670, 0xA672},
  };

  static constexpr BMPCodePointRange table[] = {
      // clang-format off
      { 0x0488, 0x0489 },
      { 0x1ABE, 0x1ABE },
      { 0x20DD, 0x20E0 },
      { 0x20E2, 0x20E4 },
      { 0xA670, 0xA672 },
      // clang-format on
  };
  CodePointSetRef setRef(0, 5, 0, table, std::size(table));

  // BMP
  const auto bmpRanges = setRef.getBMPRanges();
  ASSERT_EQ(std::size(orgBMP), bmpRanges.size());
  for (size_t i = 0; i < std::size(orgBMP); i++) {
    SCOPED_TRACE("index=" + std::to_string(i));
    ASSERT_EQ(orgBMP[i].first, bmpRanges[i].firstBMP());
    ASSERT_EQ(orgBMP[i].second, bmpRanges[i].lastBMP());
  }

  // NonBMP
  const auto nonBmpRanges = setRef.getNonBMPRanges();
  ASSERT_EQ(0, nonBmpRanges.size());

  // lookup
  for (unsigned int i = 0; i < std::size(orgBMP); i++) {
    SCOPED_TRACE("index=" + std::to_string(i));
    auto [first, last] = orgBMP[i];
    for (; first <= last; first++) {
      SCOPED_TRACE("codePoint=" + std::to_string(first));
      ASSERT_TRUE(setRef.contains(first));
    }
  }
}

TEST(CodePointSetRefTest, nonBmpOnly) {
  // unicode17, eaw:N (non-bmp only)
  static constexpr std::pair<int, int> orgNonBMP[] = {
      {0x10000, 0x16FDF},   {0x16FE5, 0x16FEF}, {0x16FF2, 0x16FFF}, {0x187F8, 0x187FF},
      {0x18CD6, 0x18CFE},   {0x18D09, 0x1AFEF}, {0x1AFF4, 0x1AFF4}, {0x1AFFC, 0x1AFFC},
      {0x1AFFF, 0x1AFFF},   {0x1B123, 0x1B131}, {0x1B133, 0x1B14F}, {0x1B153, 0x1B154},
      {0x1B156, 0x1B163},   {0x1B168, 0x1B16F}, {0x1B2FC, 0x1D2FF}, {0x1D357, 0x1D35F},
      {0x1D377, 0x1F003},   {0x1F005, 0x1F0CE}, {0x1F0D0, 0x1F0FF}, {0x1F10B, 0x1F10F},
      {0x1F12E, 0x1F12F},   {0x1F16A, 0x1F16F}, {0x1F1AD, 0x1F1FF}, {0x1F203, 0x1F20F},
      {0x1F23C, 0x1F23F},   {0x1F249, 0x1F24F}, {0x1F252, 0x1F25F}, {0x1F266, 0x1F2FF},
      {0x1F321, 0x1F32C},   {0x1F336, 0x1F336}, {0x1F37D, 0x1F37D}, {0x1F394, 0x1F39F},
      {0x1F3CB, 0x1F3CE},   {0x1F3D4, 0x1F3DF}, {0x1F3F1, 0x1F3F3}, {0x1F3F5, 0x1F3F7},
      {0x1F43F, 0x1F43F},   {0x1F441, 0x1F441}, {0x1F4FD, 0x1F4FE}, {0x1F53E, 0x1F54A},
      {0x1F54F, 0x1F54F},   {0x1F568, 0x1F579}, {0x1F57B, 0x1F594}, {0x1F597, 0x1F5A3},
      {0x1F5A5, 0x1F5FA},   {0x1F650, 0x1F67F}, {0x1F6C6, 0x1F6CB}, {0x1F6CD, 0x1F6CF},
      {0x1F6D3, 0x1F6D4},   {0x1F6D8, 0x1F6DB}, {0x1F6E0, 0x1F6EA}, {0x1F6ED, 0x1F6F3},
      {0x1F6FD, 0x1F7DF},   {0x1F7EC, 0x1F7EF}, {0x1F7F1, 0x1F90B}, {0x1F93B, 0x1F93B},
      {0x1F946, 0x1F946},   {0x1FA00, 0x1FA6F}, {0x1FA7D, 0x1FA7F}, {0x1FA8A, 0x1FA8E},
      {0x1FAC7, 0x1FACD},   {0x1FADD, 0x1FADE}, {0x1FAEA, 0x1FAEF}, {0x1FAF9, 0x1FFFF},
      {0x2FFFE, 0x2FFFF},   {0x3FFFE, 0xE00FF}, {0xE01F0, 0xEFFFF}, {0xFFFFE, 0xFFFFF},
      {0x10FFFE, 0x10FFFF},
  };

  static constexpr BMPCodePointRange table[] = {
      // clang-format off
      {0x10000}, {0x16FDF},   {0x16FE5}, {0x16FEF}, {0x16FF2}, {0x16FFF}, {0x187F8}, {0x187FF},
      {0x18CD6}, {0x18CFE},   {0x18D09}, {0x1AFEF}, {0x1AFF4}, {0x1AFF4}, {0x1AFFC}, {0x1AFFC},
      {0x1AFFF}, {0x1AFFF},   {0x1B123}, {0x1B131}, {0x1B133}, {0x1B14F}, {0x1B153}, {0x1B154},
      {0x1B156}, {0x1B163},   {0x1B168}, {0x1B16F}, {0x1B2FC}, {0x1D2FF}, {0x1D357}, {0x1D35F},
      {0x1D377}, {0x1F003},   {0x1F005}, {0x1F0CE}, {0x1F0D0}, {0x1F0FF}, {0x1F10B}, {0x1F10F},
      {0x1F12E}, {0x1F12F},   {0x1F16A}, {0x1F16F}, {0x1F1AD}, {0x1F1FF}, {0x1F203}, {0x1F20F},
      {0x1F23C}, {0x1F23F},   {0x1F249}, {0x1F24F}, {0x1F252}, {0x1F25F}, {0x1F266}, {0x1F2FF},
      {0x1F321}, {0x1F32C},   {0x1F336}, {0x1F336}, {0x1F37D}, {0x1F37D}, {0x1F394}, {0x1F39F},
      {0x1F3CB}, {0x1F3CE},   {0x1F3D4}, {0x1F3DF}, {0x1F3F1}, {0x1F3F3}, {0x1F3F5}, {0x1F3F7},
      {0x1F43F}, {0x1F43F},   {0x1F441}, {0x1F441}, {0x1F4FD}, {0x1F4FE}, {0x1F53E}, {0x1F54A},
      {0x1F54F}, {0x1F54F},   {0x1F568}, {0x1F579}, {0x1F57B}, {0x1F594}, {0x1F597}, {0x1F5A3},
      {0x1F5A5}, {0x1F5FA},   {0x1F650}, {0x1F67F}, {0x1F6C6}, {0x1F6CB}, {0x1F6CD}, {0x1F6CF},
      {0x1F6D3}, {0x1F6D4},   {0x1F6D8}, {0x1F6DB}, {0x1F6E0}, {0x1F6EA}, {0x1F6ED}, {0x1F6F3},
      {0x1F6FD}, {0x1F7DF},   {0x1F7EC}, {0x1F7EF}, {0x1F7F1}, {0x1F90B}, {0x1F93B}, {0x1F93B},
      {0x1F946}, {0x1F946},   {0x1FA00}, {0x1FA6F}, {0x1FA7D}, {0x1FA7F}, {0x1FA8A}, {0x1FA8E},
      {0x1FAC7}, {0x1FACD},   {0x1FADD}, {0x1FADE}, {0x1FAEA}, {0x1FAEF}, {0x1FAF9}, {0x1FFFF},
      {0x2FFFE}, {0x2FFFF},   {0x3FFFE}, {0xE00FF}, {0xE01F0}, {0xEFFFF}, {0xFFFFE}, {0xFFFFF},
      {0x10FFFE}, {0x10FFFF},
      // clang-format on
  };
  constexpr CodePointSetRef setRef(0, 0, 0, table, std::size(table));

  // BMP
  const auto bmpRanges = setRef.getBMPRanges();
  ASSERT_EQ(0, bmpRanges.size());

  // NonBMP
  const auto nonBmpRanges = setRef.getNonBMPRanges();
  ASSERT_EQ(std::size(orgNonBMP), nonBmpRanges.size());
  for (size_t i = 0; i < std::size(orgNonBMP); i++) {
    SCOPED_TRACE("index=" + std::to_string(i));
    ASSERT_EQ(orgNonBMP[i].first, nonBmpRanges[i].firstNonBMP());
    ASSERT_EQ(orgNonBMP[i].second, nonBmpRanges[i].lastNonBMP());
  }

  for (unsigned int i = 0; i < std::size(orgNonBMP); i++) {
    SCOPED_TRACE("index=" + std::to_string(i));
    auto [first, last] = orgNonBMP[i];
    for (; first <= last; first++) {
      SCOPED_TRACE("codePoint=" + std::to_string(first));
      ASSERT_TRUE(setRef.contains(first));
    }
  }
}

TEST(UCPTest, category) {
  auto set = ucp::getPropertySet(ucp::Property::category(ucp::Category::Me));
  ASSERT_TRUE(set);
  ASSERT_TRUE(set.ref().contains(0x20DF));
  ASSERT_EQ("Me", ucp::toString(ucp::Category::Me).toString());
  ASSERT_TRUE(ucp::getCategory(0x20DF).hasValue());
  ASSERT_EQ(ucp::Category::Me, ucp::getCategory(0x20DF).unwrap());
  ASSERT_TRUE(ucp::parseCategory("Me").hasValue());
  ASSERT_EQ(ucp::Category::Me, ucp::parseCategory("Me").unwrap());
}

TEST(UCPTest, script) {
  ASSERT_EQ("Kana", ucp::toString(ucp::Script::Kana, false));
  ASSERT_EQ("Katakana", ucp::toString(ucp::Script::Kana));
  ASSERT_EQ(ucp::Script::Kana, ucp::parseScript("Kana").unwrap());
  ASSERT_EQ(ucp::Script::Kana, ucp::parseScript("Katakana").unwrap());

  ASSERT_EQ("Zinh", ucp::toString(ucp::Script::Zinh, false));
  ASSERT_EQ("Inherited", ucp::toString(ucp::Script::Zinh, true));
  ASSERT_EQ(ucp::Script::Zinh, ucp::parseScript("Zinh").unwrap());
  ASSERT_EQ(ucp::Script::Zinh, ucp::parseScript("Inherited").unwrap());
  ASSERT_EQ(ucp::Script::Zinh, ucp::parseScript("Qaai").unwrap());
}

TEST(UCPTest, lone) {
  ASSERT_EQ("Bidi_M", ucp::toString(ucp::Lone::Bidi_Mirrored, false));
  ASSERT_EQ("Bidi_Mirrored", ucp::toString(ucp::Lone::Bidi_Mirrored, true));
  ASSERT_EQ(ucp::Lone::Bidi_Mirrored,
            static_cast<ucp::Lone>(ucp::parseProperty("Bidi_M", nullptr).unwrap().getValue()));
  ASSERT_EQ(
      ucp::Lone::Bidi_Mirrored,
      static_cast<ucp::Lone>(ucp::parseProperty("Bidi_Mirrored", nullptr).unwrap().getValue()));

  ASSERT_EQ("Cased", ucp::toString(ucp::Lone::Cased, true));
  ASSERT_EQ("", ucp::toString(ucp::Lone::Cased, false)); // not found short name
  ASSERT_EQ(ucp::Lone::Cased,
            static_cast<ucp::Lone>(ucp::parseProperty("Cased", nullptr).unwrap().getValue()));

  // internal property
  ASSERT_EQ("", ucp::toString(ucp::Lone::Other_Alphabetic, true));
  ASSERT_EQ("", ucp::toString(ucp::Lone::Other_Alphabetic, false));
  ASSERT_FALSE(ucp::parseProperty("Other_Alphabetic", nullptr).hasValue());

  ASSERT_EQ("", ucp::toString(ucp::Lone::ESRegexClassDigit, true));
  ASSERT_EQ("", ucp::toString(ucp::Lone::ESRegexClassDigit, false));
  ASSERT_FALSE(ucp::parseProperty("ESRegexClassDigit", nullptr).hasValue());

  ASSERT_EQ("", ucp::toString(ucp::Lone::ESRegexClassWord, true));
  ASSERT_EQ("", ucp::toString(ucp::Lone::ESRegexClassWord, false));
  ASSERT_FALSE(ucp::parseProperty("ESRegexClassWord", nullptr).hasValue());

  ASSERT_EQ("", ucp::toString(ucp::Lone::ESRegexClassSpace, true));
  ASSERT_EQ("", ucp::toString(ucp::Lone::ESRegexClassSpace, false));
  ASSERT_FALSE(ucp::parseProperty("ESRegexClassSpace", nullptr).hasValue());

  ASSERT_TRUE(ucp::hasPrimeLoneProperty('\n', ucp::Lone::ESRegexClassSpace));
  ASSERT_FALSE(ucp::hasPrimeLoneProperty('@', ucp::Lone::ESRegexClassSpace));
  ASSERT_FALSE(ucp::hasPrimeLoneProperty('@', static_cast<ucp::Lone>(200)));
}

TEST(UCPTest, invalid) {
  {
    ucp::Property property(static_cast<ucp::Property::Name>(100), toUnderlying(ucp::Category::Cc));
    CodePointSetBuilder builder;
    bool r = ucp::getPropertySet(property, ucp::BuilderOrSet(builder));
    ASSERT_FALSE(r);
  }
  {
    auto property = ucp::Property::category(static_cast<ucp::Category>(200));
    CodePointSetBuilder builder;
    bool r = ucp::getPropertySet(property, ucp::BuilderOrSet(builder));
    ASSERT_FALSE(r);
  }
  {
    ucp::Property property(ucp::Property::Name::Script, 250);
    CodePointSetBuilder builder;
    bool r = ucp::getPropertySet(property, ucp::BuilderOrSet(builder));
    ASSERT_FALSE(r);
  }
  {
    auto property = ucp::Property::lone(static_cast<ucp::Lone>(200));
    CodePointSetBuilder builder;
    bool r = ucp::getPropertySet(property, ucp::BuilderOrSet(builder));
    ASSERT_FALSE(r);
  }

  std::string err;
  auto property = ucp::parseProperty("AAA", "BBB", &err);
  ASSERT_FALSE(property.hasValue());
  ASSERT_EQ("unrecognized property name: AAA", err);

  err.clear();
  property = ucp::parseProperty("General_Category", "BBB", &err);
  ASSERT_FALSE(property.hasValue());
  ASSERT_EQ("unrecognized property value: BBB", err);

  err.clear();
  property = ucp::parseProperty("sc", "BBB", &err);
  ASSERT_FALSE(property.hasValue());
  ASSERT_EQ("unrecognized property value: BBB", err);

  err.clear();
  property = ucp::parseProperty("scx", "CCC", &err);
  ASSERT_FALSE(property.hasValue());
  ASSERT_EQ("unrecognized property value: CCC", err);

  err.clear();
  property = ucp::parseProperty("DDD", &err);
  ASSERT_FALSE(property.hasValue());
  ASSERT_EQ("unrecognized property value: DDD", err);
}

static CodePointSet set(std::vector<std::pair<int, int>> &&ranges) {
  CodePointSetBuilder builder;
  for (auto [first, last] : ranges) {
    builder.addRange(first, last);
  }
  return builder.build();
}

TEST(SetBuilderTest, base) {
  CodePointSetBuilder builder;
  for (int i = 0; i < 500; i += 2) {
    builder.addRange(i, i);
  }
  for (int i = UINT16_MAX - 10; i < UINT16_MAX + 10; i += 2) {
    builder.addRange(i, i);
  }
  const auto set = builder.build();
  ASSERT_EQ(64, set.getAsciiSize());
  ASSERT_EQ(256, set.getBMPSize());
  ASSERT_EQ(0, set.getPackedNonBMPSize());
  ASSERT_EQ(264, set.getSize());

  for (int i = 0; i < 500; i += 2) {
    ASSERT_TRUE(set.ref().contains(i));
    ASSERT_FALSE(set.ref().contains(i + 1));
  }
  for (int i = UINT16_MAX - 10; i < UINT16_MAX + 10; i += 2) {
    ASSERT_TRUE(set.ref().contains(i));
    ASSERT_FALSE(set.ref().contains(i + 1));
  }
  for (int i = UINT16_MAX + 10; i < UINT16_MAX + 1000; i++) {
    ASSERT_FALSE(set.ref().contains(i));
  }
}

TEST(SetBuilderTest, add) {
  static constexpr BMPCodePointRange table[] = {
      // clang-format off
      {0, 100},
      {200, 300},
      {400, 500},
      {UINT16_MAX-100, UINT16_MAX},
      {UINT16_MAX+1},{UINT16_MAX+100},
      // clang-format on
  };
  CodePointSetRef ref(1, 4, 0, table, std::size(table));

  CodePointSetBuilder builder;
  builder.add(ref);
  ASSERT_EQ(4, builder.toCompactArrayRef().size());
  ASSERT_EQ(std::make_pair(0, 100), builder.toCompactArrayRef()[0]);
  ASSERT_EQ(std::make_pair(200, 300), builder.toCompactArrayRef()[1]);
  ASSERT_EQ(std::make_pair(400, 500), builder.toCompactArrayRef()[2]);
  ASSERT_EQ(std::make_pair(UINT16_MAX - 100, UINT16_MAX + 100), builder.toCompactArrayRef()[3]);
  auto set = builder.build();
  ref = set.ref();
  ASSERT_EQ(1, ref.getAsciiSize());
  ASSERT_EQ(4, ref.getBMPRanges().size());
  ASSERT_EQ(0, ref.getBMPRanges()[0].firstBMP());
  ASSERT_EQ(100, ref.getBMPRanges()[0].lastBMP());
  ASSERT_EQ(200, ref.getBMPRanges()[1].firstBMP());
  ASSERT_EQ(300, ref.getBMPRanges()[1].lastBMP());
  ASSERT_EQ(400, ref.getBMPRanges()[2].firstBMP());
  ASSERT_EQ(500, ref.getBMPRanges()[2].lastBMP());
  ASSERT_EQ(UINT16_MAX - 100, ref.getBMPRanges()[3].firstBMP());
  ASSERT_EQ(UINT16_MAX, ref.getBMPRanges()[3].lastBMP());

  ASSERT_EQ(1, ref.getNonBMPRanges().size());
  ASSERT_EQ(UINT16_MAX + 1, ref.getNonBMPRanges()[0].firstNonBMP());
  ASSERT_EQ(UINT16_MAX + 100, ref.getNonBMPRanges()[0].lastNonBMP());
}

TEST(SetBuilderTest, sub) {
  static constexpr BMPCodePointRange table[] = {
      // clang-format off
      {0, 100},
      {200, 300},
      {400, 500},
      {UINT16_MAX-100, UINT16_MAX},
      {UINT16_MAX+1},{UINT16_MAX+100},
      // clang-format on
  };
  constexpr CodePointSetRef ref(1, 4, 0, table, std::size(table));
  ASSERT_TRUE(ref.contains(100));
  ASSERT_FALSE(ref.contains(101));
  ASSERT_FALSE(ref.contains(199));
  ASSERT_TRUE(ref.contains(200));
  ASSERT_TRUE(ref.contains(250));
  ASSERT_TRUE(ref.contains(300));

  // sub
  CodePointSetBuilder builder;
  builder.add(ref);
  auto other =
      set({{0, 10}, {50, 60}, {150, 180}, {280, 300}, {UINT16_MAX + 100, UINT16_MAX + 200}});
  builder.sub(other.ref());
  ASSERT_EQ(5, builder.toCompactArrayRef().size());
  ASSERT_EQ(11, builder.toCompactArrayRef()[0].first);
  ASSERT_EQ(49, builder.toCompactArrayRef()[0].second);
  ASSERT_EQ(61, builder.toCompactArrayRef()[1].first);
  ASSERT_EQ(100, builder.toCompactArrayRef()[1].second);
  ASSERT_EQ(200, builder.toCompactArrayRef()[2].first);
  ASSERT_EQ(279, builder.toCompactArrayRef()[2].second);
  ASSERT_EQ(400, builder.toCompactArrayRef()[3].first);
  ASSERT_EQ(500, builder.toCompactArrayRef()[3].second);
  ASSERT_EQ(UINT16_MAX - 100, builder.toCompactArrayRef()[4].first);
  ASSERT_EQ(UINT16_MAX + 99, builder.toCompactArrayRef()[4].second);

  //
  builder = CodePointSetBuilder();
  builder.add(ref);
  other = set({{0, 250}, {280, 290}, {300, 350}, {400, 450}, {480, 500}});
  builder.sub(other.ref());
  ASSERT_EQ(4, builder.toCompactArrayRef().size());
  ASSERT_EQ(251, builder.toCompactArrayRef()[0].first);
  ASSERT_EQ(279, builder.toCompactArrayRef()[0].second);
  ASSERT_EQ(291, builder.toCompactArrayRef()[1].first);
  ASSERT_EQ(299, builder.toCompactArrayRef()[1].second);
  ASSERT_EQ(451, builder.toCompactArrayRef()[2].first);
  ASSERT_EQ(479, builder.toCompactArrayRef()[2].second);
  ASSERT_EQ(UINT16_MAX - 100, builder.toCompactArrayRef()[3].first);
  ASSERT_EQ(UINT16_MAX + 100, builder.toCompactArrayRef()[3].second);
}

TEST(SetBuilderTest, intersect) {
  static constexpr BMPCodePointRange table[] = {
      // clang-format off
    {0, 100},
    {200, 300},
    {400, 500},
    {UINT16_MAX-100, UINT16_MAX},
    {UINT16_MAX+1},{UINT16_MAX+100},
      // clang-format on
  };
  constexpr CodePointSetRef ref(1, 4, 0, table, std::size(table));

  //
  CodePointSetBuilder builder;
  builder.add(ref);
  auto other =
      set({{0, 10}, {50, 60}, {150, 180}, {280, 300}, {UINT16_MAX + 100, UINT16_MAX + 200}});
  builder.intersect(other.ref());
  ASSERT_EQ(4, builder.toCompactArrayRef().size());
  ASSERT_EQ(0, builder.toCompactArrayRef()[0].first);
  ASSERT_EQ(10, builder.toCompactArrayRef()[0].second);
  ASSERT_EQ(50, builder.toCompactArrayRef()[1].first);
  ASSERT_EQ(60, builder.toCompactArrayRef()[1].second);
  ASSERT_EQ(280, builder.toCompactArrayRef()[2].first);
  ASSERT_EQ(300, builder.toCompactArrayRef()[2].second);
  ASSERT_EQ(UINT16_MAX + 100, builder.toCompactArrayRef()[3].first);
  ASSERT_EQ(UINT16_MAX + 100, builder.toCompactArrayRef()[3].second);

  //
  builder = CodePointSetBuilder();
  builder.add(ref);
  other = set({{0, 250}, {280, 290}, {300, 350}, {400, 450}, {480, 500}});
  builder.intersect(other.ref());
  ASSERT_EQ(6, builder.toCompactArrayRef().size());
  ASSERT_EQ(0, builder.toCompactArrayRef()[0].first);
  ASSERT_EQ(100, builder.toCompactArrayRef()[0].second);
  ASSERT_EQ(200, builder.toCompactArrayRef()[1].first);
  ASSERT_EQ(250, builder.toCompactArrayRef()[1].second);
  ASSERT_EQ(280, builder.toCompactArrayRef()[2].first);
  ASSERT_EQ(290, builder.toCompactArrayRef()[2].second);
  ASSERT_EQ(300, builder.toCompactArrayRef()[3].first);
  ASSERT_EQ(300, builder.toCompactArrayRef()[3].second);
  ASSERT_EQ(400, builder.toCompactArrayRef()[4].first);
  ASSERT_EQ(450, builder.toCompactArrayRef()[4].second);
  ASSERT_EQ(480, builder.toCompactArrayRef()[5].first);
  ASSERT_EQ(500, builder.toCompactArrayRef()[5].second);

  //
  builder = CodePointSetBuilder();
  builder.add(ref);
  other = set({{UINT16_MAX + 200, UINT16_MAX + 1000}});
  builder.intersect(other.ref());
  ASSERT_EQ(0, builder.toCompactArrayRef().size());
}

TEST(SetBuilderTest, complement1) {
  static constexpr BMPCodePointRange table[] = {
      // clang-format off
    {0, 100},
    {200, 300},
    {400, 500},
    {UINT16_MAX-100, UINT16_MAX},
    PackedNonBMPCodePointRange::pack(UINT16_MAX+1, UINT16_MAX+50),
    {UINT16_MAX+51},{UINT16_MAX+100},
      // clang-format on
  };
  constexpr CodePointSetRef ref(1, 4, 1, table, std::size(table));

  //
  CodePointSetBuilder builder;
  builder.add(ref);
  builder.complement();
  ASSERT_EQ(4, builder.toCompactArrayRef().size());
  ASSERT_EQ(101, builder.toCompactArrayRef()[0].first);
  ASSERT_EQ(199, builder.toCompactArrayRef()[0].second);
  ASSERT_EQ(301, builder.toCompactArrayRef()[1].first);
  ASSERT_EQ(399, builder.toCompactArrayRef()[1].second);
  ASSERT_EQ(501, builder.toCompactArrayRef()[2].first);
  ASSERT_EQ(UINT16_MAX - 101, builder.toCompactArrayRef()[2].second);
  ASSERT_EQ(UINT16_MAX + 101, builder.toCompactArrayRef()[3].first);
  ASSERT_EQ(UnicodeUtil::CODE_POINT_MAX, builder.toCompactArrayRef()[3].second);

  //
  builder.complement();
  ASSERT_EQ(4, builder.toCompactArrayRef().size());
  ASSERT_EQ(0, builder.toCompactArrayRef()[0].first);
  ASSERT_EQ(100, builder.toCompactArrayRef()[0].second);
  ASSERT_EQ(200, builder.toCompactArrayRef()[1].first);
  ASSERT_EQ(300, builder.toCompactArrayRef()[1].second);
  ASSERT_EQ(400, builder.toCompactArrayRef()[2].first);
  ASSERT_EQ(500, builder.toCompactArrayRef()[2].second);
  ASSERT_EQ(UINT16_MAX - 100, builder.toCompactArrayRef()[3].first);
  ASSERT_EQ(UINT16_MAX + 100, builder.toCompactArrayRef()[3].second);

  //
  auto codePointSet = builder.build();
  builder.complement();
  builder.add(codePointSet.ref());
  ASSERT_EQ(1, builder.toCompactArrayRef().size());
  ASSERT_EQ(0, builder.toCompactArrayRef()[0].first);
  ASSERT_EQ(UnicodeUtil::CODE_POINT_MAX, builder.toCompactArrayRef()[0].second);
}

TEST(SetBuilderTest, complement2) {
  CodePointSetBuilder builder;
  ASSERT_EQ(0, builder.toCompactArrayRef().size());
  builder.complement();
  ASSERT_EQ(1, builder.toCompactArrayRef().size());
  ASSERT_EQ(0, builder.toCompactArrayRef()[0].first);
  ASSERT_EQ(UnicodeUtil::CODE_POINT_MAX, builder.toCompactArrayRef()[0].second);
}

TEST(SetBuilderTest, caseFold) {
  CodePointSetBuilder builder;
  builder.addRange('A', 'Z');
  builder.addRange('0', '9');
  builder.addRange('_', '_');
  builder.addRange('e', 'i');
  ASSERT_EQ(4, builder.toCompactArrayRef().size());
  ASSERT_EQ('0', builder.toCompactArrayRef()[0].first);
  ASSERT_EQ('9', builder.toCompactArrayRef()[0].second);
  ASSERT_EQ('A', builder.toCompactArrayRef()[1].first);
  ASSERT_EQ('Z', builder.toCompactArrayRef()[1].second);
  ASSERT_EQ('_', builder.toCompactArrayRef()[2].first);
  ASSERT_EQ('_', builder.toCompactArrayRef()[2].second);
  ASSERT_EQ('e', builder.toCompactArrayRef()[3].first);
  ASSERT_EQ('i', builder.toCompactArrayRef()[3].second);

  //
  builder.foldCase();
  ASSERT_EQ(3, builder.toCompactArrayRef().size());
  ASSERT_EQ('0', builder.toCompactArrayRef()[0].first);
  ASSERT_EQ('9', builder.toCompactArrayRef()[0].second);
  ASSERT_EQ('_', builder.toCompactArrayRef()[1].first);
  ASSERT_EQ('_', builder.toCompactArrayRef()[1].second);
  ASSERT_EQ('a', builder.toCompactArrayRef()[2].first);
  ASSERT_EQ('z', builder.toCompactArrayRef()[2].second);

  //
  builder.foldCase();
  ASSERT_EQ(3, builder.toCompactArrayRef().size());
  ASSERT_EQ('0', builder.toCompactArrayRef()[0].first);
  ASSERT_EQ('9', builder.toCompactArrayRef()[0].second);
  ASSERT_EQ('_', builder.toCompactArrayRef()[1].first);
  ASSERT_EQ('_', builder.toCompactArrayRef()[1].second);
  ASSERT_EQ('a', builder.toCompactArrayRef()[2].first);
  ASSERT_EQ('z', builder.toCompactArrayRef()[2].second);
}

TEST(SetBuilderTest, caseFoldRange) {
  CodePointSetBuilder builder;
  builder.addRange('A', 'Z', true);
  builder.addRange('0', '9', true);
  builder.addRange('_', '_', true);
  ASSERT_EQ(3, builder.toCompactArrayRef().size());
  ASSERT_EQ('0', builder.toCompactArrayRef()[0].first);
  ASSERT_EQ('9', builder.toCompactArrayRef()[0].second);
  ASSERT_EQ('_', builder.toCompactArrayRef()[1].first);
  ASSERT_EQ('_', builder.toCompactArrayRef()[1].second);
  ASSERT_EQ('a', builder.toCompactArrayRef()[2].first);
  ASSERT_EQ('z', builder.toCompactArrayRef()[2].second);
}

constexpr unsigned int MAX_TEST_CODEPOINT_SIZE = 10;

template <typename... T>
constexpr std::array<int, MAX_TEST_CODEPOINT_SIZE> toArray(T... arg) {
  static_assert(sizeof...(T) <= MAX_TEST_CODEPOINT_SIZE);
  std::array<int, MAX_TEST_CODEPOINT_SIZE> ret = {arg...};
  return ret;
}

struct CodePointArray {
  std::array<int, MAX_TEST_CODEPOINT_SIZE> codePoints;
  unsigned int usedSize;

  template <typename... T>
  constexpr CodePointArray(int first, T &&...remain) // NOLINT
      : codePoints(toArray(first, std::forward<T>(remain)...)), usedSize(sizeof...(T) + 1) {}

  const int *begin() const { return this->codePoints.data(); }

  const int *end() const { return this->codePoints.data() + this->usedSize; }
};

struct PROPERTY_TEST_ENTRY {
  StringRef property;
  StringRef value;
  CodePointArray trueCodes;
  CodePointArray falseCodes;
};

// for error message
inline std::ostream &operator<<(std::ostream &stream, const PROPERTY_TEST_ENTRY &e) {
  if (e.property.empty()) {
    return stream << e.value.toString();
  }
  return stream << e.property.toString() << "=" << e.value.toString();
}

#define PROPERTY_NAME_TEST_ENTRY std::vector<std::pair<const char *, const char *>>

#include "./ucp_property_test.in"

struct PropertyTest : public ::testing::TestWithParam<PROPERTY_TEST_ENTRY> {
  static void doTest() {
    auto &entry = GetParam();
    auto property = ucp::parseProperty(entry.property, entry.value, nullptr);
    ASSERT_TRUE(property.hasValue());
    ASSERT_TRUE(entry.trueCodes.end() - entry.trueCodes.begin() > 0);
    for (int codePoint : entry.trueCodes) {
      auto out = format("%s, %s = 0x%04X", entry.property.toString().c_str(),
                        entry.value.toString().c_str(), codePoint);
      SCOPED_TRACE(out);
      {
        auto set = ucp::getPropertySet(property.unwrap());
        ASSERT_TRUE(set);
        ASSERT_TRUE(set.ref().contains(codePoint));
      }
      {
        CodePointSetBuilder builder;
        bool s = ucp::getPropertySet(property.unwrap(), ucp::BuilderOrSet(builder));
        ASSERT_TRUE(s);
        auto set = builder.build();
        ASSERT_TRUE(set);
        ASSERT_TRUE(set.ref().contains(codePoint));
      }
    }

    ASSERT_TRUE(entry.falseCodes.end() - entry.falseCodes.begin() > 0);
    for (int codePoint : entry.falseCodes) {
      auto out = format("%s, %s = 0x%04X", entry.property.toString().c_str(),
                        entry.value.toString().c_str(), codePoint);
      SCOPED_TRACE(out);
      {
        auto set = ucp::getPropertySet(property.unwrap());
        ASSERT_TRUE(set);
        ASSERT_FALSE(set.ref().contains(codePoint));
      }
      {
        CodePointSetBuilder builder;
        bool s = ucp::getPropertySet(property.unwrap(), ucp::BuilderOrSet(builder));
        ASSERT_TRUE(s);
        auto set = builder.build();
        ASSERT_TRUE(set);
        ASSERT_FALSE(set.ref().contains(codePoint));
      }
    }
  }
};

TEST_P(PropertyTest, base) { ASSERT_NO_FATAL_FAILURE(doTest()); }

INSTANTIATE_TEST_SUITE_P(PropertyTest, PropertyTest, ::testing::ValuesIn(property_test_table));

struct PropertyNameTest : public ::testing::TestWithParam<PROPERTY_NAME_TEST_ENTRY> {
  static void doTest() {
    auto &entries = GetParam();
    ASSERT_TRUE(!entries.empty());
    auto property = ucp::parseProperty(entries[0].first, entries[0].second, nullptr);
    ASSERT_TRUE(property.hasValue());
    for (auto &e : entries) {
      auto out = format("(%s, %s)", e.first, e.second);
      SCOPED_TRACE(out);
      auto other = ucp::parseProperty(e.first, e.second, nullptr);
      ASSERT_TRUE(other.hasValue());
      ASSERT_EQ(property.unwrap().getName(), other.unwrap().getName());
      ASSERT_EQ(property.unwrap().getValue(), other.unwrap().getValue());
    }
  }
};

TEST_P(PropertyNameTest, base) { ASSERT_NO_FATAL_FAILURE(doTest()); }

INSTANTIATE_TEST_SUITE_P(PropertyNameTest, PropertyNameTest,
                         ::testing::ValuesIn(property_name_test_table));

TEST(ESRegexClassTest, digit) {
  auto set = ucp::getPropertySet(ucp::Property::lone(ucp::Lone::ESRegexClassDigit));
  ASSERT_TRUE(set.ref().contains('0'));
  ASSERT_TRUE(set.ref().contains('1'));
  ASSERT_TRUE(set.ref().contains('2'));
  ASSERT_TRUE(set.ref().contains('3'));
  ASSERT_TRUE(set.ref().contains('4'));
  ASSERT_TRUE(set.ref().contains('5'));
  ASSERT_TRUE(set.ref().contains('6'));
  ASSERT_TRUE(set.ref().contains('7'));
  ASSERT_TRUE(set.ref().contains('8'));
  ASSERT_TRUE(set.ref().contains('9'));
  ASSERT_FALSE(set.ref().contains('A'));
  ASSERT_FALSE(set.ref().contains(0xFF10)); // ０
  ASSERT_FALSE(set.ref().contains(0xFF11)); // １
  ASSERT_FALSE(set.ref().contains(0xFF12));
  ASSERT_FALSE(set.ref().contains(0xFF13));
  ASSERT_FALSE(set.ref().contains(0xFF14));
  ASSERT_FALSE(set.ref().contains(0xFF15));
  ASSERT_FALSE(set.ref().contains(0xFF16));
  ASSERT_FALSE(set.ref().contains(0xFF17));
  ASSERT_FALSE(set.ref().contains(0xFF18));
  ASSERT_FALSE(set.ref().contains(0xFF19)); // ９
}

TEST(ESRegexClassTest, word) {
  auto set = ucp::getPropertySet(ucp::Property::lone(ucp::Lone::ESRegexClassWord));
  for (int i = 0; i < 10; i++) {
    int code = '0' + i;
    ASSERT_TRUE(set.ref().contains(code));
  }
  for (int i = 'a'; i <= 'z'; i++) {
    int lower = i;
    ASSERT_TRUE(set.ref().contains(lower));
    int upper = 'A' + (i - 'a');
    ASSERT_TRUE(set.ref().contains(upper));
  }
  ASSERT_TRUE(set.ref().contains('_'));
  ASSERT_FALSE(set.ref().contains(0xFF15));
  ASSERT_FALSE(set.ref().contains(0x3042));
  ASSERT_FALSE(set.ref().contains(0x0410));
}

TEST(ESRegexClassTest, space) {
  auto set = ucp::getPropertySet(ucp::Property::lone(ucp::Lone::ESRegexClassSpace));
  ASSERT_TRUE(set.ref().contains(' '));
  ASSERT_TRUE(set.ref().contains('\t'));
  ASSERT_TRUE(set.ref().contains('\r'));
  ASSERT_TRUE(set.ref().contains('\n'));
  ASSERT_TRUE(set.ref().contains('\f'));
  ASSERT_TRUE(set.ref().contains('\v'));
  ASSERT_TRUE(set.ref().contains(0x2028));
  ASSERT_TRUE(set.ref().contains(0x2029));
  ASSERT_TRUE(set.ref().contains(0xFEFF));
  ASSERT_TRUE(set.ref().contains(0x00A0));
  ASSERT_TRUE(set.ref().contains(0x1680));
  ASSERT_TRUE(set.ref().contains(0x2000));
  ASSERT_TRUE(set.ref().contains(0x2001));
  ASSERT_TRUE(set.ref().contains(0x2002));
  ASSERT_TRUE(set.ref().contains(0x2003));
  ASSERT_TRUE(set.ref().contains(0x2004));
  ASSERT_TRUE(set.ref().contains(0x2005));
  ASSERT_TRUE(set.ref().contains(0x2006));
  ASSERT_TRUE(set.ref().contains(0x2007));
  ASSERT_TRUE(set.ref().contains(0x2008));
  ASSERT_TRUE(set.ref().contains(0x2009));
  ASSERT_TRUE(set.ref().contains(0x200A));
  ASSERT_TRUE(set.ref().contains(0x202F));
  ASSERT_TRUE(set.ref().contains(0x205F));
  ASSERT_TRUE(set.ref().contains(0x3000));

  ASSERT_FALSE(set.ref().contains(0xFF15));
  ASSERT_FALSE(set.ref().contains(0x3042));
  ASSERT_FALSE(set.ref().contains(0x0410));
  ASSERT_FALSE(set.ref().contains(0x200C));
  ASSERT_FALSE(set.ref().contains(0x200D));
  ASSERT_FALSE(set.ref().contains(0x0085));
}

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}