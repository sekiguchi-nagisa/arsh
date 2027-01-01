/*
 * Copyright (C) 2023 Nagisa Sekiguchi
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

#include "keycode.h"
#include "io.h"
#include "keyname_lex.h"
#include "logger.h"
#include "misc/format.hpp"
#include "misc/num_util.hpp"
#include "misc/unicode.hpp"

namespace arsh {

const char *toString(ModifierKey modifier) {
  switch (modifier) {
#define GEN_CASE(E, B, S)                                                                          \
  case ModifierKey::E:                                                                             \
    return S;
    EACH_MODIFIER_KEY(GEN_CASE)
#undef GEN_CASE
  default:
    return "";
  }
}

const char *toString(FunctionKey funcKey) {
  switch (funcKey) {
#define GEN_CASE(E, S)                                                                             \
  case FunctionKey::E:                                                                             \
    return S;
    EACH_FUNCTION_KEY(GEN_CASE)
#undef GEN_CASE
  default:
    return "";
  }
}

// ######################
// ##     KeyEvent     ##
// ######################

static bool isShifted(int ch) { return ch >= 'A' && ch <= 'Z'; }

static int unshift(int ch) { return (ch - 'A') + 'a'; }

static bool isShiftableOrSpace(int ch) { return isShiftable(ch) || ch == ' '; }

static int parseNum(StringRef &seq, int defaultValue) {
  StringRef::size_type pos = 0;
  while (pos < seq.size() && isDigit(seq[pos])) {
    pos++;
  }
  if (pos) {
    StringRef param = seq.slice(0, pos);
    seq = seq.substr(pos);
    const auto ret = convertToNum10<int32_t>(param.begin(), param.end());
    if (!ret || ret.value < 0) {
      return -1;
    }
    return ret.value;
  }
  return defaultValue;
}

static FunctionKey resolveTildeFuncKey(int num) {
  switch (num) {
  case 1:
    return FunctionKey::HOME; // for GNU Screen
  case 2:
    return FunctionKey::INSERT;
  case 3:
    return FunctionKey::DELETE;
  case 4:
    return FunctionKey::END; // for GNU Screen
  case 5:
    return FunctionKey::PAGE_UP;
  case 6:
    return FunctionKey::PAGE_DOWN;
  case 7:
    return FunctionKey::HOME;
  case 8:
    return FunctionKey::END;
  case 11:
    return FunctionKey::F1;
  case 12:
    return FunctionKey::F2;
  case 13:
    return FunctionKey::F3;
  case 14:
    return FunctionKey::F4;
  case 15:
    return FunctionKey::F5;
  case 17:
    return FunctionKey::F6;
  case 18:
    return FunctionKey::F7;
  case 19:
    return FunctionKey::F8;
  case 20:
    return FunctionKey::F9;
  case 21:
    return FunctionKey::F10;
  case 23:
    return FunctionKey::F11;
  case 24:
    return FunctionKey::F12;
  case 29:
    return FunctionKey::MENU;
  case 200:
    return FunctionKey::BRACKET_START;
  default:
    break;
  }
  return FunctionKey::ESCAPE; // not found
}

static FunctionKey resolveUFuncKey(int num) {
  switch (num) {
  case 9:
    return FunctionKey::TAB;
  case 13:
    return FunctionKey::ENTER;
  case 27:
    return FunctionKey::ESCAPE;
  case 127:
    return FunctionKey::BACKSPACE;
  // case 57358:
  //   return FunctionKey::CAPS_LOCK;
  // case 57359:
  //   return FunctionKey::SCROLL_LOCK;
  // case 57360:
  //   return FunctionKey::NUM_LOCK;
  case 57361:
    return FunctionKey::PRINT_SCREEN;
  case 57362:
    return FunctionKey::PAUSE;
  case 57363:
    return FunctionKey::MENU;
  case 57414: // KP_ENTER
    return FunctionKey::ENTER;
  case 57417: // KP_LEFT
    return FunctionKey::LEFT;
  case 57418: // KP_RIGHT
    return FunctionKey::RIGHT;
  case 57419: // KP_UP
    return FunctionKey::UP;
  case 57420: // KP_DOWN
    return FunctionKey::DOWN;
  case 57421: // KP_PAGE_UP
    return FunctionKey::PAGE_UP;
  case 57422: // KP_PAGE_DOWN
    return FunctionKey::PAGE_DOWN;
  case 57423: // KP_HOME
    return FunctionKey::HOME;
  case 57424: // KP_END
    return FunctionKey::END;
  case 57425: // KP_INSERT
    return FunctionKey::INSERT;
  case 57426: // KP_DELETE
    return FunctionKey::DELETE;
  // case 57427: // KP_BEGIN
  default:
    break;
  }
  return FunctionKey::BRACKET_START; // not found
}

static int remapNumpadNonFuncKey(int num) {
  switch (num) {
  case 57399: // KP_0
    return '0';
  case 57400: // KP_1
    return '1';
  case 57401: // KP_2
    return '2';
  case 57402: // KP_3
    return '3';
  case 57403: // KP_4
    return '4';
  case 57404: // KP_5
    return '5';
  case 57405: // KP_6
    return '6';
  case 57406: // KP_7
    return '7';
  case 57407: // KP_8
    return '8';
  case 57408: // KP_9
    return '9';
  case 57409: // KP_DECIMAL
    return '.';
  case 57410: // KP_DIVIDE
    return '/';
  case 57411: // KP_MULTIPLY
    return '*';
  case 57412: // KP_SUBTRACT
    return '-';
  case 57413: // KP_ADD
    return '+';
  case 57415: // KP_EQUAL
    return '=';
  case 57416: // KP_SEPARATOR
    return ',';
  default:
    break;
  }
  return num;
}

static Optional<KeyEvent> resolveCodePoint(int num, ModifierKey modifiers, int alternateCode) {
  num = remapNumpadNonFuncKey(num);

  // ignore Unicode Private Use Area (kitty may treat theme as additional functional keys)
  if (num >= 57344 && num <= 63743) {
    return {};
  }
  if (alternateCode > -1 && !hasFlag(modifiers, ModifierKey::SHIFT)) {
    return {}; // invalid alternate code (need shift modifier)
  }
  if (hasFlag(modifiers, ModifierKey::SHIFT) && alternateCode > -1 && !isShiftable(num)) {
    num = alternateCode;
    unsetFlag(modifiers, ModifierKey::SHIFT);
  }
  return KeyEvent(num, modifiers);
}

static Optional<KeyEvent> resolveCSI(int num, ModifierKey modifiers, int alternateCode,
                                     const char finalByte) {
  switch (finalByte) {
  case 'A':
    if (num == 1) {
      return KeyEvent(FunctionKey::UP, modifiers);
    }
    break;
  case 'B':
    if (num == 1) {
      return KeyEvent(FunctionKey::DOWN, modifiers);
    }
    break;
  case 'C':
    if (num == 1) {
      return KeyEvent(FunctionKey::RIGHT, modifiers);
    }
    break;
  case 'D':
    if (num == 1) {
      return KeyEvent(FunctionKey::LEFT, modifiers);
    }
    break;
  case 'F':
    if (num == 1) {
      return KeyEvent(FunctionKey::END, modifiers);
    }
    break;
  case 'H':
    if (num == 1) {
      return KeyEvent(FunctionKey::HOME, modifiers);
    }
    break;
  case 'P':
    if (num == 1) {
      return KeyEvent(FunctionKey::F1, modifiers);
    }
    break;
  case 'Q':
    if (num == 1) {
      return KeyEvent(FunctionKey::F2, modifiers);
    }
    break;
  case 'R':
    if (num == 1) {
      return KeyEvent(FunctionKey::F3, modifiers);
    }
    break;
  case 'S':
    if (num == 1) {
      return KeyEvent(FunctionKey::F4, modifiers);
    }
    break;
  case 'Z':
    if (num == 1) {
      return KeyEvent(FunctionKey::TAB, modifiers | ModifierKey::SHIFT);
    }
    break;
  case 'u':
    if (auto funcKey = resolveUFuncKey(num); funcKey != FunctionKey::BRACKET_START) {
      return KeyEvent(funcKey, modifiers);
    }
    return resolveCodePoint(num, modifiers, alternateCode);
  case '~':
    if (auto funcKey = resolveTildeFuncKey(num); funcKey != FunctionKey::ESCAPE) {
      return KeyEvent(funcKey, modifiers);
    }
    break;
  default:
    break;
  }
  return {};
}

static constexpr unsigned int numOfModifiers() {
  constexpr ModifierKey table[] = {
#define GEN_TABLE(E, D, S) ModifierKey::E,
      EACH_MODIFIER_KEY(GEN_TABLE)
#undef GEN_TABLE
  };
  return std::size(table);
}

static constexpr ModifierKey fillModifiers() {
  ModifierKey modifiers{};
  constexpr ModifierKey table[] = {
#define GEN_TABLE(E, D, S) ModifierKey::E,
      EACH_MODIFIER_KEY(GEN_TABLE)
#undef GEN_TABLE
  };
  for (auto &e : table) {
    setFlag(modifiers, e);
  }
  return modifiers;
}

static Optional<ModifierKey> parseModifier(StringRef &seq) {
  constexpr unsigned int MODIFIER_MASK = toUnderlying(fillModifiers());
  static_assert(MODIFIER_MASK <= UINT8_MAX);
  int v = parseNum(seq, 0);
  if (v < 0 || v > UINT8_MAX + 1) {
    return {};
  }
  ModifierKey modifiers{};
  if (v) {
    modifiers = static_cast<ModifierKey>((static_cast<unsigned int>(v) - 1) & MODIFIER_MASK);
  }
  return modifiers;
}

static Optional<KeyEvent> parseCSISeq(StringRef seq) {
  assert(!seq.empty());
  ModifierKey modifiers{};
  int alternateCode = -1;
  const char finalByte = seq.back();
  seq.removeSuffix(1);

  // extract param bytes (number)
  const int num = parseNum(seq, 1);
  if (num < 0) {
    goto ERROR;
  }

  // modifyOtherKeys ( \e[27;modifier;code~ )
  if (finalByte == '~' && num == 27 && !seq.empty() && seq[0] == ';') {
    seq.removePrefix(1);
    if (auto ret = parseModifier(seq); ret.hasValue()) {
      modifiers = ret.unwrap();
    } else {
      goto ERROR;
    }
    if (seq.empty() || seq[0] != ';') {
      goto ERROR;
    }
    seq.removePrefix(1);
    const int num2 = parseNum(seq, 0);
    if (num2 <= 0 || !seq.empty()) {
      goto ERROR;
    }
    return resolveCSI(num2, modifiers, -1, 'u');
  }

  if (!seq.empty() && seq[0] == ':') { // alternate key
    seq.removePrefix(1);
    if (seq.empty()) {
      goto ERROR;
    }
    if (seq[0] != ':') {
      alternateCode = parseNum(seq, -1);
      if (alternateCode < 0) {
        goto ERROR;
      }
    }
  }
  if (!seq.empty() && seq[0] == ':') { // base-layout key
    seq.removePrefix(1);
    if (parseNum(seq, -1) < 0) { // TODO: support base-layout key (currently, parse but ignore)
      goto ERROR;
    }
  }

  // extract modifiers (number)
  if (seq.empty()) { // do nothing
  } else if (seq[0] == ';') {
    seq.removePrefix(1);
    if (auto ret = parseModifier(seq); ret.hasValue()) {
      modifiers = ret.unwrap();
    } else {
      goto ERROR;
    }
  } else {
    goto ERROR;
  }

  // event type
  if (!seq.empty() && seq[0] == ':') {
    seq.removePrefix(1);
    if (parseNum(seq, -1) != 1) { // only accept '1' (press event)
      goto ERROR;
    }
  }

  // TODO: associated text of kitty protocol
  if (seq.empty()) {
    return resolveCSI(num, modifiers, alternateCode, finalByte);
  }

ERROR:
  return {};
}

static Optional<KeyEvent> resolveSS3(ModifierKey modifiers, const char finalByte) {
  switch (finalByte) {
  case 'A':
    return KeyEvent(FunctionKey::UP, modifiers);
  case 'B':
    return KeyEvent(FunctionKey::DOWN, modifiers);
  case 'C':
    return KeyEvent(FunctionKey::RIGHT, modifiers);
  case 'D':
    return KeyEvent(FunctionKey::LEFT, modifiers);
  case 'F':
    return KeyEvent(FunctionKey::END, modifiers);
  case 'H':
    return KeyEvent(FunctionKey::HOME, modifiers);
  case 'P':
    return KeyEvent(FunctionKey::F1, modifiers);
  case 'Q':
    return KeyEvent(FunctionKey::F2, modifiers);
  case 'R':
    return KeyEvent(FunctionKey::F3, modifiers);
  case 'S':
    return KeyEvent(FunctionKey::F4, modifiers);
  case 'o': // KP_DIVIDE
    return KeyEvent('/', modifiers);
  case 'j': // KP_MULTIPLY
    return KeyEvent('*', modifiers);
  case 'm': // KP_SUBTRACT
    return KeyEvent('-', modifiers);
  case 'k': // KP_ADD
    return KeyEvent('+', modifiers);
  case 'M': // KP_ENTER
    return KeyEvent(FunctionKey::ENTER, modifiers);
  case 'n': // KP_DECIMAL
    return KeyEvent('.', modifiers);
  case 'l':
    return KeyEvent(',', modifiers);
  case 'p': // KP_0
    return KeyEvent('0', modifiers);
  case 'q': // KP_1
    return KeyEvent('1', modifiers);
  case 'r': // KP_2
    return KeyEvent('2', modifiers);
  case 's': // KP_3
    return KeyEvent('3', modifiers);
  case 't': // KP_4
    return KeyEvent('4', modifiers);
  case 'u': // KP_5
    return KeyEvent('5', modifiers);
  case 'v': // KP_6
    return KeyEvent('6', modifiers);
  case 'w': // KP_7
    return KeyEvent('7', modifiers);
  case 'x': // KP_8
    return KeyEvent('8', modifiers);
  case 'y': // KP_9
    return KeyEvent('9', modifiers);
  default:
    return {};
  }
}

static Optional<KeyEvent> parseSS3Seq(StringRef seq) {
  ModifierKey modifiers{};
  const char finalByte = seq.back();
  seq.removeSuffix(1);

  if (!seq.empty()) { // parse modifier
    if (auto ret = parseModifier(seq); ret.hasValue()) {
      modifiers = ret.unwrap();
    } else {
      return {};
    }
  }
  if (!seq.empty()) {
    return {};
  }
  return resolveSS3(modifiers, finalByte);
}

Optional<KeyEvent> KeyEvent::fromEscapeSeq(const StringRef seq) {
  if (seq.empty() || !isControlChar(seq[0])) {
    return {};
  }
  if (seq.size() == 1) { // C0 control codes
    if (auto funcKey = resolveUFuncKey(seq[0]); funcKey != FunctionKey::BRACKET_START) {
      return KeyEvent(funcKey); // for TAB, ENTER, ESC, BACKSPACE
    }
    auto v = static_cast<unsigned char>(seq[0]);
    v ^= 64u;
    assert(isCaretTarget(v));
    if (isShifted(v)) {
      v = unshift(v);
    }
    return KeyEvent(v, ModifierKey::CTRL);
  }
  if (seq[0] != '\x1b') {
    return {};
  }
  if (seq.size() == 2) { // ESC ?
    int ch = static_cast<unsigned char>(seq[1]);
    if (ch >= 0 && ch <= 127) {
      auto modifiers = ModifierKey::ALT;
      if (isControlChar(ch)) {
        if (auto funcKey = resolveUFuncKey(ch); funcKey != FunctionKey::BRACKET_START) {
          return KeyEvent(funcKey, ModifierKey::ALT); // for TAB, ENTER, ESC, BACKSPACE
        }
        setFlag(modifiers, ModifierKey::CTRL);
        auto v = static_cast<unsigned char>(ch);
        v ^= 64u;
        ch = v;
        if (isShifted(ch)) {
          ch = unshift(ch);
        }
      }
      if (isShifted(ch)) {
        setFlag(modifiers, ModifierKey::SHIFT);
        ch = unshift(ch);
      }
      return KeyEvent(ch, modifiers);
    }
    return {};
  }
  if (seq[1] == 'O' && seq.size() >= 3) { // SS3 ( ESC O ?)
    return parseSS3Seq(seq.substr(2));
  }
  if (const char next = seq[1]; next == '[') { // 'ESC [ ?'
    auto ret = parseCSISeq(seq.substr(2));
    if (ret.hasValue() && ret.unwrap().isBracketedPasteStart() && seq != BRACKET_START) {
      return {}; // only accept the '\x1b[200~' sequence (ignore extra modifiers)
    }
    return ret;
  } else if (next == '\x1b' && seq.size() == 4 && seq[2] == '[') {
    FunctionKey funcKey;
    switch (seq[3]) { // '\e \e [ ?' (alt+arrow in macOS terminal.app)
    case 'A':
      funcKey = FunctionKey::UP;
      break;
    case 'B':
      funcKey = FunctionKey::DOWN;
      break;
    case 'C':
      funcKey = FunctionKey::RIGHT;
      break;
    case 'D':
      funcKey = FunctionKey::LEFT;
      break;
    default:
      return {};
    }
    return KeyEvent(funcKey, ModifierKey::ALT);
  }
  return {};
}

static std::string normalizeIdentifier(const StringRef ref) {
  std::string value;
  for (char ch : ref) {
    if (ch == '_') {
      continue;
    }
    if (isShifted(ch)) {
      ch = static_cast<char>(unshift(ch));
    }
    value += ch;
  }
  return value;
}

static std::unordered_map<std::string, ModifierKey> initModifierMap() {
  std::unordered_map<std::string, ModifierKey> ret;
  constexpr unsigned int N = numOfModifiers();
  for (unsigned int i = 0; i < N; i++) {
    const auto modifier = static_cast<ModifierKey>(1u << i);
    std::string key = normalizeIdentifier(toString(modifier));
    assert(!key.empty());
    ret.emplace(std::move(key), modifier);
  }
  return ret;
}

static const ModifierKey *lookupModifier(const std::string &normalizedKey) {
  static const auto modifierMap = initModifierMap();
  if (auto iter = modifierMap.find(normalizedKey); iter != modifierMap.end()) {
    return &iter->second;
  }
  return nullptr;
}

static constexpr unsigned int numOfFuncKey() {
  constexpr FunctionKey table[] = {
#define GEN_TABLE(E, S) FunctionKey::E,
      EACH_FUNCTION_KEY(GEN_TABLE)
#undef GEN_TABLE
  };
  return std::size(table);
}

static std::unordered_map<std::string, FunctionKey> initFuncKeyMap() {
  std::unordered_map<std::string, FunctionKey> ret;
  constexpr unsigned int N = numOfFuncKey();
  for (unsigned int i = 0; i < N; i++) {
    auto funcKey = static_cast<FunctionKey>(i);
    if (funcKey == FunctionKey::BRACKET_START) {
      continue;
    }
    auto key = normalizeIdentifier(toString(funcKey));
    assert(!key.empty());
    ret.emplace(std::move(key), funcKey);
  }

  // add alias
  constexpr struct {
    char alias[7];
    FunctionKey funcKey;
  } aliasTable[] = {
      {"esc", FunctionKey::ESCAPE},
      {"bs", FunctionKey::BACKSPACE},
      {"ins", FunctionKey::INSERT},
      {"del", FunctionKey::DELETE},
      {"pgup", FunctionKey::PAGE_UP},
      {"pgdn", FunctionKey::PAGE_DOWN},
      /*{"caps", FunctionKey::CAPS_LOCK},*/
      /*{"scrlk", FunctionKey::SCROLL_LOCK},*/
      /*{"numlk", FunctionKey::NUM_LOCK},*/ {"prtsc", FunctionKey::PRINT_SCREEN},
      {"break", FunctionKey::PAUSE},
  };
  for (auto &e : aliasTable) {
    ret.emplace(e.alias, e.funcKey);
  }
  return ret;
}

