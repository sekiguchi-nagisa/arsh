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
 * Protocol test for the irx host (tools/irx/arsh_host.cpp).
 *
 * The host speaks irx's line protocol: it acknowledges with one `ready` line and then answers one
 * ASCII-JSON request per line with one line of hex results. Since irx itself is an external
 * project, this test drives the built `arsh_host` binary over a pipe and pins the handshake, the
 * result-bit layout, and the span, capture, offset, sticky and global layouts with known answers.
 *
 * A wrong layout does not fail loudly in irx: it minimizes into a nonsense finding. That is why
 * the per-mode formats are checked here rather than left to a campaign.
 */

#include <array>
#include <string>
#include <vector>

#include "../test_common.h"

#ifndef ARSH_HOST_PATH
#error require ARSH_HOST_PATH
#endif

using namespace arsh;

namespace {

/// A running host process with its request/response pipes.
class HostProcess {
private:
  int in{-1};
  int out{-1};
  pid_t pid{-1};

public:
  NON_COPYABLE(HostProcess);

  HostProcess() = default;

  ~HostProcess() {
    if (this->in != -1) {
      close(this->in);
    }
    if (this->out != -1) {
      close(this->out);
    }
    if (this->pid > 0) {
      int status = 0;
      waitpid(this->pid, &status, 0);
    }
  }

  /// Start `arsh_host <mode>` and consume its `ready` line.
  bool start(const char *mode) {
    int inPipe[2];
    int outPipe[2];
    if (pipe(inPipe) != 0) {
      return false;
    }
    if (pipe(outPipe) != 0) {
      close(inPipe[0]);
      close(inPipe[1]);
      return false;
    }
    this->pid = fork();
    if (this->pid < 0) {
      close(inPipe[0]);
      close(inPipe[1]);
      close(outPipe[0]);
      close(outPipe[1]);
      return false;
    }
    if (this->pid == 0) { // child
      dup2(inPipe[0], 0);
      dup2(outPipe[1], 1);
      close(inPipe[0]);
      close(inPipe[1]);
      close(outPipe[0]);
      close(outPipe[1]);
      execl(ARSH_HOST_PATH, ARSH_HOST_PATH, mode, static_cast<char *>(nullptr));
      _exit(127);
    }
    close(inPipe[0]);
    close(outPipe[1]);
    this->in = inPipe[1];
    this->out = outPipe[0];
    std::string line;
    return this->readLine(line) && StringRef(line).startsWith("ready ");
  }

  /// Send one request and return the response (without the trailing newline).
  bool request(const std::string &req, std::string &resp) {
    std::string line = req + "\n";
    if (writeAll(line) != line.size()) {
      return false;
    }
    return this->readLine(resp);
  }

  /// Send one request and split the response into the sequence number and the hex payload.
  bool request(const std::string &req, long long &seq, std::string &hex) {
    std::string resp;
    if (!this->request(req, resp)) {
      return false;
    }
    const auto pos = resp.find(' ');
    if (pos == std::string::npos) {
      return false;
    }
    seq = strtoll(resp.c_str(), nullptr, 10);
    hex = resp.substr(pos + 1);
    return true;
  }

private:
  size_t writeAll(const std::string &data) {
    size_t written = 0;
    while (written < data.size()) {
      const auto size = write(this->in, data.data() + written, data.size() - written);
      if (size <= 0) {
        return written;
      }
      written += static_cast<size_t>(size);
    }
    return written;
  }

