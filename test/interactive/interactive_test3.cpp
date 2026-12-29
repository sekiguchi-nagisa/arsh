#include "interactive_base.hpp"

TEST_F(InteractiveTest, cmd_ctrlc1) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  this->sendLine("cat");
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + "cat\n"));
  std::this_thread::sleep_for(std::chrono::milliseconds(500));
  this->send(CTRL_C);
  std::string err = strsignal(SIGINT);
  err += '\n';
  ASSERT_NO_FATAL_FAILURE(this->expect(promptAfterCtrlC(PROMPT), err));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit", 128 + SIGINT));
}

TEST_F(InteractiveTest, cmd_ctrlc2) {
  this->invoke("--quiet", "--norc", "-i");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  this->sendLine("cat < /dev/zero > /dev/null");
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + "cat < /dev/zero > /dev/null\n"));
  std::this_thread::sleep_for(std::chrono::milliseconds(500));
  this->send(CTRL_C);
  std::string err = strsignal(SIGINT);
  err += '\n';
  ASSERT_NO_FATAL_FAILURE(this->expect(promptAfterCtrlC(PROMPT), err));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit", 128 + SIGINT));
}

TEST_F(InteractiveTest, read_ctrlc1) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  this->sendLine("read");
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + "read\n"));
  std::this_thread::sleep_for(std::chrono::milliseconds(500));
  this->send(CTRL_C);

  std::string err = format(R"((stdin):1: read: 0: %s
[runtime error]
SystemError: %s
    from (builtin):8 'function _DEF_SIGINT()'
    from (stdin):1 '<toplevel>()'
)",
                           strerror(EINTR), strsignal(SIGINT));

  ASSERT_NO_FATAL_FAILURE(this->expect(promptAfterCtrlC(PROMPT), err));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit", 1));
}

TEST_F(InteractiveTest, read_ctrlc2) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  this->sendLine("read | grep hoge");
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + "read | grep hoge\n"));
  std::this_thread::sleep_for(std::chrono::milliseconds(500));
  this->send(CTRL_C);
  std::string err = strsignal(SIGINT);
  err += '\n';
  ASSERT_NO_FATAL_FAILURE(this->expect(promptAfterCtrlC(PROMPT), err));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit", 128 + SIGINT));
}

TEST_F(InteractiveTest, read_ctrlc3) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  this->sendLine("for _ in <(cat) {}");
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + "for _ in <(cat) {}\n"));
  std::this_thread::sleep_for(std::chrono::milliseconds(500));
  this->send(CTRL_C);
  std::string err = format(R"([runtime error]
SystemError: read failed, caused by `%s'
    from (stdin):1 '<toplevel>()'
)",
                           strerror(EINTR));
  ASSERT_NO_FATAL_FAILURE(this->expect(promptAfterCtrlC(PROMPT), err));
  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(1, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, read_ctrlc4) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  this->sendLine("__gets");
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + "__gets\n"));
  std::this_thread::sleep_for(std::chrono::milliseconds(500));
  this->send(CTRL_C);

  std::string err = format(R"((stdin):1: __gets: read failed: %s
[runtime error]
SystemError: %s
    from (builtin):8 'function _DEF_SIGINT()'
    from (stdin):1 '<toplevel>()'
)",
                           strerror(EINTR), strsignal(SIGINT));

  ASSERT_NO_FATAL_FAILURE(this->expect(promptAfterCtrlC(PROMPT), err));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit", 1));
}

TEST_F(InteractiveTest, expand_ctrlc1) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  {
    auto cleanup = this->withTimeout(300);
    this->sendLine(
        "echo "
        "{/*/../*/../*/../*/../*/../*/../*/../*/../*,/*/../*/../*/../*/../*/../*/../*/../"
        "*/../*,/*/../*/../*/../*/../*/../*/../*/../*/../*}");
    ASSERT_NO_FATAL_FAILURE(this->expect(
        PROMPT + "echo "
                 "{/*/../*/../*/../*/../*/../*/../*/../*/../*,/*/../*/../*/../*/../*/../"
                 "*/../*/../*/../*,/*/../*/../*/../*/../*/../*/../*/../*/../*}\n"));
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    this->send(CTRL_C);

    std::string err = format(R"([runtime error]
SystemError: glob expansion is canceled, caused by `%s'
    from (stdin):1 '<toplevel>()'
)",
                             strerror(EINTR));

    ASSERT_NO_FATAL_FAILURE(this->expect(promptAfterCtrlC(PROMPT), err));
  }
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit", 1));
}

