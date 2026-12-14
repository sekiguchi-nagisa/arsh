/*
 * Copyright (C) 2025 Nagisa Sekiguchi
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "property.h"

#include "misc/codepoint_set.hpp"
#include "misc/enum_util.hpp"
#include "misc/flag_util.hpp"
#include "misc/format.hpp"
#include "misc/unicode.hpp"
#include "radix_tree.h"

namespace arsh::ucp {

#define PROPERTY_SET_RANGE BMPCodePointRange
#define PROPERTY_SET_RANGE_TABLE CodePointSetRef
#define PACKED(F, L) PackedNonBMPCodePointRange::pack(F, L)
#define PROPERTY_SET_RANGE_TABLE_OFFSET OffsetEntry

class OffsetEntry {
private:
  unsigned short offset_;
  unsigned short bmpSize_;
  unsigned int meta; // | 7bit (ascii size, up to 64) | 12bit (packed size) | 13bit (table size) |

public:
  /**
   *
   * @param offset
   * @param asciiSize
   * unlike bmpSize, packedSize, overlap bmp code point (only count first codepoints)
   *
   * [ { 0x0023, 0x0025 }, { 0x006A, 0x0080 }, { 0x0082, 0x00AA }]
   * => asciiSize: 2
   *
   * @param bmpSize
   * @param packedSize
   * @param tableSize
   */
  constexpr OffsetEntry(unsigned short offset, unsigned char asciiSize, unsigned short bmpSize,
                        unsigned short packedSize, unsigned short tableSize)
      : offset_(offset), bmpSize_(bmpSize), meta(concat(asciiSize, packedSize, tableSize)) {}

  unsigned short offset() const { return this->offset_; }

  unsigned char asciiSize() const { return static_cast<unsigned char>(this->meta >> 25u); }

  unsigned short bmpSize() const { return this->bmpSize_; }

  unsigned short packedSize() const {
    constexpr unsigned int MASK = (1u << 12u) - 1;
    return static_cast<unsigned short>((this->meta >> 13u) & MASK);
  }

  unsigned short tableSize() const {
    constexpr unsigned int MASK = (1u << 13u) - 1;
    return static_cast<unsigned short>(this->meta & MASK);
  }

private:
  static constexpr unsigned int concat(unsigned char asciiSize, unsigned short packedSize,
                                       unsigned short tableSize) {
    constexpr unsigned char ASCII_SIZE_MAX = (1u << 7u) - 1;
    constexpr unsigned short PACKED_SIZE_MAX = (1u << 12u) - 1;
    constexpr unsigned short TABLE_SIZE_MAX = (1u << 13u) - 1;

    if (asciiSize > ASCII_SIZE_MAX) {
      throw 34;
    }
    if (packedSize > PACKED_SIZE_MAX) {
      throw 56;
    }
    if (tableSize > TABLE_SIZE_MAX) {
      throw 78;
    }
    return (static_cast<unsigned int>(asciiSize) << 25u) |
           (static_cast<unsigned int>(packedSize) << 13u) | static_cast<unsigned int>(tableSize);
  }
};

// ==============================
// ==     General Category     ==
// ==============================

#include "ucp_general_category.in"

static constexpr const char *categoryNames[] = {
#define GEN_TABLE(E, S) S,
    EACH_UCP_GENERAL_CATEGORY(GEN_TABLE)
#undef GEN_TABLE
};

static auto initCategoryNameMap() {
  StrRefMap<Category> map;
  for (unsigned int i = 0; i < std::size(categoryNames); i++) {
    auto category = static_cast<Category>(i);
    splitByDelim(categoryNames[i], '|', [&map, category](StringRef ref, bool) {
      map.emplace(ref, category);
      return true;
    });
  }
  return map;
}

Optional<Category> parseCategory(const StringRef ref) {
  static const auto map = initCategoryNameMap();
  if (const auto iter = map.find(ref); iter != map.end()) {
    return iter->second;
  }
  return {};
}

static constexpr unsigned int categoryTableSize() {
  return std::size(category_set_table_offset_except_Cn);
}

