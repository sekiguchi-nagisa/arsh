# レビュー結果: DSR 応答読み取り・文字幅プロパティチェックの修正（`fix-dsr-parsing`）

対象: `origin/master` との差分（`src/keycode.h` / `src/keycode.cpp` / `src/line_editor.cpp` / `src/line_editor.h` / `test/interactive/interactive_test1.cpp`）

## 1. 判定

**変更が必要（changes_requested）**

DSR プローブが待機中に全シグナルをマスクしてしまっていること、およびサポート判定が 1 回の偶然の応答で固定されてしまい、期限超過後の遅延応答が次のクエリに誤って消費されて文字幅プロパティが壊れ得ることが理由。

## 2. 目的

旧 `getCursorPosition()` ベースの DSR プローブを `KeyCodeReader::readDSRResponse()` ベースのクエリに置き換え、先行入力（type-ahead）を保持しつつ I/O エラーを無視し、端末が DSR に対応しているかどうかをキャッシュする変更。

## 3. 品質

`ReadDeadline` をヘッダへ移し、`queryCursorPos` / `preparePrompt` / `checkProperty` を `readDSRResponse` 上に構築したリファクタはきれいで、既存のエスケープシーケンス読み取りをうまく再利用している。プローブ経由でも先行入力が正しく保持されることは PTY 上で確認できた。弱点はプローブ周りのサポート判定とシグナル処理。

## 4. 指摘事項

### 指摘1: プローブ待機中に全シグナルがマスクされる（`src/line_editor.cpp:184`, `:242`）

`readDSRResponse()` に空の `AtomicSigSet()` を渡しているため、`readRawKeyCode()` が `sigfillset()` のままシグナルを 1 つも除かない sigset を `pselect` に渡し、全シグナルがブロックされる。

- `DSRStatus::CANCEL`（EINTR）が実際には返らないため、`queryCursorPos()` と `checkProperty()` の `while (status == DSRStatus::CANCEL)` 再試行ループは到達不可能。
- SIGWINCH / SIGINT / SIGTERM がクエリ 1 回あたり最大 500 ms（4 プロパティで合計約 2.5 秒）マスクされる。実測ではプローブ中の Ctrl-C / 終了が約 500 ms 待たされた。

### 指摘2: サポート判定と遅延応答の誤消費（`src/line_editor.cpp:255`）

`checkProperty()` が `checkCount > 0` で対応可否を返すため、1 回でも応答があれば端末がその後応答しなくなっても `dsrSupported` が有効のまま残る。

また、期限超過後に届いた DSR 応答が tty 入力キューに残り、次のクエリがそれを応答として消費して別プロパティの幅を誤属性付けする（`ps` が壊れる）。

### 指摘3: テストが実際に検証できていない（`test/interactive/interactive_test1.cpp:1108`）

追加された対話テストは `withTimeout()` でプロンプト遅延を制限できるかのように使っているが、これは `ProcHandle::readAll()` の `poll()` 待機タイムアウトを設定するだけ（出力が届く限りループは継続する）。応答なしプロンプトが約 2.5 秒かかってもパスし、プローブがその後無効化されることも検証していない。

## 5. 検証

- `ninja -C cmake-build-debug`: フルビルド成功
- `./cmake-build-debug/test/edit/keycode_test`: 34/34 パス（`DSRTest.*` すべてパス）
- `interactive_test1`: 38/38 パス
- `interactive_test2`: 51 パス + 1 スキップ（`winSize2`）
- `interactive_test3`: 27 パス
- `interactive_test4`: 47 パス
- 全体実行時に `history2` / `changeFDSetting` でタイミング由来のフレークが 1 回ずつあったが、再実行および単体実行ではパス
- ビルド済みバイナリを Python PTY ハーネスで駆動し、以下を実測
  - プロンプト遅延: 初回応答なしプロンプト 2.54 秒、以降のプロンプトはクエリ 0 回
  - 先行入力の保持: プローブ中に入力した文字がプロンプト表示後に保持されることを確認
  - プローブ中の SIGINT / SIGTERM / SIGWINCH の応答性
- 診断用ファイルは残していない
- 未実行: CTest 全体（本変更と無関係のため）

## 6. 修正コード

### 6.1 指摘1の修正: プローブへ watch シグナル集合を渡し、CANCEL の再試行ループを廃止する