TEST_F(InteractiveTest, expand_ctrlc2) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  this->sendLine("echo {1..9999999999}");
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + "echo {1..9999999999}\n"));
  this->send(CTRL_C);

  std::string err = format(R"([runtime error]
SystemError: brace expansion is canceled, caused by `%s'
    from (stdin):1 '<toplevel>()'
)",
                           strerror(EINTR));

  ASSERT_NO_FATAL_FAILURE(this->expect(promptAfterCtrlC(PROMPT), err));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit", 1));
}

TEST_F(InteractiveTest, expand_ctrlc3) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("shctl set NULL_GLOB"));
  {
    auto cleanup = this->withTimeout(300);
    this->sendLine(
        "echo "
        "{/*/../*/../*/../*/../*/../*/../*/../*/../*,/*/../*/../*/../*/../*/../*/../*/../"
        "*/../*,/*/../*/../*/../*/../*/../*/../*/../*/../*}");
    ASSERT_NO_FATAL_FAILURE(this->expect(
        PROMPT + "echo "
                 "{/*/../*/../*/../*/../*/../*/../*/../*/../*,/*/../*/../*/../*/../*/../"
                 "*/../*/../*/../*,/*/../*/../*/../*/../*/../*/../*/../*/../*}\n"));
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    this->send(CTRL_C);

    std::string err = format(R"([runtime error]
SystemError: glob expansion is canceled, caused by `%s'
    from (stdin):2 '<toplevel>()'
)",
                             strerror(EINTR));

    ASSERT_NO_FATAL_FAILURE(this->expect(promptAfterCtrlC(PROMPT), err));
  }
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit", 1));
}

