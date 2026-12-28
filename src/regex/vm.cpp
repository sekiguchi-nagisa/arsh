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

#include "instruction.h"
#include "match_context.h"
#include "matcher.h"
#include "misc/rtti.hpp"
#include "regex.h"
#include "unicode/case_fold.h"
#include "unicode/grapheme.h"

namespace arsh::regex {

template <typename T>
static uint32_t matchCharUntilImpl(uint32_t count, const T &ins, Input &input,
                                   const Matcher *matchers, const uint32_t limit) {
  for (; count < limit; count++) {
    const auto old = input.getOffset();
    if (!matchChar(ins, input, matchers)) {
      input.setOffset(old);
      break;
    }
  }
  return count;
}

static uint32_t matchCharUntil(const uint32_t count, const Inst *inst, Input &input,
                               const Matcher *matchers, const uint32_t limit) {
  switch (inst->op) {
#define GEN_CASE(OP)                                                                               \
  case OpCode::OP:                                                                                 \
    return matchCharUntilImpl(count, cast<OP##Ins>(*inst), input, matchers, limit);
    EACH_RE_MATCH_CHAR_OP(GEN_CASE)
#undef GEN_CASE
  default:
    fatal("unreachable");
  }
}

enum class BacktrackOp : unsigned char {
  SetIns,
  SetCapture,
  SetLoopState,
  NonGreedyLoop,
  GreedyCharLoop,
  NonGreedyCharLoop,
  LookAround,
  RadixState,
};

union Backtrack {
  BacktrackOp op;

  struct {
    BacktrackOp op; // NOLINT
    uint32_t target;
    uint32_t inputOffset;
  } setIns;

  struct {
    BacktrackOp op; // NOLINT
    uint32_t index;
    Capture capture;
  } setCapture;

  struct {
    BacktrackOp op; // NOLINT
    uint16_t loopIndex;
    LoopState state;
  } setLoopState;

  struct {
    BacktrackOp op; // NOLINT
    uint16_t loopIndex;
    LoopState state;
  } nonGreedyLoop;

  struct {
    BacktrackOp op;  // NOLINT
    uint32_t target; // CharLoopIns
    uint32_t inputOffset;
    uint32_t count;
  } charLoop;

  struct {
    BacktrackOp op; // NOLINT
    bool negate;
    bool matched;
    uint32_t target;
    uint32_t inputOffset;
  } lookAround;

  struct {
    BacktrackOp op; // NOLINT
    uint32_t consumedSize;
  } radixState;

  static Backtrack newSetIns(const Input &input, uint32_t target) {
    return {
        .setIns = {.op = BacktrackOp::SetIns, .target = target, .inputOffset = input.getOffset()}};
  }

  static Backtrack newSetCapture(uint32_t index, Capture capture) {
    return {.setCapture = {.op = BacktrackOp::SetCapture, .index = index, .capture = capture}};
  }

  static Backtrack newSetLoopState(uint16_t loopIndex, LoopState state) {
    return {
        .setLoopState = {.op = BacktrackOp::SetLoopState, .loopIndex = loopIndex, .state = state},
    };
  }

  static Backtrack newNonGreedyLoop(uint16_t loopIndex, LoopState state) {
    return {
        .nonGreedyLoop = {.op = BacktrackOp::NonGreedyLoop, .loopIndex = loopIndex, .state = state},
    };
  }

  static Backtrack newCharLoop(uint32_t target, const Input &input, uint32_t count, bool greedy) {
    return {
        .charLoop = {.op = greedy ? BacktrackOp::GreedyCharLoop : BacktrackOp::NonGreedyCharLoop,
                     .target = target,
                     .inputOffset = input.getOffset(),
                     .count = count},
    };
  }

  static Backtrack newLookAround(const Input &input, uint32_t target, bool negate) {
    return {
        .lookAround = {.op = BacktrackOp::LookAround,
                       .negate = negate,
                       .matched = !negate,
                       .target = target,
                       .inputOffset = input.getOffset()},
    };
  }

  static Backtrack newRadixState(uint32_t consumedSize) {
    return {.radixState = {.op = BacktrackOp::RadixState, .consumedSize = consumedSize}};
  }
};

class BacktrackStack {
private:
  static_assert(std::is_trivially_copy_constructible_v<Backtrack>);

  static constexpr unsigned int INIT_CAP = 4;

  const Inst *const start;
  Backtrack data[INIT_CAP]{};
  Backtrack *ptr{nullptr};
  unsigned int size{0};
  unsigned int cap{INIT_CAP};

public:
  NON_COPYABLE(BacktrackStack);

  static constexpr unsigned int computeMaxStackCap() {
    unsigned int cap = 0;
    for (unsigned int newCap = INIT_CAP; newCap <= Regex::MAX_STACK_DEPTH; newCap += newCap >> 1u) {
      cap = newCap;
    }
    return cap;
  }

  explicit BacktrackStack(const Inst *start) : start(start) { this->ptr = this->data; }

  ~BacktrackStack() {
    if (this->isAllocated()) {
      ::operator delete(this->ptr);
    }
  }

  const Inst *getStartInst() const { return this->start; }

  bool push(const Backtrack bt) {
    if (unlikely(!this->reserve(this->size + 1))) {
      return false;
    }
    this->ptr[this->size++] = bt;
    return true;
  }

  unsigned int getRadixState() const { return this->back().radixState.consumedSize; }

  void updateRadixState(unsigned int newSize) { this->back().radixState.consumedSize = newSize; }

  bool backtrack(const Inst *&inst, Input &input, Capture *captures, LoopState *loopStates,
                 const Matcher *matchers);

  void prepareLoopBodyUncheck(const Input &input, uint16_t loopIndex, LoopState &loop) {
    this->ptr[this->size++] = Backtrack::newSetLoopState(loopIndex, loop);
    loop.count++;
    loop.inputOffset = input.getOffset();
  }

  bool prepareLoopBody(const Input &input, uint16_t loopIndex, LoopState &loop) {
    if (unlikely(!this->reserve(this->size + 1))) {
      return false;
    }
    this->prepareLoopBodyUncheck(input, loopIndex, loop);
    return true;
  }

  bool prepareGreedyLoop(const Input &input, const BeginLoopIns &loopIns, LoopState &loop) {
    if (unlikely(!this->reserve(this->size + 2))) {
      return false;
    }
    this->ptr[this->size++] = Backtrack::newSetIns(input, loopIns.getOuter());
    this->prepareLoopBodyUncheck(input, loopIns.getLoopIndex(), loop);
    return true;
  }

  bool prepareNonGreedyLoop(const Input &input, const Inst *beginInst, const LoopState &loop) {
    if (unlikely(!this->reserve(this->size + 2))) {
      return false;
    }
    this->ptr[this->size++] = Backtrack::newSetIns(input, beginInst - this->getStartInst());
    this->ptr[this->size++] =
        Backtrack::newNonGreedyLoop(cast<BeginLoopIns>(*beginInst).getLoopIndex(), loop);
    return true;
  }

  bool cleanupLookAround(Input &input, Capture *captures) {
    assert(this->size > 0);

    // find original lookaround state
    ssize_t lookaroundIndex = static_cast<ssize_t>(this->size) - 1;
    for (; lookaroundIndex > -1; lookaroundIndex--) {
      if (this->ptr[lookaroundIndex].op == BacktrackOp::LookAround) {
        break;
      }
    }

    // discard state
    assert(lookaroundIndex > -1); // EndLookAround is only reached with a pending LookAround
    const auto bt = this->ptr[lookaroundIndex];
    unsigned int newSize = lookaroundIndex;
    if (bt.lookAround.negate) { // discard and restore capture state
      for (unsigned int i = this->size - 1; i > newSize; i--) {
        if (this->ptr[i].op == BacktrackOp::SetCapture) {
          const auto &setCapture = this->ptr[i].setCapture;
          captures[setCapture.index] = setCapture.capture;
        }
      }
    } else { // discard and remain capture state
      for (unsigned int i = lookaroundIndex + 1; i < this->size; i++) {
        if (this->ptr[i].op == BacktrackOp::SetCapture) {
          this->ptr[newSize++] = this->ptr[i];
        }
      }
    }
    this->size = newSize;
    input.setOffset(bt.lookAround.inputOffset);
    return bt.lookAround.matched;
  }

private:
  bool isAllocated() const { return this->cap > INIT_CAP; }

  bool reserve(const unsigned int newSize) {
    constexpr unsigned int MAX_STACK_CAP = computeMaxStackCap();
    if (newSize > this->cap) {
      if (unlikely(newSize > MAX_STACK_CAP)) {
        return false;
      }
      const auto newCap = std::min(newSize + (newSize >> 1u), MAX_STACK_CAP);
      auto *newPtr = static_cast<Backtrack *>(::operator new(sizeof(Backtrack) * newCap));
      memcpy(newPtr, this->ptr, sizeof(Backtrack) * this->size);
      if (this->isAllocated()) {
        ::operator delete(this->ptr);
      }
      this->ptr = newPtr;
      this->cap = newCap;
    }
    return true;
  }

  Backtrack &back() { return this->ptr[this->size - 1]; }

  const Backtrack &back() const { return this->ptr[this->size - 1]; }

  Backtrack pop() { return this->ptr[--this->size]; }

  bool empty() const { return this->size == 0; }
};

bool BacktrackStack::backtrack(const Inst *&inst, Input &input, Capture *captures,
                               LoopState *loopStates, const Matcher *matchers) {
  while (!this->empty()) {
    auto bt = this->pop();
    switch (bt.op) {
    case BacktrackOp::SetIns:
      inst = this->getStartInst() + bt.setIns.target;
      input.setOffset(bt.setIns.inputOffset);
      return true;
    case BacktrackOp::SetCapture:
      captures[bt.setCapture.index] = bt.setCapture.capture;
      break;
    case BacktrackOp::SetLoopState:
      loopStates[bt.setLoopState.loopIndex] = bt.setLoopState.state;
      break;
    case BacktrackOp::NonGreedyLoop: {
      const auto loopIndex = bt.nonGreedyLoop.loopIndex;
      loopStates[loopIndex] = bt.nonGreedyLoop.state;
      assert(!this->empty());
      const auto extra = this->pop();
      assert(extra.op == BacktrackOp::SetIns);
      inst = this->getStartInst() + extra.setIns.target;
      input.setOffset(extra.setIns.inputOffset);
      inst += sizeof(BeginLoopIns); // goto loop body
      this->prepareLoopBodyUncheck(input, loopIndex,
                                   loopStates[loopIndex]); // never fail (already pop)
      return true;
    }
    case BacktrackOp::GreedyCharLoop: {
      const auto *const loopInst = this->getStartInst() + bt.charLoop.target;
      auto &ins = cast<CharLoopIns>(*loopInst);
      input.setOffset(bt.charLoop.inputOffset);
      if (bt.charLoop.count == ins.getMin()) {
        break;
      }
      if (ins.direction) {
        assert(input.availableBackward());
        input.consumeBackward();
      } else {
        assert(input.available());
        input.consumeForward();
      }
      bt.charLoop.count--;
      bt.charLoop.inputOffset = input.getOffset();
      inst = loopInst;
      inst += sizeof(CharLoopIns);
      inst += sizeOfInst(inst);
      this->ptr[this->size++] = bt; // never fail (already pop)
      return true;
    }
    case BacktrackOp::NonGreedyCharLoop: {
      const auto *loopInst = this->getStartInst() + bt.charLoop.target;
      auto &ins = cast<CharLoopIns>(*loopInst);
      input.setOffset(bt.charLoop.inputOffset);
      if (bt.charLoop.count == ins.getMax()) {
        break;
      }
      loopInst += sizeof(CharLoopIns);
      if (matchCharUntil(bt.charLoop.count, loopInst, input, matchers, bt.charLoop.count + 1) ==
          bt.charLoop.count) { // not match
        break;
      }
      bt.charLoop.count++;
      bt.charLoop.inputOffset = input.getOffset();
      inst = loopInst;
      inst += sizeOfInst(inst);
      this->ptr[this->size++] = bt; // never fail (already pop)
      return true;
    }
    case BacktrackOp::LookAround:
      inst = this->getStartInst() + bt.lookAround.target;
      bt.lookAround.matched = bt.lookAround.negate; // if negative lookaround, matched
      this->ptr[this->size++] = bt;                 // never fail (already pop)
      return true;
    case BacktrackOp::RadixState:
      break;
    }
  }
  return false;
}

static StringRef foldAll(const StringRef ref, std::string &buf) {
  buf.resize(ref.size() * 4);
  char *out = buf.data();
  const char *iter = ref.begin();
  const char *end = ref.end();
  while (iter != end) {
    const int codePoint = doSimpleCaseFolding(unsafeNextUtf8(iter));
    const auto len = UnicodeUtil::codePointToUtf8(codePoint, out);
    assert(len);
    out += len;
  }
  buf.resize(static_cast<size_t>(out - buf.data()));
  return buf;
}

static std::pair<unsigned short, unsigned char>
findLongestMatched(const PackedRadixTree tree, StringRef ref, std::string &foldBuf,
                   const bool caseFold, const uint8_t propMask = PackedRadixTree::PROP_MASK_ALL) {
  const auto old = ref;
  if (caseFold) {
    ref = foldAll(ref, foldBuf);
  }
  auto [s, p] = tree.findLongestMatched(ref, propMask);
  if (caseFold && p) { // remap to original byte size
    ref = ref.substr(0, s);
    const char *begin = ref.begin();
    const char *const end = ref.end();
    const char *oldBegin = old.begin();
    const char *const oldEnd = old.end();
    while (begin != end && oldBegin != oldEnd) {
      unsafeNextUtf8Noreturn(begin);
      unsafeNextUtf8Noreturn(oldBegin);
    }
    s = oldBegin - old.begin();
  }
  return {s, p};
}

static std::pair<unsigned short, unsigned char>
findBackwardLongestMatched(const PackedRadixTree tree, StringRef ref, std::string &foldBuf,
                           const bool caseFold,
                           const uint8_t propMask = PackedRadixTree::PROP_MASK_ALL) {
  auto old = ref;
  if (caseFold) {
    ref = foldAll(ref, foldBuf);
  }
  while (!ref.empty()) {
    auto [s, p] = tree.findLongestMatched(ref, propMask);
    if (caseFold && p) { // remap to original byte size
      StringRef sub = ref.substr(0, s);
      const char *begin = sub.begin();
      const char *const end = sub.end();
      const char *oldBegin = old.begin();
      const char *const oldEnd = old.end();
      while (begin != end && oldBegin != oldEnd) {
        unsafeNextUtf8Noreturn(begin);
        unsafeNextUtf8Noreturn(oldBegin);
      }
      s = oldBegin - old.begin();
    }
    if (s == old.size()) {
      return {s, p};
    }
    unsafeRemovePrefixUtf8(ref);
    if (caseFold) {
      unsafeRemovePrefixUtf8(old);
    } else {
      old = ref;
    }
  }
  return {0, 0};
}

static Capture resolveBackRef(const Regex &regex, const MatchContext &ctx,
                              const unsigned int refIndex, const bool named) {
  const auto captures = ctx.toCapturesRef();
  if (named) {
    return findValidNamedCapture(*regex.getNamedCaptureGroups().findByIndex(refIndex), captures);
  }
  return captures[refIndex];
}

static bool nextCandidates(const Inst *&inst, Input &input, const char *&startIter,
                           MatchContext &ctx, const Prefilter &prefilter, const Matcher *matchers) {
  switch (inst->op) {
  case OpCode::Char:
  case OpCode::String: {
    char data[4];
    StringRef needle;
    if (inst->op == OpCode::Char) {
      const int codePoint = cast<CharIns>(*inst).getCodePoint();
      const unsigned int len = UnicodeUtil::codePointToUtf8(codePoint, data);
      needle = StringRef(data, len);
      inst += sizeof(CharIns);
    } else {
      needle = matchers[cast<StringIns>(*inst).getIndex()].asStrRef();
      inst += sizeof(StringIns);
    }
    if (const auto retPos = input.remainForward().find(needle); retPos != StringRef::npos) {
      startIter = input.getIter() + retPos;
      input.setIter(startIter + needle.size());
      return true;
    }
    startIter = input.getEnd();
    return false;
  }
  default:
    break;
  }

  // redo
  const char *const scanStart = startIter;
  unsigned int &prevCodePoints = ctx.refPrevCodePoints();
  if (prevCodePoints) {
    prevCodePoints--;
    if (prevCodePoints >= prefilter.getMinPrevCodePoints()) {
      return true;
    }
    prevCodePoints = 0;
    input.setIter(ctx.refPrefilterFound());
    input.consumeForward();
  }

  // search match start candidates
  switch (prefilter.getType()) {
  case Prefilter::Type::NONE:
    break;
  case Prefilter::Type::START:
  case Prefilter::Type::LINE_START:
    if (ctx.getStartOffset() == static_cast<unsigned int>(scanStart - input.getBegin())) {
      return true;
    }
    if (prefilter.getType() == Prefilter::Type::LINE_START) {
      assert(input.getBegin() != input.getIter());
      while (true) {
        if (isLineTerminator(input.prev())) {
          startIter = input.getIter();
          return true;
        }
        if (!input.available()) {
          break;
        }
        input.consumeForward();
      }
    }
    startIter = input.getEnd();
    return false;
  case Prefilter::Type::BITSET: {
    auto &firstSet = prefilter.asBitSet();
    bool matched = false;
    const auto *iter = input.getIter();
    for (const auto *end = input.getEnd(); iter != end; ++iter) {
      const auto b = static_cast<unsigned char>(*iter);
      if (firstSet[b]) { // never match utf8 following bytes
        matched = true;
        break;
      }
    }
    if (matched) {
      ctx.refPrefilterFound() = iter;
      while (prevCodePoints < prefilter.getMaxPrevCodePoints() && iter != scanStart) {
        prevCodePoints++;
        unsafePrevUtf8(iter);
      }
    }
    startIter = iter;
    input.setIter(iter);
    return matched;
  }
  case Prefilter::Type::CHAR:
  case Prefilter::Type::STRING: {
    const StringRef needle = prefilter.getType() == Prefilter::Type::CHAR
                                 ? prefilter.asCodePoint().asStrRef()
                                 : prefilter.asStrRef();
    if (const auto retPos = input.remainForward().find(needle); retPos != StringRef::npos) {
      startIter = input.getIter() + retPos;
      ctx.refPrefilterFound() = startIter;
      while (prevCodePoints < prefilter.getMaxPrevCodePoints() && startIter != scanStart) {
        prevCodePoints++;
        unsafePrevUtf8(startIter);
      }
      input.setIter(startIter);
      return true;
    }
    startIter = input.getEnd();
    return false;
  }
  }
  return true; // do nothing
}

#define TRY(E)                                                                                     \
  do {                                                                                             \
    if (unlikely(!(E))) {                                                                          \
      return MatchStatus::STACK_LIMIT;                                                             \
    }                                                                                              \
  } while (false)

#define TRY_MATCH_CHAR(T)                                                                          \
  if (matchChar(cast<T>(*inst), input, matchers)) {                                                \
    inst += sizeof(T);                                                                             \
    vmnext;                                                                                        \
  }                                                                                                \
  goto BACKTRACK

#ifdef __GNUC__
#define USE_THREADED_CODE
#else
#endif

#ifdef USE_THREADED_CODE
#define vmdispatch(op) goto *jumpTable[toUnderlying(op)];
#define vmcase(OP) L_##OP:
#define vmnext vmdispatch(inst->op)
#else
#define vmdispatch(op) switch (op)
#define vmcase(OP) case OpCode::OP:
#define vmnext continue
#endif

MatchStatus match(const Regex &regex, MatchContext &ctx, ObserverPtr<Timer> timer,
                  const bool startTimer) {
  // prepare
  Input input = ctx.copyInput();
  const char *startIter = input.getIter();
  const Inst *inst = regex.getInstSeq().data();
  const auto *const matchers = regex.getMatchers().begin();
  Capture *const captures = ctx.prepare();
  LoopState *const loopStates = ctx.getLoops();
  unsigned int btCount = 0;
  BacktrackStack bts(inst);
  if (timer && startTimer) {
    timer->start();
  }

#ifdef USE_THREADED_CODE
  static const void *jumpTable[] = {
#define GEN_TABLE(E) &&L_##E,
      EACH_RE_OPCODE(GEN_TABLE)
#undef GEN_TABLE
  };
#endif

START:
  if (ctx.isPrefilter() &&
      !nextCandidates(inst, input, startIter, ctx, regex.getPrefilter(), matchers)) {
    goto BACKTRACK;
  }
  while (true) {
    vmdispatch(inst->op) {
      vmcase(Nop) {
        inst += sizeof(NopIns);
        vmnext;
      }
      vmcase(Match) {
        captures[0].offset = startIter - input.getBegin();
        captures[0].size = input.getIter() - startIter;
        ctx.syncInput(input);
        return MatchStatus::OK;
      }
      vmcase(Jump) {
        auto &ins = cast<JumpIns>(*inst);
        inst = bts.getStartInst() + ins.getTarget();
        vmnext;
      }
      vmcase(Alt) {
        auto &ins = cast<AltIns>(*inst);
        TRY(bts.push(Backtrack::newSetIns(input, ins.getSecond())));
        inst += sizeof(AltIns);
        vmnext;
      }
      vmcase(Start) {
        auto &ins = cast<StartIns>(*inst);
        if (input.isBegin() || (ins.multiline && isLineTerminator(input.prev()))) {
          inst += sizeof(StartIns);
          vmnext;
        }
        goto BACKTRACK;
      }
      vmcase(End) {
        auto &ins = cast<EndIns>(*inst);
        if (input.isEnd() || (ins.multiline && isLineTerminator(input.cur()))) {
          inst += sizeof(EndIns);
          vmnext;
        }
        goto BACKTRACK;
      }
      vmcase(Word) {
        const bool invert = cast<WordIns>(*inst).invert;
        const bool prevIsWord = !input.isBegin() && isWord(input.prev());
        const bool curIsWord = !input.isEnd() && isWord(input.cur());
        if (invert ? prevIsWord == curIsWord : prevIsWord != curIsWord) {
          inst += sizeof(WordIns);
          vmnext;
        }
        goto BACKTRACK;
      }
      vmcase(IWord) {
        const bool invert = cast<IWordIns>(*inst).invert;
        const bool prevIsWord = !input.isBegin() && isExtendWord(input.prev());
        const bool curIsWord = !input.isEnd() && isExtendWord(input.cur());
        if (invert ? prevIsWord == curIsWord : prevIsWord != curIsWord) {
          inst += sizeof(IWordIns);
          vmnext;
        }
        goto BACKTRACK;
      }
#define GEN_CASE(OP) vmcase(OP) TRY_MATCH_CHAR(OP##Ins);
      EACH_RE_MATCH_CHAR_OP(GEN_CASE)
#undef GEN_CASE
      vmcase(PrepareRadix) {
        inst += sizeof(PrepareRadixIns);
        auto &radixIns = cast<RadixOrEmojiIns>(*inst);
        unsigned int codePointCount = 0;
        if (radixIns.hasEmoji()) {
          codePointCount = ucp::getEmojiTrie().getMaxCodePointCount();
        }
        if (radixIns.hasRadix) {
          codePointCount = std::max<unsigned int>(
              codePointCount, matchers[radixIns.getIndex()].asRadixTree().getMaxCodePointCount());
        }
        unsigned int size = input.remainForwardOfCodePoints(codePointCount).size();
        TRY(bts.push(Backtrack::newRadixState(size)));
        goto RADIX_OR_EMOJI;
      }
      vmcase(RadixOrEmoji) {
        {
          StringRef ref(input.getIter(), bts.getRadixState());
          unsafeRemoveSuffixUtf8(ref);
          bts.updateRadixState(ref.size());
        }
      RADIX_OR_EMOJI:
        auto &radixIns = cast<RadixOrEmojiIns>(*inst);
        if (const auto strSize = bts.getRadixState(); strSize && input.available()) {
          const StringRef ref(input.getIter(), strSize);
          const auto nextOffset = radixIns.nextOffset;
          unsigned int consumedSize = 0;
          if (radixIns.hasEmoji()) {
            auto [s, p] = findLongestMatched(ucp::getEmojiTrie(), ref, ctx.refFoldBuf(),
                                             radixIns.ignoreCase(), toUnderlying(radixIns.emoji));
            if (p) {
              consumedSize = s;
            }
          }
          if (radixIns.hasRadix) {
            auto [s, p] = findLongestMatched(matchers[radixIns.getIndex()].asRadixTree(), ref,
                                             ctx.refFoldBuf(), radixIns.ignoreCase());
            if (p) {
              consumedSize = std::max<unsigned int>(consumedSize, s);
            }
          }
          if (consumedSize) {
            bts.updateRadixState(consumedSize);
            TRY(bts.push(Backtrack::newSetIns(input, inst - bts.getStartInst())));
            input.setIter(input.getIter() + consumedSize);
            inst += sizeof(RadixOrEmojiIns) + nextOffset;
            vmnext;
          }
          if (nextOffset) {
            inst += sizeof(RadixOrEmojiIns);
            vmnext; // try next
          }
        }
        goto BACKTRACK;
      }
      vmcase(PrepareLBRadix) {
        inst += sizeof(PrepareLBRadixIns);
        auto &radixIns = cast<LBRadixOrEmojiIns>(*inst);
        unsigned int codePointCount = 0;
        if (radixIns.hasEmoji()) {
          codePointCount = ucp::getEmojiTrie().getMaxCodePointCount();
        }
        if (radixIns.hasRadix) {
          codePointCount = std::max<unsigned int>(
              codePointCount, matchers[radixIns.getIndex()].asRadixTree().getMaxCodePointCount());
        }
        unsigned int size = input.remainBackwardOfCodePoints(codePointCount).size();
        TRY(bts.push(Backtrack::newRadixState(size)));
        goto LBRADIX_OR_EMOJI;
      }
      vmcase(LBRadixOrEmoji) {
        {
          StringRef ref(input.getIter() - bts.getRadixState(), bts.getRadixState());
          unsafeRemovePrefixUtf8(ref);
          bts.updateRadixState(ref.size());
        }
      LBRADIX_OR_EMOJI:
        auto &radixIns = cast<LBRadixOrEmojiIns>(*inst);
        if (const auto strSize = bts.getRadixState(); strSize && input.availableBackward()) {
          const StringRef ref(input.getIter() - strSize, strSize);
          const auto nextOffset = radixIns.nextOffset;
          unsigned int consumedSize = 0;
          if (radixIns.hasEmoji()) {
            auto [s, p] =
                findBackwardLongestMatched(ucp::getEmojiTrie(), ref, ctx.refFoldBuf(),
                                           radixIns.ignoreCase(), toUnderlying(radixIns.emoji));
            if (p) {
              consumedSize = s;
            }
          }
          if (radixIns.hasRadix) {
            auto [s, p] = findBackwardLongestMatched(matchers[radixIns.getIndex()].asRadixTree(),
                                                     ref, ctx.refFoldBuf(), radixIns.ignoreCase());
            if (p) {
              consumedSize = std::max<unsigned int>(consumedSize, s);
            }
          }
          if (consumedSize) {
            bts.updateRadixState(consumedSize);
            TRY(bts.push(Backtrack::newSetIns(input, inst - bts.getStartInst())));
            input.setIter(input.getIter() - consumedSize);
            inst += sizeof(LBRadixOrEmojiIns) + nextOffset;
            vmnext;
          }
          if (nextOffset) {
            inst += sizeof(LBRadixOrEmojiIns);
            vmnext; // try next
          }
        }
        goto BACKTRACK;
      }
      vmcase(Grapheme) {
        if (input.available()) {
          StringRef ref = input.remainForward();
          size_t byteSize = 0;
          iterateGraphemeUntil(ref, 1, true, [&byteSize](const GraphemeCluster &grapheme) {
            byteSize = grapheme.getRef().size();
          });
          input.setIter(input.getIter() + byteSize);
          inst += sizeof(GraphemeIns);
          vmnext;
        }
        goto BACKTRACK;
      }
      vmcase(String) {
        if (input.expectForward(matchers[cast<StringIns>(*inst).getIndex()].asStrRef())) {
          inst += sizeof(StringIns);
          vmnext;
        }
        goto BACKTRACK;
      }
      vmcase(LBString) {
        if (input.expectBackward(matchers[cast<LBStringIns>(*inst).getIndex()].asStrRef())) {
          inst += sizeof(LBStringIns);
          vmnext;
        }
        goto BACKTRACK;
      }
      vmcase(BeginCapture) {
        auto &ins = cast<BeginCaptureIns>(*inst);
        const unsigned int index = ins.getCaptureIndex();
        captures[index] = {.offset = input.getOffset(), .size = 0};
        TRY(bts.push(Backtrack::newSetCapture(index, Capture())));
        inst += sizeof(BeginCaptureIns);
        vmnext;
      }
      vmcase(EndCapture) {
        auto &ins = cast<EndCaptureIns>(*inst);
        const unsigned int index = ins.getCaptureIndex();
        auto &capture = captures[index];
        assert(capture.offset <= input.getOffset());
        capture.size = input.getOffset() - capture.offset;
        inst += sizeof(EndCaptureIns);
        vmnext;
      }
      vmcase(LBEndCapture) {
        auto &ins = cast<LBEndCaptureIns>(*inst);
        const unsigned int index = ins.getCaptureIndex();
        auto &capture = captures[index];
        const unsigned int actualEndOffset = capture.endOffset();
        capture.offset = input.getOffset();
        assert(capture.offset <= actualEndOffset);
        capture.size = actualEndOffset - capture.offset;
        inst += sizeof(LBEndCaptureIns);
        vmnext;
      }
      vmcase(ResetCaptures) {
        auto &ins = cast<ResetCapturesIns>(*inst);
        const unsigned int last = ins.getLastIndex();
        for (unsigned int i = ins.getFirstIndex(); i <= last; i++) {
          TRY(bts.push(Backtrack::newSetCapture(i, captures[i]))); // save original capture
          captures[i] = Capture();
        }
        inst += sizeof(ResetCapturesIns);
        vmnext;
      }
      vmcase(BackRef) {
        auto &ins = cast<BackRefIns>(*inst);
        if (const auto capture = resolveBackRef(regex, ctx, ins.getRefIndex(), ins.named)) {
          const StringRef ref(input.getBegin() + capture.offset, capture.size);
          if (!input.expectForward(ref)) {
            goto BACKTRACK;
          }
        }
        inst += sizeof(BackRefIns);
        vmnext;
      }
      vmcase(IBackRef) {
        auto &ins = cast<IBackRefIns>(*inst);
        if (const auto capture = resolveBackRef(regex, ctx, ins.getRefIndex(), ins.named)) {
          const StringRef ref(input.getBegin() + capture.offset, capture.size);
          const char *end = ref.end();
          for (const char *iter = ref.begin(); iter != end;) {
            if (input.available() && doSimpleCaseFolding(unsafeNextUtf8(iter)) ==
                                         doSimpleCaseFolding(input.consumeForward())) {
              continue;
            }
            goto BACKTRACK;
          }
        }
        inst += sizeof(IBackRefIns);
        vmnext;
      }
      vmcase(LBBackRef) {
        auto &ins = cast<LBBackRefIns>(*inst);
        if (const auto capture = resolveBackRef(regex, ctx, ins.getRefIndex(), ins.named)) {
          const StringRef ref(input.getBegin() + capture.offset, capture.size);
          if (ins.ignoreCase) {
            const char *begin = ref.begin();
            for (const char *iter = ref.end(); iter != begin;) {
              if (input.availableBackward() && doSimpleCaseFolding(unsafePrevUtf8(iter)) ==
                                                   doSimpleCaseFolding(input.consumeBackward())) {
                continue;
              }
              goto BACKTRACK;
            }
          } else {
            if (!input.expectBackward(ref)) {
              goto BACKTRACK;
            }
          }
        }
        inst += sizeof(LBBackRefIns);
        vmnext;
      }
      vmcase(BeginLoop) {
        const auto loopIndex = cast<BeginLoopIns>(*inst).getLoopIndex();
        TRY(bts.push(
            Backtrack::newSetLoopState(loopIndex, loopStates[loopIndex]))); // for nested loop
        loopStates[loopIndex] = LoopState();
        goto LOOP;
      }
      vmcase(EndLoop) {
        inst = bts.getStartInst() + cast<EndLoopIns>(*inst).getTarget();
      LOOP:
        auto &loopIns = cast<BeginLoopIns>(*inst);
        auto &loop = loopStates[loopIns.getLoopIndex()];
        if (loop.inputOffset == input.getOffset() && loop.count > loopIns.getMin()) {
          goto BACKTRACK; // after minimum repeat, if not consume input, backtrack
        }
        if (const auto count = loop.count; count < loopIns.getMin()) {
          TRY(bts.prepareLoopBody(input, loopIns.getLoopIndex(), loop));
          inst += sizeof(BeginLoopIns);
        } else if (count == loopIns.getMax()) {
          inst = bts.getStartInst() + loopIns.getOuter();
        } else if (loopIns.greedy) {
          TRY(bts.prepareGreedyLoop(input, loopIns, loop));
          inst += sizeof(BeginLoopIns);
        } else {
          TRY(bts.prepareNonGreedyLoop(input, inst, loop));
          inst = bts.getStartInst() + loopIns.getOuter();
        }
        vmnext;
      }
      vmcase(CharLoop) {
        const uint32_t loopInstOffset = inst - bts.getStartInst();
        auto &ins = cast<CharLoopIns>(*inst);
        inst += sizeof(CharLoopIns);
        uint32_t count =
            matchCharUntil(0, inst, input, matchers, ins.greedy ? ins.getMax() : ins.getMin());
        if (count < ins.getMin()) {
          goto BACKTRACK;
        }
        inst += sizeOfInst(inst);
        if (ins.getMin() != ins.getMax()) { // fixed count loop, nothing to backtrack
          TRY(bts.push(Backtrack::newCharLoop(loopInstOffset, input, count, ins.greedy)));
        }
        vmnext;
      }
      vmcase(BeginLookAround) {
        auto &lookAround = cast<BeginLookAroundIns>(*inst);
        TRY(bts.push(Backtrack::newLookAround(input, lookAround.getTarget(), lookAround.negate)));
        inst += sizeof(BeginLookAroundIns);
        vmnext;
      }
      vmcase(EndLookAround) {
        if (bts.cleanupLookAround(input, captures)) {
          inst += sizeof(EndLookAroundIns);
          vmnext;
        }
        goto BACKTRACK;
      }
    }

  BACKTRACK:
    if (!bts.backtrack(inst, input, captures, loopStates, matchers)) {
      break;
    }
    if (unlikely(++btCount == Regex::TIMER_CHECK_INTERVAL)) {
      btCount = 0;
      if (timer) {
        switch (timer->check()) {
        case Timer::Status::None:
          break;
        case Timer::Status::Canceled:
          return MatchStatus::CANCEL;
        case Timer::Status::Expired:
          return MatchStatus::TIMEOUT;
        }
      }
    }
  }
  // increment input and redo until end-of-input.
  input.setIter(startIter);
  if (input.available()) {
    input.consumeForward();
    startIter = input.getIter();
    inst = bts.getStartInst();
    ctx.resetState();
    goto START;
  }
  ctx.syncInput(input);
  return MatchStatus::FAIL;
}

} // namespace arsh::regex