static const FunctionKey *lookupFuncKey(const std::string &normalizedKey) {
  static const auto funcKeyMap = initFuncKeyMap();
  if (auto iter = funcKeyMap.find(normalizedKey); iter != funcKeyMap.end()) {
    return &iter->second;
  }
  return nullptr;
}

static char lookupAsciiChar(const std::string &normalizedKey) {
  constexpr struct {
    char abbr[7];
    char ch;
  } entries[] = {{"space", ' '}, {"plus", '+'}, {"minus", '-'}};
  for (auto &e : entries) {
    if (e.abbr == normalizedKey) {
      return e.ch;
    }
  }
  return '\0';
}

class KeyNameParser {
private:
  KeyNameLexer lexer;
  Token token;
  KeyNameTokenKind kind{};
  ModifierKey modifiers{};
  std::string *err{nullptr};

public:
  KeyNameParser(StringRef ref, std::string *err) : lexer(ref), err(err) {}

  /**
   * sequence : modifier ('+' | '-') sequence
   *          | ASCII_CHAR
   *          | funcKey
   * modifier : IDENTIFIER
   * funcKey  : IDENTIFIER
   */
  Optional<KeyEvent> operator()() {
    this->fetchNext();

    KeyEvent event;
    std::string key;
    while (this->kind == KeyNameTokenKind::IDENTIFIER) {
      key = this->getNormalizedKey();
      auto *modifier = lookupModifier(key);
      if (!modifier) {
        break;
      }
      this->fetchNext();
      if (this->kind == KeyNameTokenKind::PLUS || this->kind == KeyNameTokenKind::MINUS) {
        this->fetchNext();
        setFlag(this->modifiers, *modifier);
        key.clear();
      } else {
        if (this->err) {
          *err += "need '+' or '-' after modifier";
        }
        goto ERROR;
      }
    }

    switch (this->kind) {
    case KeyNameTokenKind::ASCII_CHAR:
    case KeyNameTokenKind::PLUS:
    case KeyNameTokenKind::MINUS: {
      StringRef ref = this->getTokenText();
      assert(ref.size() == 1);
      char ch = ref[0];
      if (hasFlag(this->modifiers, ModifierKey::SHIFT) && !isShiftableOrSpace(ch)) {
        this->reportShiftError();
        goto ERROR;
      }
      if (isShifted(ch)) {
        ch = static_cast<char>(unshift(ch));
        setFlag(this->modifiers, ModifierKey::SHIFT);
      }
      event = KeyEvent(ch, this->modifiers);
      this->fetchNext();
      break;
    }
    case KeyNameTokenKind::IDENTIFIER: {
      assert(!key.empty());
      if (auto *funcKey = lookupFuncKey(key)) {
        event = KeyEvent(*funcKey, this->modifiers);
      } else if (char ch = lookupAsciiChar(key); ch != '\0') {
        if (hasFlag(this->modifiers, ModifierKey::SHIFT) && !isShiftableOrSpace(ch)) {
          this->reportShiftError();
          goto ERROR;
        }
        event = KeyEvent(ch, this->modifiers);
      } else {
        if (this->err) {
          *this->err += "unrecognized modifier or function key: ";
          *this->err += this->getTokenText();
        }
        goto ERROR;
      }
      this->fetchNext();
      break;
    }
    default:
      if (this->err) {
        *this->err += "need modifiers or keyname: ";
        *this->err += this->getTokenText();
      }
      goto ERROR;
    }

    if (this->kind == KeyNameTokenKind::EOS) {
      return event;
    }
    if (this->err) {
      *this->err += "invalid token: ";
      *this->err += this->lexer.toStrRef(this->token);
    }

  ERROR:
    return {};
  }

private:
  void fetchNext() { this->kind = this->lexer.nextToken(this->token); }