TEST_F(InteractiveTest, wait_ctrlc1) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("var j = while(true){} &"));
  {
    auto cleanup = this->withTimeout(300);
    this->sendLine("$j.wait()");
    ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + "$j.wait()\n"));
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    this->send(CTRL_C);

    std::string err = format(R"([runtime error]
SystemError: wait failed, caused by `%s'
    from (stdin):2 '<toplevel>()'
)",
                             strerror(EINTR));

    ASSERT_NO_FATAL_FAILURE(this->expect(promptAfterCtrlC(PROMPT), err));
  }
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit", 1));
}

TEST_F(InteractiveTest, wait_ctrlc2) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("while(true){} &", ": Job = %1"));
  {
    auto cleanup = this->withTimeout(300);
    this->sendLine("fg");
    ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + "fg\nwhile(true){}\n"));
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    this->send(CTRL_C);

    std::string err = strsignal(SIGINT);
    err += '\n';
    ASSERT_NO_FATAL_FAILURE(this->expect(promptAfterCtrlC(PROMPT), err));
  }
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit", 128 + SIGINT));
}

TEST_F(InteractiveTest, lastpipe_ctrlc1) {
  if (const char *logName = getenv("ARSH_DEBUG_LOG")) {
    this->addEnv("ARSH_APPENDER", logName);
    this->addEnv("ARSH_DUMP_WAIT", "on");
    this->addEnv("ARSH_DUMP_TCSETPGRP", "on");
    this->addEnv("ARSH_TRACE_JOB", "on");
  }
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  auto cleanup = this->withTimeout(300);
  this->sendLine("true | while($true){}");
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + "true | while($true){}\n"));
  std::this_thread::sleep_for(std::chrono::milliseconds(500));
  this->send(CTRL_C);
  std::string err = format(R"([runtime error]
SystemError: %s
    from (builtin):8 'function _DEF_SIGINT()'
    from (stdin):1 '<toplevel>()'
)",
                           strsignal(SIGINT));
  ASSERT_NO_FATAL_FAILURE(this->expect(promptAfterCtrlC(PROMPT), err));
  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(1, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, lastpipe_ctrlc2) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  this->sendLine("var aa = sleep 1000 | sleep 2000 | { sleep 3000; }");
  ASSERT_NO_FATAL_FAILURE(
      this->expect(PROMPT + "var aa = sleep 1000 | sleep 2000 | { sleep 3000; }\n"));
  std::this_thread::sleep_for(std::chrono::milliseconds(500));
  this->send(CTRL_C);
  std::string err = strsignal(SIGINT);
  err += '\n';
  ASSERT_NO_FATAL_FAILURE(this->expect(promptAfterCtrlC(PROMPT), err));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert ! $aa"));
  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(130, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, lastpipe_ctrlc3) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  this->sendLine("sleep 3000");
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + "sleep 3000\n"));
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  this->send(CTRL_Z);
  ASSERT_NO_FATAL_FAILURE(this->expect(promptAfterCtrlZ(PROMPT), "[1] + Stopped  sleep 3000\n"));

  this->sendLine("var aa = sleep 1000 | sleep 2000 | { jobs; fg; }");
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT +
                                       "var aa = sleep 1000 | sleep 2000 | { jobs; fg; }\n"
                                       "[1] + Stopped  sleep 3000\n"
                                       "[2]   Running  sleep 1000 | sleep 2000 | { jobs; fg; }\n"
                                       "sleep 3000\n"));

  std::this_thread::sleep_for(std::chrono::milliseconds(500));
  this->send(CTRL_C);
  std::string err = strsignal(SIGINT);
  err += '\n';
  ASSERT_NO_FATAL_FAILURE(this->expect(ctrlCChar(), err));
  this->send(CTRL_C);
  ASSERT_NO_FATAL_FAILURE(this->expect(promptAfterCtrlC(PROMPT)));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert ! $aa"));
  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(130, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, regex_ctrlc1) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));

  // timeout
  std::string src = "$/^(([a-zA-Z0-9])+)+$/.match('abcdefghijklmnopqrstuvwxyzABC@', 100)";
  std::string err = format(R"([runtime error]
RegexMatchError: match timeout
    from (stdin):1 '<toplevel>()'
)");
  this->sendLine(src.c_str());
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + src + "\n" + PROMPT, err));

  // interrupt
  src = "$/^(([a-zA-Z0-9])+)+$/.match('abcdefghijklmnopqrstuvwxyzABC@', 30000)";
  err = format(R"([runtime error]
SystemError: regex match canceled, caused by `%s'
    from (stdin):2 '<toplevel>()'
)",
               strerror(EINTR));
  this->sendLine(src.c_str());
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + src + "\n"));
  this->send(CTRL_C);
  ASSERT_NO_FATAL_FAILURE(this->expect(promptAfterCtrlC(PROMPT), err));

  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(1, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, regex_ctrlc2) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));

  // timeout
  std::string src =
      "$/^(([a-zA-Z0-9])+)+$/.replace('abcdefghijklmnopqrstuvwxyzABC@', '', $timeout:100)";
  std::string err = format(R"([runtime error]
RegexMatchError: match timeout
    from (stdin):1 '<toplevel>()'
)");
  this->sendLine(src.c_str());
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + src + "\n" + PROMPT, err));

  // interrupt
  src = "$/^(([a-zA-Z0-9])+)+$/.replace('abcdefghijklmnopqrstuvwxyzABC@', '', $timeout:30000)";
  err = format(R"([runtime error]
SystemError: regex replace canceled, caused by `%s'
    from (stdin):2 '<toplevel>()'
)",
               strerror(EINTR));
  this->sendLine(src.c_str());
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + src + "\n"));
  this->send(CTRL_C);
  ASSERT_NO_FATAL_FAILURE(this->expect(promptAfterCtrlC(PROMPT), err));

  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(1, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, regex_ctrlc3) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));

  // timeout
  std::string src =
      "$REGEX_TIMEOUT=100; $/^(([a-zA-Z0-9])+)+$/ =~ 'abcdefghijklmnopqrstuvwxyzABC@'";
  std::string err = format(R"([runtime error]
RegexMatchError: match timeout
    from (stdin):1 '<toplevel>()'
)");
  this->sendLine(src.c_str());
  std::this_thread::sleep_for(std::chrono::milliseconds(150));
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + src + "\n" + PROMPT, err));

  // interrupt
  src = "$REGEX_TIMEOUT=100000; $/^(([a-zA-Z0-9])+)+$/ !~ 'abcdefghijklmnopqrstuvwxyzABC@'";
  err = format(R"([runtime error]
SystemError: regex match canceled, caused by `%s'
    from (stdin):2 '<toplevel>()'
)",
               strerror(EINTR));
  this->sendLine(src.c_str());
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + src + "\n"));
  this->send(CTRL_C);
  ASSERT_NO_FATAL_FAILURE(this->expect(promptAfterCtrlC(PROMPT), err));

  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(1, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, regex_ctrlc4) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));

  // timeout
  std::string src =
      "$REGEX_TIMEOUT=100; 'abcdefghijklmnopqrstuvwxyzABC@' =~ $/^(([a-zA-Z0-9])+)+$/";
  std::string err = format(R"([runtime error]
RegexMatchError: match timeout
    from (stdin):1 '<toplevel>()'
)");
  this->sendLine(src.c_str());
  std::this_thread::sleep_for(std::chrono::milliseconds(150));
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + src + "\n" + PROMPT, err));

  // interrupt
  src = "$REGEX_TIMEOUT=100000; 'abcdefghijklmnopqrstuvwxyzABC@' !~ $/^(([a-zA-Z0-9])+)+$/";
  err = format(R"([runtime error]
SystemError: regex match canceled, caused by `%s'
    from (stdin):2 '<toplevel>()'
)",
               strerror(EINTR));
  this->sendLine(src.c_str());
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + src + "\n"));
  this->send(CTRL_C);
  ASSERT_NO_FATAL_FAILURE(this->expect(promptAfterCtrlC(PROMPT), err));

  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(1, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, ctrlz1) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  this->sendLine("sh -c 'while true; do true; done'");
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + "sh -c 'while true; do true; done'\n"));
  std::this_thread::sleep_for(std::chrono::milliseconds(500));
  this->send(CTRL_Z);
  ASSERT_NO_FATAL_FAILURE(
      this->expect(promptAfterCtrlZ(PROMPT), "[1] + Stopped  sh -c while true; do true; done\n"));

  // send CTRL_C, but already stopped.
  this->send(CTRL_C);
  ASSERT_NO_FATAL_FAILURE(this->expect("\n" + PROMPT));

  // resume and kill
  this->sendLine("fg");
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + "fg\nsh -c while true; do true; done\n"));
  std::this_thread::sleep_for(std::chrono::milliseconds(500));
  this->send(CTRL_C);

  std::string err = strsignal(SIGINT);
  err += '\n';
  ASSERT_NO_FATAL_FAILURE(this->expect(promptAfterCtrlC(PROMPT), err));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit", 128 + SIGINT));
}

TEST_F(InteractiveTest, ctrlz2) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("while(true 1){} &", ": Job = %1"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("while(true 2){} &", ": Job = %2"));

  // foreground and suspend
  this->sendLine("fg");
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + "fg\nwhile(true 2){}\n"));
  std::this_thread::sleep_for(std::chrono::milliseconds(500));
  this->send(CTRL_Z);
  ASSERT_NO_FATAL_FAILURE(
      this->expect(promptAfterCtrlZ(PROMPT), "[2] + Stopped  while(true 2){}\n"));

  // resume all jobs
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("bg %1 %2", "[1]  while(true 1){}\n"
                                                              "[2]  while(true 2){}"));

  // show jobs list
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("jobs", "[1] - Running  while(true 1){}\n"
                                                          "[2] + Running  while(true 2){}"));

  // foreground [2] and interrupt
  this->sendLine("fg");
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + "fg\nwhile(true 2){}\n"));
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  this->send(CTRL_C);

  std::string err = strsignal(SIGINT);
  err += '\n';
  ASSERT_NO_FATAL_FAILURE(this->expect(promptAfterCtrlC(PROMPT), err));

  // foreground [1] and interrupt
  this->sendLine("fg");
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + "fg\nwhile(true 1){}\n"));
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  this->send(CTRL_C);

  ASSERT_NO_FATAL_FAILURE(this->expect(promptAfterCtrlC(PROMPT), err));

  // show empty jobs
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("jobs"));

  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit", 0));
}

TEST_F(InteractiveTest, ctrlz3) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("loop() { while(true $@){} }"));
  this->sendLine("while(true 1){}  |  loop 2");
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + "while(true 1){}  |  loop 2\n"));
  std::this_thread::sleep_for(std::chrono::milliseconds(500));
  this->send(CTRL_Z);
  ASSERT_NO_FATAL_FAILURE(
      this->expect(promptAfterCtrlZ(PROMPT), "[1] + Stopped  while(true 1){} | loop 2\n"));

  // resume and kill
  this->sendLine("fg");
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + "fg\nwhile(true 1){} | loop 2\n"));
  std::this_thread::sleep_for(std::chrono::milliseconds(500));
  this->send(CTRL_C);

  std::string err = strsignal(SIGINT);
  err += '\n';
  ASSERT_NO_FATAL_FAILURE(this->expect(promptAfterCtrlC(PROMPT), err));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit", 128 + SIGINT));
}

TEST_F(InteractiveTest, subshell_ctrlz1) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  this->sendLine("var a = &(while(true){})");
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + "var a = &(while(true){})\n"));
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  this->send(CTRL_Z);
  ASSERT_NO_FATAL_FAILURE(this->expect(promptAfterCtrlZ(PROMPT), "[1] + Stopped  while(true){}\n"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("$a", ": Bool = false"));
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpect("$?", format(": Int = %d", 128 + SIGTSTP).c_str()));

  // send CTRL_C, but already stopped.
  this->send(CTRL_C);
  ASSERT_NO_FATAL_FAILURE(this->expect("\n" + PROMPT));

  // resume and kill
  this->sendLine("fg");
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + "fg\nwhile(true){}\n"));
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  this->send(CTRL_C);

  std::string err = strsignal(SIGINT);
  err += '\n';
  ASSERT_NO_FATAL_FAILURE(this->expect(promptAfterCtrlC(PROMPT), err));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit", 128 + SIGINT));
}

TEST_F(InteractiveTest, subshell_ctrlz2) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  this->sendLine("var s = &(while(true){} | while(true){ ; })");
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + "var s = &(while(true){} | while(true){ ; })\n"));
  std::this_thread::sleep_for(std::chrono::milliseconds(500));
  this->send(CTRL_Z);
  ASSERT_NO_FATAL_FAILURE(
      this->expect(promptAfterCtrlZ(PROMPT), "[1] + Stopped  while(true){} | while(true){ ; }\n"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("$s", ": Bool = false"));
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpect("$?", format(": Int = %d", 128 + SIGTSTP).c_str()));

  // send CTRL_C, but already stopped.
  this->send(CTRL_C);
  ASSERT_NO_FATAL_FAILURE(this->expect("\n" + PROMPT));

  // resume and kill
  this->sendLine("fg");
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + "fg\nwhile(true){} | while(true){ ; }\n"));
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  this->send(CTRL_C);

  std::string err = strsignal(SIGINT);
  err += '\n';
  ASSERT_NO_FATAL_FAILURE(this->expect(promptAfterCtrlC(PROMPT), err));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit", 128 + SIGINT));
}

TEST_F(InteractiveTest, cmdsub_ctrlz1) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  const char *line = "var a = \"$(while(true){})\"";
  this->sendLine(line);
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + line + "\n"));
  std::this_thread::sleep_for(std::chrono::milliseconds(500));

  // send CTRL_Z, but not stopped (due to ignore SIGTSTP)
  this->send(CTRL_Z);
  ASSERT_NO_FATAL_FAILURE(this->expect(ctrlZChar()));
  std::this_thread::sleep_for(std::chrono::milliseconds(200));

  // send 'echo hello', but still wait output (not stopped)
  this->sendLine("echo hello");
  ASSERT_NO_FATAL_FAILURE(this->expect("echo hello\n"));

  // send CTRL_C and terminated
  this->send(CTRL_C);

  std::string err = format(R"([runtime error]
SystemError: command substitution failed, caused by `%s'
    from (stdin):1 '<toplevel>()'
)",
                           strerror(EINTR));
  ASSERT_NO_FATAL_FAILURE(this->expect(promptAfterCtrlC(PROMPT), err));
  err = format("^\\[1\\] \\+ [0-9]+ %s  while\\(true\\)\\{\\}\n", strsignal(SIGINT));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpectRegex("1", ": Int = 1", err));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit", 1));
}

