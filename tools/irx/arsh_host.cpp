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

/**
 * Protocol host which lets the irx regex fuzzer drive the arsh regex engine.
 *
 * irx (https://github.com/robertmorelli/irx) does not compare engines against each other: from a
 * model of the engine's semantics it derives patterns that must fully match an accept string A and
 * must not fully match a reject string R, and reports each case where the engine disagrees. An
 * engine talks to it through a line protocol; this program is the arsh side of it.
 *
 *   usage: arsh_host [interp|tierup|repeat|span|lspan|ospan|aspan|capture|lcapture|gspan|bench]
 *
 * It prints one `ready <name> mode=<mode>` line, then answers one request per line:
 *
 *   request : [batch_seq, [[flags, A, R, pattern], ...]]
 *   response: <batch_seq> <hex result per case>
 *
 * The request is ASCII JSON (`\uXXXX` per UTF-16 unit) and the result layouts are the ones
 * described by irx's `hosts/c/proto.h`. Matching goes through the same code path as the `Regex`
 * builtin (`regex::Parser` -> `regex::CodeGen` -> `regex::match`), so a finding is a bug in arsh
 * itself. Positions are reported as UTF-8 byte offsets (arsh's native unit), which the target
 * declares as `[span] units = "utf8"`.
 *
 * Every match runs under a wall-clock `regex::Timer`; a case that hits it is reported as
 * "unsupported", which irx counts as skipped instead of as a disagreement.
 */

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/types.h>
#include <vector>

#ifdef __has_include
#if __has_include(<config.h>)
#include <config.h>
#endif
#endif
#ifndef X_INFO_VERSION
#define X_INFO_VERSION "unknown"
#endif

#include <misc/unicode.hpp>
#include <regex/emit.h>
#include <regex/match_context.h>
#include <regex/parser.h>
#include <regex/regex.h>

using namespace arsh;

namespace {

/// Wall-clock budget of one match. The backtracking VM checks the timer every
/// `Regex::TIMER_CHECK_INTERVAL` backtracks, so this is a real bound. irx's batch deadline is
/// 2 s + 2 s per 512 cases, and a single case must never eat a whole batch.
constexpr int64_t MATCH_TIMEOUT_MSEC = 250;

/// irx checks the whole match and up to 6 groups (src/capture.zig).
constexpr unsigned int CAP_PAIRS = 7;

/// The number of matches irx checks in a global search (src/span.zig).
constexpr unsigned int GLOBAL_MATCHES = 4;

/// Result bits (see irx's hosts/c/proto.h).
constexpr int BIT_A = 0x01;       // A matched
constexpr int BIT_R = 0x02;       // R matched
constexpr int BIT_SYNTAX = 0x04;  // the pattern did not compile
constexpr int BIT_EXCEPTION = 0x08;
constexpr int BIT_A2 = 0x10;      // second A run ("repeat"/"tierup")
constexpr int BIT_R2 = 0x20;
constexpr int BIT_SKIP = 0x40;    // unsupported, e.g. the match hit the time limit

/// Result bits of one run, indexed by [run][subject] (subject 0 is A, 1 is R).
constexpr int RUN_BITS[2][2] = {{BIT_A, BIT_R}, {BIT_A2, BIT_R2}};

enum class Mode : unsigned char {
  INTERP,       // full match of A and R
  REPEAT,       // the same, run twice (arsh has a single engine)
  SPAN,         // span of the first match of A and R
  LONG_SPAN,    // the same, with 16-bit positions
  OFFSET,       // span of a search that starts at a per-case offset
  STICKY,       // a match anchored at the offset
  CAPTURE,      // span plus groups 1..6
  LONG_CAPTURE, // the same, with 16-bit positions
  GLOBAL,       // the first matches of a global search
  BENCH,        // performance mode
};

struct Options {
  Mode mode{Mode::INTERP};
  bool repeat{false};
  bool wide{false}; // 16-bit positions (the long modes)
};

/**
 * Decode a JSON string of a case. irx escapes every non-ASCII byte as `\uXXXX` and an astral
 * character as a surrogate pair; a lone surrogate (a code point in arsh) becomes WTF-8.
 */
class CaseParser {
private:
  const char *iter;
  const char *end;

public:
  explicit CaseParser(const char *begin, const char *end) : iter(begin), end(end) {}