  void reportShiftError() const {
    if (this->err) {
      *this->err += "shift modifier is only allowed with lower letter or function key";
    }
  }

  StringRef getTokenText() const { return this->lexer.toStrRef(this->token); }

  std::string getNormalizedKey() const { return normalizeIdentifier(this->getTokenText()); }
};

Optional<KeyEvent> KeyEvent::fromKeyName(StringRef ref, std::string *err) {
  KeyNameParser parser(ref, err);
  return parser();
}

std::string KeyEvent::parseCaret(StringRef caret) {
  std::string value;
  auto size = caret.size();
  for (StringRef::size_type i = 0; i < size; i++) {
    char ch = caret[i];
    if (ch == '^' && i + 1 < size && isCaretTarget(caret[i + 1])) {
      i++;
      unsigned int v = static_cast<unsigned char>(caret[i]);
      v ^= 64u;
      assert(isControlChar(static_cast<int>(v)));
      ch = static_cast<char>(static_cast<int>(v));
    }
    value += ch;
  }
  return value;
}

std::string KeyEvent::toCaret(StringRef value) {
  std::string ret;
  for (char ch : value) {
    if (isControlChar(ch)) {
      unsigned int v = static_cast<unsigned char>(ch);
      v ^= 64u;
      assert(isCaretTarget(static_cast<int>(v)));
      ret += '^';
      ret += static_cast<char>(static_cast<int>(v));
    } else {
      ret += ch;
    }
  }
  return ret;
}

