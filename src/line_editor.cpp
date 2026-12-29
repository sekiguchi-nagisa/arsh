/*
 * Copyright (C) 2022-2024 Nagisa Sekiguchi <s dot nagisa dot xyz at gmail dot com>
 * Copyright (c) 2010-2014, Salvatore Sanfilippo <antirez at gmail dot com>
 * Copyright (c) 2010-2013, Pieter Noordhuis <pcnoordhuis at gmail dot com>
 *
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *  *  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 *
 *  *  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *
 */

/*
 * linenoise.c -- VERSION 1.0
 *
 * Guerrilla line editing library against the idea that a line editing lib
 * needs to be 20,000 lines of C code.
 *
 * You can find the latest source code at:
 *
 *   http://github.com/antirez/linenoise
 *
 * Does a number of crazy assumptions that happen to be true in 99.9999% of
 * the 2010 UNIX computers around.
 *
 * ------------------------------------------------------------------------
 *
 * References:
 * - http://invisible-island.net/xterm/ctlseqs/ctlseqs.html
 * - http://www.3waylabs.com/nw/WWW/products/wizcon/vt220.html
 *
 * Todo list:
 * - Filter bogus Ctrl+<char> combinations.
 * - Win32 support
 *
 * Bloat:
 * - History search like Ctrl+r in readline?
 *
 * List of escape sequences used by this program, we do everything just
 * with three sequences. In order to be so cheap we may have some
 * flickering effect with some slow terminal, but the lesser sequences
 * the more compatible.
 *
 * EL (Erase Line)
 *    Sequence: ESC [ n K
 *    Effect: if n is 0 or missing, clear from cursor to end of line
 *    Effect: if n is 1, clear from beginning of line to cursor
 *    Effect: if n is 2, clear entire line
 *
 * CUF (CUrsor Forward)
 *    Sequence: ESC [ n C
 *    Effect: moves cursor forward n chars
 *
 * CUB (CUrsor Backward)
 *    Sequence: ESC [ n D
 *    Effect: moves cursor backward n chars
 *
 * The following is used to get the terminal width if getting
 * the width with the TIOCGWINSZ ioctl fails
 *
 * DSR (Device Status Report)
 *    Sequence: ESC [ 6 n
 *    Effect: reports the current cursor position as ESC [ n ; m R
 *            where n is the row and m is the column
 *
 * When multi line mode is enabled, we also use an additional escape
 * sequence. However multi line editing is disabled by default.
 *
 * CUU (Cursor Up)
 *    Sequence: ESC [ n A
 *    Effect: moves cursor up of n chars.
 *
 * CUD (Cursor Down)
 *    Sequence: ESC [ n B
 *    Effect: moves cursor down of n chars.
 *
 * When linenoiseClearScreen() is called, two additional escape sequences
 * are used in order to clear the screen and position the cursor at home
 * position.
 *
 * CUP (Cursor position)
 *    Sequence: ESC [ H
 *    Effect: moves the cursor to upper left corner
 *
 * ED (Erase display)
 *    Sequence: ESC [ 2 J
 *    Effect: clear the whole screen
 *
 */

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>

#include "line_buffer.h"
#include "line_editor.h"
#include "logger.h"
#include "misc/pty.hpp"
#include "pager.h"
#include "token_edit.h"
#include "vm.h"

// ++++++++++ copied from linenoise.c ++++++++++++++

/* ======================= Low level terminal handling ====================== */

/* Return true if the terminal name is in the list of terminals we know are
 * not able to understand basic escape sequences. */
static bool isUnsupportedTerm(const int fd) {
  static constexpr const char *unsupported_terms[] = {"dumb", "cons25", "emacs"};

  const auto tcpgid = tcgetpgrp(fd);
  const auto pgid = getpgrp();
  if (tcpgid == -1 || pgid == -1 || tcpgid != pgid) {
    return true; // not foreground
  }
  if (const char *term = getenv("TERM")) {
    for (auto &unsupported : unsupported_terms) {
      if (!strcasecmp(term, unsupported)) {
        return true;
      }
    }
  }
  return false;
}

/* Use the ESC [6n escape sequence to query the horizontal cursor position
 * and return it. On error -1 is returned, on success the position of the
 * cursor. */
static int getCursorPosition(const int ttyFd, const bool queryCursor) {
  char buf[32];
  int cols, rows;

  /* Report cursor location */
  if (queryCursor) {
    constexpr char data[] = "\x1b[6n";
    if (constexpr auto size = std::size(data) - 1; !writeAll(ttyFd, data, size)) {
      return -1;
    }
  }

  /* Read the response: ESC [ rows ; cols R */
  unsigned int i = 0;
  for (; i < sizeof(buf) - 1; i++) {
    if (readRetryWithTimeout(ttyFd, buf + i, 1, 2000) != 1) {
      break;
    }
    if (buf[i] == 'R') {
      break;
    }
  }
  buf[i] = '\0';
  LOG(TRACE_EDIT, "i=%d, buf:[%02x %02x %02x %02x %02x %02x %02x]", i, buf[0], buf[1], buf[2],
      buf[3], buf[4], buf[5], buf[6]);

  /* Parse it. */
  if (constexpr int ESC = 27; buf[0] != ESC || buf[1] != '[') {
    return -1;
  }
  if (sscanf(buf + 2, "%d;%d", &rows, &cols) != 2) {
    return -1;
  }
  return cols;
}

/* Clear the screen. Used to handle ctrl+l */
static void linenoiseClearScreen(const int fd) {
  if (constexpr char data[] = "\x1b[H\x1b[2J"; !writeAll(fd, data, std::size(data) - 1)) {
    /* nothing to do, just to avoid warning. */
  }
}

/* Beep, used for completion when there is nothing to complete or when all
 * the choices were already shown. */
static void linenoiseBeep(const int fd) {
  constexpr char data[] = "\x07";
  auto r = writeAll(fd, data, std::size(data) - 1);
  static_cast<void>(r);
  fsync(fd);
}

/**
 * workaround for screen/tmux
 * @return
 */
static bool underMultiplexer() {
  if (const char *v = getenv("TERM")) {
    if (StringRef(v).contains("screen")) {
      return true;
    }
  }
  if (getenv("TMUX")) {
    return true;
  }
  return false;
}

/**
 * must call before initial line refresh
 * @param ps
 * @param ttyFd
 */
