/*
 * Copyright (C) 2026 Nagisa Sekiguchi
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

#ifndef ARSH_REGEX_MATCHER_H
#define ARSH_REGEX_MATCHER_H

#include "input.h"
#include "instruction.h"
#include "misc/codepoint_set.hpp"
#include "misc/flag_util.hpp"
#include "unicode/case_fold.h"
#include "unicode/property.h"
#include "unicode/radix_tree.h"

namespace arsh::regex {

inline bool isLineTerminator(int codePoint) {
  return codePoint == '\n' || codePoint == '\r' || codePoint == 0x2028 || codePoint == 0x2029;
}

inline bool isWord(int codePoint) {
  return (codePoint >= 'A' && codePoint <= 'Z') || (codePoint >= 'a' && codePoint <= 'z') ||
         (codePoint >= '0' && codePoint <= '9') || codePoint == '_';
}

inline bool isExtendWord(int codePoint) {
  return ucp::hasPrimeLoneProperty(codePoint, ucp::Lone::ESRegexClassExtendWord);
}

class AsciiSet {
private:
  uint64_t sets[2]{};

public:
  static constexpr int MIN = 0;
  static constexpr int MAX = 127;

  AsciiSet() = default;

  AsciiSet(uint64_t first, uint64_t second) : sets{first, second} {}

  void add(int codePoint) {
    if (codePoint <= MAX && codePoint >= MIN) {
      setFlag(this->sets[static_cast<unsigned int>(codePoint) / 64],
              static_cast<uint64_t>(1) << (static_cast<unsigned int>(codePoint) % 64));
    }
  }

  bool contains(int codePoint) const {
    if (codePoint <= MAX && codePoint >= MIN) {
      return hasFlag(this->sets[static_cast<unsigned int>(codePoint) / 64],
                     static_cast<uint64_t>(1) << (static_cast<unsigned int>(codePoint) % 64));
    }
    return false;
  }

  const auto &underlying() const { return this->sets; }
};

enum class MatcherType : unsigned char {
  ASCII,
  OWNED_CODE_POINT_SET,
  BORROWED_CODE_POINT_SET,
  RADIX_TREE,
  STRING,
};

class Matcher {
private:
  static_assert(sizeof(MatcherType) == sizeof(uint8_t));

  static_assert(toUnderlying(MatcherType::ASCII) == 0);

  /**
   * | 56bit (data) | 8bit (MatcherType)
   *
   * if MatcherType is ASCII
   * | 56bit (bitset, 8~63 code point) | 8bit (MatcherType=ASCII)
   *
   * if MatcherType is *_CODE_POINT_SET
   * | 7bit (ascii size) | 16bit (bmpSize) | 12bit (packedBmpSize)
   * | 21bit (size) | 8bit (MatcherType=*_CODE_POINT_SET)
   *
   * if MatcherType is RADIX_TREE
   * | 32bit (size) | 16bit (longestStringSize) | 8bit (dummy) | 8bit (MatcherType=RADIX_TREE)
   *
   * if MatcherType is STRING
   * | 32bit (size) | 24bit (dummy) | 8bit (MatcherType=STRING)
   */
  uint64_t first;
  union {
    uint64_t second;        // if MatcherType is ASCII
    BMPCodePointRange *ptr; // if MatcherType is OWNED_CODE_POINT_SET or BORROWED_CODE_POINT_SET
    uint8_t *radix;         // if MatcherType is RADIX_TREE
    char *str;              // if MatcherType is STRING
  };

public:
  static constexpr bool withinAsciiSet(const int codePoint) {
    return codePoint >= 8 && codePoint <= 127;
  }

  explicit Matcher(CodePointSet &&set) noexcept {
    const bool owned = set.isOwned();
    this->first = static_cast<uint64_t>(set.getAsciiSize()) << 57u;
    this->first |= static_cast<uint64_t>(set.getBMPSize()) << 41u;
    this->first |= static_cast<uint64_t>(set.getPackedNonBMPSize()) << 29u;
    this->first |= static_cast<uint64_t>(set.getSize()) << 8u;
    this->first |= toUnderlying(owned ? MatcherType::OWNED_CODE_POINT_SET
                                      : MatcherType::BORROWED_CODE_POINT_SET);
    this->ptr = std::move(set).take();
  }

  /**
   * always ignore codepoint 0-7
   * @param set
   */
  explicit Matcher(AsciiSet set) noexcept {
    this->first = set.underlying()[0];
    this->first &= ~static_cast<uint64_t>(0xFFu); // always ignore the first 8bit
    this->first |= toUnderlying(MatcherType::ASCII);
    this->second = set.underlying()[1];
  }

  Matcher(FlexBuffer<uint8_t> &&radixBuf, unsigned short longestStringSize) noexcept {
    this->first = static_cast<uint64_t>(radixBuf.size()) << 32u;
    this->first |= static_cast<uint64_t>(longestStringSize) << 16u;
    this->first |= toUnderlying(MatcherType::RADIX_TREE);
    this->radix = std::move(radixBuf).take();
  }

  explicit Matcher(ByteBuffer &&buf) noexcept {
    this->first = static_cast<uint64_t>(buf.size()) << 32u;
    this->first |= toUnderlying(MatcherType::STRING);
    this->str = std::move(buf).take();
  }

  Matcher(Matcher &&o) noexcept : first(o.first) {
    if (o.type() == MatcherType::ASCII) {
      this->second = o.second;
    } else if (o.type() == MatcherType::RADIX_TREE) {
      this->radix = o.radix;
    } else if (o.type() == MatcherType::STRING) {
      this->str = o.str;
    } else {
      this->ptr = o.ptr;
    }
    o.first = 0;
  }

  ~Matcher() {
    if (type() == MatcherType::OWNED_CODE_POINT_SET) {
      free(this->ptr);
    } else if (type() == MatcherType::RADIX_TREE) {
      free(this->radix);
    } else if (type() == MatcherType::STRING) {
      free(this->str);
    }
  }

  Matcher &operator=(Matcher &&o) noexcept {
    if (this != std::addressof(o)) {
      this->~Matcher();
      new (this) Matcher(std::move(o));
    }
    return *this;
  }

  MatcherType type() const { return static_cast<MatcherType>(this->first & 0xFFu); }

  CodePointSetRef asCodePointSetRef() const {
    return {this->getAsciiSize(), this->getBMPSize(), this->getPackedBMPSize(), this->ptr,
            this->getSize()};
  }

  AsciiSet asAsciiSet() const { return {this->first, this->second}; }

  bool contains(const int codePoint) const {
    if (type() == MatcherType::ASCII) {
      return this->asAsciiSet().contains(codePoint);
    }
    return this->asCodePointSetRef().contains(codePoint);
  }

  PackedRadixTree asRadixTree() const {
    return {this->getLongestStringSize(), this->radix, this->getRadixSize()};
  }

  StringRef asStrRef() const { return {this->str, static_cast<size_t>(this->getRadixSize())}; }