std::string KeyEvent::toString() const {
  std::string ret;
  constexpr unsigned int N = numOfModifiers();
  for (unsigned int i = 0; i < N; i++) {
    const auto modifier = static_cast<ModifierKey>(1u << i);
    if (this->hasModifier(modifier)) {
      ret += arsh::toString(modifier);
      ret += '+';
    }
  }
  if (this->isFuncKey()) {
    ret += arsh::toString(this->asFuncKey());
  } else if (this->asCodePoint() == ' ') {
    ret += "space";
  } else {
    char buf[4];
    const unsigned int len = UnicodeUtil::codePointToUtf8(this->asCodePoint(), buf);
    ret.append(buf, len);
  }
  return ret;
}

// ###########################
// ##     KeyCodeReader     ##
// ###########################

class ReadDeadline {
private:
  using timepoint = std::chrono::time_point<std::chrono::steady_clock>;

  static auto now() { return timepoint::clock::now(); }

  bool enabled{false};
  timepoint deadline;

public:
  explicit ReadDeadline(int timeoutMSec)
      : enabled(timeoutMSec > -1), deadline(now() + std::chrono::milliseconds(timeoutMSec)) {}

  int remainMSec() const {
    if (!this->enabled) {
      return -1;
    }
    const auto d = std::chrono::ceil<std::chrono::milliseconds>(this->deadline - now()).count();
    return d < 0 ? 0 : static_cast<int>(d);
  }

