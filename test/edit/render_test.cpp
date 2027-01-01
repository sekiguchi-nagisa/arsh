#include "pager_test_base.hpp"

#include <line_buffer.h>
#include <line_renderer.h>
#include <pager.h>
#include <renderer.h>

using namespace arsh;

TEST(ColorEscapeTest, base) {
  ASSERT_TRUE(ANSIEscapeSeqMap::checkSGRSeq(""));
  ASSERT_TRUE(ANSIEscapeSeqMap::checkSGRSeq("\x1b[m"));
  ASSERT_TRUE(ANSIEscapeSeqMap::checkSGRSeq("\x1b[0m"));
  ASSERT_TRUE(ANSIEscapeSeqMap::checkSGRSeq("\x1b[000;0001234432;124123;234524300000m"));
  ASSERT_FALSE(ANSIEscapeSeqMap::checkSGRSeq(" "));
  ASSERT_FALSE(ANSIEscapeSeqMap::checkSGRSeq("abc"));
  ASSERT_FALSE(ANSIEscapeSeqMap::checkSGRSeq("\x1bqqqq"));
  ASSERT_FALSE(ANSIEscapeSeqMap::checkSGRSeq("\x1b["));
  ASSERT_FALSE(ANSIEscapeSeqMap::checkSGRSeq("\x1b[a"));
  ASSERT_FALSE(ANSIEscapeSeqMap::checkSGRSeq("\x1b[1"));
  ASSERT_FALSE(ANSIEscapeSeqMap::checkSGRSeq("\x1b[1a"));
  ASSERT_FALSE(ANSIEscapeSeqMap::checkSGRSeq("\x1b[1233"));
  ASSERT_FALSE(ANSIEscapeSeqMap::checkSGRSeq("\x1b[1324231a"));
  ASSERT_FALSE(ANSIEscapeSeqMap::checkSGRSeq("\x1b[1324231;"));
  ASSERT_FALSE(ANSIEscapeSeqMap::checkSGRSeq("\x1b[1324231;;"));
  ASSERT_FALSE(ANSIEscapeSeqMap::checkSGRSeq("\x1b[1324231;m"));
  ASSERT_FALSE(ANSIEscapeSeqMap::checkSGRSeq("\x1b[1324231;a"));
  ASSERT_FALSE(ANSIEscapeSeqMap::checkSGRSeq("\x1b[1324231;3"));
  ASSERT_FALSE(ANSIEscapeSeqMap::checkSGRSeq("\x1b[1324231;30"));
  ASSERT_FALSE(ANSIEscapeSeqMap::checkSGRSeq("\x1b[1324231;2342a"));
  ASSERT_FALSE(ANSIEscapeSeqMap::checkSGRSeq("\x1b[1324231;2324m1"));
}

TEST(ColorEscapeTest, map) {
  StringRef color =
      "lineno=\x1b[38;2;149;149;149m background=\x1b[38;2;212;212;212m "
      "foreground=\x1b[38;2;212;212;212m "
      "attribute=\x1b[38;2;212;212;212m none=\x1b[38;2;212;212;212m comment=\x1b[38;2;128;128;128m "
      "keyword=\x1b[38;2;204;120;50m\x1b[1m operator=\x1b[38;2;204;120;50m\x1b[1m "
      "number=\x1b[38;2;104;151;187m regex=\x1b[38;2;100;102;149m string=\x1b[38;2;106;135;89m "
      "command=\x1b[38;2;255;198;109m command_arg=\x1b[38;2;169;183;198m "
      "redirect=\x1b[38;2;169;183;198m variable=\x1b[38;2;152;118;170m type=\x1b[38;2;255;198;109m "
      "member=\x1b[38;2;169;183;198m";

  auto seqMap = ANSIEscapeSeqMap::fromString(color);
  auto &values = seqMap.getValues();
  ASSERT_EQ(16, values.size());
  ASSERT_TRUE(values.find(HighlightTokenClass::NONE_) == values.end()); // always ignore NONE
  ASSERT_EQ(values.find(HighlightTokenClass::COMMENT)->second, "\x1b[38;2;128;128;128m");
  ASSERT_EQ(values.find(HighlightTokenClass::KEYWORD)->second, "\x1b[38;2;204;120;50m\x1b[1m");
  ASSERT_EQ(values.find(HighlightTokenClass::OPERATOR)->second, "\x1b[38;2;204;120;50m\x1b[1m");
  ASSERT_EQ(values.find(HighlightTokenClass::NUMBER)->second, "\x1b[38;2;104;151;187m");
  ASSERT_EQ(values.find(HighlightTokenClass::REGEX)->second, "\x1b[38;2;100;102;149m");
  ASSERT_EQ(values.find(HighlightTokenClass::STRING)->second, "\x1b[38;2;106;135;89m");
  ASSERT_EQ(values.find(HighlightTokenClass::COMMAND)->second, "\x1b[38;2;255;198;109m");
  ASSERT_EQ(values.find(HighlightTokenClass::COMMAND_ARG)->second, "\x1b[38;2;169;183;198m");
  ASSERT_EQ(values.find(HighlightTokenClass::REDIRECT)->second, "\x1b[38;2;169;183;198m");
  ASSERT_EQ(values.find(HighlightTokenClass::VARIABLE)->second, "\x1b[38;2;152;118;170m");
  ASSERT_EQ(values.find(HighlightTokenClass::TYPE)->second, "\x1b[38;2;255;198;109m");
  ASSERT_EQ(values.find(HighlightTokenClass::MEMBER)->second, "\x1b[38;2;169;183;198m");
  ASSERT_EQ(values.find(HighlightTokenClass::ATTRIBUTE)->second, "\x1b[38;2;212;212;212m");
  ASSERT_EQ(values.find(HighlightTokenClass::FOREGROUND_)->second, "\x1b[38;2;212;212;212m");
  ASSERT_EQ(values.find(HighlightTokenClass::BACKGROUND_)->second, "\x1b[38;2;212;212;212m");
  ASSERT_EQ(values.find(HighlightTokenClass::LINENO_)->second, "\x1b[38;2;149;149;149m");
}