static CodePointSetRef getCategoryTable(unsigned int index) {
  assert(index < categoryTableSize());
  const OffsetEntry &e = category_set_table_offset_except_Cn[index];
  return {e.asciiSize(), e.bmpSize(), e.packedSize(), category_set_table_except_Cn + e.offset(),
          e.tableSize()};
}

Optional<Category> getCategory(const int codePoint) {
  if (UnicodeUtil::isCodePoint(codePoint)) {
    for (unsigned int i = 0; i < categoryTableSize(); i++) {
      if (getCategoryTable(i).contains(codePoint)) {
        return static_cast<Category>(i);
      }
    }
    return Category::Cn;
  }
  return {};
}

static constexpr struct CategoryCombination {
  Category category;
  Category combination[7]; // Cn is sentinel
} categoryCombinations[] = {
    {Category::LC, {Category::Lu, Category::Ll, Category::Lt, Category::Cn}},
    {Category::L,
     {Category::Lu, Category::Ll, Category::Lt, Category::Lm, Category::Lo, Category::Cn}},
    {Category::M, {Category::Mn, Category::Mc, Category::Me, Category::Cn}},
    {Category::N, {Category::Nd, Category::Nl, Category::No, Category::Cn}},
    {Category::P,
     {Category::Pc, Category::Pd, Category::Ps, Category::Pe, Category::Pi, Category::Pf,
      Category::Po}},
    {Category::S, {Category::Sm, Category::Sc, Category::Sk, Category::So, Category::Cn}},
    {Category::Z, {Category::Zs, Category::Zl, Category::Zp, Category::Cn}},
};

static CategoryCombination lookupCategoryCombination(const Category category) {
  for (auto &e : categoryCombinations) {
    if (e.category == category) {
      return e;
    }
  }
  return {Category::Cn, {Category::Cn}}; // dummy
}

static bool getCategorySet(const Category category, BuilderOrSet out) {
  CodePointSet set;
  switch (category) {
#define GEN_CASE(E, S) case Category::E:
    EACH_UCP_GENERAL_CATEGORY_PRIME(GEN_CASE)
#undef GEN_CASE
    if (auto ref = getCategoryTable(toUnderlying(category)); out.isBuilder) {
      out.builder->add(ref);
    } else {
      *out.set = CodePointSet::borrow(ref);
    }
    return true;
  case Category::LC:
  case Category::L:
  case Category::M:
  case Category::N:
  case Category::P:
  case Category::S:
  case Category::Z: {
    CodePointSetBuilder builder;
    CodePointSetBuilder *b = &builder;
    if (out.isBuilder) {
      b = out.builder;
    }
    for (auto c : lookupCategoryCombination(category).combination) {
      if (unsigned int index = toUnderlying(c); index < categoryTableSize()) {
        b->add(getCategoryTable(index));
      } else {
        break; // sentinel
      }
    }
    if (!out.isBuilder) {
      *out.set = b->build();
    }
    return true;
  }
  case Category::Cn:
  case Category::C: {
    // build Cn
    CodePointSetBuilder builder;
    for (unsigned int i = 0; i < categoryTableSize(); i++) {
      builder.add(getCategoryTable(i));
    }
    builder.complement();

    if (category == Category::C) {
      for (auto c : {Category::Cc, Category::Cf, Category::Cs, Category::Co}) {
        builder.add(getCategoryTable(toUnderlying(c)));
      }
    }
    if (out.isBuilder) {
      out.builder->add(builder);
    } else {
      *out.set = builder.build();
    }
    return true;
  }
  }
  return false; // normally unreachable (for broken category)
}

// ====================
// ==     Script     ==
// ====================

#include "ucp_script.in"

static constexpr const char *scriptNames[] = {
#define GEN_TABLE(E, S) S,
    EACH_UCP_SCRIPT(GEN_TABLE)
#undef GEN_TABLE
};

static auto initScriptNameMap() {
  StrRefMap<Script> map;
  for (unsigned int i = 0; i < std::size(scriptNames); i++) {
    auto category = static_cast<Script>(i);
    splitByDelim(scriptNames[i], '|', [&map, category](StringRef ref, bool) {
      map.emplace(ref, category);
      return true;
    });
  }
  return map;
}