  bool atEnd() const { return this->iter == this->end; }

  bool consume(const int ch) {
    if (this->iter != this->end && *this->iter == static_cast<char>(ch)) {
      this->iter++;
      return true;
    }
    return false;
  }

  void skipSpaces() {
    while (this->iter != this->end &&
           (*this->iter == ' ' || *this->iter == '\t' || *this->iter == '\r' ||
            *this->iter == '\n')) {
      this->iter++;
    }
  }

  /// Skip spaces and consume `ch`; used between the members of a case.
  bool skipAndConsume(const int ch) {
    this->skipSpaces();
    return this->consume(ch);
  }

  /// Skip spaces and parse a string.
  bool parseValue(std::string &out) {
    this->skipSpaces();
    return this->parseString(out);
  }

  bool parseString(std::string &out) {
    out.clear();
    if (!this->consume('"')) {
      return false;
    }
    while (!this->atEnd()) {
      if (this->consume('"')) {
        return true;
      }
      if (!this->consume('\\')) {
        out += *this->iter++;
        continue;
      }
      if (this->atEnd()) {
        return false;
      }
      switch (*this->iter++) {
      case '"':
        out += '"';
        break;
      case '\\':
        out += '\\';
        break;
      case '/':
        out += '/';
        break;
      case 'n':
        out += '\n';
        break;
      case 'r':
        out += '\r';
        break;
      case 't':
        out += '\t';
        break;
      case 'b':
        out += '\b';
        break;
      case 'f':
        out += '\f';
        break;
      case 'u': {
        unsigned int codePoint = 0;
        if (!this->parseHex4(codePoint)) {
          return false;
        }
        // A high surrogate directly followed by another escape is either a pair (one astral
        // code point) or a lone surrogate followed by an unrelated escape.
        if (codePoint >= 0xD800 && codePoint <= 0xDBFF && this->end - this->iter >= 6 &&
            this->iter[0] == '\\' && this->iter[1] == 'u') {
          this->iter += 2;
          unsigned int low = 0;
          if (!this->parseHex4(low)) {
            return false;
          }
          if (low >= 0xDC00 && low <= 0xDFFF) {
            codePoint = 0x10000 + ((codePoint - 0xD800) << 10) + (low - 0xDC00);
          } else {
            this->appendCodePoint(out, codePoint);
            codePoint = low;
          }
        }
        this->appendCodePoint(out, codePoint);
        break;
      }
      default:
        return false;
      }
    }
    return false;
  }

private:
  bool parseHex4(unsigned int &out) {
    if (this->end - this->iter < 4) {
      return false;
    }
    out = 0;
    for (unsigned int i = 0; i < 4; i++) {
      out <<= 4u;
      const char ch = *this->iter++;
      if (ch >= '0' && ch <= '9') {
        out |= static_cast<unsigned int>(ch - '0');
      } else if (ch >= 'a' && ch <= 'f') {
        out |= static_cast<unsigned int>(ch - 'a' + 10);
      } else if (ch >= 'A' && ch <= 'F') {
        out |= static_cast<unsigned int>(ch - 'A' + 10);
      } else {
        return false;
      }
    }
    return true;
  }