private:
  // for CodePointSetRef
  unsigned char getAsciiSize() const { return static_cast<unsigned char>(this->first >> 57u); }

  unsigned short getBMPSize() const {
    constexpr uint64_t MASK = (1u << 16u) - 1;
    return static_cast<unsigned short>((this->first >> 41u) & MASK);
  }

  unsigned short getPackedBMPSize() const {
    constexpr uint64_t MASK = (1u << 12u) - 1;
    return static_cast<unsigned short>((this->first >> 29u) & MASK);
  }

  unsigned int getSize() const {
    constexpr uint64_t MASK = (1u << 21u) - 1;
    return static_cast<unsigned int>((this->first >> 8u) & MASK);
  }

  // for PackedRadixTree
  unsigned short getLongestStringSize() const {
    return static_cast<unsigned short>((this->first >> 16u) & 0xFFFFu);
  }

  unsigned int getRadixSize() const { return static_cast<unsigned int>(this->first >> 32u); }
};

template <typename T>
bool matchChar(const T &ins, Input &input, const Matcher *matchers); // NOLINT

template <>
inline bool matchChar(const AnyIns &, Input &input, const Matcher *) {
  if (input.available()) {
    input.consumeForward();
    return true;
  }
  return false;
}

template <>
inline bool matchChar(const AnyExceptNLIns &, Input &input, const Matcher *) {
  if (input.available()) {
    const int codePoint = input.consumeForward();
    return !isLineTerminator(codePoint);
  }
  return false;
}

template <>
inline bool matchChar(const LBAnyIns &ins, Input &input, const Matcher *) {
  if (input.availableBackward()) {
    const int codePoint = input.consumeBackward();
    return ins.dotAll || !isLineTerminator(codePoint);
  }
  return false;
}

template <>
inline bool matchChar(const CharIns &ins, Input &input, const Matcher *) {
  return input.available() && input.consumeForward() == ins.getCodePoint();
}

template <>
inline bool matchChar(const ICharIns &ins, Input &input, const Matcher *) {
  return input.available() && doSimpleCaseFolding(input.consumeForward()) == ins.getCodePoint();
}

template <>
inline bool matchChar(const LBCharIns &ins, Input &input, const Matcher *) {
  if (input.availableBackward()) {
    int codePoint = input.consumeBackward();
    if (ins.ignoreCase) {
      codePoint = doSimpleCaseFolding(codePoint);
    }
    return codePoint == ins.getCodePoint();
  }
  return false;
}

template <>
inline bool matchChar(const CharSetIns &ins, Input &input, const Matcher *matchers) {
  if (input.available()) {
    /**
     * contain==true, invert==true => false
     * contain==true, invert==false => true
     * contain==false, invert==true => true
     * contain==false, invert==false => false
     */
    return matchers[ins.getMatcherIndex()].contains(input.consumeForward()) != ins.invert;
  }
  return false;
}

template <>
inline bool matchChar(const ICharSetIns &ins, Input &input, const Matcher *matchers) {
  if (input.available()) {
    const int codePoint = input.consumeForward();
    return matchers[ins.getMatcherIndex()].contains(doSimpleCaseFolding(codePoint)) != ins.invert;
  }
  return false;
}

template <>
inline bool matchChar(const LBCharSetIns &ins, Input &input, const Matcher *matchers) {
  if (input.availableBackward()) {
    int codePoint = input.consumeBackward();
    if (ins.ignoreCase) {
      codePoint = doSimpleCaseFolding(codePoint);
    }
    return matchers[ins.getMatcherIndex()].contains(codePoint) != ins.invert;
  }
  return false;
}

} // namespace arsh::regex

#endif // ARSH_REGEX_MATCHER_H