static constexpr unsigned int scriptTableSize() {
  return std::size(script_set_table_offset_except_Zzzz);
}

static CodePointSetRef getScriptTable(unsigned int index) {
  assert(index < scriptTableSize());
  const OffsetEntry &e = script_set_table_offset_except_Zzzz[index];
  return {e.asciiSize(), e.bmpSize(), e.packedSize(), script_set_table_except_Zzzz + e.offset(),
          e.tableSize()};
}

Optional<Script> getScript(const int codePoint) {
  if (UnicodeUtil::isCodePoint(codePoint)) {
    for (unsigned int i = 0; i < scriptTableSize(); i++) {
      if (getScriptTable(i).contains(codePoint)) {
        return static_cast<Script>(i);
      }
    }
    return Script::Zzzz;
  }
  return {};
}

Optional<Script> parseScript(const StringRef ref) {
  static const auto map = initScriptNameMap();
  if (const auto iter = map.find(ref); iter != map.end()) {
    return iter->second;
  }
  return {};
}

static bool getScriptSet(const Script script, BuilderOrSet out) {
  CodePointSet set;
  switch (script) {
#define GEN_CASE(E, S) case Script::E:
    EACH_UCP_SCRIPT_PRIME(GEN_CASE)
#undef GEN_CASE
    if (auto ref = getScriptTable(toUnderlying(script)); out.isBuilder) {
      out.builder->add(ref);
    } else {
      *out.set = CodePointSet::borrow(ref);
    }
    return true;
  case Script::Zzzz: {
    CodePointSetBuilder builder;
    for (unsigned int i = 0; i < scriptTableSize(); i++) {
      builder.add(getScriptTable(i));
    }
    builder.complement();
    if (out.isBuilder) {
      out.builder->add(builder);
    } else {
      *out.set = builder.build();
    }
    return true;
  }
  }
  return false; // normally unreachable (for a broken script)
}

static bool getScriptXSet(const Script script, BuilderOrSet out) {
  CodePointSetRef ref;
  switch (script) {
#define GEN_CASE(E, O, A, B, P, S)                                                                 \
  case Script::E:                                                                                  \
    ref = {A, B, P, scriptx_set_table + (O), S};                                                   \
    break;
    EACH_UCP_SCRIPT_EXTENSION(GEN_CASE)
#undef GEN_CASE
  default:
    break;
  }
  if (script == Script::Zyyy || script == Script::Zinh) { // Common, Inherited
    assert(ref.getSize());
    if (out.isBuilder) {
      out.builder->add(ref);
    } else {
      *out.set = CodePointSet::borrow(ref);
    }
    return true;
  }

  CodePointSetBuilder builder;
  if (ref.getSize()) {
    builder.add(ref);
  }
  if (getScriptSet(script, BuilderOrSet(builder))) {
    if (out.isBuilder) {
      out.builder->add(builder);
    } else {
      *out.set = builder.build();
    }
    return true;
  }
  return false;
}

// ===========================
// ==     Lone Property     ==
// ===========================

#include "ucp_lone.in"

static constexpr const char *loneNames[] = {
#define GEN_TABLE(E, S) S,
    EACH_UCP_LONE_PROPERTY_NAME(GEN_TABLE)
#undef GEN_TABLE
};

static auto initLoneNameMap() {
  StrRefMap<Lone> map;
  for (unsigned int i = UCP_LONE_PROPERTY_PRIME_INTERNAL_SIZE; i < UCP_LONE_PROPERTY_SIZE; i++) {
    auto category = static_cast<Lone>(i);
    const unsigned int index = i - UCP_LONE_PROPERTY_PRIME_INTERNAL_SIZE;
    splitByDelim(loneNames[index], '|', [&map, category](StringRef ref, bool) {
      map.emplace(ref, category);
      return true;
    });
  }
  return map;
}

constexpr unsigned int primeLoneTableSize() { return std::size(lone_set_prime_table_offset); }