  static void appendCodePoint(std::string &out, const unsigned int codePoint) {
    char buf[4];
    const auto size = UnicodeUtil::codePointToUtf8(static_cast<int>(codePoint), buf);
    out.append(buf, size);
  }
};

/// One request case.
struct WireCase {
  std::string flags;
  std::string a;
  std::string r;
  std::string pattern;
};

regex::Flag toFlag(const std::string &flags) {
  auto mode = regex::Mode::BMP;
  auto modifiers = regex::Modifier::NONE;
  if (flags.find('v') != std::string::npos) {
    mode = regex::Mode::UNICODE_SET;
  } else if (flags.find('u') != std::string::npos) {
    mode = regex::Mode::UNICODE;
  }
  if (flags.find('i') != std::string::npos) {
    setFlag(modifiers, regex::Modifier::IGNORE_CASE);
  }
  if (flags.find('m') != std::string::npos) {
    setFlag(modifiers, regex::Modifier::MULTILINE);
  }
  if (flags.find('s') != std::string::npos) {
    setFlag(modifiers, regex::Modifier::DOT_ALL);
  }
  return {mode, modifiers};
}

/// Compile a pattern. A parse or a code generation failure is a compile error (bit 0x04).
Optional<regex::Regex> compileRegex(const std::string &pattern, const regex::Flag flag) {
  regex::Parser parser;
  auto tree = parser(StringRef(pattern), flag);
  if (parser.hasError()) {
    return {};
  }
  regex::CodeGen codeGen;
  return codeGen(std::move(tree));
}

/**
 * Classify a match status which is neither OK nor FAIL. Running out of time or stack is a limit of
 * the host, not an answer of the engine, so it is reported as unsupported (skipped by irx); the
 * remaining failures are reported as exceptions.
 */
int bitsOfStatus(const regex::MatchStatus status) {
  switch (status) {
  case regex::MatchStatus::OK:
  case regex::MatchStatus::FAIL:
    return 0;
  case regex::MatchStatus::TIMEOUT:
  case regex::MatchStatus::STACK_LIMIT:
  case regex::MatchStatus::CANCEL:
    return BIT_SKIP;
  default:
    return BIT_EXCEPTION;
  }
}

/// Result of a single search.
struct Found {
  regex::MatchStatus status{regex::MatchStatus::FAIL};
  std::vector<regex::Capture> captures;
};

/**
 * Search `text` for `re`, starting at code point `start`. With `anchored`, only a match that
 * starts exactly at `start` is accepted: a leftmost-first search tries that position first, so
 * its first match is the anchored one iff it starts there.
 */
Found search(const regex::Regex &re, const StringRef text, const unsigned int start,
             const bool anchored) {
  Found ret;
  auto ctx = regex::tryToCreateMatchContext(re, text, start, ret.captures);
  if (!ctx) {
    ret.status = ctx.asErr();
    return ret;
  }
  auto &matchCtx = ctx.asOk();
  regex::Timer timer{std::chrono::milliseconds(MATCH_TIMEOUT_MSEC)};
  ret.status = regex::match(re, matchCtx, makeObserver(timer));
  if (ret.status == regex::MatchStatus::OK && anchored &&
      (!ret.captures[0] || ret.captures[0].offset != matchCtx.getStartOffset())) {
    ret.status = regex::MatchStatus::FAIL;
    ret.captures.clear();
  }
  return ret;
}

/// Code point offset of a byte offset (irx picks offsets at character boundaries of the subject).
unsigned int toCodePointOffset(const StringRef text, size_t byteOffset) {
  if (byteOffset > text.size()) {
    byteOffset = text.size();
  }
  unsigned int count = 0;
  const char *const limit = text.begin() + byteOffset;
  for (const char *iter = text.begin(); iter < limit; count++) {
    const auto size = UnicodeUtil::utf8ByteSize(static_cast<unsigned char>(*iter));
    iter += size ? size : 1;
  }
  return count;
}

/// Split the `"<flags>@<a>,<r>"` of the offset modes into the flags and the two start offsets,
/// which are in the host's unit (UTF-8 bytes).
void splitOffsets(const std::string &flags, std::string &modifiers, size_t &offA, size_t &offR) {
  modifiers = flags;
  offA = 0;
  offR = 0;
  const auto at = modifiers.find('@');
  if (at == std::string::npos) {
    return;
  }
  char *end = nullptr;
  offA = std::strtoul(modifiers.data() + at + 1, &end, 10);
  if (end != nullptr && *end == ',') {
    offR = std::strtoul(end + 1, nullptr, 10);
  }
  modifiers.resize(at);
}

/**
 * Writer of the per-case result. A position is 2 or 4 hex digits (`ff` / `ffff` for "no match");
 * a failed case is `fe`/`fffe`, then the failure bits, then zeros for the remaining positions.
 */
class Wire {
private:
  const bool wide;

public:
  explicit Wire(const bool wide) : wide(wide) {}