  bool readLine(std::string &line) {
    line.clear();
    char ch = 0;
    while (true) {
      const auto size = read(this->out, &ch, 1);
      if (size <= 0) {
        return false;
      }
      if (ch == '\n') {
        return true;
      }
      line += ch;
    }
  }
};

/// The 2-digit result of case `i` of a payload that has one such result per case.
std::string bitsAt(const std::string &hex, const size_t i) { return hex.substr(2 * i, 2); }

/// The 2-digit result of case `i` of a payload with `width` hex digits per case.
std::string fieldAt(const std::string &hex, const size_t i, const size_t digits) {
  return hex.substr(i * digits, digits);
}

constexpr const char *ASTRAL = "\\ud83d\\ude00";       // U+1F600 as a surrogate pair
constexpr const char *ASTRAL_PATTERN = "\\\\u{1F600}"; // ... and as the JSON-escaped pattern

} // namespace

TEST(irxHost, fullMatch) {
  HostProcess host;
  ASSERT_TRUE(host.start("interp"));
  long long seq = 0;
  std::string hex;
  const std::string req = std::string("[1,[") + "[\"\",\"a\",\"b\",\"a\"]," +
                          "[\"\",\"a\",\"a\",\"a\"]," +
                          "[\"i\",\"A\",\"b\",\"a\"]," +
                          "[\"\",\"a\",\"b\",\"(\"]," + "[\"u\",\"" + ASTRAL +
                          "\",\"a\",\"" + ASTRAL_PATTERN + "\"]]";
  ASSERT_TRUE(host.request(req, seq, hex));
  ASSERT_EQ(1, seq);
  ASSERT_EQ(10U, hex.size());
  EXPECT_EQ("01", bitsAt(hex, 0)); // A matches, R does not
  EXPECT_EQ("03", bitsAt(hex, 1)); // both match
  EXPECT_EQ("01", bitsAt(hex, 2)); // ignore case
  EXPECT_EQ("04", bitsAt(hex, 3)); // syntax error
  EXPECT_EQ("01", bitsAt(hex, 4)); // an astral character is one code point in `u` mode
}

TEST(irxHost, span) {
  HostProcess host;
  ASSERT_TRUE(host.start("span"));
  long long seq = 0;
  std::string hex;
  // One case is four 2-digit positions: A start, A end, R start, R end (ff: no match).
  ASSERT_TRUE(host.request("[1,[[\"\",\"abc\",\"xyz\",\"b\"]]]", seq, hex));
  EXPECT_EQ("0102ffff", hex);
}

TEST(irxHost, capture) {
  HostProcess host;
  ASSERT_TRUE(host.start("capture"));
  long long seq = 0;
  std::string hex;
  // Two subjects, each the whole match and groups 1..6 (7 position pairs).
  ASSERT_TRUE(host.request("[1,[[\"\",\"ab\",\"zz\",\"(a)(b)\"]]]", seq, hex));
  ASSERT_EQ(56U, hex.size());
  EXPECT_EQ("0002", fieldAt(hex, 0, 4));  // whole match of A
  EXPECT_EQ("0001", fieldAt(hex, 1, 4));  // group 1
  EXPECT_EQ("0102", fieldAt(hex, 2, 4));  // group 2
  EXPECT_EQ("ffff", fieldAt(hex, 3, 4));  // group 3 is unset
  EXPECT_EQ("ffff", fieldAt(hex, 13, 4)); // R does not match at all
}

TEST(irxHost, offset) {
  HostProcess host;
  ASSERT_TRUE(host.start("ospan"));
  long long seq = 0;
  std::string hex;
  // The search starts at byte 1 of "aa", so the match is [1, 2).
  ASSERT_TRUE(host.request("[1,[[\"@1,0\",\"aa\",\"aa\",\"a\"]]]", seq, hex));
  EXPECT_EQ("01020001", hex);
}

TEST(irxHost, sticky) {
  HostProcess host;
  ASSERT_TRUE(host.start("aspan"));
  long long seq = 0;
  std::string hex;
  // "b" matches exactly at offset 1 of A, and cannot match at offset 0 of R.
  ASSERT_TRUE(host.request("[1,[[\"@1,0\",\"ab\",\"ab\",\"b\"]]]", seq, hex));
  EXPECT_EQ("0102ffff", hex);
  // "a" cannot match at offset 1 of A (a search there would find nothing), and matches at 0 of R.
  ASSERT_TRUE(host.request("[2,[[\"@1,0\",\"ab\",\"ab\",\"a\"]]]", seq, hex));
  EXPECT_EQ(2, seq);
  EXPECT_EQ("ffff0001", hex);
}