static CodePointSetRef getLonePrimeTable(unsigned int index) {
  assert(index < primeLoneTableSize());
  const OffsetEntry &e = lone_set_prime_table_offset[index];
  return {e.asciiSize(), e.bmpSize(), e.packedSize(), lone_set_prime_table + e.offset(),
          e.tableSize()};
}

static Optional<Lone> parseLone(const StringRef ref) {
  static const auto map = initLoneNameMap();
  if (const auto iter = map.find(ref); iter != map.end()) {
    return iter->second;
  }
  return {};
}

static bool getLoneSet(const Lone lone, BuilderOrSet out) {
  switch (lone) {
#define GEN_CASE(E) case Lone::E:
    EACH_UCP_LONE_PROPERTY_PRIME_INTERNAL(GEN_CASE)
    EACH_UCP_LONE_PROPERTY_PRIME(GEN_CASE)
#undef GEN_CASE
    if (auto ref = getLonePrimeTable(toUnderlying(lone)); out.isBuilder) {
      out.builder->add(ref);
    } else {
      *out.set = CodePointSet::borrow(ref);
    }
    return true;
  case Lone::Alphabetic: {
    // Generated from: Lowercase + Uppercase + Lt + Lm + Lo + Nl + Other_Alphabetic
    CodePointSetBuilder builder;
    constexpr Property combs[] = {
        Property::lone(Lone::Lowercase),        Property::lone(Lone::Uppercase),
        Property::category(Category::Lt),       Property::category(Category::Lm),
        Property::category(Category::Lo),       Property::category(Category::Nl),
        Property::lone(Lone::Other_Alphabetic),
    };
    for (auto &p : combs) {
      getPropertySet(p, BuilderOrSet(builder));
    }
    if (out.isBuilder) {
      out.builder->add(builder);
    } else {
      *out.set = builder.build();
    }
    return true;
  }
  case Lone::Assigned: {
    /*
     * \P{Cn}
     * --> !(Cn)
     */
    CodePointSetBuilder builder;
    getPropertySet(Property::category(Category::Cn), BuilderOrSet(builder));
    builder.complement();
    if (out.isBuilder) {
      out.builder->add(builder);
    } else {
      *out.set = builder.build();
    }
    return true;
  }
  case Lone::Case_Ignorable: {
    /*
     * Generated from:
     *    Mn + Me + Cf + Lm + Sk
     *    + Word_Break=MidLetter + Word_Break=MidNumLet + Word_Break=Single_Quote
     */
    CodePointSetBuilder builder;
    constexpr Property combs[] = {
        Property::category(Category::Mn), Property::category(Category::Me),
        Property::category(Category::Cf), Property::category(Category::Lm),
        Property::category(Category::Sk), Property::lone(Lone::MidLetter),
        Property::lone(Lone::MidNumLet),  Property::lone(Lone::Single_Quote),
    };
    for (auto &p : combs) {
      getPropertySet(p, BuilderOrSet(builder));
    }
    if (out.isBuilder) {
      out.builder->add(builder);
    } else {
      *out.set = builder.build();
    }
    return true;
  }
  case Lone::Cased: {
    // Generated from: Lowercase + Uppercase + Lt
    CodePointSetBuilder builder;
    constexpr Property combs[] = {
        Property::lone(Lone::Lowercase),
        Property::lone(Lone::Uppercase),
        Property::category(Category::Lt),
    };
    for (auto &p : combs) {
      getPropertySet(p, BuilderOrSet(builder));
    }
    if (out.isBuilder) {
      out.builder->add(builder);
    } else {
      *out.set = builder.build();
    }
    return true;
  }
  case Lone::Default_Ignorable_Code_Point: {
    /*
     * Generated from:
     *    Other_Default_Ignorable_Code_Point + Cf (Format characters)
     *    + Variation_Selector - White_Space - FFF9..FFFB (Interlinear annotation format characters)
     *    - 13430..1343F (Egyptian hieroglyph format characters) - Prepended_Concatenation_Mark
     * (Exceptional format characters that should be visible)
     */
    CodePointSetBuilder builder;
    constexpr Property combs[] = {
        Property::lone(Lone::Other_Default_Ignorable_Code_Point),
        Property::category(Category::Cf),
        Property::lone(Lone::Variation_Selector),
    };
    for (auto &p : combs) {
      getPropertySet(p, BuilderOrSet(builder));
    }
    builder.sub(getPropertySet(Property::lone(Lone::White_Space)).ref());
    {
      CodePointSetBuilder tmp;
      tmp.addRange(0xFFF9, 0xFFFB);
      builder.sub(tmp);
      tmp.clear();
      tmp.addRange(0x13430, 0x1343F);
      builder.sub(tmp);
    }
    builder.sub(getPropertySet(Property::lone(Lone::Prepended_Concatenation_Mark)).ref());

    if (out.isBuilder) {
      out.builder->add(builder);
    } else {
      *out.set = builder.build();
    }
    return true;
  }
  case Lone::Grapheme_Base: {
    /**
     * Generated from: [0..10FFFF] - Cc - Cf - Cs - Co - Cn - Zl - Zp - Grapheme_Extend
     * --> !(Cc + Cf + Cs + Co + Cn + Zl + Zp + Grapheme_Extend)
     * --> !(C + Zl + Zp + Grapheme_Extend)
     */
    CodePointSetBuilder builder;
    constexpr Property combs[] = {
        Property::category(Category::C),
        Property::category(Category::Zl),
        Property::category(Category::Zp),
        Property::lone(Lone::Grapheme_Extend),
    };
    for (auto &p : combs) {
      getPropertySet(p, BuilderOrSet(builder));
    }
    builder.complement();
    if (out.isBuilder) {
      out.builder->add(builder);
    } else {
      *out.set = builder.build();
    }
    return true;
  }
  case Lone::Grapheme_Extend: {
    // Generated from: Me + Mn + Other_Grapheme_Extend
    CodePointSetBuilder builder;
    constexpr Property combs[] = {
        Property::category(Category::Me),
        Property::category(Category::Mn),
        Property::lone(Lone::Other_Grapheme_Extend),
    };
    for (auto &p : combs) {
      getPropertySet(p, BuilderOrSet(builder));
    }
    if (out.isBuilder) {
      out.builder->add(builder);
    } else {
      *out.set = builder.build();
    }
    return true;
  }
  case Lone::ID_Continue: {
    /*
     * Generated from:
     * [\p{ID_Start}\p{Mn}\p{Mc}\p{Nd}\p{Pc}\p{Other_ID_Continue}-\p{Pattern_Syntax}-\p{Pattern_White_Space}]
     * --> ID_Start + Mn + Mc + Nd + Pc + Other_ID_Continue
     *     - Pattern_Syntax - Pattern_White_Space
     *
     */
    CodePointSetBuilder builder;
    constexpr Property combs[] = {
        Property::lone(Lone::ID_Start),   Property::category(Category::Mn),
        Property::category(Category::Mc), Property::category(Category::Nd),
        Property::category(Category::Pc), Property::lone(Lone::Other_ID_Continue),
    };
    for (auto &p : combs) {
      getPropertySet(p, BuilderOrSet(builder));
    }
    builder.sub(getPropertySet(Property::lone(Lone::Pattern_Syntax)).ref());
    builder.sub(getPropertySet(Property::lone(Lone::Pattern_White_Space)).ref());
    if (out.isBuilder) {
      out.builder->add(builder);
    } else {
      *out.set = builder.build();
    }
    return true;
  }
  case Lone::ID_Start: {
    /*
     * Generated from: [\p{L}\p{Nl}\p{Other_ID_Start}-\p{Pattern_Syntax}-\p{Pattern_White_Space}]
     * --> L + Nl + Other_ID_Start - Pattern_Syntax - Pattern_White_Space
     */
    CodePointSetBuilder builder;
    constexpr Property combs[] = {
        Property::category(Category::L),
        Property::category(Category::Nl),
        Property::lone(Lone::Other_ID_Start),
    };
    for (auto &p : combs) {
      getPropertySet(p, BuilderOrSet(builder));
    }
    builder.sub(getPropertySet(Property::lone(Lone::Pattern_Syntax)).ref());
    builder.sub(getPropertySet(Property::lone(Lone::Pattern_White_Space)).ref());
    if (out.isBuilder) {
      out.builder->add(builder);
    } else {
      *out.set = builder.build();
    }
    return true;
  }
  case Lone::Lowercase: {
    // Generated from: Ll + Other_Lowercase
    CodePointSetBuilder builder;
    getPropertySet(Property::category(Category::Ll), BuilderOrSet(builder));
    getPropertySet(Property::lone(Lone::Other_Lowercase), BuilderOrSet(builder));
    if (out.isBuilder) {
      out.builder->add(builder);
    } else {
      *out.set = builder.build();
    }
    return true;
  }
  case Lone::Math: {
    // Generated from: Sm + Other_Math
    CodePointSetBuilder builder;
    getPropertySet(Property::category(Category::Sm), BuilderOrSet(builder));
    getPropertySet(Property::lone(Lone::Other_Math), BuilderOrSet(builder));
    if (out.isBuilder) {
      out.builder->add(builder);
    } else {
      *out.set = builder.build();
    }
    return true;
  }
  case Lone::Uppercase: {
    // Generated from: Lu + Other_Uppercase
    CodePointSetBuilder builder;
    getPropertySet(Property::category(Category::Lu), BuilderOrSet(builder));
    getPropertySet(Property::lone(Lone::Other_Uppercase), BuilderOrSet(builder));
    if (out.isBuilder) {
      out.builder->add(builder);
    } else {
      *out.set = builder.build();
    }
    return true;
  }
  case Lone::XID_Continue: {
    CodePointSetBuilder builder;
    getPropertySet(Property::lone(Lone::ID_Continue), BuilderOrSet(builder));
    builder.sub(getPropertySet(Property::lone(Lone::XID_Continue_Delta)).ref());
    if (out.isBuilder) {
      out.builder->add(builder);
    } else {
      *out.set = builder.build();
    }
    return true;
  }
  case Lone::XID_Start: {
    CodePointSetBuilder builder;
    getPropertySet(Property::lone(Lone::ID_Start), BuilderOrSet(builder));
    builder.sub(getPropertySet(Property::lone(Lone::XID_Start_Delta)).ref());
    if (out.isBuilder) {
      out.builder->add(builder);
    } else {
      *out.set = builder.build();
    }
    return true;
  }
  }
  return false; // normally unreachable (for a broken lone property)
}