TEST_F(InteractiveTest, cmdsub_ctrlz2) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));

  {
    auto cleanup = this->withTimeout(400);

    // launch new arsh (new process group)
    this->sendLine("call $BIN_NAME --quiet --norc");
    ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + "call $BIN_NAME --quiet --norc\n" + PROMPT));

    const char *line = "var a = $(while(true){})";
    this->sendLine(line);
    ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + line + "\n"));

    // send CTRL_Z, but not stopped (due to ignore SIGTSTP)
    this->send(CTRL_Z);
    ASSERT_NO_FATAL_FAILURE(this->expect(ctrlZChar()));

    // send 'echo hello', but still wait output (not stopped)
    this->sendLine("echo hello");
    ASSERT_NO_FATAL_FAILURE(this->expect("echo hello\n"));

    // send CTRL_C and terminated
    this->send(CTRL_C);

    std::string err = format(R"([runtime error]
SystemError: command substitution failed, caused by `%s'
    from (stdin):1 '<toplevel>()'
)",
                             strerror(EINTR));
    ASSERT_NO_FATAL_FAILURE(this->expect(promptAfterCtrlC(PROMPT), err));
    err = format("^\\[1\\] \\+ [0-9]+ %s  while\\(true\\)\\{\\}\n", strsignal(SIGINT));
    ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpectRegex("2", ": Int = 2", err));
    this->send(CTRL_D);
    ASSERT_NO_FATAL_FAILURE(this->expect("\n" + PROMPT));
  }

  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit", 1));
}

TEST_F(InteractiveTest, changeTCPGRPInChild) {
  if (platform::isCygwinOrMsys(platform::platform())) {
    GTEST_SKIP() << "unsupported platform: " << platform::toString(platform::platform());
  }

  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  {
    auto cleanup = this->withTimeout(800);
    ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect(
        "call $BIN_NAME -c 'shctl set monitor; ls > /dev/null;' &", ": Job = %1"));
    std::string err = format("[warn] retry readLine, caused by `%s'\n", strerror(EIO));
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("", "", err.c_str()));
  }
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit", 0));
}

TEST_F(InteractiveTest, changeFDSetting) {
  if (platform::isCygwinOrMsys(platform::platform())) {
    GTEST_SKIP() << platform::toString(platform::platform())
                 << " does not correctly set O_NONBLOCK";
  }

  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));

  {
    auto cleanup = this->withTimeout(500);

    std::string err = format("cat: .*: %s\n", strerror(EAGAIN));
    ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpectRegex(
        HELPER_PATH " nonblock-in && LANG=C cat - ", ": Bool = false", err));
  }
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $? == 1"));

  // change stdin to non-blocking
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert " HELPER_PATH " nonblock-in"));

  // cat command still blocking mode even if previous command change to non-blocking mode
  this->sendLine("cat");
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + "cat\n"));
  std::this_thread::sleep_for(std::chrono::milliseconds(500));
  this->send(CTRL_C);
  std::string err = strsignal(SIGINT);
  err += '\n';
  ASSERT_NO_FATAL_FAILURE(this->expect(promptAfterCtrlC(PROMPT), err));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit", 128 + SIGINT));
}

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}