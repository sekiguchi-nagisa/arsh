#include "interactive_base.hpp"

TEST_F(InteractiveTest, exit) {
  this->invoke("--quiet", "--norc");
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit 30", 30, WaitStatus::EXITED));
}

TEST_F(InteractiveTest, arg) {
  this->invoke("--quiet", "--norc", "-s", "hello", "world");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect(
      format("assert $0 == '%s'; assert $1 == 'hello';", BIN_PATH).c_str()));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $@.size() == 2; assert $# == 2;"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $2 == 'world'"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait(
      "assert $@[0] == 'hello'; assert $@[1] == 'world'; exit", 0, WaitStatus::EXITED));
}

TEST_F(InteractiveTest, assert1) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));

  const char *e = R"([runtime error]
AssertionFailed: `(false)'
    from (stdin):1 '<toplevel>()'
)";
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("assert(false)", 1, WaitStatus::EXITED, "", e));
}

TEST_F(InteractiveTest, assert2) {
  this->invoke("--quiet", "--norc", "-s", "hello", "world");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));

  const char *e = R"([runtime error]
AssertionFailed: `($x == $y)'
binary expression `<LHS> == <RHS>' is false
  <LHS>: Int = 1
  <RHS>: Int = 2
    from (stdin):2 '<toplevel>()'
)";
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("var x = 1; var y = 2;"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("assert($x == $y)", 1, WaitStatus::EXITED, "", e));
}

TEST_F(InteractiveTest, status) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("true"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $? == 0"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("false"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $? == 1"));

  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(1, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, except1) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));

  const char *estr = R"([runtime error]
ArithmeticError: zero division
    from (stdin):1 '<toplevel>()'
)";

  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("45 / 0", "", estr));

  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(1, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, except2) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));

  const char *estr = R"([runtime error]
ArithmeticError: zero division
    from (stdin):1 '<toplevel>()'
)";

  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("45 / 0", "", estr));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit", 1, WaitStatus::EXITED));
}

TEST_F(InteractiveTest, signal) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpect("assert ($SIG['int'].trap() as String) != $SIG_IGN as String"));
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpect("assert ($SIG['int'].trap() as String) != $SIG_DFL as String"));
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpect("assert ($SIG['quit'].trap() as String) == $SIG_IGN as String"));
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpect("assert ($SIG['tstp'].trap() as String) == $SIG_IGN as String"));
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpect("assert ($SIG['ttin'].trap() as String) == $SIG_IGN as String"));
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpect("assert ($SIG['ttou'].trap() as String) == $SIG_IGN as String"));

  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(0, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, standardInput) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert test -t 0;"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert test -t $STDIN"));

  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert test -t 1;"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert test -t $STDOUT"));

  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert !test -t 2;"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert !test -t $STDERR"));

  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(1, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, rc1) {
  this->invokeImpl({"--quiet", "--rcfile", INTERACTIVE_TEST_WORK_DIR "/rcfile1"}, 400);

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $IS_REPL"));
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndWait("assert $RC_VAR == 'rc file'; exit 23;", 23, WaitStatus::EXITED));
}

TEST_F(InteractiveTest, rc2) {
  this->invokeImpl({"--quiet", "--rcfile", INTERACTIVE_TEST_WORK_DIR "/rcfile2"}, 400);
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(10, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, rc3) {
  this->invokeImpl({"--quiet", "--rcfile", INTERACTIVE_TEST_WORK_DIR "/faiurehfianf325d"}, 400);

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $? == 0"));

  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(0, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, rc4) {
  this->invokeImpl({"--quiet", "--rcfile", "."}, 400);
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT, "arsh: cannot load file: ., by `Is a directory'\n"));
  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(0, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, rc5) {
  this->invokeImpl({"--quiet", "--rcfile", INTERACTIVE_TEST_WORK_DIR "/rcfile1"}, 400);

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  {
    auto cleanup = this->withTimeout(200);
    ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("var a = $(shctl module)"));
  }
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $a.size() == 3: $a.size() as String"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $a[0] == '(builtin)'"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $a[1] == '(root)'"));
  const char *src = "assert $a[2] == '" INTERACTIVE_TEST_WORK_DIR "/rcfile1'";
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect(src));

  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(0, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, rc6) {
  this->invokeImpl({"--quiet", "--rcfile", INTERACTIVE_TEST_WORK_DIR "/rcfile1"}, 400);

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $IS_REPL"));
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpect("source " INTERACTIVE_TEST_WORK_DIR "/rcfile1 as mod"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $RC_VAR == $mod.RC_VAR;"));
  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(0, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, rc7) {
  this->addEnv("XDG_CONFIG_HOME", INTERACTIVE_TEST_WORK_DIR);
  this->invokeImpl({"--quiet"}, 400);

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect(
      "assert $RC_VAR == 'rcfile loaded: " INTERACTIVE_TEST_WORK_DIR "/arsh/arshrc'"));
  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(0, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, termHook1) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpect("function f() { echo atexit: $?; }; $TERM_HOOK=$f;"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("false"));

  this->send(CTRL_D); // automatically insert 'exit'
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(1, WaitStatus::EXITED, "\natexit: 1\n"));
}

