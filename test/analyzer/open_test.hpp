
#ifndef ARSH_TEST_ANALYZER_OPEN_TEST_HPP
#define ARSH_TEST_ANALYZER_OPEN_TEST_HPP

#include <regex>

#include "../test_common.h"

#ifndef ANALYZER_TEST_DIR
#error require ANALYZER_TEST_DIR
#endif

#ifndef ANALYZER_PATH
#error require ANALYZ_PATH
#endif

using namespace arsh;

struct OpenTest : public ::testing::TestWithParam<std::string> {
  std::vector<std::regex> largeFilePatterns;

  OpenTest() {
    this->largeFilePatterns = {
        std::regex("/codegen_fail[0-9]+\\.(ds|arsh)$", std::regex_constants::ECMAScript),
        std::regex("/source_brace4\\.ds$", std::regex_constants::ECMAScript),
    };
  }

  static bool test(const std::regex &re, const std::string &path) {
    std::smatch match;
    return std::regex_search(path, match, re);
  }

  void doTest() {
    unsigned int waitTime = 10;
    for (auto &e : this->largeFilePatterns) {
      auto &param = GetParam();
      if (test(e, param)) {
#ifdef __SANITIZE_THREAD__
        waitTime = 6000;
#else
        waitTime = 3000;
#endif
        break;
      }
    }

    if (StringRef(GetParam()).endsWith("/source_glob_limit.ds")) {
      fprintf(stderr, "@@@ skip: %s\n", GetParam().c_str());
      return; // skip
    }

    auto file = createFilePtr(fopen, "/dev/null", "w");
    auto result = ProcBuilder{ANALYZER_PATH, "--test-open"}
                      .addArg(GetParam())
                      .addArg("--debounce-time")
                      .addArg(std::to_string(0))
                      .addArg("--wait-time")
                      .addArg(std::to_string(waitTime))
                      .setOut(fileno(file.get()))
                      .exec();
    ASSERT_EQ(WaitStatus::EXITED, result.kind);
    ASSERT_EQ(0, result.value);
  }
};

#endif // ARSH_TEST_ANALYZER_OPEN_TEST_HPP