StringRef Property::toStringValue(const bool longName) const {
  StringRef nameEntry;
  unsigned int limit = 0;
  switch (this->getName()) {
  case Name::General_Category:
    if (this->value < std::size(categoryNames)) {
      nameEntry = categoryNames[this->value];
    }
    limit = longName ? 2 : 1;
    break;
  case Name::Script:
  case Name::Script_Extensions:
    if (this->value < std::size(scriptNames)) {
      nameEntry = scriptNames[this->value];
    }
    limit = longName ? 2 : 1;
    break;
  case Name::Lone:
    if (this->value >= UCP_LONE_PROPERTY_PRIME_INTERNAL_SIZE &&
        this->value < UCP_LONE_PROPERTY_SIZE) {
      nameEntry = loneNames[this->value - UCP_LONE_PROPERTY_PRIME_INTERNAL_SIZE];
    }
    limit = longName ? 1 : 2;
    break;
  }
  StringRef ret;
  unsigned int count = 0;
  splitByDelim(nameEntry, '|', [&count, &limit, &ret](StringRef ref, bool) {
    ret = ref;
    return ++count < limit;
  });
  if (count == limit) {
    return ret;
  }
  return "";
}

static StrRefMap<Property::Name> initPropertyNameMap() {
  static constexpr struct {
    const char *name;
    Property::Name p;
  } table[] = {
      {"General_Category", Property::Name::General_Category},
      {"gc", Property::Name::General_Category},
      {"Script", Property::Name::Script},
      {"sc", Property::Name::Script},
      {"Script_Extensions", Property::Name::Script_Extensions},
      {"scx", Property::Name::Script_Extensions},
  };
  StrRefMap<Property::Name> map;
  for (auto [name, p] : table) {
    map.emplace(name, p);
  }
  return map;
}