  int cap(const int timeoutMSec) const {
    if (!this->enabled) {
      return timeoutMSec;
    }
    const int remain = this->remainMSec();
    return timeoutMSec < 0 ? remain : std::min(remain, timeoutMSec);
  }
};

#define READ_AND_APPEND_BYTE()                                                                     \
  do {                                                                                             \
    ssize_t r = this->readAndAppendByte(dl.cap(this->timeout));                                    \
    if (r <= 0) {                                                                                  \
      if (r == -1) {                                                                               \
        return -1; /* read error */                                                                \
      }                                                                                            \
      goto END; /* read timeout or EOF */                                                          \
    }                                                                                              \
  } while (false)

ssize_t KeyCodeReader::readByte(char &ch, const int timeoutMSec) {
  if (this->hasUnread()) {
    ch = this->unread[this->unreadOffset++];
    if (this->unreadOffset == this->unread.size()) {
      this->unread.clear();
      this->unreadOffset = 0;
    }
    return 1;
  }
  return readRetryWithTimeout(this->fd, &ch, 1, timeoutMSec);
}

ssize_t KeyCodeReader::readCodePoint(char (&buf)[8], const ReadDeadline &dl) {
  ssize_t readSize = this->readByte(buf[0], dl.remainMSec());
  if (readSize <= 0) {
    return readSize;
  }
  const unsigned int byteSize = UnicodeUtil::utf8ByteSize(buf[0]);
  for (unsigned int i = 1; i < byteSize; i++) {
    if (const ssize_t r = this->readByte(buf[i], dl.cap(100)); r <= 0) {
      if (r == -1) {
        return -1;
      }
      break;
    }
    readSize++;
  }
  return readSize;
}