  unsigned int digits() const { return this->wide ? 4 : 2; }

  void put(std::string &out, const long value) const {
    if (value < 0) {
      out.append(this->digits(), 'f');
      return;
    }
    char buf[16];
    snprintf(buf, sizeof(buf), "%0*lx", static_cast<int>(this->digits()), value);
    out.append(buf);
  }

  void putFailure(std::string &out, const int bits, const unsigned int positions) const {
    char buf[16];
    if (this->wide) {
      snprintf(buf, sizeof(buf), "fffe%04x", bits & 0xff);
    } else {
      snprintf(buf, sizeof(buf), "fe%02x", bits & 0xff);
    }
    out.append(buf);
    out.append(static_cast<size_t>(positions - 2) * this->digits(), '0');
  }

  static void putBits(std::string &out, const int bits) {
    char buf[8];
    snprintf(buf, sizeof(buf), "%02x", bits & 0xff);
    out.append(buf);
  }
};

/// Replace the partial result of a case with a failure record (all of its positions).
void failCase(std::string &out, const Wire &wire, const int bits, const unsigned int positions) {
  out.clear();
  wire.putFailure(out, bits, positions);
}

/**
 * Wrap a pattern so that it has to consume the whole subject. The two negative lookarounds are
 * free of `m`-dependent behaviour (unlike `^` and `$`) and add no capture group.
 */
std::string wrapFullMatch(const std::string &pattern) {
  std::string out;
  out.reserve(pattern.size() + 32);
  out += "(?<![\\s\\S])(?:";
  out += pattern;
  out += ")(?![\\s\\S])";
  return out;
}

/// Full match of A and R (modes interp and repeat).
int runFullMatch(const WireCase &c, const bool repeat) {
  const auto re = compileRegex(wrapFullMatch(c.pattern), toFlag(c.flags));
  if (!re.hasValue()) {
    return BIT_SYNTAX;
  }
  const StringRef subj[2] = {StringRef(c.a), StringRef(c.r)};
  int bits = 0;
  for (int rep = 0; rep < (repeat ? 2 : 1); rep++) {
    for (int k = 0; k < 2; k++) {
      const auto found = search(re.unwrap(), subj[k], 0, false);
      if (const int failed = bitsOfStatus(found.status)) {
        return failed;
      }
      if (found.status == regex::MatchStatus::OK) {
        bits |= RUN_BITS[rep][k];
      }
    }
  }
  return bits;
}

/// Span of the first match of A and R (modes span, lspan, ospan, aspan).
void runSpan(const WireCase &c, const Options &opt, std::string &out) {
  const Wire wire(opt.wide);
  std::string modifiers;
  size_t offA = 0;
  size_t offR = 0;
  const bool offsetMode = opt.mode == Mode::OFFSET || opt.mode == Mode::STICKY;
  if (offsetMode) {
    splitOffsets(c.flags, modifiers, offA, offR);
  } else {
    modifiers = c.flags;
  }
  const auto re = compileRegex(c.pattern, toFlag(modifiers));
  if (!re.hasValue()) {
    failCase(out, wire, BIT_SYNTAX, 4);
    return;
  }
  const StringRef subj[2] = {StringRef(c.a), StringRef(c.r)};
  const size_t offs[2] = {offA, offR};
  for (int k = 0; k < 2; k++) {
    const auto start = offsetMode ? toCodePointOffset(subj[k], offs[k]) : 0;
    const auto found = search(re.unwrap(), subj[k], start, opt.mode == Mode::STICKY);
    if (const int failed = bitsOfStatus(found.status)) {
      failCase(out, wire, failed, 4);
      return;
    }
    if (found.status == regex::MatchStatus::OK && found.captures[0]) {
      wire.put(out, found.captures[0].offset);
      wire.put(out, found.captures[0].endOffset());
    } else {
      wire.put(out, -1);
      wire.put(out, -1);
    }
  }
}

/// Whole match and groups 1..6 of A and R (modes capture and lcapture).
void runCapture(const WireCase &c, const Options &opt, std::string &out) {
  const Wire wire(opt.wide);
  const auto re = compileRegex(c.pattern, toFlag(c.flags));
  if (!re.hasValue()) {
    failCase(out, wire, BIT_SYNTAX, 2 * CAP_PAIRS);
    return;
  }
  const StringRef subj[2] = {StringRef(c.a), StringRef(c.r)};
  for (int k = 0; k < 2; k++) {
    const auto found = search(re.unwrap(), subj[k], 0, false);
    if (const int failed = bitsOfStatus(found.status)) {
      failCase(out, wire, failed, 2 * CAP_PAIRS);
      return;
    }
    for (unsigned int g = 0; g < CAP_PAIRS; g++) {
      if (found.status == regex::MatchStatus::OK && g < found.captures.size() &&
          found.captures[g]) {
        wire.put(out, found.captures[g].offset);
        wire.put(out, found.captures[g].endOffset());
      } else {
        wire.put(out, -1);
        wire.put(out, -1);
      }
    }
  }
}

/// The first matches of a global search of A and R (mode gspan).
void runGlobal(const WireCase &c, const Options &opt, std::string &out) {
  const Wire wire(opt.wide);
  const auto re = compileRegex(c.pattern, toFlag(c.flags));
  if (!re.hasValue()) {
    failCase(out, wire, BIT_SYNTAX, 2 * 2 * GLOBAL_MATCHES);
    return;
  }
  const StringRef subj[2] = {StringRef(c.a), StringRef(c.r)};
  for (int k = 0; k < 2; k++) {
    std::vector<std::pair<unsigned int, unsigned int>> spans;
    regex::Timer timer{std::chrono::milliseconds(MATCH_TIMEOUT_MSEC)};
    // The consumer returns false once the matches irx checks are collected: that suspends the
    // iteration (MatchStatus::CONSUMED_LIMIT) instead of scanning the rest of the subject.
    auto consumer = [&spans](const ArrayRef<regex::Capture> captures) {
      spans.emplace_back(captures[0].offset, captures[0].endOffset());
      return spans.size() < GLOBAL_MATCHES;
    };
    const auto status =
        regex::matchAll(re.unwrap(), subj[k], 0, consumer, makeObserver(timer));
    if (status != regex::MatchStatus::OK && status != regex::MatchStatus::CONSUMED_LIMIT) {
      if (const int failed = bitsOfStatus(status)) {
        failCase(out, wire, failed, 2 * 2 * GLOBAL_MATCHES);
        return;
      }
    }
    for (unsigned int m = 0; m < GLOBAL_MATCHES; m++) {
      if (m < spans.size()) {
        wire.put(out, spans[m].first);
        wire.put(out, spans[m].second);
      } else {
        wire.put(out, -1);
        wire.put(out, -1);
      }
    }
  }
}

/// Answer one case and append its result to `out`. Each case builds its own record, so a failure
/// (which replaces the record) never disturbs the results already collected for the batch.
void runCase(const WireCase &c, const Options &opt, std::string &out) {
  std::string result;
  switch (opt.mode) {
  case Mode::INTERP:
  case Mode::REPEAT:
    Wire::putBits(result, runFullMatch(c, opt.repeat));
    break;
  case Mode::SPAN:
  case Mode::LONG_SPAN:
  case Mode::OFFSET:
  case Mode::STICKY:
    runSpan(c, opt, result);
    break;
  case Mode::CAPTURE:
  case Mode::LONG_CAPTURE:
    runCapture(c, opt, result);
    break;
  case Mode::GLOBAL:
    runGlobal(c, opt, result);
    break;
  case Mode::BENCH: // not a correctness mode: 2 result bits and three 12-digit nanosecond fields
    result.append("fe40");
    result.append(36, '0');
    break;
  }
  out += result;
}

/**
 * Parse one request line and append its response line to `out`. Returns false on a malformed
 * request.
 */
bool handleRequest(const char *line, const Options &opt, std::string &out) {
  const char *const end = line + std::strlen(line);
  const char *iter = line;
  while (iter != end && *iter == ' ') {
    iter++;
  }
  out.clear();
  if (iter == end || *iter != '[') {
    return true; // ignore an empty or unrelated line
  }
  iter++;
  char *seqEnd = nullptr;
  const long long seq = std::strtoll(iter, &seqEnd, 10);
  if (seqEnd == iter) {
    return false;
  }
  iter = seqEnd;
  char buf[32];
  snprintf(buf, sizeof(buf), "%lld ", seq);
  out.append(buf);
  CaseParser parser(iter, end);
  parser.skipSpaces();
  if (!parser.consume(',')) {
    return false;
  }
  parser.skipSpaces();
  if (!parser.consume('[')) {
    return false;
  }
  WireCase wireCase;
  for (;;) {
    parser.skipSpaces();
    if (parser.atEnd()) {
      return false;
    }
    if (parser.consume(']')) {
      break;
    }
    if (parser.consume(',')) {
      continue;
    }
    if (!parser.consume('[') || !parser.parseValue(wireCase.flags) ||
        !parser.skipAndConsume(',') || !parser.parseValue(wireCase.a) ||
        !parser.skipAndConsume(',') || !parser.parseValue(wireCase.r) ||
        !parser.skipAndConsume(',') || !parser.parseValue(wireCase.pattern) ||
        !parser.skipAndConsume(']')) {
      return false;
    }
    runCase(wireCase, opt, out);
  }
  out += '\n';
  return true;
}

Mode toMode(const char *name, Options &opt) {
  if (std::strcmp(name, "repeat") == 0 || std::strcmp(name, "tierup") == 0) {
    opt.repeat = true;
    return Mode::REPEAT;
  }
  if (std::strcmp(name, "span") == 0) {
    return Mode::SPAN;
  }
  if (std::strcmp(name, "lspan") == 0) {
    opt.wide = true;
    return Mode::LONG_SPAN;
  }
  if (std::strcmp(name, "ospan") == 0) {
    return Mode::OFFSET;
  }
  if (std::strcmp(name, "aspan") == 0) {
    return Mode::STICKY;
  }
  if (std::strcmp(name, "capture") == 0) {
    return Mode::CAPTURE;
  }
  if (std::strcmp(name, "lcapture") == 0) {
    opt.wide = true;
    return Mode::LONG_CAPTURE;
  }
  if (std::strcmp(name, "gspan") == 0) {
    return Mode::GLOBAL;
  }
  if (std::strcmp(name, "bench") == 0) {
    return Mode::BENCH;
  }
  return Mode::INTERP; // "interp" and anything else irx does not name explicitly
}

} // namespace

int main(int argc, char **argv) {
  const char *const modeName = argc > 1 ? argv[1] : "interp";
  Options opt;
  opt.mode = toMode(modeName, opt);

  printf("ready arsh-" X_INFO_VERSION " mode=%s\n", modeName);
  fflush(stdout);

  char *line = nullptr;
  size_t cap = 0;
  ssize_t size;
  std::string out;
  while ((size = getline(&line, &cap, stdin)) > 0) {
    if (!handleRequest(line, opt, out)) {
      fprintf(stderr, "arsh_host: malformed request\n");
      free(line);
      return 1;
    }
    if (!out.empty()) {
      fwrite(out.data(), sizeof(char), out.size(), stdout);
      fflush(stdout);
    }
  }
  free(line);
  return 0;
}