static void checkProperty(CharWidthProperties &ps, const int ttyFd) {
  if (underMultiplexer()) {
    /**
     * if run under terminal multiplexer (screen/tmux), disable character width checking
     */
    return;
  }

  for (auto &[p, str] : getCharWidthPropertyChecks()) {
    char buf[64];
    /**
     * hide cursor and clear line immediately (due to suppress cursor flicker)
     */
    const int s = snprintf(buf, std::size(buf), "\x1b[?25l<%s>\x1b[1K\x1b[6n\r", str);
    assert(s > 0);
    assert(static_cast<size_t>(s) < std::size(buf));
    tcflush(ttyFd, TCIFLUSH); // force clear inbound data
    if (!writeAll(ttyFd, buf, s)) {
      break;
    }
    const int pos = getCursorPosition(ttyFd, false);
    const int len = pos - 3;
    LOG(TRACE_EDIT, "char:<%s>, pos:%d, len:%d", str, pos, len);
    if (len <= 0) {
      continue; // skip unresolved property
    }
    ps.setProperty(p, len);
  }
}

/* =========================== Line editing ================================= */

static bool linenoiseEditSwapChars(LineBuffer &buf) {
  if (buf.getCursor() == 0) { //  does not swap
    return false;
  }
  if (buf.getCursor() == buf.getUsedSize()) {
    buf.moveCursorToLeftByChar();
  }

  return buf.intoAtomicEdit([](LineBuffer &b) {
    std::string cutStr;
    return b.deletePrevChar(&cutStr) && b.moveCursorToRightByChar() && b.insertToCursor(cutStr);
  });
}

// +++++++++++++++++++++++++++++++++++++++++++++++++++