TEST(ColorEscapeTest, invalid) {
  StringRef color = "lineno=\x1b[38;2;149;149;149m hogea BBB=23 background=\x1b[38;2;212;212;212m "
                    "AAAAA=\x1b[38;2;212;212;212m";
  auto seqMap = ANSIEscapeSeqMap::fromString(color);
  auto &values = seqMap.getValues();
  ASSERT_EQ(2, values.size());
  ASSERT_EQ(values.find(HighlightTokenClass::LINENO_)->second, "\x1b[38;2;149;149;149m");
  ASSERT_EQ(values.find(HighlightTokenClass::BACKGROUND_)->second, "\x1b[38;2;212;212;212m");
}

struct Len {
  unsigned int byteSize;
  unsigned int colSize;
};

static Len getCharLen(StringRef line, const CharWidthProperties &ps, unsigned int initCols = 0) {
  Len len{0, 0};
  iterateGraphemeUntil(line, 1, [&](const GraphemeCluster &grapheme) {
    LineRenderer renderer(ps, initCols);
    renderer.setEmitNewline(false);
    renderer.renderLines(grapheme.getRef());
    len.byteSize = grapheme.getRef().size();
    len.colSize = renderer.getTotalCols() - initCols;
  });
  return len;
}

TEST(EncodingTest, charLen1) {
  // next char
  CharWidthProperties ps;
  StringRef line = "あaう";
  ASSERT_EQ("あaう", line);
  auto ret = getCharLen(line, ps); // あ
  ASSERT_EQ(3, ret.byteSize);
  ASSERT_EQ(2, ret.colSize);

  line.removePrefix(ret.byteSize);
  ASSERT_EQ("aう", line);
  ret = getCharLen(line, ps); // a
  ASSERT_EQ(1, ret.byteSize);
  ASSERT_EQ(1, ret.colSize);

  line.removePrefix(ret.byteSize);
  ASSERT_EQ("う", line);
  ret = getCharLen(line, ps); // う
  ASSERT_EQ(3, ret.byteSize);
  ASSERT_EQ(2, ret.colSize);

  line.removePrefix(ret.byteSize);
  ASSERT_EQ("", line);
  ret = getCharLen(line, ps); // end
  ASSERT_EQ(0, ret.byteSize);
  ASSERT_EQ(0, ret.colSize);
}

TEST(EncodingTest, charLen2) {
  // next char
  CharWidthProperties ps;
  StringRef line = "○a○🇦🇽b🇦🇽💁🏾‍♀️c💁🏾‍♀️🇦";
  auto ret = getCharLen(line, ps); // ○
  ASSERT_EQ(3, ret.byteSize);
  ASSERT_EQ(1, ret.colSize); // half width

  line.removePrefix(ret.byteSize);
  ASSERT_EQ("a○🇦🇽b🇦🇽💁🏾‍♀️c💁🏾‍♀️🇦", line);
  ret = getCharLen(line, ps); // a
  ASSERT_EQ(1, ret.byteSize);
  ASSERT_EQ(1, ret.colSize);

  line.removePrefix(ret.byteSize);
  ASSERT_EQ("○🇦🇽b🇦🇽💁🏾‍♀️c💁🏾‍♀️🇦", line);
  ps.setProperty(CharWidthPropertyCheck::EAW, 2);
  ret = getCharLen(line, ps); // ○
  ASSERT_EQ(3, ret.byteSize);
  ASSERT_EQ(2, ret.colSize); // full width

  line.removePrefix(ret.byteSize);
  ASSERT_EQ("🇦🇽b🇦🇽💁🏾‍♀️c💁🏾‍♀️🇦", line);
  ps = CharWidthProperties();
  ps.setProperty(CharWidthPropertyCheck::EMOJI_FLAG_SEQ, 2);
  ret = getCharLen(line, ps); // 🇦🇽
  ASSERT_EQ(8, ret.byteSize);
  ASSERT_EQ(2, ret.colSize); // FLAG_SEQ width is 2

  line.removePrefix(ret.byteSize);
  ASSERT_EQ("b🇦🇽💁🏾‍♀️c💁🏾‍♀️🇦", line);
  ret = getCharLen(line, ps); // b
  ASSERT_EQ(1, ret.byteSize);
  ASSERT_EQ(1, ret.colSize);

  line.removePrefix(ret.byteSize);
  ASSERT_EQ("🇦🇽💁🏾‍♀️c💁🏾‍♀️🇦", line);
  ps = CharWidthProperties();
  ps.setProperty(CharWidthPropertyCheck::EMOJI_FLAG_SEQ, 4);
  ret = getCharLen(line, ps); // 🇦🇽
  ASSERT_EQ(8, ret.byteSize);
  ASSERT_EQ(4, ret.colSize); // FLAG_SEQ width is 4

  line.removePrefix(ret.byteSize);
  ASSERT_EQ("💁🏾‍♀️c💁🏾‍♀️🇦", line);
  ps = CharWidthProperties();
  ret = getCharLen(line, ps); // 💁🏾‍♀️
  ASSERT_EQ(17, ret.byteSize);
  ASSERT_EQ(2, ret.colSize);

  line.removePrefix(ret.byteSize);
  ASSERT_EQ("c💁🏾‍♀️🇦", line);
  ret = getCharLen(line, ps); // c
  ASSERT_EQ(1, ret.byteSize);
  ASSERT_EQ(1, ret.colSize);

  line.removePrefix(ret.byteSize);
  ASSERT_EQ("💁🏾‍♀️🇦", line);
  ps = CharWidthProperties();
  ps.setProperty(CharWidthPropertyCheck::EMOJI_ZWJ_SEQ, 3);
  ps.setProperty(CharWidthPropertyCheck::EAW, 2);
  ret = getCharLen(line, ps); // 💁🏾‍♀️
  ASSERT_EQ(17, ret.byteSize);
  ASSERT_EQ(6, ret.colSize);

  line.removePrefix(ret.byteSize);
  ASSERT_EQ("🇦", line);
  ret = getCharLen(line, ps); //
  ASSERT_EQ(4, ret.byteSize);
  ASSERT_EQ(1, ret.colSize); // regional indicator is half

  ps.setProperty(CharWidthPropertyCheck::RGI, 2); // override width
  ASSERT_EQ("🇦", line);
  ret = getCharLen(line, ps); //
  ASSERT_EQ(4, ret.byteSize);
  ASSERT_EQ(2, ret.colSize);
}