ssize_t KeyCodeReader::readRawKeyCode(const AtomicSigSet &watchSigSet, const int timeoutMSec) {
  const ReadDeadline dl(timeoutMSec);
  this->keycode.clear();
  this->event = {};
  if (!this->hasUnread()) {
    const int remain = dl.remainMSec();
    if (remain == 0) { // expired
      return -2;
    }
    sigset_t set;
    sigfillset(&set);
    watchSigSet.iterate([&set](int sigNum) {
      sigdelset(&set, sigNum);
      return true;
    });
    errno = 0;
    if (const int r = waitForInputReady(this->fd, remain, &set); r < 0) {
      return r;
    }
  }

  // read code point
  {
    char buf[8];
    const ssize_t readSize = this->readCodePoint(buf, dl);
    if (readSize <= 0) {
      return readSize;
    }
    assert(readSize > 0 && readSize < 5);
    this->keycode.assign(buf, static_cast<size_t>(readSize));
  }

  if (isEscapeChar(this->keycode[0])) {
    assert(this->keycode.size() == 1);
    READ_AND_APPEND_BYTE();
    if (const char next = this->keycode.back(); next == '[') { // CSI sequence ('\e [ ?')
      READ_AND_APPEND_BYTE();
      char ch = this->keycode.back();

      // try to consume parameter bytes [0-9:;<=>?]
      while (ch >= 0x30 && ch <= 0x3F) {
        READ_AND_APPEND_BYTE();
        ch = this->keycode.back();
      }

      // try to consume intermediate bytes [ !"#$%&'()*+,-./]
      while (ch >= 0x20 && ch <= 0x2F) {
        READ_AND_APPEND_BYTE();
        ch = this->keycode.back();
      }

      // consume a single final byte [@A-Z[\]^_`a-z{|}~]
      if (ch >= 0x40 && ch <= 0x7E) {
        goto END; // valid CSI sequence
      }
    } else if (next == 'O') { // '\e O ?'
      READ_AND_APPEND_BYTE();
      char ch = this->keycode.back();

      // try to consume digits (some terminal emulator emit like '\e O 2 R')
      while (ch >= '0' && ch <= '9') {
        READ_AND_APPEND_BYTE();
        ch = this->keycode.back();
      }
    } else if (next == '\x1b') { // '\e \e [ ?' (alt+arrow in macOS terminal.app)
      READ_AND_APPEND_BYTE();
      if (this->keycode.back() == '[') {
        READ_AND_APPEND_BYTE();
      }
    }
  }
END:
  return static_cast<ssize_t>(this->keycode.size());
}