namespace arsh {

// ##############################
// ##     LineEditorObject     ##
// ##############################

LineEditorObject::LineEditorObject(ARState &state)
    : ObjectWithRtti(TYPE::LineEditor), ttyFd(state.getTTYFd()) {}

static void enableTermFeatures(const int fd, const LineEditorFeature features) {
  constexpr char BRACKET_PASTE_MODE_ON[] = "\x1b[?2004h";

  /**
   * only enable the following progressive enhancement.
   * (see https://sw.kovidgoyal.net/kitty/keyboard-protocol/#progressive-enhancement)
   *
   * 0b1    Disambiguate escape codes
   * 0b100  Report alternate keys
   *
   * note that, do not enable `Report all keys as escape codes` due to some quirks
   * (ex. Japanese-IME, macOS opt-key)
   */
  constexpr char KITTY_PROTOCOL_ON[] = "\x1b[=5u"; // 0b101

  constexpr char MODIFY_OTHER_KEYS_ON[] = "\x1b[>4;1m"; // enable level1

  char buf[std::size(BRACKET_PASTE_MODE_ON) + std::size(KITTY_PROTOCOL_ON) +
           std::size(MODIFY_OTHER_KEYS_ON) + 1];
  const int len = snprintf(
      buf, std::size(buf), "%s%s%s",
      hasFlag(features, LineEditorFeature::BRACKETED_PASTE) ? BRACKET_PASTE_MODE_ON : "",
      hasFlag(features, LineEditorFeature::KITTY_KEYBOARD_PROTOCOL) ? KITTY_PROTOCOL_ON : "",
      hasFlag(features, LineEditorFeature::XTERM_MODIFY_OTHER_KEYS) ? MODIFY_OTHER_KEYS_ON : "");

  if (!writeAll(fd, buf, len)) { /* ignore error */
  }
}

static void disableTermFeatures(const int fd, const LineEditorFeature features) {
  constexpr char BRACKET_PASTE_MODE_OFF[] = "\x1b[?2004l";
  constexpr char KITTY_PROTOCOL_OFF[] = "\x1b[=0u";      // reset all enhancement flags
  constexpr char MODIFY_OTHER_KEYS_OFF[] = "\x1b[>4;0m"; // reset (level0)

  char buf[std::size(BRACKET_PASTE_MODE_OFF) + std::size(KITTY_PROTOCOL_OFF) +
           std::size(MODIFY_OTHER_KEYS_OFF) + 1];
  const int len = snprintf(
      buf, std::size(buf), "%s%s%s",
      hasFlag(features, LineEditorFeature::BRACKETED_PASTE) ? BRACKET_PASTE_MODE_OFF : "",
      hasFlag(features, LineEditorFeature::KITTY_KEYBOARD_PROTOCOL) ? KITTY_PROTOCOL_OFF : "",
      hasFlag(features, LineEditorFeature::XTERM_MODIFY_OTHER_KEYS) ? MODIFY_OTHER_KEYS_OFF : "");

  if (!writeAll(fd, buf, len)) { /* ignore error */
  }
}

/* Raw mode: 1960 magic shit. */
bool LineEditorObject::enableRawMode() {
  if (this->rawMode) {
    return true; // already raw mode
  }
  if (tcgetattr(this->ttyFd, &this->orgTermios) == -1) {
    return false;
  }

  /* inherit original termios setting like other shells due to reflect stty */
  termios raw = this->orgTermios;
  /* input modes: no break, no CR to NL, no parity check, no strip char */
  raw.c_iflag &= ~(BRKINT | ICRNL | INPCK | ISTRIP | IXANY | IMAXBEL);
  raw.c_iflag |= IUTF8;
  if (this->hasFeature(LineEditorFeature::FLOW_CONTROL)) {
    raw.c_iflag |= IXON | IXOFF;
  } else {
    raw.c_iflag &= ~(IXON | IXOFF);
  }
  /* output modes - disable post-processing (manually insert \r\n) */
  raw.c_oflag &= ~(OPOST | TAB3);
  /* control modes - set 8 bit chars */
  raw.c_cflag |= CS8;
  raw.c_cflag &= ~(HUPCL | PARENB | CSTOPB);
  /* local modes - choing off, canonical off, no extended functions,
   * no signal chars (^Z,^C) */
  raw.c_lflag &= ~(ECHO | ICANON | IEXTEN | ISIG);
  /* control chars - set return condition: min number of bytes and timer.
   * We want read to return every single byte, without timeout. */
  raw.c_cc[VMIN] = 1;
  raw.c_cc[VTIME] = 0; /* 1 byte, no timer */

  /* put terminal in raw mode after flushing */
  if (tcsetattrWithRetry(this->ttyFd, TCSAFLUSH, &raw) < 0) {
    return false;
  }
  enableTermFeatures(this->ttyFd, this->features);
  this->rawMode = true;
  return true;
}

bool LineEditorObject::disableRawMode() {
  if (this->rawMode) {
    disableTermFeatures(this->ttyFd, this->features);
    if (tcsetattrWithRetry(this->ttyFd, TCSAFLUSH, &this->orgTermios) < 0) {
      return false;
    }
    this->rawMode = false;
  }
  return true;
}

/**
 * if the current cursor is not head of line. write % symbol like zsh
 * @param ttyFd
 */
static int preparePrompt(int ttyFd) {
  if (getCursorPosition(ttyFd, true) > 1) {
    constexpr char s[] = "\x1b[7m%\x1b[0m\r\n";
    if (!writeAll(ttyFd, s, std::size(s) - 1)) {
      return -1;
    }
  }
  return 0;
}

/* Multi-line low-level line refresh.
 *
 * Rewrite the currently edited line accordingly to the buffer content,
 * cursor position, and number of columns of the terminal. */
void LineEditorObject::refreshLine(ARState &state, RenderingContext &ctx, const bool syncNewline,
                                   ObserverPtr<ArrayPager> pager) {
  const WinSize prevWinSize = this->winSize;
  syncWinSize(state, &this->winSize);

  if (pager) {
    pager->updateWinSize({.rows = this->winSize.rows, .cols = this->winSize.cols});
  }
  if (syncNewline) {
    ctx.buf.syncNewlinePosList();
  }

  auto ret = doRendering(ctx, pager,
                         this->hasFeature(LineEditorFeature::LANG_EXTENSION)
                             ? makeObserver(this->escapeSeqMap)
                             : nullptr,
                         this->winSize.cols);
  this->continueLine = ret.continueLine;

  LOG(TRACE_EDIT, "[len=%u, pos=%u, oldCursorRows=%u, oldRenderedCols=%u]", ctx.buf.getUsedSize(),
      ctx.buf.getCursor(), this->prevRendered.cursorRows, this->prevRendered.renderedCols);
  LOG(TRACE_EDIT, "(rows,cols)=(%u, %u)", this->winSize.rows, this->winSize.cols);
  LOG(TRACE_EDIT, "renderedRows: %u, cursor(rows,cols)=(%u,%u)", ret.renderedRows(), ret.cursorRows,
      ret.cursorCols);

  /* adjust too long rendered lines */
  LOG(TRACE_EDIT, "scrolling: %s", this->prevRendered.scrolling ? "true" : "false");
  ret.fitToWinSize(this->prevRendered, static_cast<bool>(pager), this->winSize.rows);
  LOG(TRACE_EDIT, "adjust renderedRows: %u. cursorRows: %u", ret.renderedRows(), ret.cursorRows);

  const bool fullDraw = this->prevRendered.renderedRows() == 0 || this->winSize != prevWinSize;
  LOG(TRACE_EDIT, "fullDraw=%s", fullDraw ? "true" : "false");

  /*
   * hide cursor during rendering due to suppress potential cursor flicker
   */
  std::string ab = "\x1b[?25l"; // hide cursor (from VT220 extension)
  char seq[64];
  if (fullDraw) {
    /* move cursor original position and clear screen */
    if (this->prevRendered.renderedCols > this->winSize.cols) {
      ab += "\x1b[H\x1b[2J"; // clear screen due to screen corruption
    } else {
      if (this->prevRendered.cursorRows > 1) { // set cursor original row position
        const auto diff = this->prevRendered.cursorRows - 1;
        LOG(TRACE_EDIT, "go up cursor: %u", diff);
        snprintf(seq, std::size(seq), "\x1b[%uA", diff);
        ab += seq;
      }
      /* Clean the top and below lines. */
      LOG(TRACE_EDIT, "clear");
      ab += "\r\x1b[0J";
    }
    ret.appendTo(ab);
  } else {
    if (this->prevRendered.cursorRows > 1) { // set cursor original row position
      const auto diff = this->prevRendered.cursorRows - 1;
      LOG(TRACE_EDIT, "go up cursor: %u", diff);
      snprintf(seq, std::size(seq), "\x1b[%uA", diff);
      ab += seq;
    }
    ab += '\r';
    const unsigned int renderedRows = ret.renderedRows();
    for (unsigned int i = 0; i < renderedRows; i++) {
      if (StringRef line(ret.renderedLines[i]);
          i < this->prevRendered.renderedRows() && line == this->prevRendered.renderedLines[i]) {
        if (line.endsWith("\r\n")) {
          ab += "\r\n"; // not change (just down cursor)
        }
      } else {
        ab += "\r\x1b[0K";
        ab += ret.renderedLines[i];
      }
    }
    if (renderedRows < this->prevRendered.renderedRows()) {
      ab += "\x1b[0J"; // clear below lines
    }
  }

  /* Go up till we reach the expected position. */
  if (ret.renderedRows() > ret.cursorRows) {
    const auto dist = ret.renderedRows() - ret.cursorRows;
    LOG(TRACE_EDIT, "go-up %u", dist);
    snprintf(seq, std::size(seq), "\x1b[%uA", dist);
    ab += seq;
  }

  /* Set column position, zero-based. */
  LOG(TRACE_EDIT, "set col %u", 1 + ret.cursorCols);
  if (ret.cursorCols) {
    snprintf(seq, std::size(seq), "\r\x1b[%uC", ret.cursorCols);
  } else {
    snprintf(seq, std::size(seq), "\r");
  }
  ab += seq;
  ab += "\x1b[?25h"; // show cursor (from VT220 extension)

  this->prevRendered = std::move(ret);
  if (!writeAll(this->ttyFd, ab)) {
  } /* Can't recover from write error. */
}

ssize_t LineEditorObject::accept(ARState &state, RenderingContext &ctx, bool expandAbbr) {
  if (ctx.buf.moveCursorToEndOfBuf() || this->hasFeature(LineEditorFeature::SEMANTIC_PROMPT)) {
    ctx.semanticPrompt = this->hasFeature(LineEditorFeature::SEMANTIC_PROMPT);
    this->refreshLine(state, ctx, false);
  }
  if (expandAbbr && tryToExpandAbbreviation(ctx.buf, this->abbrMap, ctx.tokenizeCache)) {
    this->refreshLine(state, ctx);
  }
  if (auto ret = this->kickAcceptorCallback(state, ctx.buf)) {
    if (ret.asOk()) {
      return static_cast<ssize_t>(ctx.buf.getUsedSize());
    }
    errno = EAGAIN;
    return -1;
  } else {
    errno = ret.asErr();
    return -1;
  }
}

static bool rotateHistory(HistRotator &histRotate, bool continueRotate, LineBuffer &buf,
                          HistRotator::Op op, bool multiline) {
  if (!histRotate) {
    return false;
  }
  multiline = multiline && !buf.isSingleLine();

  auto curBuf = buf.getCurLine(true);
  if (!histRotate.rotate(curBuf, op)) {
    return false;
  }
  if (continueRotate) {
    buf.undo();
  } else {
    if (multiline) {
      buf.deleteLineToCursor(true, nullptr);
    } else {
      buf.deleteAll();
    }
  }
  return buf.insertToCursor(curBuf);
}

static bool rotateHistoryOrUpDown(HistRotator &histRotate, LineBuffer &buf, bool &rotating,
                                  HistRotator::Op op, bool continueRotate) {
  if (buf.isSingleLine() || continueRotate) {
    rotating = rotateHistory(histRotate, continueRotate, buf, op, false);
    return rotating;
  } else {
    return buf.moveCursorUpDown(op == HistRotator::Op::PREV);
  }
}

#define OSC133_(O) "\x1b]133;" O "\x1b\\"

/* This function is the core of the line editing capability of linenoise.
 * It expects 'fd' to be already in "raw mode" so that every key pressed
 * will be returned ASAP to read().
 *
 * The resulting string is put into 'buf' when the user type enter, or
 * when ctrl+d is typed.
 *
 * The function returns the length of the current buffer. */
ssize_t LineEditorObject::editLine(ARState &state, RenderingContext &ctx) {
  if (!this->enableRawMode()) {
    return -1;
  }

  const ssize_t count = this->editInRawMode(state, ctx);
  int errNum = errno;
  bool putNewline = true;
  if (count == -1) {
    if (this->prevRendered.scrolling) {
      linenoiseClearScreen(this->ttyFd);
      putNewline = false;
    } else if (ctx.buf.moveCursorToEndOfBuf() ||
               this->hasFeature(LineEditorFeature::SEMANTIC_PROMPT)) {
      ctx.semanticPrompt = this->hasFeature(LineEditorFeature::SEMANTIC_PROMPT);
      this->refreshLine(state, ctx, false);
    }
  }
  if (!this->disableRawMode() && !errNum) {
    errNum = errno;
  }
  if (putNewline) {
    dprintf(this->ttyFd, "\n%s",
            this->hasFeature(LineEditorFeature::SEMANTIC_PROMPT) ? OSC133_("C") : "");
  }
  errno = errNum;
  return count;
}

static AtomicSigSet toSigSet(const SignalVector &sigVector) {
  AtomicSigSet sigSet;
  for (auto &e : sigVector.getData()) {
    sigSet.add(e.first);
  }
  sigSet.add(SIGWINCH);
  return sigSet;
}

ssize_t LineEditorObject::editInRawMode(ARState &state, RenderingContext &ctx) {
  /* The latest history entry is always our current buffer, that
   * initially is just an empty string. */
  if (unlikely(this->history && !this->history->checkIteratorInvalidation(state))) {
    errno = EAGAIN;
    return -1;
  }
  HistRotator histRotate(this->history);

  preparePrompt(this->ttyFd);
  if (this->hasFeature(LineEditorFeature::SEMANTIC_PROMPT)) {
    // emit OSC133 before property check due to workaround for iTerm2
    dprintf(this->ttyFd, "\x1b]133;D;%d\x1b\\" OSC133_("A"), state.getMaskedExitStatus());
  }
  checkProperty(ctx.ps, this->ttyFd);
  if (this->eaw != 0) { // force set east asin width
    ctx.ps.eaw = this->eaw == 1 ? AmbiguousCharWidth::HALF : AmbiguousCharWidth::FULL;
  }
  state.setGlobal(BuiltinVarOffset::EAW,
                  Value::createInt(ctx.ps.eaw == AmbiguousCharWidth::HALF ? 1 : 2));
  this->refreshLine(state, ctx);

  bool rotating = false;
  unsigned int yankedSize = 0;
  KeyCodeReader reader(this->ttyFd);
  while (true) {
    if (ssize_t r = reader.fetch(toSigSet(state.sigVector)); r <= 0) {
      if (r == -1) {
        if (errno == EINTR) {
          if (auto ret = this->handleSignals(state)) {
            if (ret.asOk()) {
              this->refreshLine(state, ctx);
              continue;
            }
            if (state.hasError()) {
              errno = EAGAIN;
              return -1;
            }
          } else {
            errno = ret.asErr();
            return -1;
          }
        }
        return -1;
      }
      return static_cast<ssize_t>(ctx.buf.getUsedSize());
    }

  NO_FETCH:
    const bool prevRotating = rotating;
    rotating = false;
    const unsigned int prevYankedSize = yankedSize;
    yankedSize = 0;

    if (!reader.hasControlChar()) { // valid or invalid utf8 sequence
      auto &buf = reader.get();
      if (const bool merge = buf != " "; ctx.buf.insertToCursor(buf, merge)) {
        this->refreshLine(state, ctx);
        if (buf.size() == 1 && isAbbrTriggerChar(buf[0]) &&
            tryToExpandAbbreviation(ctx.buf, this->abbrMap, ctx.tokenizeCache)) {
          this->refreshLine(state, ctx);
        }
        continue;
      }
      return -1;
    }
    if (const auto codePoint = reader.getEscapedPlainCodePoint(); codePoint > -1) {
      char buf[6];
      unsigned int r = UnicodeUtil::codePointToUtf8(codePoint, buf);
      if (ctx.buf.insertToCursor({buf, r}, codePoint != ' ')) {
        this->refreshLine(state, ctx);
        if (isAbbrTriggerChar(codePoint) &&
            tryToExpandAbbreviation(ctx.buf, this->abbrMap, ctx.tokenizeCache)) {
          this->refreshLine(state, ctx);
        }
        continue;
      }
      return -1;
    }
    if (reader.hasBracketedPasteStart()) {
      ctx.buf.commitLastChange();
      const auto oldTimeout = reader.getTimeout();
      reader.setTimeout(oldTimeout * 2);
      bool r = reader.intoBracketedPasteMode(
          [&ctx](StringRef ref) { return ctx.buf.insertToCursor(ref, true); });
      reader.setTimeout(oldTimeout);
      const int old = errno;
      ctx.buf.commitLastChange();
      this->refreshLine(state, ctx); // always refresh the line even if error
      if (!r) {
        errno = old;
        return -1;
      }
      continue;
    }

    // dispatch edit action
    const auto *const action = this->keyBindings.findAction(reader.getEvent());
    if (!action) {
      continue; // skip unbound key action
    }

    switch (action->type) {
    case EditActionType::ACCEPT:
      if (this->continueLine) {
        if (ctx.buf.insertToCursor({"\n", 1})) {
          this->refreshLine(state, ctx);
          if (tryToExpandAbbreviation(ctx.buf, this->abbrMap, ctx.tokenizeCache)) {
            this->refreshLine(state, ctx);
          }
        } else {
          return -1;
        }
      } else {
        histRotate.revertAll();
        return this->accept(state, ctx, true);
      }
      continue;
    case EditActionType::CANCEL:
      errno = EAGAIN;
      return -1;
    case EditActionType::REVERT:
    case EditActionType::TOGGLE_SEARCH:
      continue; // do nothing (just used in completion pager)
    case EditActionType::COMPLETE:
    case EditActionType::COMPLETE_BACKWARD:
      if (this->completionCallback) {
        auto s = this->completeLine(state, ctx, reader,
                                    action->type == EditActionType::COMPLETE_BACKWARD);
        if (s == EditActionStatus::ERROR) {
          return -1;
        } else if (s == EditActionStatus::CANCEL) {
          errno = EAGAIN;
          return -1;
        }
        if (!reader.empty()) {
          goto NO_FETCH;
        }
      }
      continue;
    case EditActionType::BACKWARD_DELETE_CHAR:
      if (ctx.buf.deletePrevChar(nullptr, true)) {
        this->refreshLine(state, ctx);
      }
      continue;
    case EditActionType::DELETE_CHAR:
      if (ctx.buf.deleteNextChar(nullptr, true)) {
        this->refreshLine(state, ctx);
      }
      continue;
    case EditActionType::DELETE_OR_EXIT: /* remove char at right of cursor, or if the line is empty,
                                        act as end-of-file. */
      if (ctx.buf.getUsedSize() > 0) {
        if (ctx.buf.deleteNextChar(nullptr, true)) {
          this->refreshLine(state, ctx);
        }
      } else {
        errno = 0;
        return -1;
      }
      continue;
    case EditActionType::TRANSPOSE_CHAR: /* swaps current character with previous */
      if (linenoiseEditSwapChars(ctx.buf)) {
        this->refreshLine(state, ctx);
      }
      continue;
    case EditActionType::BACKWARD_CHAR:
      if (ctx.buf.moveCursorToLeftByChar()) {
        this->refreshLine(state, ctx, false);
      }
      continue;
    case EditActionType::FORWARD_CHAR:
      if (ctx.buf.moveCursorToRightByChar()) {
        this->refreshLine(state, ctx, false);
      }
      continue;
    case EditActionType::PREV_HISTORY:
    case EditActionType::NEXT_HISTORY: {
      auto op = action->type == EditActionType::PREV_HISTORY ? HistRotator::Op::PREV
                                                             : HistRotator::Op::NEXT;
      if (rotateHistory(histRotate, prevRotating, ctx.buf, op, true)) {
        rotating = true;
        this->refreshLine(state, ctx);
      }
      continue;
    }
    case EditActionType::UP_OR_HISTORY:
    case EditActionType::DOWN_OR_HISTORY: {
      auto op = action->type == EditActionType::UP_OR_HISTORY ? HistRotator::Op::PREV
                                                              : HistRotator::Op::NEXT;
      if (rotateHistoryOrUpDown(histRotate, ctx.buf, rotating, op, prevRotating)) {
        this->refreshLine(state, ctx);
      }
      continue;
    }
    case EditActionType::BACKWARD_KILL_LINE: /* delete the whole line or delete to current */
      if (std::string capture; ctx.buf.deleteLineToCursor(false, &capture)) {
        this->killRing.add(std::move(capture));
        this->refreshLine(state, ctx);
      }
      continue;
    case EditActionType::KILL_LINE: /* delete from current to end of line */
      if (std::string capture; ctx.buf.deleteLineFromCursor(&capture)) {
        this->killRing.add(std::move(capture));
        this->refreshLine(state, ctx);
      }
      continue;
    case EditActionType::BEGINNING_OF_LINE: /* go to the start of the line */
      if (ctx.buf.moveCursorToStartOfLine()) {
        this->refreshLine(state, ctx, false);
      }
      continue;
    case EditActionType::END_OF_LINE: /* go to the end of the line */
      if (ctx.buf.moveCursorToEndOfLine()) {
        this->refreshLine(state, ctx, false);
      }
      continue;
    case EditActionType::BEGINNING_OF_BUF: /* go to the start of the buffer */
      if (ctx.buf.moveCursorToStartOfBuf()) {
        this->refreshLine(state, ctx, false);
      }
      continue;
    case EditActionType::END_OF_BUF: /* go to the end of the buffer */
      if (ctx.buf.moveCursorToEndOfBuf()) {
        this->refreshLine(state, ctx, false);
      }
      continue;
    case EditActionType::CLEAR_SCREEN:
      linenoiseClearScreen(this->ttyFd);
      this->prevRendered.clearLines();
      this->refreshLine(state, ctx);
      continue;
    case EditActionType::BACKWARD_KILL_WORD:
    BACKWARD_KILL_WORD_L:
      if (std::string capture; ctx.buf.deletePrevWord(&capture)) {
        this->killRing.add(std::move(capture));
        this->refreshLine(state, ctx);
      }
      continue;
    case EditActionType::KILL_WORD:
    KILL_WORD_L:
      if (std::string capture; ctx.buf.deleteNextWord(&capture)) {
        this->killRing.add(std::move(capture));
        this->refreshLine(state, ctx);
      }
      continue;
    case EditActionType::BACKWARD_WORD:
    BACKWARD_WORD_L:
      if (ctx.buf.moveCursorToLeftByWord()) {
        this->refreshLine(state, ctx, false);
      }
      continue;
    case EditActionType::FORWARD_WORD:
    FORWARD_WORD_L:
      if (ctx.buf.moveCursorToRightByWord()) {
        this->refreshLine(state, ctx, false);
      }
      continue;
    case EditActionType::BACKWARD_KILL_TOKEN:
      if (this->hasFeature(LineEditorFeature::LANG_EXTENSION)) {
        std::string capture;
        if (auto ret = tryToDeletePrevToken(ctx.buf, &capture, &ctx.tokenizeCache);
            ret.hasValue()) {
          if (ret.unwrap()) {
            this->killRing.add(std::move(capture));
            this->refreshLine(state, ctx);
          }
          continue;
        }
      }
      goto BACKWARD_KILL_WORD_L;
    case EditActionType::KILL_TOKEN:
      if (this->hasFeature(LineEditorFeature::LANG_EXTENSION)) {
        std::string capture;
        if (auto ret = tryToDeleteNextToken(ctx.buf, &capture, &ctx.tokenizeCache);
            ret.hasValue()) {
          if (ret.unwrap()) {
            this->killRing.add(std::move(capture));
            this->refreshLine(state, ctx);
          }
          continue;
        }
      }
      goto KILL_WORD_L;
    case EditActionType::BACKWARD_TOKEN:
      if (this->hasFeature(LineEditorFeature::LANG_EXTENSION)) {
        if (auto ret = tryToMoveCursorToLeftByToken(ctx.buf, &ctx.tokenizeCache); ret.hasValue()) {
          if (ret.unwrap()) {
            this->refreshLine(state, ctx, false);
          }
          continue;
        }
      }
      goto BACKWARD_WORD_L;
    case EditActionType::FORWARD_TOKEN:
      if (this->hasFeature(LineEditorFeature::LANG_EXTENSION)) {
        if (auto ret = tryToMoveCursorToRightByToken(ctx.buf, &ctx.tokenizeCache); ret.hasValue()) {
          if (ret.unwrap()) {
            this->refreshLine(state, ctx, false);
          }
          continue;
        }
      }
      goto FORWARD_WORD_L;
    case EditActionType::NEWLINE:
      if (ctx.buf.insertToCursor({"\n", 1})) {
        this->refreshLine(state, ctx);
        if (tryToExpandAbbreviation(ctx.buf, this->abbrMap, ctx.tokenizeCache)) {
          this->refreshLine(state, ctx);
        }
      } else {
        return -1;
      }
      continue;
    case EditActionType::YANK:
      if (this->killRing) {
        this->killRing.reset();
        StringRef line = this->killRing.getCurrent();
        if (!line.empty()) {
          yankedSize = line.size();
          if (ctx.buf.insertToCursor(line)) {
            this->refreshLine(state, ctx);
          } else {
            return -1;
          }
        }
      }
      continue;
    case EditActionType::YANK_POP:
      if (prevYankedSize > 0) {
        assert(this->killRing);
        ctx.buf.undo();
        this->killRing.rotate();
        StringRef line = this->killRing.getCurrent();
        if (!line.empty()) {
          yankedSize = line.size();
          if (ctx.buf.insertToCursor(line)) {
            this->refreshLine(state, ctx);
          } else {
            return -1;
          }
        }
      }
      continue;
    case EditActionType::UNDO:
      if (ctx.buf.undo()) {
        this->refreshLine(state, ctx);
      }
      continue;
    case EditActionType::REDO:
      if (ctx.buf.redo()) {
        this->refreshLine(state, ctx);
      }
      continue;
    case EditActionType::INSERT_KEYCODE:
    REDO_INSERT_KEYCODE:
      if (ssize_t r = reader.fetch(toSigSet(state.sigVector)); r > 0) {
        if (reader.hasBracketedPasteStart()) {
          goto NO_FETCH; // not insert bracket start bytes
        }
        auto &buf = reader.get();
        if (const bool merge = buf != " " && buf != "\n"; ctx.buf.insertToCursor(buf, merge)) {
          this->refreshLine(state, ctx);
        } else {
          return -1;
        }
      } else if (r == -1) {
        if (errno == EINTR) {
          if (auto ret = this->handleSignals(state)) {
            if (ret.asOk()) {
              this->refreshLine(state, ctx);
              goto REDO_INSERT_KEYCODE;
            }
            if (state.hasError()) {
              errno = EAGAIN;
            }
          } else {
            errno = ret.asErr();
          }
        }
        return -1;
      }
      continue;
    case EditActionType::CUSTOM: {
      const bool r = this->kickCustomCallback(state, ctx.buf, action->customActionType,
                                              action->customActionIndex);
      const int errNum = errno;
      this->refreshLine(state, ctx); // always refresh lines even if error
      if (r && action->customActionType == CustomActionType::REPLACE_WHOLE_ACCEPT) {
        histRotate.revertAll();
        return this->accept(state, ctx, false);
      }
      if (state.hasError()) {
        errno = EAGAIN;
        return -1;
      }
      if (!r && errNum != 0) {
        errno = errNum;
        return -1;
      }
      continue;
    }
    }
  }
}

static ssize_t readLineFallback(const int fd, char *buf, size_t bufLen) {
  size_t len = 0;
  const size_t cap = bufLen - 1; // reserve sentinel
  while (len < cap) {
    const ssize_t readSize = readWith(fd, buf + len, cap - len, {ReadRetry::NONE, -1});
    if (readSize < 0) {
      if (errno == EINTR) { // Ctrl-C
        ARState::clearPendingSignal(SIGINT);
        errno = EAGAIN;
      }
      const int old = errno;
      static_cast<void>(writeAll(fd, "\n"));
      errno = old;
      return -1;
    }
    if (readSize == 0) {
      static_cast<void>(writeAll(fd, "\n"));
      if (len == 0) { // end of stream (same as Ctrl-D)
        errno = 0;
        return -1;
      }
      break;
    }
    len += static_cast<size_t>(readSize);
    if (const auto ret = StringRef(buf, len).find('\n'); ret != StringRef::npos) {
      len = ret;
      break;
    }
  }
  while (len && (buf[len - 1] == '\n' || buf[len - 1] == '\r')) { // trim last newlines
    len--;
  }
  buf[len] = '\0';
  errno = 0;
  return static_cast<ssize_t>(len);
}

/* The high level function that is the main API of the linenoise library.
 * This function checks if the terminal has basic capabilities, just checking
 * for a blacklist of stupid terminals, and later either calls the line
 * editing function or uses dummy fgets() so that you will be able to type
 * something even in the most desperate of the conditions. */
ssize_t LineEditorObject::readline(ARState &state, StringRef prompt, char *buf, size_t bufLen) {
  if (bufLen == 0 || bufLen > INT32_MAX || !buf) {
    errno = EINVAL;
    return -1;
  }
  if (!isatty(this->ttyFd)) {
    return -1;
  }

  state.incReadlineCallCount();
  this->lock = true;
  this->continueLine = false;
  auto cleanup = finally([&] {
    this->lock = false;
    this->prevRendered = {}; // reset all rendered state
    state.declReadlineCallCount();
  });

  // check call count (not allow recursive readline call)
  if (state.getReadlineCallCount() > 1) {
    raiseError(state, TYPE::InvalidOperationError, "cannot call readline recursively");
    errno = EAGAIN;
    return -1;
  }

  // prepare prompt
  Value promptVal;
  if (this->promptCallback) {
    auto args = makeArgs(Value::createStr(prompt));
    Value callback = this->promptCallback;
    auto ret = this->kickCallback(state, std::move(callback), std::move(args));
    if (state.hasError()) {
      errno = EAGAIN;
      return -1;
    }
    if (ret) {
      promptVal = std::move(ret).take();
    } else {
      errno = ret.asErr();
      return -1;
    }
  }
  if (promptVal.hasStrRef()) {
    prompt = promptVal.asStrRef();
  }
  errno = 0;
  if (isUnsupportedTerm(this->ttyFd)) {
    if (!writeAll(this->ttyFd, prompt)) {
      return -1;
    }
    return readLineFallback(this->ttyFd, buf, bufLen);
  }
  PathLikeChecker pathLikeChecker(state);
  RenderingContext ctx(buf, bufLen, prompt, pathLikeChecker);
  return this->editLine(state, ctx);
}

static bool insertCandidate(LineBuffer &buf, const StringRef inserting,
                            const CandidateAttr::Suffix suffix) {
  bool s = buf.insertToCursor(inserting, true);
  if (s) {
    StringRef suffixChar;
    switch (suffix) {
    case CandidateAttr::Suffix::NONE:
      break;
    case CandidateAttr::Suffix::SPACE:
      suffixChar = " ";
      break;
    case CandidateAttr::Suffix::PAREN:
      suffixChar = "(";
      break;
    case CandidateAttr::Suffix::PAREN_PAIR:
      suffixChar = "()";
      break;
    }
    if (!suffixChar.empty()) {
      s = buf.insertToCursor(suffixChar, true);
    }
  }
  buf.commitLastChange();
  return s;
}

EditActionStatus LineEditorObject::completeLine(ARState &state, RenderingContext &ctx,
                                                KeyCodeReader &reader, const bool backward) {
  reader.clear();

  ObjPtr<CandidatesObject> candidates;
  if (auto ret = this->kickCompletionCallback(state, ctx.buf.getToCursor())) {
    candidates = std::move(ret).take();
    if (!candidates || candidates->size() <= 1) {
      this->refreshLine(state, ctx);
    }
    if (!candidates) {
      return EditActionStatus::CANCEL;
    }
  } else {
    errno = ret.asErr();
    return EditActionStatus::ERROR;
  }

  const auto watchSigSet = toSigSet(state.sigVector);
  unsigned int undoCount = 0;
  StringRef inserting = candidates->resolveCommonPrefixStr();
  ctx.buf.commitLastChange();
  if (const auto trimSize = candidates->getTrimSize();
      ctx.buf.deleteToCursor(std::min(trimSize, ctx.buf.getCursor()))) {
    undoCount++;
  }
  const size_t offset = candidates->getTrimSize()
                            ? ctx.buf.getCursor()
                            : ctx.buf.resolveInsertingSuffix(inserting, candidates->size() == 1);
  if (const auto size = candidates->size(); size > 0) {
    const auto suffix = size == 1 ? candidates->getAttrAt(0).suffix : CandidateAttr::Suffix::NONE;
    if (insertCandidate(ctx.buf, inserting, suffix)) {
      this->refreshLine(state, ctx);
    } else {
      return EditActionStatus::ERROR;
    }
    if (!inserting.empty()) {
      undoCount++;
    }
  }
  if (const auto len = candidates->size(); len == 0) {
    linenoiseBeep(this->ttyFd);
    return EditActionStatus::OK;
  } else if (len == 1) {
    return EditActionStatus::OK;
  }

  // show candidates
  auto status = EditActionStatus::CONTINUE;
  auto pager = ArrayPager::create(*candidates, ctx.ps, {}, this->pagerRatio);

  if (backward) { // enable search filter
    syncWinSize(state, &this->winSize);
    pager.updateWinSize({.rows = winSize.rows, .cols = winSize.cols});
    pager.tryToEnableFilterMode();
  } else {
    /**
     * first, only show pager and wait next completion action.
     * if next action is not completion action, break paging
     */
    pager.setShowCursor(false);

  FIRST_DRAW:
    this->refreshLine(state, ctx, true, makeObserver(pager));
  FETCH:
    if (ssize_t r = reader.fetch(watchSigSet); r <= 0) {
      if (r == -1 && errno == EINTR) {
        if (auto ret = this->handleSignals(state)) {
          if (ret.asOk()) {
            goto FIRST_DRAW;
          }
          if (state.hasError()) {
            status = EditActionStatus::CANCEL;
            goto END;
          }
        } else {
          errno = ret.asErr();
        }
      }
      status = EditActionStatus::ERROR;
      goto END;
    }
    if (!reader.hasControlChar()) {
      status = EditActionStatus::OK;
      goto END;
    }
    if (!reader.getEvent().hasValue()) {
      goto FETCH; // ignore unrecognized escape sequence
    }
    if (const auto *action = this->keyBindings.findAction(reader.getEvent())) {
      switch (action->type) {
      case EditActionType::COMPLETE:
        goto ROTATE;
      case EditActionType::COMPLETE_BACKWARD:
      case EditActionType::TOGGLE_SEARCH:
        pager.tryToEnableFilterMode();
        goto ROTATE;
      default:
        break;
      }
    }
    status = EditActionStatus::OK;
    goto END;
  }

ROTATE:
  /**
   * paging completion candidates
   */
  pager.setShowCursor(true);
  undoCount++;
  for (const unsigned int oldSize = ctx.buf.getUsedSize(); status == EditActionStatus::CONTINUE;) {
    // render pager
    if (oldSize != ctx.buf.getUsedSize()) {
      ctx.buf.undo();
    }
    if (pager.filteredItemSize()) {
      const unsigned int itemIndex = pager.toCurItemIndex();
      const auto can = candidates->getCandidateAt(itemIndex);
      const auto suffix = candidates->getAttrAt(itemIndex).suffix;
      assert(offset <= ctx.buf.getCursor());
      size_t prefixLen = ctx.buf.getCursor() - offset;
      size_t prevCanLen = can.size() - prefixLen;
      if (insertCandidate(ctx.buf, {can.data() + prefixLen, prevCanLen}, suffix)) {
        this->refreshLine(state, ctx, true, makeObserver(pager));
      } else {
        status = EditActionStatus::ERROR;
        break;
      }
    } else {
      if (insertCandidate(ctx.buf, {}, CandidateAttr::Suffix::NONE)) { // insert empty
        this->refreshLine(state, ctx, true, makeObserver(pager));
      }
    }
    status = waitPagerAction(pager, this->keyBindings, reader, watchSigSet);
    if (status == EditActionStatus::REVERT) {
      status = EditActionStatus::OK;
      while (undoCount > 0) {
        ctx.buf.undo();
        undoCount--;
      }
      goto END;
    }
    if (status == EditActionStatus::CANCEL && errno == EINTR) {
      if (auto ret = this->handleSignals(state)) {
        if (ret.asOk()) {
          status = EditActionStatus::CONTINUE;
        }
        if (state.hasError()) {
          break;
        }
      } else {
        errno = ret.asErr();
        break;
      }
    }
  }

END:
  const int old = errno;
  this->refreshLine(state, ctx); // clear pager
  errno = old;
  return status;
}

Result<Value, int> LineEditorObject::kickCallback(ARState &state, Value &&callback,
                                                  CallArgs &&callArgs) {
  const int old = errno;
  auto oldStatus = state.getGlobal(BuiltinVarOffset::EXIT_STATUS);
  auto oldIFS = state.getGlobal(BuiltinVarOffset::IFS);
  auto oldREPLY = state.getGlobal(BuiltinVarOffset::REPLY);
  auto oldReply = state.getGlobal(BuiltinVarOffset::REPLY_VAR);
  auto oldPipe = state.getGlobal(BuiltinVarOffset::PIPESTATUS);

  Value ret;
  int errNum = 0;
  const bool restoreTTY = this->rawMode;
  if (restoreTTY && !this->disableRawMode()) {
    errNum = errno;
    goto END;
  }
  ret = VM::callFunction(state, std::move(callback), std::move(callArgs));
  if (restoreTTY && !this->enableRawMode()) {
    errNum = errno;
  }

END:
  // restore state
  this->prevRendered.clearLines();
  state.setGlobal(BuiltinVarOffset::EXIT_STATUS, std::move(oldStatus));
  state.setGlobal(BuiltinVarOffset::IFS, std::move(oldIFS));
  state.setGlobal(BuiltinVarOffset::REPLY, std::move(oldREPLY));
  state.setGlobal(BuiltinVarOffset::REPLY_VAR, std::move(oldReply));
  state.setGlobal(BuiltinVarOffset::PIPESTATUS, std::move(oldPipe));
  errno = old;
  if (errNum && !state.hasError()) { // not ignore exception
    return Err(errNum);
  }
  return Ok(std::move(ret));
}

Result<ObjPtr<CandidatesObject>, int> LineEditorObject::kickCompletionCallback(ARState &state,
                                                                               StringRef line) {
  assert(this->completionCallback);

  const auto &modType = getCurRuntimeModule(state);
  auto mod = state.getGlobal(modType.getIndex());
  auto args = makeArgs(std::move(mod), Value::createStr(line));
  Value callback = this->completionCallback;
  const auto ret = this->kickCallback(state, std::move(callback), std::move(args));
  if (state.hasError()) {
    return Ok(nullptr);
  }
  if (!ret) {
    return Err(ret.asErr());
  }
  return Ok(toObjPtr<CandidatesObject>(ret.asOk()));
}

Result<bool, int> LineEditorObject::kickAcceptorCallback(ARState &state, const LineBuffer &buf) {
  if (this->acceptorCallback) {
    if (auto ret =
            this->kickCallback(state, this->acceptorCallback,
                               makeArgs(Value::createStr(buf.get()),
                                        this->history ? this->history : Value::createInvalid()))) {
      return Ok(!state.hasError());
    } else {
      return Err(ret.asErr());
    }
  }
  return Ok(!this->history || this->history->append(state, Value::createStr(buf.get())));
}

static ObjPtr<ArrayObject> toObj(const TypePool &pool, const KillRing &killRing) {
  auto obj = createObject<ArrayObject>(pool.get(TYPE::StringArray));
  const auto &buf = killRing.get();
  const unsigned int size = buf.size();
  for (unsigned int i = 0; i < size; i++) {
    obj->append(Value::createStr(buf[i])); // not check iterator invalidation
  }
  return obj;
}

bool LineEditorObject::kickCustomCallback(ARState &state, LineBuffer &buf, CustomActionType type,
                                          unsigned int index) {
  StringRef line;
  auto optArg = Value::createInvalid();
  switch (type) {
  case CustomActionType::REPLACE_WHOLE:
  case CustomActionType::REPLACE_WHOLE_ACCEPT:
    line = buf.get();
    break;
  case CustomActionType::REPLACE_LINE:
  case CustomActionType::HIST_SELCT: {
    if (type == CustomActionType::HIST_SELCT) {
      if (!this->history) {
        return false;
      }
      optArg = this->history;
    }
    line = buf.getCurLine(true);
    break;
  }
  case CustomActionType::INSERT:
    line = "";
    break;
  case CustomActionType::KILL_RING_SELECT:
    if (!this->killRing) {
      return true; // do nothing
    }
    line = "";
    optArg = toObj(state.typePool, this->killRing);
    break;
  }

  auto iter = this->customCallbacks.find(index);
  assert(iter != this->customCallbacks.end());
  errno = 0; // always clear
  const auto ret = this->kickCallback(state, Value(iter->second),
                                      makeArgs(Value::createStr(line), std::move(optArg)));
  if (state.hasError()) {
    return false;
  }
  if (!ret) {
    errno = ret.asErr();
    return false;
  }
  if (ret.asOk().isInvalid()) {
    return false;
  }
  assert(ret.asOk().hasStrRef());
  switch (type) {
  case CustomActionType::REPLACE_WHOLE:
  case CustomActionType::REPLACE_WHOLE_ACCEPT:
    buf.deleteAll();
    break;
  case CustomActionType::REPLACE_LINE:
  case CustomActionType::HIST_SELCT:
    buf.deleteLineToCursor(true, nullptr);
    break;
  case CustomActionType::INSERT:
  case CustomActionType::KILL_RING_SELECT:
    break;
  }
  return buf.insertToCursor(ret.asOk().asStrRef());
}

Result<bool, int> LineEditorObject::handleSignals(ARState &state) {
  errno = 0; // clear EINTR
  if (ARState::hasSignal(SIGWINCH)) {
    if (!state.sigVector.lookup(SIGWINCH)) {
      ARState::clearPendingSignal(SIGWINCH);
      if (!ARState::hasSignals()) { // if received signal is only SIGWINCH, just refresh.
        return Ok(true);
      }
    }
  }

  auto func = getBuiltinGlobal(state, VAR_SIG_IGN); // dummy function
  auto args = makeArgs(Value::createSig(SIGHUP));   // dummy
  /**
   * implicitly call signal handler via dummy function call
   */
  if (auto ret = this->kickCallback(state, std::move(func), std::move(args))) {
    return Ok(!state.hasError());
  } else {
    return Err(ret.asErr());
  }
}

Value LineEditorObject::getkey(ARState &state) {
  int errNum = 0;
  Value ret;

  KeyCodeReader reader(this->ttyFd);
  if (this->enableRawMode() && reader.fetch() >= 0) {
    auto typeOrError = state.typePool.createTupleType(
        {&state.typePool.get(TYPE::String), &state.typePool.get(TYPE::String)});
    assert(typeOrError && typeOrError.asOk()->isTupleType());
    auto &tupleType = cast<TupleType>(*typeOrError.asOk());
    std::string event;
    if (reader.getEvent().hasValue()) {
      event = reader.getEvent().unwrap().toString();
    }
    Value values[] = {Value::createStr(KeyEvent::toCaret(reader.get())),
                      Value::createStr(std::move(event))};
    ret = Value::create<BaseObject>(state.typePool, tupleType, values);
  } else {
    errNum = errno;
  }

  // force consume remain bytes
  while (true) {
    char data[256];
    if (const ssize_t readSize = readRetryWithTimeout(this->ttyFd, data, std::size(data), 10);
        readSize <= 0) { // EOF, timeout or error
      break;
    }
  }

  if (!this->disableRawMode() && !errNum) {
    errNum = errno;
  }
  if (errNum) {
    raiseSystemError(state, errNum, "cannot read keycode");
  }
  return ret;
}

} // namespace arsh