TEST(irxHost, global) {
  HostProcess host;
  ASSERT_TRUE(host.start("gspan"));
  long long seq = 0;
  std::string hex;
  // "a*" scans "aba" as [0,1), [1,1), [2,3), [3,3): an empty match at the current position is
  // reported, then the scan advances one code point (ECMAScript's AdvanceStringIndex).
  ASSERT_TRUE(host.request("[1,[[\"\",\"aba\",\"b\",\"a*\"]]]", seq, hex));
  ASSERT_EQ(32U, hex.size());
  EXPECT_EQ("0001", fieldAt(hex, 0, 4));
  EXPECT_EQ("0101", fieldAt(hex, 1, 4));
  EXPECT_EQ("0203", fieldAt(hex, 2, 4));
  EXPECT_EQ("0303", fieldAt(hex, 3, 4));
  EXPECT_EQ("0000", fieldAt(hex, 4, 4)); // R: the empty match at 0
  EXPECT_EQ("0101", fieldAt(hex, 5, 4)); // then the empty match at the end
  EXPECT_EQ("ffff", fieldAt(hex, 6, 4));
  EXPECT_EQ("ffff", fieldAt(hex, 7, 4));
}

TEST(irxHost, longSpan) {
  HostProcess host;
  ASSERT_TRUE(host.start("lspan"));
  long long seq = 0;
  std::string hex;
  // 16-bit positions: the astral character is 4 bytes of UTF-8.
  std::string req = std::string("[1,[[\"u\",\"") + ASTRAL + "x\",\"\",\"x\"]]]";
  ASSERT_TRUE(host.request(req, seq, hex));
  ASSERT_EQ(16U, hex.size());
  EXPECT_EQ("0004", fieldAt(hex, 0, 4));
  EXPECT_EQ("0005", fieldAt(hex, 1, 4));
  EXPECT_EQ("ffff", fieldAt(hex, 2, 4));
  EXPECT_EQ("ffff", fieldAt(hex, 3, 4));
}

TEST(irxHost, failureKeepsEarlierCases) {
  HostProcess host;
  ASSERT_TRUE(host.start("interp"));
  long long seq = 0;
  std::string hex;
  // A per-case failure record replaces only that case's result, never the whole batch.
  ASSERT_TRUE(host.request("[1,[[\"\",\"a\",\"b\",\"(\"],[\"\",\"a\",\"b\",\"a\"]]]", seq,
                           hex));
  EXPECT_EQ("0401", hex);
}

TEST(irxHost, whitespaceTolerant) {
  HostProcess host;
  ASSERT_TRUE(host.start("span"));
  long long seq = 0;
  std::string hex;
  // irx writes compact JSON, but a hand-written or piped request may carry spaces after the
  // separators; both must decode to the same case.
  ASSERT_TRUE(host.request("[1, [[\"\", \"abc\", \"xyz\", \"b\"]]]", seq, hex));
  EXPECT_EQ("0102ffff", hex);
}

TEST(irxHost, batches) {
  HostProcess host;
  ASSERT_TRUE(host.start("interp"));
  // One process has to answer many batches, and the sequence number is echoed unchanged.
  for (long long seq : {1LL, 2LL, 42LL}) {
    long long gotSeq = 0;
    std::string hex;
    ASSERT_TRUE(
        host.request("[" + std::to_string(seq) + ",[[\"\",\"a\",\"b\",\"a\"]]]", gotSeq, hex));
    EXPECT_EQ(seq, gotSeq);
    EXPECT_EQ("01", hex);
  }
}