`src/line_editor.cpp` の `queryCursorPos` / `preparePrompt` / `editInRawMode` を次のように変更する。`toSigSet()` は `editInRawMode()` より前に定義済みなのでそのまま利用できる。

```cpp
static DSRStatus queryCursorPos(const int ttyFd, KeyCodeReader &reader,
                                const AtomicSigSet &watchSigSet, const int timeoutMSec,
                                CursorPos &pos) {
  const ReadDeadline dl(timeoutMSec);
  constexpr char DSR[] = "\x1b[6n";
  errno = 0;
  if (!writeAll(ttyFd, DSR, sizeof(DSR) - 1)) {
    return DSRStatus::ERROR;
  }
  // 応答待ちの 1 回だけで終える。CANCEL（EINTR）はそのまま返し、
  // 保留シグナルはメインループ（waitKeyEvent）側で処理させる
  return reader.readDSRResponse(watchSigSet, dl.remainMSec(), pos);
}

static void preparePrompt(const int ttyFd, KeyCodeReader &reader,
                          const AtomicSigSet &watchSigSet) {
  reader.discardStaleDSRReply();
  switch (CursorPos pos;
          queryCursorPos(ttyFd, reader, watchSigSet, DSR_RESPONSE_TIMEOUT_MSEC, pos)) {
  case DSRStatus::OK:
    if (pos.cols > 1) {
      constexpr char s[] = "\x1b[7m%\x1b[0m\r\n";
      static_cast<void>(writeAll(ttyFd, s, std::size(s) - 1)); // ignore error
    }
    break;
  case DSRStatus::NO_REPLY:
  case DSRStatus::CANCEL:
  case DSRStatus::ERROR:
    break; // ignore error
  }
}
```

```cpp
ssize_t LineEditorObject::editInRawMode(ARState &state, RenderingContext &ctx) {
  /* The latest history entry is always our current buffer, that
   * initially is just an empty string. */
  if (unlikely(this->history && !this->history->checkIteratorInvalidation(state))) {
    errno = EAGAIN;
    return -1;
  }
  HistRotator histRotate(this->history);
  KeyCodeReader reader(this->ttyFd);

  // prepare
  const AtomicSigSet watchSigSet = toSigSet(state.sigVector);
  if (this->dsrSupported) {
    preparePrompt(this->ttyFd, reader, watchSigSet);
  }
  if (this->hasFeature(LineEditorFeature::SEMANTIC_PROMPT)) {
    /* 既存のまま */
    dprintf(this->ttyFd, OSC133HEAD "D;%d" OSC133TAIL, state.getMaskedExitStatus());
  }
  if (this->dsrSupported) {
    this->dsrSupported = checkProperty(this->ttyFd, reader, watchSigSet, ctx.ps);
  }
  /* 以下既存のまま */
```

`toSigSet()` は `SIGWINCH` と `state.sigVector` のシグナルをすべて含むので、`pselect` はこれらで中断可能になり、`DSRStatus::CANCEL` が実際に返るようになる。

### 6.2 指摘2の修正: 最初のタイムアウトで DSR を無効化し、期限超過の遅延応答を破棄する

`src/line_editor.cpp` の `checkProperty`:

```cpp
static bool checkProperty(const int ttyFd, KeyCodeReader &reader, const AtomicSigSet &watchSigSet,
                          CharWidthProperties &ps) {
  if (underMultiplexer()) {
    /**
     * if run under terminal multiplexer (screen/tmux), disable character width checking
     */
    return true;
  }
  unsigned int checkedCount = 0;
  for (auto &[p, str] : getCharWidthPropertyChecks()) {
    char buf[64];
    /**
     * hide cursor and clear line immediately (due to suppress cursor flicker)
     */
    const int s = snprintf(buf, std::size(buf), "\x1b[?25l<%s>\x1b[1K\x1b[6n\r", str);
    assert(s > 0);
    assert(static_cast<size_t>(s) < std::size(buf));
    // 前回のタイムアウト後に届いた DSR 応答を破棄してからクエリを送る
    reader.discardStaleDSRReply();
    if (!writeAll(ttyFd, buf, s)) {
      return false;
    }
    ReadDeadline dl(DSR_RESPONSE_TIMEOUT_MSEC);
    CursorPos pos;
    errno = 0;
    const DSRStatus status = reader.readDSRResponse(watchSigSet, dl.remainMSec(), pos);
    if (status == DSRStatus::CANCEL) {
      // シグナルによる中断。設定は現状維持し、次のプロンプトで再試行する
      return true;
    }
    if (status != DSRStatus::OK) {
      /*
       * タイムアウト/エラーは「DSR 非対応」とみなして以降のクエリも打ち切る。
       * 続行すると遅延応答が別プロパティの応答として解釈されてしまう
       */
      return false;
    }
    const int len = static_cast<int>(pos.cols) - 3;
    LOG(TRACE_EDIT, "char:<%s>, pos:%d, len:%d", str, pos.cols, len);
    if (len <= 0) {
      continue; // skip unresolved property
    }
    ps.setProperty(p, len);
    checkedCount++;
  }
  return checkedCount > 0;
}
```