ssize_t KeyCodeReader::fetch(const AtomicSigSet &watchSigSet) {
  const auto readSize = this->readRawKeyCode(watchSigSet, -1);
  if (readSize <= 0) {
    return readSize;
  }
  this->event = KeyEvent::fromEscapeSeq(this->keycode);
  LOG(TRACE_EDIT, "\n@@ keycode:%s, event:%s", KeyEvent::toCaret(this->keycode).c_str(),
      this->event.hasValue() ? this->event.unwrap().toString().c_str() : "");
  return readSize;
}

bool KeyCodeReader::intoBracketedPasteMode(const FunctionRef<bool(StringRef)> func) {
  errno = 0;
  bool noMem = false;
  while (true) {
    char buf;
    if (const ssize_t r = this->readByte(buf, this->timeout); r <= 0) {
      if (r < 0) {
        if (r == -2) {
          errno = ETIME;
        }
        return false;
      }
      goto END;
    }
    switch (buf) {
    case '\r':
      if (!func({"\n", 1})) { // insert \n instead of \r
        noMem = true;
      }
      continue;
    case '\x1b': { // bracket stop \e[201~
      constexpr char expect[] = {'[', '2', '0', '1', '~'};
      char seq[std::size(expect) + 1];
      seq[0] = '\x1b';
      unsigned int count = 0;
      for (; count < std::size(expect); count++) {
        if (const ssize_t r = this->readByte(seq[count + 1], this->timeout); r <= 0) {
          if (r < 0) {
            if (r == -2) {
              errno = ETIME;
            }
            return false;
          }
          goto END;
        }
        if (seq[count + 1] != expect[count]) {
          if (!func({seq, count + 2})) {
            noMem = true;
          }
          break;
        }
      }
      if (count == std::size(expect)) {
        goto END; // end bracket paste mode
      }
      continue;
    }
    default:
      if (!func({&buf, 1})) {
        noMem = true;
      }
      break;
    }
  }

END:
  if (noMem) {
    errno = ENOMEM;
    return false;
  }
  return true;
}