Optional<Property> parseProperty(StringRef name, StringRef value, std::string *err) {
  static const auto propertyNames = initPropertyNameMap();
  // resolve property name
  Property::Name prefix;
  if (name.empty()) {
    prefix = Property::Name::Lone; // Lone or General Category
  } else if (auto iter = propertyNames.find(name); iter != propertyNames.end()) {
    prefix = iter->second;
  } else {
    if (err) {
      *err += "unrecognized property name: ";
      *err += name;
    }
    return {};
  }

  // resolve property value
  switch (prefix) {
  case Property::Name::General_Category:
    if (auto ret = parseCategory(value); ret.hasValue()) {
      return Property::category(ret.unwrap());
    }
    break;
  case Property::Name::Script:
  case Property::Name::Script_Extensions:
    if (auto ret = parseScript(value); ret.hasValue()) {
      return Property(prefix, toUnderlying(ret.unwrap()));
    }
    break;
  case Property::Name::Lone:
    if (auto ret = parseCategory(value); ret.hasValue()) {
      return Property::category(ret.unwrap());
    }
    if (auto ret = parseLone(value); ret.hasValue()) {
      return Property::lone(ret.unwrap());
    }
    break;
  }
  if (err) {
    *err += "unrecognized property value: ";
    *err += value;
  }
  return {};
}

