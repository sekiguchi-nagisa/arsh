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

#ifndef MISC_LIB_CODEPOINT_SET_H
#define MISC_LIB_CODEPOINT_SET_H

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <type_traits>

#include "array_ref.hpp"
#include "buffer.hpp"
#include "noncopyable.h"

BEGIN_MISC_LIB_NAMESPACE_DECL

class BMPCodePointRange {
private:
  /**
   * BMP code point range (inclusive, inclusive)
   */
  uint32_t value;

public:
  constexpr BMPCodePointRange(uint16_t first, uint16_t last)
      : value(static_cast<uint32_t>(first) << 16u | static_cast<uint32_t>(last)) {}

  /**
   * unsage api. normally unused
   * @param value
   */
  constexpr BMPCodePointRange(uint32_t value) : value(value) {} // NOLINT

  uint16_t firstBMP() const { return static_cast<uint16_t>(this->value >> 16u); }

  uint16_t lastBMP() const { return static_cast<uint16_t>(this->value & 0xFFFFu); }

  uint32_t underlying() const { return this->value; }

  struct SearchComp {
    bool operator()(const BMPCodePointRange &x, uint16_t y) const { return x.lastBMP() < y; }

    bool operator()(uint16_t x, const BMPCodePointRange &y) const { return x < y.firstBMP(); }
  };
};

class NonBMPCodePointRange : public BMPCodePointRange {
private:
  BMPCodePointRange next;

public:
  constexpr NonBMPCodePointRange(int first, int last) : BMPCodePointRange(first), next(last) {}

  int firstNonBMP() const { return static_cast<int>(this->underlying()); }

  int lastNonBMP() const { return static_cast<int>(this->next.underlying()); }

  struct SearchComp {
    bool operator()(const NonBMPCodePointRange &x, int y) const { return x.lastNonBMP() < y; }

    bool operator()(int x, const NonBMPCodePointRange &y) const { return x < y.firstNonBMP(); }
  };
};

class PackedNonBMPCodePointRange : public BMPCodePointRange {
public:
  /**
   *
   * @param first
   * @param size must be less than 2048 (1<<11)
   */
  constexpr PackedNonBMPCodePointRange(int first, unsigned int size)
      : BMPCodePointRange(static_cast<uint32_t>(first) | (size << 21u)) {}

  static constexpr auto pack(int first, int last) {
    if (first <= last && (last - first) < (1 << 11)) {
      return PackedNonBMPCodePointRange(first, static_cast<unsigned int>(last - first));
    }
    throw 23;
  }

  int firstNonBMP() const { return static_cast<int>(this->underlying() & 0x1FFFFFu); }

  int lastNonBMP() const {
    return this->firstNonBMP() + static_cast<int>(this->underlying() >> 21u);
  }

  struct SearchComp {
    bool operator()(const PackedNonBMPCodePointRange &x, int y) const { return x.lastNonBMP() < y; }

    bool operator()(int x, const PackedNonBMPCodePointRange &y) const {
      return x < y.firstNonBMP();
    }
  };
};

class CodePointSetRef {
private:
  static_assert(sizeof(BMPCodePointRange) == sizeof(uint32_t));
  static_assert(sizeof(NonBMPCodePointRange) == sizeof(uint32_t) * 2);
  static_assert(sizeof(PackedNonBMPCodePointRange) == sizeof(uint32_t));
  static_assert(alignof(BMPCodePointRange) == alignof(NonBMPCodePointRange));
  static_assert(alignof(BMPCodePointRange) == alignof(PackedNonBMPCodePointRange));
  static_assert(std::is_trivially_destructible_v<BMPCodePointRange>);
  static_assert(std::is_trivially_destructible_v<NonBMPCodePointRange>);
  static_assert(std::is_trivially_destructible_v<PackedNonBMPCodePointRange>);

  const BMPCodePointRange *ptr{nullptr};
  unsigned short bmpSize{0};
  unsigned short packedNonBmpSize{0}; // up to 12bit
  unsigned int sizeWithMeta{0}; // | 8bit (ascii size, up to 7bit) | 24bit (size, up to 21bit) |

public:
  constexpr CodePointSetRef() = default;

  constexpr CodePointSetRef(unsigned char asciiSize, unsigned short bmpSize,
                            unsigned short packedSize, const BMPCodePointRange *ptr,
                            unsigned int size)
      : ptr(ptr), bmpSize(bmpSize), packedNonBmpSize(packedSize),
        sizeWithMeta(size | (static_cast<unsigned int>(asciiSize) << 24u)) {}

  explicit operator bool() const { return this->getSize() > 0; }

  const BMPCodePointRange *getPtr() const { return this->ptr; }

  unsigned char getAsciiSize() const {
    return static_cast<unsigned char>(this->sizeWithMeta >> 24u);
  }

  unsigned short getBMPSize() const { return this->bmpSize; }

  unsigned short getPackedNonBMPSize() const { return this->packedNonBmpSize; }

  unsigned int getSize() const {
    constexpr unsigned int MASK = (1u << 24u) - 1;
    return this->sizeWithMeta & MASK;
  }

  ArrayRef<BMPCodePointRange> getBMPRanges() const { return {this->ptr, this->bmpSize}; }

  ArrayRef<PackedNonBMPCodePointRange> getPackedNonBMPRanges() const {
    auto *remain = static_cast<const PackedNonBMPCodePointRange *>(this->ptr + this->bmpSize);
    return {remain, this->packedNonBmpSize};
  }

