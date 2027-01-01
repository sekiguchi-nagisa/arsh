/*
 * Copyright (C) 2024 Nagisa Sekiguchi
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

#ifndef ARSH_RENDERER_H
#define ARSH_RENDERER_H

#include "line_buffer.h"
#include "line_renderer.h"

namespace arsh {
#define OSC133HEAD "\x1b]133;"
#define OSC133TAIL "\x1b\\"
#define OSC133_(O) OSC133HEAD O OSC133TAIL

class ArrayPager;

struct RenderingResult {
  std::vector<std::string> renderedLines;
  unsigned int renderedCols{0};
  unsigned int cursorRows{0}; // initial value is equivalent to originalCursorRows
  unsigned int cursorCols{0};
  unsigned int promptRows{0};
  unsigned int originalCursorRows{0};
  bool continueLine{false};
  bool scrolling{false};
  bool promptTrimmed{false};    // prompt rows are trimmed by scrolling
  bool promptEndTrimmed{false}; // prompt end row is not visible by scrolling
  size_t promptEndPos{0};       // offset of prompt end within the last prompt row

  void appendRow(std::string &out, unsigned int index, bool markPrompt = false) const;

  void appendTo(std::string &out, const bool markPrompt = false) const {
    for (unsigned int i = 0; i < this->renderedRows(); i++) {
      this->appendRow(out, i, markPrompt);
    }
  }

  std::string join(const bool markPrompt = false) const {
    std::string ret;
    this->appendTo(ret, markPrompt);
    return ret;
  }

  unsigned int renderedRows() const { return this->renderedLines.size(); }

  void clearLines() { this->renderedLines.clear(); }

  void fitToWinSize(const RenderingResult &prev, bool showPager, unsigned int winRows);
};

struct RenderingContext {
  LineBuffer buf;
  const StringRef prompt;
  CharWidthProperties ps;
  OptionalFuncRef<bool(StringRef)> errorCmdChecker;
  mutable TokenizerResult tokenizeCache; // previously tokenized result

  RenderingContext(char *data, size_t len, StringRef prompt,
                   OptionalFuncRef<bool(StringRef)> errorCmdChecker)
      : buf(data, len), prompt(prompt), errorCmdChecker(errorCmdChecker) {
    this->ps.replaceInvalid = true;
  }
};

RenderingResult doRendering(const RenderingContext &ctx, ObserverPtr<const ArrayPager> pager,
                            ObserverPtr<const ANSIEscapeSeqMap> escapeSeqMap, unsigned int maxCols);

} // namespace arsh

#endif // ARSH_RENDERER_H