`src/keycode.h` の `KeyCodeReader`（`appendToUnread` 付近）に次の 2 つを追加する。

```cpp
  void appendToUnread(const StringRef ref) { this->unread += ref; }

  void prependUnread(const StringRef ref) {
    std::string value(ref.data(), ref.size());
    if (this->hasUnread()) {
      value.append(this->unread.begin() + static_cast<ssize_t>(this->unreadOffset),
                   this->unread.end());
    }
    this->unread = std::move(value);
    this->unreadOffset = 0;
  }

  /**
   * 前回のプローブ期限後に届いた DSR 応答（ESC [ rows ; cols R）が tty の
   * 入力キューに残っていれば破棄する。DSR 応答でないバイト列は先行入力なので
   * unread の先頭へ戻す
   */
  void discardStaleDSRReply();
```

`src/keycode.cpp` に実装を追加する。

```cpp
void KeyCodeReader::discardStaleDSRReply() {
  if (this->hasUnread()) {
    return;
  }
  char buf[32];
  ssize_t size = 0;
  while (size < static_cast<ssize_t>(std::size(buf))) {
    errno = 0;
    const ssize_t r = readRetryWithTimeout(this->fd, buf + size, 1, 0); // 非ブロッキング
    if (r <= 0) {
      break;
    }
    size += r;
    if (buf[size - 1] == 'R') {
      break;
    }
  }
  if (size <= 0) {
    return;
  }
  const StringRef pending(buf, static_cast<size_t>(size));
  if (CursorPos::fromDSRCursorPosEscape(pending)) {
    return; // 古い DSR 応答なのでそのまま破棄
  }
  this->prependUnread(pending); // DSR 応答以外は先行入力として保持
}
```

### 6.3 指摘3の修正: タイムアウト後にプローブが無効化されることを検証する

`test/interactive/interactive_test1.cpp` の `noDSRResponse2` を、クエリ回数を数えて検証するように変更する（`withTimeout()` は待機の総時間を制限しない点に注意し、クエリ回数で決定的に検証する）。

```cpp
TEST_F(InteractiveTest, noDSRResponse2) {
  this->invoke("--quiet", "--norc");

  ASSERT_NO_FATAL_FAILURE(this->expect(PROMPT));
  unsigned int queries = 0;
  this->screen.setReporter([&](std::string &&res) {
    // 最初の 3 回（プロンプト確認 1 回＋プロパティ 2 回）のみ応答し、以後は無応答にする
    if (queries++ < 3) {
      this->send(res);
    }
  });
  {
    auto cleanup = this->withTimeout(800);
    ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("12", ": Int = 12"));
  }

  // プローブがタイムアウトしたら、以降のプロンプトでは二度と DSR クエリを出さない
  const unsigned int failedQueries = queries;
  ASSERT_NO_FATAL_FAILURE(this->sendLineAndExpect("23", ": Int = 23"));
  ASSERT_EQ(failedQueries, queries);

  this->send(CTRL_D);
  ASSERT_NO_FATAL_FAILURE(this->waitAndExpect(0, WaitStatus::EXITED, "\n"));
}
```

`noDSRResponse1` についても同様に、初回プロンプト後に `queries` が増えないことを `ASSERT_EQ` で確認するアサーションを追加すると、`dsrSupported` キャッシュの回帰を直接検証できる。

なお、プロンプト遅延の上限をテストで検証したい場合は `withTimeout()` ではなく計測区間の経過時間を測る必要がある（ただし CI では時間依存の検証は不安定になりやすいため、上記のクエリ回数による検証の方が決定的）。