  ArrayRef<NonBMPCodePointRange> getNonBMPRanges() const {
    assert(this->bmpSize + this->packedNonBmpSize <= this->getSize());
    assert((this->getSize() - this->bmpSize - this->packedNonBmpSize) % 2 == 0);
    unsigned int remainSize = (this->getSize() - this->bmpSize - this->packedNonBmpSize) / 2;
    auto *remain = static_cast<const NonBMPCodePointRange *>(this->ptr + this->bmpSize +
                                                             this->packedNonBmpSize);
    return {remain, remainSize};
  }

  bool contains(const int codePoint) const {
    if (codePoint < 0) {
      return false;
    }
    if (codePoint <= UINT16_MAX) {
      const auto ranges = this->getBMPRanges();
      if (ranges.empty() || codePoint < ranges[0].firstBMP() ||
          codePoint > ranges[ranges.size() - 1].lastBMP()) {
        return false;
      }
      auto begin = ranges.begin();
      auto end = ranges.end();
      if (const auto asciiSize = this->getAsciiSize(); codePoint < 128) { // for ascii
        end = begin + asciiSize;
      } else if (asciiSize) {
        /**
         * skip ascii range (unlike bmpSize, asciiSize is overlapped with bmp range)
         */
        begin += asciiSize - 1;
      }
      return std::binary_search(begin, end, static_cast<uint16_t>(codePoint),
                                BMPCodePointRange::SearchComp());
    }
    if (this->packedNonBmpSize) {
      auto packedRanges = this->getPackedNonBMPRanges();
      if (std::binary_search(packedRanges.begin(), packedRanges.end(), codePoint,
                             PackedNonBMPCodePointRange::SearchComp())) {
        return true;
      }
    }
    const auto ranges = this->getNonBMPRanges();
    if (ranges.empty() || codePoint < ranges[0].firstNonBMP() ||
        codePoint > ranges[ranges.size() - 1].lastNonBMP()) {
      return false;
    }
    return std::binary_search(ranges.begin(), ranges.end(), codePoint,
                              NonBMPCodePointRange::SearchComp());
  }
};

class CodePointSet {
private:
  BMPCodePointRange *ptr{nullptr};
  unsigned short bmpSize{0};
  unsigned short packedNonBmpSize{0}; // up to 12bit

  /*
   * | 1bit (1:owned, 0:borrowed) | 7bit (ascii size, up to 64) | 24bit (set size, up to 21bit) |
   */
  unsigned int sizeWithMeta{0};

  CodePointSet(unsigned char asciiSize, unsigned short bmpSize, unsigned short packedSize,
               BMPCodePointRange *ptr, unsigned int size, bool borrowed)
      : ptr(ptr), bmpSize(bmpSize), packedNonBmpSize(packedSize),
        sizeWithMeta(size | ((borrowed ? 0u : 1u) << 31u) |
                     (static_cast<unsigned int>(asciiSize) << 24u)) {
    assert(asciiSize <= 64);
    assert(packedSize <= ((1u << 12u) - 1));
    assert(size <= ((1u << 21u) - 1));
  }

public:
  static CodePointSet take(unsigned char asciiSize, unsigned short bmpSize,
                           unsigned short packedSize, FlexBuffer<BMPCodePointRange> &&buf) {
    unsigned int size = buf.size();
    return {asciiSize, bmpSize, packedSize, buf.take(), size, false};
  }

  static CodePointSet borrow(unsigned char asciiSize, unsigned short bmpSize,
                             unsigned short packedSize, const BMPCodePointRange *ptr,
                             unsigned int size) {
    return {asciiSize, bmpSize, packedSize, const_cast<BMPCodePointRange *>(ptr), size, true};
  }

  static CodePointSet borrow(const CodePointSetRef ref) {
    return borrow(ref.getAsciiSize(), ref.getBMPSize(), ref.getPackedNonBMPSize(), ref.getPtr(),
                  ref.getSize());
  }

  CodePointSet() = default;

  NON_COPYABLE(CodePointSet);

  CodePointSet(CodePointSet &&o) noexcept
      : ptr(o.ptr), bmpSize(o.bmpSize), packedNonBmpSize(o.packedNonBmpSize),
        sizeWithMeta(o.sizeWithMeta) {
    o.ptr = nullptr;
    o.sizeWithMeta = o.getSize(); // clear first bit
  }

  ~CodePointSet() {
    if (this->isOwned()) {
      free(this->ptr);
    }
  }

  CodePointSet &operator=(CodePointSet &&o) noexcept {
    if (this->ptr != o.ptr) {
      this->~CodePointSet();
      new (this) CodePointSet(std::move(o));
    }
    return *this;
  }

  explicit operator bool() const { return this->getSize() > 0; }

  bool isOwned() const { return (this->sizeWithMeta >> 31u) == 1; }

  unsigned char getAsciiSize() const {
    constexpr unsigned int MASK = (1u << 7u) - 1;
    return static_cast<unsigned char>((this->sizeWithMeta >> 24u) & MASK);
  }

  unsigned int getSize() const {
    constexpr unsigned int MASK = (1u << 24u) - 1;
    return this->sizeWithMeta & MASK;
  }

  unsigned short getBMPSize() const { return this->bmpSize; }

  unsigned short getPackedNonBMPSize() const { return this->packedNonBmpSize; }

  BMPCodePointRange *take() && {
    auto *p = this->ptr;
    this->ptr = nullptr;
    return p;
  }

  CodePointSetRef ref() const {
    return {this->getAsciiSize(), this->bmpSize, this->packedNonBmpSize, this->ptr,
            this->getSize()};
  }
};

END_MISC_LIB_NAMESPACE_DECL

#endif // MISC_LIB_CODEPOINT_SET_H