bool getPropertySet(const Property property, BuilderOrSet out) {
  switch (property.getName()) {
  case Property::Name::General_Category:
    return getCategorySet(static_cast<Category>(property.getValue()), out);
  case Property::Name::Script:
    return getScriptSet(static_cast<Script>(property.getValue()), out);
  case Property::Name::Script_Extensions:
    return getScriptXSet(static_cast<Script>(property.getValue()), out);
  case Property::Name::Lone:
    return getLoneSet(static_cast<Lone>(property.getValue()), out);
  }
  return false;
}

bool hasPrimeLoneProperty(int codePoint, Lone lone) {
  if (const unsigned int v = toUnderlying(lone); v < primeLoneTableSize()) {
    auto set = getPropertySet(Property(Property::Name::Lone, v));
    return set.ref().contains(codePoint);
  }
  return false;
}

static StrRefMap<RGIEmojiSeq> initEmojiNameMap() {
  static constexpr RGIEmojiSeq table[] = {
#define GEN_TABLE(E, B) RGIEmojiSeq::E,
      EACH_RGI_EMOJI_SEQ(GEN_TABLE)
#undef GEN_TABLE
  };
  StrRefMap<RGIEmojiSeq> propertyNames;
  for (auto &seq : table) {
    propertyNames.emplace(toString(seq), seq);
  }
  return propertyNames;
}

Optional<RGIEmojiSeq> parseEmojiProperty(StringRef ref) {
  static const auto propertyNames = initEmojiNameMap();
  if (const auto iter = propertyNames.find(ref); iter != propertyNames.end()) {
    return iter->second;
  }
  return {};
}

const char *toString(RGIEmojiSeq p) {
  switch (p) {
#define GEN_CASE(E, B)                                                                             \
  case RGIEmojiSeq::E:                                                                             \
    return #E;
    EACH_RGI_EMOJI_SEQ(GEN_CASE)
#undef GEN_CASE
  default:
    break;
  }
  return "";
}

#include <packed_emoji_trie.h>

PackedRadixTree getEmojiTrie() {
  return {max_packed_emoji_code_point_count, packed_emoji_radix_tree_table,
          std::size(packed_emoji_radix_tree_table)};
}

RGIEmojiSeq getEmojiProperty(StringRef ref) {
  if (auto p = static_cast<RGIEmojiSeq>(getEmojiTrie().find(ref));
      !hasFlag(p, RGIEmojiSeq::CASE_IGNORE)) {
    return p;
  }
  return RGIEmojiSeq::None;
}

} // namespace arsh::ucp