TEST(EncodingTest, charLenControl) {
  CharWidthProperties ps;
  StringRef line = "\x1b\r\r\n\n"; // control char
  auto ret = getCharLen(line, ps); // \x1b
  ASSERT_EQ(1, ret.byteSize);
  ASSERT_EQ(2, ret.colSize); // caret

  line.removePrefix(ret.byteSize);
  ASSERT_EQ("\r\r\n\n", line);
  ret = getCharLen(line, ps); // \r
  ASSERT_EQ(1, ret.byteSize);
  ASSERT_EQ(2, ret.colSize);

  line.removePrefix(ret.byteSize);
  ASSERT_EQ("\r\n\n", line);
  ret = getCharLen(line, ps); // \r\n
  ASSERT_EQ(2, ret.byteSize);
  ASSERT_EQ(2, ret.colSize);

  line.removePrefix(ret.byteSize);
  ASSERT_EQ("\n", line);
  ret = getCharLen(line, ps); // \n
  ASSERT_EQ(1, ret.byteSize);
  ASSERT_EQ(0, ret.colSize);
}

TEST(EncodingTest, charTab) {
  CharWidthProperties ps;
  StringRef line = "\t\t\t\t";
  auto ret = getCharLen(line, ps, 0); // \t
  ASSERT_EQ(1, ret.byteSize);
  ASSERT_EQ(4, ret.colSize);

  line.removePrefix(ret.byteSize);
  ASSERT_EQ("\t\t\t", line);
  ret = getCharLen(line, ps, 1); // \t
  ASSERT_EQ(1, ret.byteSize);
  ASSERT_EQ(3, ret.colSize);

  line.removePrefix(ret.byteSize);
  ASSERT_EQ("\t\t", line);
  ret = getCharLen(line, ps, 3); // \t
  ASSERT_EQ(1, ret.byteSize);
  ASSERT_EQ(1, ret.colSize);

  line.removePrefix(ret.byteSize);
  ASSERT_EQ("\t", line);
  ret = getCharLen(line, ps, 4); // \t
  ASSERT_EQ(1, ret.byteSize);
  ASSERT_EQ(4, ret.colSize);
}

TEST(EncodingTest, charInvalid) {
  CharWidthProperties ps;
  StringRef line = "\xFF\xFA";
  auto ret = getCharLen(line, ps);
  ASSERT_EQ(1, ret.byteSize);
  ASSERT_EQ(0, ret.colSize);

  ps.replaceInvalid = true;
  ps.eaw = AmbiguousCharWidth::HALF;
  ret = getCharLen(line, ps);
  ASSERT_EQ(1, ret.byteSize);
  ASSERT_EQ(1, ret.colSize);

  ps.replaceInvalid = true;
  ps.eaw = AmbiguousCharWidth::FULL;
  ret = getCharLen(line, ps);
  ASSERT_EQ(1, ret.byteSize);
  ASSERT_EQ(2, ret.colSize);
}

class LineRendererTest : public ExpectOutput {
protected:
  static std::string join(const std::vector<std::string> &values) {
    std::string ret;
    for (auto &e : values) {
      ret += e;
    }
    return ret;
  }

public:
  static bool isCompleteLine(StringRef source) {
    CharWidthProperties ps;
    std::vector<std::string> out;
    LineRenderer renderer(ps, 0, out);
    return renderer.renderScript(source);
  }

  static std::string renderPrompt(StringRef source, size_t offset = 0) {
    CharWidthProperties ps;
    ps.replaceInvalid = true;
    std::vector<std::string> out;
    LineRenderer renderer(ps, offset, out);
    renderer.renderWithANSI(source);
    return join(out);
  }

  static std::string renderLines(StringRef source, size_t offset = 0) {
    CharWidthProperties ps;
    ps.replaceInvalid = true;
    std::vector<std::string> out;
    LineRenderer renderer(ps, offset, out);
    renderer.renderLines(source);
    return join(out);
  }

  static std::string renderScript(StringRef source, size_t offset = 0,
                                  ObserverPtr<const ANSIEscapeSeqMap> seqMap = nullptr) {
    CharWidthProperties ps;
    ps.replaceInvalid = true;
    std::vector<std::string> out;
    LineRenderer renderer(ps, offset, out, seqMap);
    renderer.renderScript(source);
    return join(out);
  }
};

