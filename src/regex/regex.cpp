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

#include "match_context.h"
#include "misc/format.hpp"
#include "misc/num_util.hpp"

namespace arsh::regex {

const char *toString(const MatchStatus s) {
  switch (s) {
  case MatchStatus::OK:
    break;
  case MatchStatus::FAIL:
    return "failed";
  case MatchStatus::INVALID_UTF8:
    return "input string is invalid UTF-8";
  case MatchStatus::INPUT_LIMIT:
    return "size of input string is too large";
  case MatchStatus::CANCEL:
    return "canceled";
  case MatchStatus::TIMEOUT:
    return "match timeout";
  case MatchStatus::STACK_LIMIT:
    return "stack depth reaches limit";
  case MatchStatus::CONSUMED_LIMIT:
  case MatchStatus::INVALID_REPLACE_PATTERN:
    break;
  }
  return "";
}

MatchStatus match(const Regex &regex, const StringRef text, const unsigned int codePointOffset,
                  std::vector<Capture> &captures, const ObserverPtr<Timer> timer) {
  auto ctx = tryToCreateMatchContext(regex, text, codePointOffset, captures);
  if (!ctx) {
    return ctx.asErr();
  }
  return match(regex, ctx.asOk(), timer);
}

#define TRY(E)                                                                                     \
  do {                                                                                             \
    if (unlikely(!(E))) {                                                                          \
      return MatchStatus::CONSUMED_LIMIT;                                                          \
    }                                                                                              \
  } while (false)

static MatchStatus interpretReplacePattern(const Regex &regex, const ArrayRef<Capture> captures,
                                           const ReplaceParam &param) {
  for (size_t pos = 0;;) {
    auto retPos = param.replacement.find('$', pos);
    const auto sub = param.replacement.slice(pos, retPos);
    TRY(param.consumer(sub));
    if (retPos == StringRef::npos) {
      break;
    }
    retPos++;
    if (retPos == param.replacement.size()) { // end with '$'
      if (param.err) {
        *param.err += "invalid replace pattern: `$'";
      }
      return MatchStatus::INVALID_REPLACE_PATTERN;
    }
    StringRef inserting;
    switch (param.replacement[retPos]) {
    case '$':
      inserting = "$";
      retPos++;
      break;
    case '&':
      inserting = param.text.substr(captures[0].offset, captures[0].size);
      retPos++;
      break;
    case '`':
      inserting = param.text.substr(0, captures[0].offset);
      retPos++;
      break;
    case '\'':
      inserting = param.text.substr(captures[0].endOffset());
      retPos++;
      break;
    case '0':
    case '1':
    case '2':
    case '3':
    case '4':
    case '5':
    case '6':
    case '7':
    case '8':
    case '9': {
      const auto startPos = retPos++;
      while (retPos < param.replacement.size() && isDecimal(param.replacement[retPos])) {
        retPos++;
      }
      StringRef num = param.replacement.slice(startPos, retPos);
      if (auto ret = convertToNum10<unsigned int>(num.begin(), num.end());
          ret && ret.value <= regex.getCaptureGroupCount() && ret.value > 0) {
        if (auto cap = captures[ret.value]) {
          inserting = param.text.substr(cap.offset, cap.size);
        }
        break;
      }
      if (param.err) {
        *param.err += "undefined capture group index: `";
        *param.err += num;
        *param.err += '\'';
      }
      return MatchStatus::INVALID_REPLACE_PATTERN;
    }
    case '<': {
      retPos++;
      auto p = param.replacement.find('>', retPos);
      if (p == StringRef::npos) {
        if (param.err) {
          *param.err += "replace pattern `$<' must end with `>'";
        }
        return MatchStatus::INVALID_REPLACE_PATTERN;
      }
      auto name = param.replacement.slice(retPos, p);
      if (auto *e = regex.getNamedCaptureGroups().find(name)) {
        if (auto cap = findValidNamedCapture(*e, captures)) {
          inserting = param.text.substr(cap.offset, cap.size);
        }
        retPos = p + 1;
        break;
      }
      if (param.err) {
        *param.err += "undefined capture group name: `";
        *param.err += name;
        *param.err += '\'';
      }
      return MatchStatus::INVALID_REPLACE_PATTERN;
    }
    default:
      if (param.err) {
        *param.err += "invalid replace pattern: `$'";
      }
      return MatchStatus::INVALID_REPLACE_PATTERN;
    }
    TRY(param.consumer(inserting));
    pos = retPos;
  }
  return MatchStatus::OK;
}

MatchStatus replace(const Regex &regex, const ReplaceParam &param, const ObserverPtr<Timer> timer) {
  std::vector<Capture> captures;
  auto ctx = tryToCreateMatchContext(regex, param.text, 0, captures);
  if (!ctx) {
    return ctx.asErr();
  }
  unsigned int fieldOffset = 0;
  const auto status =
      scan(regex, ctx.asOk(), timer, [&](const ArrayRef<Capture> caps) -> Optional<MatchStatus> {
        TRY(param.consumer(param.text.slice(fieldOffset, caps[0].offset)));
        if (auto s = interpretReplacePattern(regex, caps, param); s != MatchStatus::OK) {
          return s;
        }
        fieldOffset = caps[0].endOffset(); // input is also updated to the match end
        if (!param.global) {
          return MatchStatus::OK;
        }
        return {};
      });
  if (status != MatchStatus::OK) {
    return status;
  }
  TRY(param.consumer(param.text.substr(fieldOffset)));
  return MatchStatus::OK;
}

MatchStatus split(const Regex &regex, const StringRef text, const unsigned int limit,
                  const FunctionRef<bool(StringRef)> consumer, const ObserverPtr<Timer> timer) {
  if (!limit) {
    return MatchStatus::OK;
  }
  if (limit == 1) {
    TRY(consumer(text));
    return MatchStatus::OK;
  }
  std::vector<Capture> captures;
  auto ctx = tryToCreateMatchContext(regex, text, 0, captures);
  if (!ctx) {
    return ctx.asErr();
  }
  if (text.empty()) {
    const auto s = match(regex, ctx.asOk(), timer);
    if (s == MatchStatus::OK) {
      return MatchStatus::OK;
    }
    if (s != MatchStatus::FAIL) {
      return s;
    }
    TRY(consumer(text));
    return MatchStatus::OK;
  }
  unsigned int fieldOffset = 0;
  unsigned int fieldCount = 0;
  const auto status =
      scan(regex, ctx.asOk(), timer, [&](const ArrayRef<Capture> caps) -> Optional<MatchStatus> {
        if (!caps[0].size && caps[0].offset == fieldOffset) {
          /**
           * $/(?:)/.split("-a-b-c-")
           * => [-, a, -, b, -, c, -]
           *
           * without this condition, may produce [, -, a, -, b, -, c, -]
           */
          return {};
        }
        if (caps[0].offset == text.size()) {
          /**
           * $/(?:)/.split("-a-b-c-")
           * => [-, a, -, b, -, c, -]
           *
           * without this condition, may produce [-, a, -, b, -, c, -, ]
           */
          return MatchStatus::OK;
        }
        TRY(consumer(text.slice(fieldOffset, caps[0].offset)));
        fieldCount++;
        fieldOffset = caps[0].endOffset();
        if (fieldCount < limit - 1) {
          return {}; // continue
        }
        return MatchStatus::OK;
      });
  if (status != MatchStatus::OK) {
    return status;
  }
  TRY(consumer(text.substr(fieldOffset)));
  return MatchStatus::OK;
}

MatchStatus matchAll(const Regex &regex, const StringRef text, const unsigned int codePointOffset,
                     const FunctionRef<bool(ArrayRef<Capture>)> consumer,
                     const ObserverPtr<Timer> timer) {
  std::vector<Capture> captures;
  auto ctx = tryToCreateMatchContext(regex, text, codePointOffset, captures);
  if (!ctx) {
    return ctx.asErr();
  }
  return scan(regex, ctx.asOk(), timer,
              [&consumer](const ArrayRef<Capture> caps) -> Optional<MatchStatus> {
                TRY(consumer(caps));
                return {};
              });
}

#undef TRY
#define TRY(E)                                                                                     \
  do {                                                                                             \
    if (unlikely(!(E))) {                                                                          \
      return false;                                                                                \
    }                                                                                              \
  } while (false)

bool escape(const StringRef ref, const size_t maxSize, std::string &out) {
  const char *const end = ref.end();
  const char *iter = ref.begin();
  out.reserve(ref.size() + out.size());
  if (iter != end && isLetterOrDigit(*iter)) {
    char ch = *(iter++);
    char data[16];
    snprintf(data, std::size(data), "\\x%02x", ch);
    TRY(checkedAppend(data, maxSize, out));
  }
  for (; iter != end; ++iter) {
    char buf[16];
    unsigned int len = 0;
    switch (*iter) {
    case '^':
    case '$':
    case '\\':
    case '.':
    case '*':
    case '+':
    case '?':
    case '(':
    case ')':
    case '[':
    case ']':
    case '{':
    case '}':
    case '|':
    case '/':
      buf[0] = '\\';
      buf[1] = *iter;
      len = 2;
      break;
    case ',':
    case '-':
    case '=':
    case '<':
    case '>':
    case '#':
    case '&':
    case '!':
    case '%':
    case ':':
    case ';':
    case '@':
    case '~':
    case '\'':
    case '`':
    case '"': {
      const char *table = "0123456789abcdef";
      const auto ch = static_cast<unsigned char>(*iter);
      buf[0] = '\\';
      buf[1] = 'x';
      buf[2] = table[ch / 16];
      buf[3] = table[ch % 16];
      len = 4;
      break;
    }
    case '\f':
      buf[0] = '\\';
      buf[1] = 'f';
      len = 2;
      break;
    case '\n':
      buf[0] = '\\';
      buf[1] = 'n';
      len = 2;
      break;
    case '\r':
      buf[0] = '\\';
      buf[1] = 'r';
      len = 2;
      break;
    case '\t':
      buf[0] = '\\';
      buf[1] = 't';
      len = 2;
      break;
    case '\v':
      buf[0] = '\\';
      buf[1] = 'v';
      len = 2;
      break;
    case ' ':
      buf[0] = '\\';
      buf[1] = 'x';
      buf[2] = '2';
      buf[3] = '0';
      len = 4;
      break;
    default:
      int codePoint;
      if (unsigned int byteSize = UnicodeUtil::wtf8ToCodePoint(iter, end, codePoint)) {
        if (ucp::hasPrimeLoneProperty(codePoint, ucp::Lone::ESRegexClassSpace) ||
            UnicodeUtil::isSurrogate(codePoint)) {
          if (codePoint <= 0xFF) {
            len = snprintf(buf, std::size(buf), "\\x%02x", codePoint);
          } else {
            len = snprintf(buf, std::size(buf), "\\u%04x", codePoint);
          }
        } else {
          memcpy(buf, iter, byteSize);
          len = byteSize;
        }
        iter += byteSize - 1;
      } else {
        buf[0] = *iter;
        len = 1;
      }
      break;
    }
    TRY(checkedAppend(StringRef(buf, len), maxSize, out));
  }
  return true;
}

} // namespace arsh::regex