#define TRY(E)                                                                                     \
  do {                                                                                             \
    if (!(E)) {                                                                                    \
      return {};                                                                                   \
    }                                                                                              \
  } while (false)

// ESC [ rows ; cols R
CursorPos CursorPos::fromDSRCursorPosEscape(StringRef ref) {
  TRY(!ref.empty() && isEscapeChar(ref[0]));
  ref.removePrefix(1);
  TRY(!ref.empty() && ref[0] == '[');
  ref.removePrefix(1);
  CursorPos cursorPos;
  if (const int r = parseNum(ref, 0); r > 0) {
    cursorPos.rows = static_cast<unsigned int>(r);
  } else {
    return {};
  }
  TRY(!ref.empty() && ref[0] == ';');
  ref.removePrefix(1);
  if (const int r = parseNum(ref, 0); r > 0) {
    cursorPos.cols = static_cast<unsigned int>(r);
  } else {
    return {};
  }
  TRY(!ref.empty() && ref[0] == 'R');
  ref.removePrefix(1);
  TRY(ref.empty());
  return cursorPos;
}

DSRStatus KeyCodeReader::readDSRResponse(const AtomicSigSet &watchSigSet, const int timeoutMSec,
                                         CursorPos &cursorPos) {
  const ReadDeadline dl(timeoutMSec);
  std::string unrecognized;
  DSRStatus status;
  while (true) {
    const auto remain = dl.remainMSec();
    if (remain == 0) {
      status = DSRStatus::NO_REPLY;
      break;
    }
    if (const ssize_t readSize = this->readRawKeyCode(watchSigSet, remain); readSize <= 0) {
      const int errNum = errno;
      if (readSize == -2 || readSize == 0) {
        status = DSRStatus::NO_REPLY;
      } else if (errNum == EINTR) {
        status = DSRStatus::CANCEL;
      } else {
        assert(errNum != 0);
        status = DSRStatus::ERROR;
      }
      // keep partially read response as unrecognized buffer
      unrecognized += this->keycode;
      errno = errNum;
      break;
    }
    // check response format
    if (const auto ret = CursorPos::fromDSRCursorPosEscape(this->keycode)) {
      cursorPos = ret;
      status = DSRStatus::OK;
      break;
    }
    unrecognized += this->keycode;
  }

  // prepend unrecognized buffer to unread
  const int old = errno;
  if (!unrecognized.empty()) {
    if (this->hasUnread()) {
      unrecognized.append(this->unread.begin() + static_cast<ssize_t>(this->unreadOffset),
                          this->unread.end());
    }
    this->unread = std::move(unrecognized);
    this->unreadOffset = 0;
  }
  errno = old;
  return status;
}

} // namespace arsh