TEST_F(LineRendererTest, continuation) {
  ASSERT_TRUE(isCompleteLine("echo"));
  ASSERT_TRUE(isCompleteLine("var 34y47yyr234"));
  ASSERT_TRUE(isCompleteLine("{}}"));
  ASSERT_TRUE(isCompleteLine("$OSTYPE ++"));
  ASSERT_TRUE(isCompleteLine("$/frefrear\\/fer"));
  ASSERT_TRUE(isCompleteLine("echo >"));
  ASSERT_TRUE(isCompleteLine("{ echo >"));
  ASSERT_TRUE(isCompleteLine("if true"));
  ASSERT_TRUE(isCompleteLine("cat <<< EOF"));
  ASSERT_TRUE(isCompleteLine("cat << EOF\nthis is a pen\nEOF"));
  ASSERT_FALSE(isCompleteLine("echo\\"));
  ASSERT_FALSE(isCompleteLine("echo AAA\\"));
  ASSERT_FALSE(isCompleteLine("var 34y47yyr234; echo\\"));
  ASSERT_FALSE(isCompleteLine("if (true"));
  ASSERT_FALSE(isCompleteLine("(echo >"));
  ASSERT_FALSE(isCompleteLine("{ echo hello"));
  ASSERT_FALSE(isCompleteLine("$(23456"));
  ASSERT_FALSE(isCompleteLine("23456."));
  ASSERT_FALSE(isCompleteLine(R"("ehochll$OSTYPE )"));
  ASSERT_FALSE(isCompleteLine("$OSTYPE + "));
  ASSERT_FALSE(isCompleteLine("$OSTYPE \\"));
  ASSERT_FALSE(isCompleteLine("echo hello  \\"));
  ASSERT_FALSE(isCompleteLine("echo hello 'frefera"));
  ASSERT_FALSE(isCompleteLine("34 + $'frefera"));
  ASSERT_FALSE(isCompleteLine("cat << EOF"));
  ASSERT_FALSE(isCompleteLine("cat 0<< 'EOF-_1d'"));
  ASSERT_FALSE(isCompleteLine("cat <<- EOF"));
  ASSERT_FALSE(isCompleteLine("cat << EOF\nthis is a pen"));
  ASSERT_FALSE(isCompleteLine("cat << EOF\n$OSTYPE"));
}

TEST_F(LineRendererTest, lines) {
  ASSERT_EQ("echo hello", renderLines("echo hello"));
  ASSERT_EQ("echo \r\n  hello\r\n  \r\n  ", renderLines("echo \nhello\n\n", 2));
  ASSERT_EQ("echo  1   ^H^G\r\n  @ ^[", renderLines("echo \t1\t\b\a\n@\t\x1b", 2));
  ASSERT_EQ("   @\r\n 1  @", renderLines("\t@\n1\t@", 1));
  ASSERT_EQ("  @\r\n  1 @", renderLines("\t@\n1\t@", 2));
  ASSERT_EQ(" @\r\n   1    @", renderLines("\t@\n1\t@", 3));
  ASSERT_EQ("    @\r\n    1   @", renderLines("\t@\n1\t@", 4));

  std::string expect = "echo ";
  expect += UnicodeUtil::REPLACEMENT_CHAR_UTF8;
  expect += "^M";
  expect += UnicodeUtil::REPLACEMENT_CHAR_UTF8;
  ASSERT_EQ(expect, this->renderLines("echo \xFF\r\xFF"));
}

TEST_F(LineRendererTest, prompt) {
  ASSERT_EQ("echo hello", renderPrompt("echo hello"));
  ASSERT_EQ("echo \r\n   hello", renderPrompt("echo \nhello", 3));
  ASSERT_EQ("\x1b[23mecho\x1b[0m ^[\r\n   hello",
            renderPrompt("\x1b[23mecho\x1b[0m \x1b\nhello", 3));
}

TEST_F(LineRendererTest, script) {
  ANSIEscapeSeqMap seqMap({
      {HighlightTokenClass::COMMAND, "\x1b[30m"},
      {HighlightTokenClass::COMMAND_ARG, "\x1b[40m"},
  });

  ASSERT_EQ("echo hello \\", renderScript("echo hello \\"));
  ASSERT_EQ("echo hello\r\n  ", renderScript("echo hello\n", 2));
  ASSERT_EQ("\x1b[30mecho\x1b[0m \x1b[40mhello\x1b[0m \\\r\n    \x1b[40m!!\x1b[0m",
            renderScript("echo hello \\\n  !!", 2, makeObserver(seqMap)));
}

TEST_F(LineRendererTest, ignoreNewline) {
  CharWidthProperties ps;
  std::vector<std::string> out;
  StringRef line = "echo 111\necho 222\necho 333\necho 444";
  {
    LineRenderer renderer(ps, 2, out);
    renderer.setEmitNewline(false);
    renderer.renderLines(line);
    ASSERT_EQ(0, renderer.getTotalRows());
    ASSERT_EQ(34, renderer.getTotalCols());
  }
  ASSERT_EQ("echo 111echo 222echo 333echo 444", join(out));
}

TEST_F(LineRendererTest, softwrap) {
  CharWidthProperties ps;
  std::vector<std::string> out;
  StringRef line = "\t1234567890";
  {
    LineRenderer renderer(ps, 2, out);
    renderer.setColLimit(5);
    renderer.renderLines(line);
    ASSERT_EQ(2, renderer.getTotalRows());
    ASSERT_EQ(4, renderer.getTotalCols());
  }
  ASSERT_EQ("  1\r\n23456\r\n7890", join(out));

  out.clear();
  line = "\t1234567890あab\r\n@";
  {
    LineRenderer renderer(ps, 3, out);
    renderer.setColLimit(5);
    renderer.renderLines(line);
    ASSERT_EQ(5, renderer.getTotalRows());
    ASSERT_EQ(4, renderer.getTotalCols());
  }
  ASSERT_EQ(" 1\r\n23456\r\n7890\r\nあab\r\n^M\r\n   @", join(out));

  out.clear();
  line = "1234\t@ \r";
  {
    LineRenderer renderer(ps, 0, out);
    renderer.setColLimit(4);
    renderer.renderLines(line);
    ASSERT_EQ(3, renderer.getTotalRows());
    ASSERT_EQ(0, renderer.getTotalCols());
  }
  ASSERT_EQ("1234\r\n    \r\n@ ^M\r\n", join(out));
}

TEST(RendererTest, semanticPrompt) {
  std::string str;
  str.resize(1024);
  RenderingContext ctx(str.data(), str.size(), "1>\n2>\n>> ", nullptr);
  ctx.buf.insertToCursor("1111\n2222\n3333");

  {
    auto ret = doRendering(ctx, nullptr, nullptr, 80);
    std::string expect = "\x1b]133;A\x1b\\1>\r\n"
                         "2>\r\n"
                         ">> \x1b]133;B\x1b\\1111\r\n"
                         "   2222\r\n"
                         "   3333";
    ASSERT_EQ(expect, ret.join(true));
  }

  {
    auto ret = doRendering(ctx, nullptr, nullptr, 80);
    std::string expect = "1>\r\n"
                         "2>\r\n"
                         ">> 1111\r\n"
                         "   2222\r\n"
                         "   3333";
    ASSERT_EQ(expect, ret.join()); // OSC133 not emitted
  }
}

class ScrollTest : public PagerTest {
protected:
  WinSize winSize;
  std::string buf;
  RenderingContext ctx;
  RenderingResult prev;

public:
  ScrollTest() : buf(4096, '\0'), ctx(this->buf.data(), this->buf.size(), "> ", nullptr) {}

  void setRows(unsigned short rows) { this->winSize.rows = rows; }

  void setCols(unsigned short cols) { this->winSize.cols = cols; }

  LineBuffer &getLineBuffer() { return this->ctx.buf; }

  RenderingResult render(const ObserverPtr<const ArrayPager> pager = nullptr) {
    this->ctx.buf.syncNewlinePosList();
    return doRendering(this->ctx, pager, nullptr, this->winSize.cols);
  }

  bool fit(RenderingResult &result, bool showPager = false) {
    result.fitToWinSize(this->prev, showPager, this->winSize.rows);
    this->prev = result;
    return result.scrolling;
  }
};

TEST_F(ScrollTest, base) {
  const char *lines = "01\n02\n03\n04\n05\n06\n07\n08\n09\n10\n11\n12";
  auto &lineBuf = getLineBuffer();
  lineBuf.insertToCursor(lines);
  this->setRows(5);

  {
    auto ret = render();
    ASSERT_EQ(12, ret.renderedRows());
    ASSERT_EQ(12, ret.cursorRows);
    ASSERT_GE(ret.renderedRows(), this->winSize.rows);
    ASSERT_EQ(4, ret.renderedCols);

    ASSERT_TRUE(this->fit(ret));
    ASSERT_EQ(5, ret.renderedRows());
    ASSERT_EQ(5, ret.cursorRows);
    ASSERT_EQ("  08\r\n  09\r\n  10\r\n  11\r\n  12", ret.join());
  }

  // move cursor (but not up/down)
  {
    lineBuf.moveCursorToStartOfLine();
    ASSERT_EQ(lineBuf.getUsedSize() - 2, lineBuf.getCursor());
    auto ret = render();
    ASSERT_TRUE(this->fit(ret));
    ASSERT_EQ(5, ret.renderedRows());
    ASSERT_EQ(5, ret.cursorRows);
    ASSERT_EQ("  08\r\n  09\r\n  10\r\n  11\r\n  12", ret.join());
  }

  // move cursor up
  {
    lineBuf.moveCursorUpDown(true);
    auto ret = render();
    ASSERT_TRUE(this->fit(ret));
    ASSERT_EQ(5, ret.renderedRows());
    ASSERT_EQ(4, ret.cursorRows);
    ASSERT_EQ("  08\r\n  09\r\n  10\r\n  11\r\n  12", ret.join());
  }

  // move cursor up * 3
  {
    lineBuf.moveCursorUpDown(true);
    lineBuf.moveCursorUpDown(true);
    lineBuf.moveCursorUpDown(true);
    auto ret = render();
    ASSERT_TRUE(this->fit(ret));
    ASSERT_EQ(5, ret.renderedRows());
    ASSERT_EQ(1, ret.cursorRows);
    ASSERT_EQ("  08\r\n  09\r\n  10\r\n  11\r\n  12", ret.join());
  }

  // move cursor (but not up/down)
  {
    lineBuf.moveCursorToEndOfLine();
    auto ret = render();
    ASSERT_TRUE(this->fit(ret));
    ASSERT_EQ(5, ret.renderedRows());
    ASSERT_EQ(1, ret.cursorRows);
    ASSERT_EQ("  08\r\n  09\r\n  10\r\n  11\r\n  12", ret.join());
  }

  // move cursor up (scroll up)
  {
    lineBuf.moveCursorUpDown(true);
    auto ret = render();
    ASSERT_TRUE(this->fit(ret));
    ASSERT_EQ(5, ret.renderedRows());
    ASSERT_EQ(1, ret.cursorRows);
    ASSERT_EQ("  07\r\n  08\r\n  09\r\n  10\r\n  11", ret.join());
  }

  // move cursor up (scroll up)
  {
    lineBuf.moveCursorUpDown(true);
    auto ret = render();
    ASSERT_TRUE(this->fit(ret));
    ASSERT_EQ(5, ret.renderedRows());
    ASSERT_EQ(1, ret.cursorRows);
    ASSERT_EQ("  06\r\n  07\r\n  08\r\n  09\r\n  10", ret.join());
  }

  // move cursor down (not scroll down)
  {
    lineBuf.moveCursorUpDown(false);
    auto ret = render();
    ASSERT_TRUE(this->fit(ret));
    ASSERT_EQ(5, ret.renderedRows());
    ASSERT_EQ(2, ret.cursorRows);
    ASSERT_EQ("  06\r\n  07\r\n  08\r\n  09\r\n  10", ret.join());
  }

  // move cursor begin
  {
    lineBuf.moveCursorToStartOfBuf();
    ASSERT_EQ(0, lineBuf.getCursor());
    auto ret = render();
    ASSERT_TRUE(this->fit(ret));
    ASSERT_EQ(5, ret.renderedRows());
    ASSERT_EQ(1, ret.cursorRows);
    ASSERT_EQ("> 01\r\n  02\r\n  03\r\n  04\r\n  05", ret.join());
  }

  // move cursor down * 6 (scroll down)
  {
    for (unsigned int i = 0; i < 6; i++) {
      lineBuf.moveCursorUpDown(false);
    }
    auto ret = render();
    ASSERT_TRUE(this->fit(ret));
    ASSERT_EQ(5, ret.renderedRows());
    ASSERT_EQ(5, ret.cursorRows);
    ASSERT_EQ("  03\r\n  04\r\n  05\r\n  06\r\n  07", ret.join());
  }

  // move cursor end
  {
    lineBuf.moveCursorToEndOfBuf();
    ASSERT_EQ(lineBuf.getUsedSize(), lineBuf.getCursor());
    auto ret = render();
    ASSERT_TRUE(this->fit(ret));
    ASSERT_EQ(5, ret.renderedRows());
    ASSERT_EQ(5, ret.cursorRows);
    ASSERT_EQ("  08\r\n  09\r\n  10\r\n  11\r\n  12", ret.join());
  }
}

TEST_F(ScrollTest, expandRows1) {
  const char *lines = "01\n02\n03\n04\n05\n06\n07\n08\n09\n10\n11\n12";
  auto &lineBuf = getLineBuffer();
  lineBuf.insertToCursor(lines);
  lineBuf.syncNewlinePosList();
  lineBuf.moveCursorUpDown(true);
  lineBuf.moveCursorUpDown(true);
  this->setRows(5);

  {
    auto ret = render();
    ASSERT_EQ(12, ret.renderedRows());
    ASSERT_EQ(10, ret.cursorRows);
    ASSERT_GE(ret.renderedRows(), this->winSize.rows);

    ASSERT_TRUE(this->fit(ret));
    ASSERT_EQ(5, ret.renderedRows());
    ASSERT_EQ(3, ret.cursorRows);
    ASSERT_EQ("  08\r\n  09\r\n  10\r\n  11\r\n  12", ret.join());
  }

  // expand rows
  {
    this->setRows(7);
    auto ret = render();
    ASSERT_TRUE(this->fit(ret));
    ASSERT_EQ(7, ret.renderedRows());
    ASSERT_EQ(5, ret.cursorRows);
    ASSERT_EQ("  06\r\n  07\r\n  08\r\n  09\r\n  10\r\n  11\r\n  12", ret.join());
  }

  // remove line
  {
    lineBuf.deleteLineToCursor(true, nullptr);
    lineBuf.deletePrevChar(nullptr);
    auto ret = render();
    ASSERT_TRUE(this->fit(ret));
    ASSERT_EQ(7, ret.renderedRows());
    ASSERT_EQ(5, ret.cursorRows);
    ASSERT_EQ("  05\r\n  06\r\n  07\r\n  08\r\n  09\r\n  11\r\n  12", ret.join());
  }

  // remove lines
  {
    for (unsigned int i = 0; i < 4; i++) {
      lineBuf.deleteLineToCursor(true, nullptr);
      lineBuf.deletePrevChar(nullptr);
    }
    auto ret = render();
    ASSERT_FALSE(this->fit(ret));
    ASSERT_EQ(7, ret.renderedRows());
    ASSERT_EQ(5, ret.cursorRows);
    ASSERT_EQ("> 01\r\n  02\r\n  03\r\n  04\r\n  05\r\n  11\r\n  12", ret.join());
  }

  // remove line (shrink scroll window)
  {
    lineBuf.deleteLineToCursor(true, nullptr);
    lineBuf.deletePrevChar(nullptr);
    auto ret = render();
    ASSERT_FALSE(this->fit(ret));
    ASSERT_EQ(6, ret.renderedRows());
    ASSERT_EQ(4, ret.cursorRows);
    ASSERT_EQ("> 01\r\n  02\r\n  03\r\n  04\r\n  11\r\n  12", ret.join());
  }
}

TEST_F(ScrollTest, expandRows2) {
  const char *lines = "01\n02\n03\n04\n05\n06\n07\n08\n09\n10\n11\n12\n13";
  auto &lineBuf = getLineBuffer();
  lineBuf.insertToCursor(lines);
  lineBuf.syncNewlinePosList();
  for (unsigned int i = 0; i < 5; i++) {
    lineBuf.moveCursorUpDown(true);
  }
  this->setRows(4);

  {
    auto ret = render();
    ASSERT_EQ(13, ret.renderedRows());
    ASSERT_EQ(8, ret.cursorRows);
    ASSERT_GE(ret.renderedRows(), this->winSize.rows);

    ASSERT_TRUE(this->fit(ret));
    ASSERT_EQ(4, ret.renderedRows());
    ASSERT_EQ(4, ret.cursorRows);
    ASSERT_EQ("  05\r\n  06\r\n  07\r\n  08", ret.join());
  }

  {
    this->setRows(20);
    auto ret = render();
    ASSERT_FALSE(this->fit(ret));
    ASSERT_EQ(13, ret.renderedRows());
    ASSERT_EQ(8, ret.cursorRows);
    ASSERT_EQ("> 01\r\n  02\r\n  03\r\n  04\r\n  05\r\n  06\r\n"
              "  07\r\n  08\r\n  09\r\n  10\r\n  11\r\n  12\r\n  13",
              ret.join());
  }
}

TEST_F(ScrollTest, shrinkRows) {
  const char *lines = "01\n02\n03\n04\n05\n06\n07\n08\n09\n10\n11\n12";
  auto &lineBuf = getLineBuffer();
  lineBuf.insertToCursor(lines);
  lineBuf.syncNewlinePosList();
  lineBuf.moveCursorToStartOfBuf();
  lineBuf.moveCursorUpDown(false);
  this->setRows(5);

  {
    auto ret = render();
    ASSERT_EQ(12, ret.renderedRows());
    ASSERT_EQ(2, ret.cursorRows);
    ASSERT_GE(ret.renderedRows(), this->winSize.rows);

    ASSERT_TRUE(this->fit(ret));
    ASSERT_EQ(5, ret.renderedRows());
    ASSERT_EQ(2, ret.cursorRows);
    ASSERT_EQ("> 01\r\n  02\r\n  03\r\n  04\r\n  05", ret.join());
  }

  // shrink rows
  {
    this->setRows(3);
    auto ret = render();
    ASSERT_TRUE(this->fit(ret));
    ASSERT_EQ(3, ret.renderedRows());
    ASSERT_EQ(2, ret.cursorRows);
    ASSERT_EQ("> 01\r\n  02\r\n  03", ret.join());
  }

  // down * 2
  {
    lineBuf.moveCursorUpDown(false);
    lineBuf.moveCursorUpDown(false);
    auto ret = render();
    ASSERT_TRUE(this->fit(ret));
    ASSERT_EQ(3, ret.renderedRows());
    ASSERT_EQ(3, ret.cursorRows);
    ASSERT_EQ("  02\r\n  03\r\n  04", ret.join());
  }
}

TEST_F(ScrollTest, softwrap) {
  const char *lines = "011111\n022222\n033333\n044444\n055555\n"
                      "066666\n077777\n088888\n099999\n100000";
  auto &lineBuf = getLineBuffer();
  lineBuf.insertToCursor(lines);
  lineBuf.syncNewlinePosList();
  this->setRows(5);
  this->setCols(5);

  {
    auto ret = render();
    ASSERT_EQ(20, ret.renderedRows());
    ASSERT_EQ(20, ret.cursorRows);
    ASSERT_GE(ret.renderedRows(), this->winSize.rows);
    ASSERT_EQ(5, ret.renderedCols);
    ASSERT_TRUE(this->fit(ret));
    ASSERT_EQ(5, ret.renderedRows());
    ASSERT_EQ(5, ret.cursorRows);
    ASSERT_EQ("888\r\n  099\r\n999\r\n  100\r\n000", ret.join());
  }

  // move cursor left
  {
    for (unsigned int i = 0; i < 5; i++) {
      lineBuf.moveCursorToLeftByChar();
    }
    auto ret = render();
    ASSERT_EQ(20, ret.renderedRows());
    ASSERT_EQ(19, ret.cursorRows);
    ASSERT_GE(ret.renderedRows(), this->winSize.rows);
    ASSERT_TRUE(this->fit(ret));
    ASSERT_EQ(5, ret.renderedRows());
    ASSERT_EQ(4, ret.cursorRows);
    ASSERT_EQ("888\r\n  099\r\n999\r\n  100\r\n000", ret.join());
  }

  // move cursor up
  {
    lineBuf.moveCursorUpDown(true);
    auto ret = render();
    ASSERT_EQ(20, ret.renderedRows());
    ASSERT_EQ(17, ret.cursorRows);
    ASSERT_GE(ret.renderedRows(), this->winSize.rows);
    ASSERT_TRUE(this->fit(ret));
    ASSERT_EQ(5, ret.renderedRows());
    ASSERT_EQ(2, ret.cursorRows);
    ASSERT_EQ("888\r\n  099\r\n999\r\n  100\r\n000", ret.join());
  }
}

TEST_F(ScrollTest, pager) {
  const char *lines = "011111\n022222\n033333\n044444\n055555\n"
                      "066666\n077777\n088888\n099999\n100000";
  auto &lineBuf = getLineBuffer();
  lineBuf.insertToCursor(lines);
  lineBuf.syncNewlinePosList();
  this->setRows(5);

  auto array = this->createWith({
      {"AAAAA", "regular file"},
      {"BBBBB", "executable"},
      {"CCCCC", "directory"},
      {"DDD", "named pipe"},
      {"EEEE", ""},
  });
  auto pager = ArrayPager::create(*array, this->ps,
                                  {.rows = this->winSize.rows, .cols = this->winSize.cols});
  ASSERT_EQ(2, pager.getPanes());
  ASSERT_EQ(28, pager.getPaneLen());
  ASSERT_EQ(3, pager.getRenderedRows());
  pager.setShowCursor(false);

  {
    auto ret = render(makeObserver(pager));
    ASSERT_EQ(14, ret.renderedRows());
    ASSERT_EQ(10, ret.cursorRows);
    ASSERT_GE(ret.renderedRows(), this->winSize.rows);
    ASSERT_TRUE(this->fit(ret, true));
    ASSERT_EQ(5, ret.renderedRows());
    ASSERT_EQ(1, ret.cursorRows);
    ASSERT_EQ("  100000\r\n"
              "AAAAA     (regular file)    DDD         (named pipe)    \r\n"
              "BBBBB       (executable)    EEEE                        \r\n"
              "\x1b[7mrows 1-2/3\x1b[0m\r\n",
              ret.join());
  }

  // resize
  {
    this->setRows(10);
    auto ret = render(makeObserver(pager));
    ASSERT_EQ(14, ret.renderedRows());
    ASSERT_EQ(10, ret.cursorRows);
    ASSERT_GE(ret.renderedRows(), this->winSize.rows);
    ASSERT_TRUE(this->fit(ret, true));
    ASSERT_EQ(10, ret.renderedRows());
    ASSERT_EQ(6, ret.cursorRows);
    ASSERT_EQ("  055555\r\n  066666\r\n  077777\r\n  088888\r\n  099999\r\n  100000\r\n"
              "AAAAA     (regular file)    DDD         (named pipe)    \r\n"
              "BBBBB       (executable)    EEEE                        \r\n"
              "\x1b[7mrows 1-2/3\x1b[0m\r\n",
              ret.join());
  }
}

TEST_F(ScrollTest, semanticPrompt1) {
  const char *lines = "011111\n022222\n033333\n044444\n055555\n"
                      "066666\n077777\n088888\n099999\n100000";
  auto &lineBuf = getLineBuffer();
  lineBuf.insertToCursor(lines);
  lineBuf.syncNewlinePosList();
  this->setRows(5);
  this->setCols(10);

  // remove lower rows
  {
    lineBuf.moveCursorToStartOfBuf();
    auto ret = render();
    this->fit(ret, false);
    ASSERT_EQ(1, ret.promptRows);
    ASSERT_EQ("\x1b]133;A\x1b\\> \x1b]133;B\x1b\\011111\r\n"
              "  022222\r\n"
              "  033333\r\n"
              "  044444\r\n"
              "  055555",
              ret.join(true));
  }

  // remove upper rows
  // (also trim prompt, so OSC133-A/OSC133-B are emitted at the top of the visible rows)
  {
    lineBuf.moveCursorToEndOfBuf();
    auto ret = render();
    this->fit(ret, false);
    ASSERT_EQ(1, ret.promptRows);
    ASSERT_EQ("\x1b]133;A\x1b\\\x1b]133;B\x1b\\  066666\r\n"
              "  077777\r\n"
              "  088888\r\n"
              "  099999\r\n"
              "  100000",
              ret.join(true));
  }

  // remove upper and lower rows
  // (also trim prompt, so OSC133-A/OSC133-B are emitted at the top of the visible rows)
  {
    for (unsigned int i = 0; i < 7; i++) {
      lineBuf.moveCursorUpDown(true);
    }
    auto ret = render();
    this->fit(ret, false);
    ASSERT_EQ(1, ret.promptRows);
    ASSERT_EQ("\x1b]133;A\x1b\\\x1b]133;B\x1b\\  033333\r\n"
              "  044444\r\n"
              "  055555\r\n"
              "  066666\r\n"
              "  077777",
              ret.join(true));
  }
}

TEST_F(ScrollTest, semanticPrompt2) {
  const char *lines = "011111\n022222\n033333\n044444\n055555\n"
                      "066666\n077777\n088888\n099999\n100000";
  auto &lineBuf = getLineBuffer();
  lineBuf.insertToCursor(lines);
  lineBuf.syncNewlinePosList();
  this->setRows(5);
  this->setCols(10);
  const_cast<StringRef &>(this->ctx.prompt) = "1>\n2>\n3>\n> ";

  // remove upper rows (trim prompt)
  {
    lineBuf.moveCursorToStartOfBuf();
    lineBuf.moveCursorUpDown(false);
    lineBuf.moveCursorUpDown(false);
    auto ret = render();
    ASSERT_EQ(4, ret.promptRows);
    ASSERT_EQ(6, ret.cursorRows);
    this->fit(ret, false);
    ASSERT_EQ(3, ret.promptRows);
    ASSERT_EQ("\x1b]133;A\x1b\\2>\r\n"
              "3>\r\n"
              "> \x1b]133;B\x1b\\011111\r\n"
              "  022222\r\n"
              "  033333",
              ret.join(true));
  }
}

TEST_F(ScrollTest, semanticPrompt3) {
  const char *lines = "011111\n022222\n033333";
  auto &lineBuf = getLineBuffer();
  lineBuf.insertToCursor(lines);
  lineBuf.syncNewlinePosList();
  this->setCols(10);

  // zero height window (all rows are trimmed, so OSC133-A/OSC133-B are not emitted)
  {
    this->setRows(0);
    auto ret = render();
    ASSERT_EQ(3, ret.renderedRows());
    ASSERT_EQ(1, ret.promptRows);
    ASSERT_EQ(3, ret.cursorRows);
    ASSERT_TRUE(this->fit(ret, false));
    ASSERT_EQ(0, ret.renderedRows());
    ASSERT_EQ(0, ret.cursorRows);
    ASSERT_EQ(1, ret.promptRows);
    ASSERT_TRUE(ret.promptTrimmed);
    ASSERT_TRUE(ret.promptEndTrimmed);
    ASSERT_EQ("", ret.join(true));
  }
}

struct Deleter {
  void operator()(ARState *state) const { ARState_delete(&state); }
};

using ARStateHandle = std::unique_ptr<ARState, Deleter>;

TEST(ErrorHighlightTest, path) {
  auto state = ARStateHandle(ARState_create());
  PathLikeChecker checker(*state);

  ASSERT_FALSE(checker(""));
  ASSERT_FALSE(checker("fjaeirfj fjaeirjfa127419234"));
  ASSERT_FALSE(checker("fjaeirfj fjaeirjfa127419234"));
  ASSERT_TRUE(checker("."));
  ASSERT_TRUE(checker(".."));
  ASSERT_TRUE(checker("./././././"));
  ASSERT_TRUE(checker("../../..///////"));
  ASSERT_FALSE(checker("..."));
  ASSERT_TRUE(checker("ps"));
  ASSERT_TRUE(checker("shctl"));
  ASSERT_TRUE(checker("/usr/bin/env"));
  ASSERT_FALSE(checker("/fjirfa/fjaeirj/23453"));
  ASSERT_FALSE(checker("/fjirfa/fjaeirj/23453")); // use cache
}

TEST(ErrorHighlightTest, base) {
  auto state = ARStateHandle(ARState_create());
  ANSIEscapeSeqMap seqMap({
      {HighlightTokenClass::COMMAND, "\x1b[30m"},
      {HighlightTokenClass::COMMAND_ARG, "\x1b[40m"},
      {HighlightTokenClass::ERROR_, "\x1b[50m"},
      {HighlightTokenClass::COMMENT, "\x1b[45m"},
  });

  std::string buf;
  buf.resize(32);
  PathLikeChecker checker(*state);
  RenderingContext ctx(buf.data(), buf.size(), "> ", checker);

  {
    ctx.buf.insertToCursor("slsss -la");
    auto ret = doRendering(ctx, nullptr, makeObserver(seqMap), 100);
    ASSERT_EQ("> \x1b[50mslsss\x1b[0m \x1b[40m-la\x1b[0m", ret.join());
  }

  { // no highlight (user-defined definition)
    ctx.buf.deleteAll();
    ctx.buf.insertToCursor("slsss () {}");
    auto ret = doRendering(ctx, nullptr, makeObserver(seqMap), 100);
    ASSERT_EQ("> \x1b[30mslsss\x1b[0m () {}", ret.join());
  }

  { // no highlight (user-defined definition)
    ctx.buf.deleteAll();
    ctx.buf.insertToCursor("slsss \\\n \\\n () {}");
    auto ret = doRendering(ctx, nullptr, makeObserver(seqMap), 100);
    ASSERT_EQ("> \x1b[30mslsss\x1b[0m \\\r\n   \\\r\n   () {}", ret.join());
  }

  { // no highlight (user-defined definition)
    ctx.buf.deleteAll();
    ctx.buf.insertToCursor("(slsss \\\n \n () {})");
    auto ret = doRendering(ctx, nullptr, makeObserver(seqMap), 100);
    ASSERT_EQ("> (\x1b[30mslsss\x1b[0m \\\r\n   \r\n   () {})", ret.join());
  }

  { // no highlight (user-defined definition)
    ctx.buf.deleteAll();
    ctx.buf.insertToCursor("(slsss # this\n () {})");
    auto ret = doRendering(ctx, nullptr, makeObserver(seqMap), 100);
    ASSERT_EQ("> (\x1b[30mslsss\x1b[0m \x1b[45m# this\x1b[0m\r\n   () {})", ret.join());
  }
}

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}