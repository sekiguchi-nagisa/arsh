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

#ifndef ARSH_REGEX_MATCH_CONTEXT_H
#define ARSH_REGEX_MATCH_CONTEXT_H

#include <algorithm>
#include <cstdint>
#include <vector>

#include "input.h"
#include "regex.h"

namespace arsh::regex {

struct LoopState {
  uint32_t count{0};
  uint32_t inputOffset{0};
};

class MatchContext {
private:
  Input input;
  const unsigned int captureGroupCount;
  bool prefilter{true};
  std::vector<Capture> &captures;
  std::vector<LoopState> loops;
  std::string foldBuf;
  const char *prefilterFound{nullptr};
  unsigned int startOffset{0};
  unsigned int prevCodePoints{0};

public:
  MatchContext(const Regex &regex, const Input &input, std::vector<Capture> &captures)
      : input(input), captureGroupCount(regex.getCaptureGroupCount()), captures(captures) {
    this->loops.resize(regex.getLoopCount());
  }

  Capture *getCaptures() const { return this->captures.data(); }

  ArrayRef<Capture> toCapturesRef() const { return this->captures; }

  LoopState *getLoops() { return this->loops.data(); }

  Input copyInput() const { return this->input; }

  void syncInput(const Input &in) { this->input = in; }

  const Input &getInput() const { return this->input; }

  Input &refInput() { return this->input; }

  std::string &refFoldBuf() { return this->foldBuf; }

  unsigned int &refPrevCodePoints() { return this->prevCodePoints; }

  const char *&refPrefilterFound() { return this->prefilterFound; }

  bool isPrefilter() const { return this->prefilter; }

  void setPrefilter(bool set) { this->prefilter = set; }

  unsigned int getStartOffset() const { return this->startOffset; }

  Capture *prepare() {
    this->prefilterFound = nullptr;
    this->prevCodePoints = 0;
    this->captures.resize(this->captureGroupCount + 1);
    this->startOffset = this->input.getOffset();
    this->resetState();
    return this->getCaptures();
  }

  void resetState() {
    std::fill(this->captures.begin(), this->captures.end(), Capture());
    std::fill(this->loops.begin(), this->loops.end(), LoopState());
  }
};

inline Result<MatchContext, MatchStatus> tryToCreateMatchContext(const Regex &regex,
                                                                 const StringRef text,
                                                                 const unsigned int codePointOffset,
                                                                 std::vector<Capture> &captures) {
  Input input;
  if (auto ret = Input::create(text, codePointOffset)) {
    input = ret.asOk();
  } else {
    switch (ret.asErr()) {
    case Input::Error::TOO_LARGE:
      return Err(MatchStatus::INPUT_LIMIT);
    case Input::Error::INVALID_UTF8:
      return Err(MatchStatus::INVALID_UTF8);
    }
  }
  return Ok(MatchContext(regex, input, captures));
}

/**
 * low level match api
 * @param regex
 * @param ctx
 * @param timer
 * @param startTimer
 * @return
 */
MatchStatus match(const Regex &regex, MatchContext &ctx, ObserverPtr<Timer> timer,
                  bool startTimer = true);

template <typename Func>
constexpr bool scan_func_requirement_v =
    std::is_same_v<Optional<MatchStatus>, std::invoke_result_t<Func, ArrayRef<Capture>>>;

template <typename Func, enable_when<scan_func_requirement_v<Func>> = nullptr>
MatchStatus scan(const Regex &regex, MatchContext &ctx, ObserverPtr<Timer> timer, Func func) {
  bool startTimer = true;
  while (true) {
    const unsigned int searchOffset = ctx.getInput().getOffset();
    const auto s = match(regex, ctx, timer, startTimer);
    startTimer = false;           // inherit timer
    auto &input = ctx.refInput(); // input is updated after call match
    if (s == MatchStatus::FAIL) {
      input.setOffset(searchOffset); // restore the entry position
      break;
    }
    if (s != MatchStatus::OK) {
      return s;
    }
    const auto captures = ctx.toCapturesRef();
    if (auto ret = func(captures); ret.hasValue()) {
      return ret.unwrap();
    }
    if (!captures[0].size) { // empty match: AdvanceStringIndex from its own position
      if (!input.available()) {
        break;
      }
      input.consumeForward();
    }
  }
  return MatchStatus::OK;
}

} // namespace arsh::regex

#endif // ARSH_REGEX_MATCH_CONTEXT_H