TEST_F(InteractiveTest, termHook2) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect(
      "function f() { echo atexit: $?; assert !$THROWN; }; $TERM_HOOK=$f;"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit 56", 56, WaitStatus::EXITED, "atexit: 56\n"));
}

TEST_F(InteractiveTest, termHook3) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpect("function f() { echo atexit: $?; }; $TERM_HOOK=$f;"));

  const char *estr = R"([runtime error]
AssertionFailed: `false'
    from (stdin):2 '<toplevel>()'
)";
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndWait("assert false", 1, WaitStatus::EXITED, "atexit: 1\n", estr));
}

TEST_F(InteractiveTest, termHook4) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpect("function f() { echo atexit: $?; }; $TERM_HOOK=$f;"));

  const char *estr = R"([runtime error]
ArithmeticError: zero division
    from (stdin):2 '<toplevel>()'
)";
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpect("34 / 0", "", estr)); // call term hook in interactive mode

  this->send(CTRL_D); // automatically insert 'exit'
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(1, WaitStatus::EXITED, "\natexit: 1\n"));
}

TEST_F(InteractiveTest, skip) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("      "));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect(""));

  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(0, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, wait1) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("sleep 1 &", ": Job = %1"));
  std::this_thread::sleep_for(std::chrono::seconds(1));
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpectRegex("wait", "", "^\\[1\\] \\+ [0-9]+ Done  sleep 1\n"));

  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("var j = sleep 0.3 &"));
  {
    auto cleanup = this->withTimeout(500);
    ASSERT_NO_FATAL_FAILURE(
        this->sendLineAndExpectRegex("wait $j", "", "^\\[1\\] \\+ [0-9]+ Done  sleep 0.3\n"));
  }
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit", 0));
}

TEST_F(InteractiveTest, wait2) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("{ sleep 0.5; exit 45; } &", ": Job = %1"));
  std::this_thread::sleep_for(std::chrono::seconds(1));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpectRegex(
      "1230 + 4", ": Int = 1234", "^\\[1\\] \\+ [0-9]+ Exit 45  \\{ sleep 0.5; exit 45; \\}\n"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit", 0));
}

TEST_F(InteractiveTest, wait3) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("var j = while(true){} &"));

  // fg/bg/wait in subshell
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpect("$(wait $j); assert $? == 255", ": [String] = []"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("$(fg $j); assert $? == 1", ": [String] = []",
                                                  "(stdin):3: fg: no job control in this shell\n"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("$(bg $j); assert $? == 1", ": [String] = []",
                                                  "(stdin):4: bg: no job control in this shell\n"));

  std::string err = format("^\\[1\\] \\+ [0-9]+ %s  while\\(true\\)\\{\\}\n", strsignal(SIGKILL));
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpectRegex("$j.kill($SIGKILL); $j.wait()", ": Int = 137", err));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit", 1));
}

TEST_F(InteractiveTest, wait4) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("var j = while(true){} &!"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("jobs")); // disowned job is not printed
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpect("jobs $j", "", "(stdin):3: jobs: %1: no such job\n"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("$(jobs $j)", ": [String] = []",
                                                  "(stdin):4: jobs: %1: no such job\n"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("wait $j; assert $? == 127", "",
                                                  "(stdin):5: wait: %1: no such job\n"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("$j.kill($SIGKILL); $j.wait()", ": Int = 137"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit", 127));
}

TEST_F(InteractiveTest, bg1) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));

  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("read &", ": Job = %1"));
  this->sendLine("fg");
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + "fg\nread\n"));
  this->sendLine("true");
  ASSERT_NO_FATAL_FAILURE(this->expect("true\n" + PROMPT));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $REPLY.empty()")); // REPLY is empty

  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("read | __gets &", ": Job = %1"));
  this->sendLine("fg");
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + "fg\nread | __gets\n"));
  this->sendLine("false");
  ASSERT_NO_FATAL_FAILURE(this->expect("false\n" + PROMPT));

  // disable monitor option
  {
    auto cleanup = this->withTimeout(400);
    ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("call $BIN_NAME -c 'read &'"));
    ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $? == 0"));
    ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("call $BIN_NAME -c 'read | __gets &'"));
    ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $? == 0"));
  }
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit", 0));
}

TEST_F(InteractiveTest, bg2) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));

  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("read &|", ": Job = %1"));
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpect("fg", "", "(stdin):2: fg: current: no such job\n"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $? == 1"));

  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("read | __gets &!", ": Job = %2"));
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpect("fg", "", "(stdin):5: fg: current: no such job\n"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $? == 1"));

  // disable monitor option
  {
    auto cleanup = this->withTimeout(400);
    ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("call $BIN_NAME -c 'read &!'"));
    ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $? == 0"));
    ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("call $BIN_NAME -c 'read | __gets &|'"));
    ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $? == 0"));
  }
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit", 0));
}

TEST_F(InteractiveTest, disown1) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpect("disown", "", "(stdin):1: disown: current: no such job\n"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("var j1 = while(true 1){} &"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("var j2 = while(true 2){} &"));
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpect("disown hoge %1", "", "(stdin):4: disown: hoge: no such job\n"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("jobs", "[1] - Running  while(true 1){}\n"
                                                          "[2] + Running  while(true 2){}"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("disown %1 %2; assert $? == 0"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("jobs"));
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpect("disown %1", "", "(stdin):8: disown: %1: no such job\n"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("wait $j1; assert $? == 127", "",
                                                  "(stdin):9: wait: %1: no such job\n"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("$j1.kill($SIGKILL); $j1.wait()", ": Int = 137"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("$j2.kill($SIGTERM); $j2.wait()", ": Int = 143"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit", 127));
}

TEST_F(InteractiveTest, disown2) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpect("disown", "", "(stdin):1: disown: current: no such job\n"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("var j1 = while(true 1){} &"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("jobs", "[1] + Running  while(true 1){}"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("disown; assert $? == 0"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("jobs"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("$j1.kill($SIGTERM); $j1.wait()", ": Int = 143"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit", 0));
}

TEST_F(InteractiveTest, read) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  this->sendLine("read -u 0 -p '> ';");
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + "read -u 0 -p '> ';\n", "> "));
  this->sendLine("hello");
  ASSERT_NO_FATAL_FAILURE(this->expect("hello\n" + PROMPT));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $REPLY == 'hello'"));

  // disable echo
  this->sendLine("read -u 0 -s -p '> ';");
  this->expect(PROMPT + "read -u 0 -s -p '> ';\n", "> ");
  this->sendLine("world!!");
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $REPLY == 'world!!'"));

  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(0, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, fdRead) {
  this->invoke("--quiet", "--norc");
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));

  this->sendLine("var aa = $STDIN.read(5)");
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + "var aa = $STDIN.read(5)\n"));
  this->sendLine("0123456789");
  ASSERT_NO_FATAL_FAILURE(this->expect("0123456789\n" + PROMPT));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $aa == '01234'"));

  this->sendLine("$aa = $STDIN.readAll()");
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + "$aa = $STDIN.readAll()\n"));
  this->sendLine("0123456789");
  ASSERT_NO_FATAL_FAILURE(this->expect("0123456789\n"));
  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $aa == $'0123456789\\n'"));

  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(0, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, throwFromLastPipe1) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));

  const char *estr = R"([runtime error]
ExecError: foo
    from (stdin):1 '<toplevel>()'
)";
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("true | throw new ExecError('foo')", "", estr));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("$false", ": Bool = false"));
  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(1, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, throwFromLastPipe2) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("var jj: Job?"));
  const char *estr = R"([runtime error]
ArithmeticError: zero division
    from (stdin):2 '<toplevel>()'
)";
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpect("sleep 1000 | { $jj = $JOB['%1']; 1/0; }", "", estr));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $PIPESTATUS.size() == 2"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $jj!.status(0)! == 130"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $jj!.size() == 1"));

  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(1, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, readAfterLastPipe) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  this->sendLine("var a = 23|'>> '; read -u 0 -p $a;");
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + "var a = 23|'>> '; read -u 0 -p $a;\n", ">> "));
  this->sendLine("hello");
  ASSERT_NO_FATAL_FAILURE(this->expect("hello\n" + PROMPT));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $REPLY == 'hello'"));

  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(0, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, printStackTop) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  {
    auto cleanup = this->withTimeout(300);
    ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("34|$false", ": Bool = false"));
    ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("34|true"));
  }
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("true"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("AAA=34 true"));

  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(0, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, cmdSubstitution) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  {
    auto cleanup = this->withTimeout(600);
    ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("var a = \"$(stty sane)\""));
  }
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("$a", ": String = "));
  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(0, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, cmdsub_interactive) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));

  // launch new arsh with force interactive
  const char *line = "var aa = $(call $BIN_NAME -i --quiet --norc)";
  this->sendLine(line);
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + line + "\n" + PROMPT));

  line = "echo hello world";
  this->sendLine(line);
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + line + "\n" + PROMPT));
  std::this_thread::sleep_for(std::chrono::milliseconds(200));

  // exit shell
  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->expect("\n" + PROMPT));

  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("$aa", ": [String] = [hello, world]"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit", 0));
}

TEST_F(InteractiveTest, procsub_job) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpect("var aa = >(__gets); assert ($aa as String).startsWith('/dev/fd/')"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert ! $JOB.get($aa.job() as String)"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("jobs"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("$aa.job().kill($SIGTERM)"));
  std::string out = format(": Int = %d", 128 + SIGTERM);
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("$aa.job().wait()", out.c_str()));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndWait("exit", 0));
}

TEST_F(InteractiveTest, procSubstitution) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("echo <(ls) > /dev/null"));

  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(0, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, subshell) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("&(echo hello && echo 1>&2 world)",
                                                  "hello\n: Bool = true", "world\n"));

  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert \"$PIPESTATUS\" == ''"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect(
      "echo ZZZ | &(IFS=$'\\n' read && echo '<'$REPLY'>')", "<ZZZ>\n: Bool = true"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert \"$PIPESTATUS\" == '0 0'"));

  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(0, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, pipestatus) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpect("kill -s STOP $PID | kill -s STOP $PID | 1234", ": Int = 1234"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $PIPESTATUS.size() == 3"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect(
      format("assert $PIPESTATUS[0] == %d : $PIPESTATUS[0] as String", 128 + SIGSTOP).c_str()));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect(
      format("assert $PIPESTATUS[1] == %d : $PIPESTATUS[1] as String", 128 + SIGSTOP).c_str()));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $PIPESTATUS[2] == 0"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("kill -s CONT %1"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("true"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("fg %1", "", "(stdin):8: fg: %1: no such job\n"));

  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(1, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, cmdFallback) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("$CMD_FALLBACK = function(m,s) => $false"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("{ fjeriferi; }", ": Bool = false"));

  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(0, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, execFail) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));

  const char *error = R"([runtime error]
SystemError: execution error: hgoirahj: command not found
    from (stdin):1 '<toplevel>()'
)";

  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("exec hgoirahj", "", error));

  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(127, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, winSize1) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  const auto size = this->handle.getWinSize();
  std::string out = format("LINES=%d\nCOLUMNS=%d", size.rows, size.cols);
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("shctl winsize", out.c_str()));
  std::string src = format("assert $LINES == %d; assert $COLUMNS == %d", size.rows, size.cols);
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect(src.c_str()));

  // change winsize
  this->changeWinSize({.rows = 100, .cols = 100});
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $LINES == 100; assert $COLUMNS == 100"));

  if (platform::isLinux(platform::platform())) {
    std::string err = format("(stdin):4: shctl winsize: io error: %s\n", strerror(ENOSPC));
    ASSERT_NO_FATAL_FAILURE(
        this->sendLineAndExpect("shctl winsize > /dev/full; true", "", err.c_str()));
  }

  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(0, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, winSize2) {
  if (!platform::isLinux(platform::platform())) {
    GTEST_SKIP() << "unsupported platform: " << platform::toString(platform::platform());
  }

  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));

  {
    const auto size = this->handle.getWinSize();
    ASSERT_NE(100, size.rows);
    ASSERT_NE(300, size.cols);
  }

  // change winsize
  std::string line = "call $BIN_NAME -c 'for(var i = 0; $i < 5; $i++) { sleep 0.5; }; true; assert "
                     "$LINES == 100; assert "
                     "$COLUMNS == 300; echo $LINES;'";
  this->sendLine(line.c_str());
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  this->changeWinSize({.rows = 100, .cols = 300});
  std::this_thread::sleep_for(std::chrono::seconds(3));
  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT + line + "\n100\n" + PROMPT));

  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(0, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, moduleError1) {
  this->invokeImpl({"--quiet", "--norc"}, 200, true);

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));

  auto eout = format("[semantic error] require `Int' type, but is `Bool' type\n"
                     " --> " INTERACTIVE_TEST_WORK_DIR "/mod1.ds:6:6\n"
                     "34 / /\n"
                     "     ^\n"
                     "[note] at module import\n"
                     " --> (stdin):1:8\n"
                     "source " INTERACTIVE_TEST_WORK_DIR "/mod1.ds\n"
                     "       %s",
                     makeLineMarker(INTERACTIVE_TEST_WORK_DIR "/mod1.ds").c_str());
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpect("source " INTERACTIVE_TEST_WORK_DIR "/mod1.ds", eout.c_str()));
  {
    auto cleanup = this->withTimeout(400);
    ASSERT_NO_FATAL_FAILURE(
        this->sendLineAndExpect("f", "[runtime error]\n"
                                     "SystemError: execution error: f: command not found\n"
                                     "    from (stdin):2 '<toplevel>()'"));
  }

  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(127, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, moduleError2) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));

  auto eout = format("[semantic error] require `Int' type, but is `Bool' type\n"
                     " --> " INTERACTIVE_TEST_WORK_DIR "/mod1.ds:6:6\n"
                     "34 / /\n"
                     "     ^\n"
                     "[note] at module import\n"
                     " --> (stdin):1:8\n"
                     "source " INTERACTIVE_TEST_WORK_DIR "/mod1.ds\n"
                     "       %s\n",
                     makeLineMarker(INTERACTIVE_TEST_WORK_DIR "/mod1.ds").c_str());
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpect("source " INTERACTIVE_TEST_WORK_DIR "/mod1.ds", "", eout.c_str()));
  {
    auto cleanup = this->withTimeout(600);
    ASSERT_NO_FATAL_FAILURE(
        this->sendLineAndExpect("hey", "",
                                "[runtime error]\n"
                                "SystemError: execution error: hey: command not found\n"
                                "    from (stdin):2 '<toplevel>()'\n"));
  }

  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(127, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, moduleError3) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));

  const char *eout = "[runtime error]\n"
                     "ArithmeticError: zero division\n"
                     "    from " INTERACTIVE_TEST_WORK_DIR "/mod2.ds:6 '<toplevel>()'\n"
                     "    from (stdin):1 '<toplevel>()'\n";
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpect("source " INTERACTIVE_TEST_WORK_DIR "/mod2.ds", "", eout));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("hey", "hey!!"));

  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(0, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, moduleError4) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));

  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $? == 0"));
  const char *eout = "[runtime error]\n"
                     "ArithmeticError: zero division\n"
                     "    from " INTERACTIVE_TEST_WORK_DIR "/mod2.ds:6 '<toplevel>()'\n"
                     "    from (stdin):2 '<toplevel>()'\n";
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpect("source " INTERACTIVE_TEST_WORK_DIR "/mod2.ds as mod", "", eout));

  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("$mod", ": %mod2 = module(%mod2)"));

  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(1, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, sourceGlobLimit) {
  if (isCygwinOrMsys(platform::platform())) {
    GTEST_SKIP() << "ulimit -S -n does not work in " << platform::toString(platform::platform());
  }

  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpect("ulimit -S -n 6; assert \"$(ulimit -S -n)\" == '6'"));
  {
    auto cleanup = this->withTimeout(800);

    std::string err =
        format(R"([semantic error] not enough resources for glob expansion, caused by `%s'
 --> (stdin):2:9
source? /*//*//*/*//*/*//*/*/*//**/?!/*/*/*/*/s*/../*/../*
        ^~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
)",
               strerror(EMFILE));
    ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect(
        "source? /*//*//*/*//*/*//*/*/*//**/?!/*/*/*/*/s*/../*/../*", "", err.c_str()));
  }

  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(0, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, illegalcmd) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));

  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert $? == 0"));
  const char *eout = "[runtime error]\n"
                     "ArithmeticError: zero division\n"
                     "    from (stdin):2 '<toplevel>()'\n";
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("23/0; f() { echo $0 $@; }", "", eout));

  eout = "[runtime error]\n"
         "IllegalAccessError: attempt to access uninitialized user-defined command: `f'\n"
         "    from (stdin):3 '<toplevel>()'\n";
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("f 1 2 3", "", eout));

  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("command -v f; assert $? == 1"));
  ASSERT_NO_FATAL_FAILURE(
      this->sendLineAndExpect("command -V f", "", "(stdin):5: command: f: uninitialized\n"));
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("assert ! $MODULE._fullname('f')"));

  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(1, WaitStatus::EXITED, "\n"));
}

TEST_F(InteractiveTest, illegalMethod) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));

  // illegal method call
  const char *eout = "[runtime error]\n"
                     "ArithmeticError: zero division\n"
                     "    from (stdin):1 '<toplevel>()'\n";
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("typedef BigInt(a:Int) { let v = $a;}; 23/0; "
                                                  "function f() for BigInt {}",
                                                  "", eout));
  eout = "[runtime error]\n"
         "IllegalAccessError: attempt to call uninitialized method or constructor\n"
         "    from (stdin):2 '<toplevel>()'\n";
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("new BigInt(34).f()", "", eout));

  // illegal constructor call
  eout = "[runtime error]\n"
         "ArithmeticError: zero modulo\n"
         "    from (stdin):3 '<toplevel>()'\n";
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("23%0; typedef AAA ( ){ var a = 0; }", "", eout));
  eout = "[runtime error]\n"
         "IllegalAccessError: attempt to call uninitialized method or constructor\n"
         "    from (stdin):4 '<toplevel>()'\n";
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("new AAA()", "", eout));
}

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}