# 指摘事項2 修正案: DSR 待ちの高速化・先行入力保持（`KeyCodeReader` 共通化案）

対象: `review_line_editor.md` の指摘2「`checkProperty` が入力キューを破棄し、DSR 非対応端末では毎プロンプト最大 8 秒待つ」

## 1. 現状の問題

- `checkProperty`（`src/line_editor.cpp:225-253`）はプロパティごとに `tcflush(ttyFd, TCIFLUSH)`（241行目）で先行入力を破棄し、`getCursorPosition(ttyFd, false)`（245行目）で応答を待つ。
- `getCursorPosition`（`src/line_editor.cpp:152-186`）は 1 バイトごとに `readRetryWithTimeout(..., 2000)`（167行目）で待つため、応答が無いと 1 プロパティにつき 2 秒、4 プロパティ（`src/unicode/grapheme.h:264-268` の `EAW` / `RGI` / `EMOJI_FLAG_SEQ` / `EMOJI_ZWJ_SEQ`）で最大 8 秒。応答が逐次届く場合は 1 クエリで最大 12 秒まで伸び得る。
- `preparePrompt`（`src/line_editor.cpp:384-392`）の `getCursorPosition(ttyFd, true)`（385行目）も先行入力を DSR 応答として消費し得る。タイムアウト時はさらに 2 秒。
- `enableRawMode` / `disableRawMode` の `tcsetattrWithRetry(..., TCSAFLUSH, ...)`（361行目・372行目）も入力キューを破棄する。`editLine` は毎プロンプトで raw mode を有効化するため、`tcflush` を外すだけでは先行入力は保持されない。
- 関連して、指摘1（`buf[32]`）は commit `e89dab1d9` で `buf[64]` 化＋`assert` 追加済み、指摘10（`IXOFF`/`PARENB`/`CSTOPB`）は commit `662c53c82` で対応済み。指摘11の未初期化ログ（175-176行目）は今回の書き換えで同時に解消できる。

## 2. 基本方針

1. **検出は初回の 1 回だけ試し、結果と可否を保持する**: DSR プローブ結果を `LineEditorObject` にキャッシュし、非対応と判定したら以降のプロンプトでは一切クエリを出さない。
2. **待ち時間を「1 バイトごと 2 秒」から「クエリ全体で 1 つのデッドライン」へ変更する**: タイムアウトは 1 回のプローブごとに固定し、最悪値はプロセス寿命で 1 回のタイムアウトに抑える。
3. **入力を破棄しない**: `tcflush` を廃止し、DSR 応答（`ESC [ rows ; cols R`）だけを切り出して、それ以外の受信バイトは先行入力としてキー入力側へ戻す。
4. **tty からの読み取りを `fetch` と共通化する**: `KeyCodeReader::fetch` の「待機・コードポイント読み取り・ESC シーケンス収集」を `readInputUnit` として抽出し、DSR 読み取りはそれを総デッドライン付きでループ呼び出しする。DSR 応答は `KeyEvent` には押し込まず、専用の戻り値型（`DSRStatus` / `CursorPosition`）で返す。

これにより、`ESC [ ... R` と F3 の曖昧性は `KeyEvent` のパーサに持ち込まず、DSR 待機中であるという文脈を知っている呼び出し側（`line_editor`）で処理できる。

## 3. 変更対象

| ファイル | 変更内容 |
|---|---|
| `src/keycode.h` | `CursorPosition` / `DSRStatus` 型追加、`unread` バッファ、`ReadDeadline`、`readByte` / `readInputUnit` / `readDSRResponse` / `prependUnread` の宣言、`intoBracketedPasteMode` を非 const 化 |
| `src/keycode.cpp` | `unread` を優先する `readByte` と、`fetch` / `readCodePoint` / `readAndAppendByte` / `READ_AND_APPEND_BYTE` の統一、`readInputUnit` 抽出、`parseCursorPosition` と `readDSRResponse` 実装 |
| `src/line_editor.h` | `DSRState`、`dsrState`、`propertyChecked`、`detectedPs` フィールド追加 |
| `src/line_editor.cpp` | `getCursorPosition` 削除、`queryCursorPosition` / `preparePrompt` / `checkProperty` の差し替え、`editInRawMode` の初期化順とキャッシュ処理、`tcflush` 削除、`TCSAFLUSH` → `TCSANOW`、未初期化ログ修正 |
| `test/edit/keycode_test.cpp` | `readDSRResponse`・`readInputUnit` 経由の退避・分割到着・タイムアウト・F3 状シーケンスの単体テスト追加 |
| `test/interactive/interactive_test4.cpp` | DSR 非対応端末でのプロンプト応答時間、先行入力保持、既存 EAW/termios テストの維持確認 |
| `CHANGELOG.md` | `LineEditor` の修正として追記 |

## 4. `KeyCodeReader` の変更（`src/keycode.h` / `src/keycode.cpp`）

### 4.1 公開型と API

```cpp
namespace arsh {

struct CursorPosition {
  int rows{0};
  int cols{0};
};

enum class DSRStatus : unsigned char {
  OK,
  NO_REPLY,    // デッドライン超過または EOF（応答なし）
  INTERRUPTED, // EINTR（シグナル到着）
  ERROR,       // その他の読み取りエラー（errno 設定）
};

class KeyCodeReader {
private:
  int fd{-1}; // do not close
  int timeout{DEFAULT_READ_TIMEOUT_MSEC};
  std::string keycode;      // single utf8 character (maybe raw bytes) or escape sequence
  Optional<KeyEvent> event; // recognized key event (via ANSI Escape Sequence)

  std::string unread;     // fd から既に読んだが未解釈のバイト列
  size_t unreadOffset{0}; // 先頭から消費済みのバイト数

  bool hasUnread() const { return this->unreadOffset < this->unread.size(); }

  // unread を優先し、空なら fd から1バイト読む
  ssize_t readByte(char &c, int timeoutMSec);

  // 1コードポイント（UTF-8継続バイト含む）を読む
  ssize_t readCodePoint(char (&buf)[8], const ReadDeadline &dl);

  // ESCシーケンスの継続バイトを1バイト読んで keycode に追加
  ssize_t readAndAppendByte(int timeoutMSec);

  // 入力1単位（コードポイント or ESCシーケンス）を keycode に読む。
  // >0: 読んだバイト数, 0: EOF, -1: エラー(errno), -2: タイムアウト
  ssize_t readInputUnit(const AtomicSigSet &watchSigSet, int timeoutMSec);

  // 応答待ちで読んだ余剰バイトを unread の先頭に戻す
  void prependUnread(std::string bytes);

public:
  explicit KeyCodeReader(int fd) : fd(fd) {}

  // 未解釈バッファの末尾にバイト列を追加する（テスト・呼び出し側からの投入用）
  void pushBack(std::string bytes) { this->unread += bytes; }

  // 既存の fetch は readInputUnit + KeyEvent 変換の薄いラッパーに
  ssize_t fetch(const AtomicSigSet &watchSigSet);

  ssize_t fetch() {
    AtomicSigSet set;
    set.add(SIGWINCH);
    return this->fetch(set);
  }

  /**
   * DSR応答（ESC [ rows ; cols R）を待つ。
   * 応答待ち中に読んだキー入力は unread に退避される。
   */
  DSRStatus readDSRResponse(const AtomicSigSet &watchSigSet, int timeoutMSec,
                            CursorPosition &pos);

  // テスト・getkey 用の簡易版
  DSRStatus readDSRResponse(int timeoutMSec, CursorPosition &pos) {
    AtomicSigSet set;
    set.add(SIGWINCH);
    return this->readDSRResponse(set, timeoutMSec, pos);
  }

  void clear() {
    this->keycode.clear();
    this->event = {};
    // unread はキー入力として未処理なのでクリアしない
  }
  // ...
};
```

### 4.2 低レベル読み取り（`unread` 優先の `readByte`）

```cpp
ssize_t KeyCodeReader::readByte(char &c, int timeoutMSec) {
  if (this->hasUnread()) {
    c = this->unread[this->unreadOffset++];
    if (this->unreadOffset == this->unread.size()) {
      this->unread.clear();
      this->unreadOffset = 0;
    }
    return 1;
  }
  return readRetryWithTimeout(this->fd, &c, 1, timeoutMSec);
}

void KeyCodeReader::prependUnread(std::string bytes) {
  if (bytes.empty()) {
    return;
  }
  if (this->hasUnread()) {
    bytes.append(this->unread, this->unreadOffset);
  }
  this->unread = std::move(bytes);
  this->unreadOffset = 0;
}
```

`readDSRResponse` 中に読んだ非 DSR 入力は到着順で `deferred` に貯め、終了時に `unread` の**先頭**へ連結する必要がある。`readInputUnit` は `unread` を先に消費するため、単純な末尾 pushBack では同じ入力を再読してループする。

### 4.3 デッドライン付き待機・読み取り

```cpp
class ReadDeadline {
  bool enabled{false};
  std::chrono::steady_clock::time_point deadline;

public:
  explicit ReadDeadline(int timeoutMSec)
      : enabled(timeoutMSec >= 0),
        deadline(std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMSec)) {}

  // 残り時間(ms)。無期限なら -1、期限切れなら 0
  int remainingMSec() const {
    if (!this->enabled) {
      return -1;
    }
    const auto d = std::chrono::duration_cast<std::chrono::milliseconds>(
        this->deadline - std::chrono::steady_clock::now()).count();
    return d > 0 ? static_cast<int>(d) : 0;
  }

  // 各読み取りのタイムアウトを残り時間で上限化する
  int cap(int timeoutMSec) const {
    if (!this->enabled) {
      return timeoutMSec;
    }
    const int rem = this->remainingMSec();
    return timeoutMSec < 0 ? rem : std::min(timeoutMSec, rem);
  }
};
```

`fetch` は従来どおり無期限（`timeoutMSec = -1`）で呼び、DSR は総デッドラインを渡す。継続バイトの待ち（従来 `this->timeout` = 100ms）も、残り時間で上限を切る。

```cpp
ssize_t KeyCodeReader::readInputUnit(const AtomicSigSet &watchSigSet, int timeoutMSec) {
  const ReadDeadline dl(timeoutMSec);
  this->keycode.clear();
  this->event = {};

  if (!this->hasUnread()) {
    const int remain = dl.remainingMSec();
    if (remain == 0) {
      return -2;
    }
    sigset_t set;
    sigfillset(&set);
    watchSigSet.iterate([&set](int sigNum) {
      sigdelset(&set, sigNum);
      return true;
    });
    errno = 0;
    const int w = waitForInputReady(this->fd, remain, &set);
    if (w == -1) {
      return -1; // EINTR 含む
    }
    if (w == -2) {
      return -2; // タイムアウト
    }
  }

  char buf[8];
  const ssize_t readSize = this->readCodePoint(buf, dl);
  if (readSize <= 0) {
    return readSize; // 0: EOF, -1: error, -2: timeout
  }
  assert(readSize > 0 && readSize < 5);
  this->keycode.assign(buf, static_cast<size_t>(readSize));

  if (isEscapeChar(this->keycode[0])) {
    assert(this->keycode.size() == 1);
    READ_AND_APPEND_BYTE(); // dl.cap(this->timeout) を使う
    // ... 既存 CSI / SS3 / ESC ESC の収集ロジック（keycode.cpp:926-964）を維持 ...
  }
  return static_cast<ssize_t>(this->keycode.size());
}

ssize_t KeyCodeReader::fetch(const AtomicSigSet &watchSigSet) {
  const ssize_t r = this->readInputUnit(watchSigSet, -1);
  if (r <= 0) {
    return r;
  }
  this->event = KeyEvent::fromEscapeSeq(this->keycode);
  LOG(TRACE_EDIT, "\n@@ keycode:%s, event:%s", KeyEvent::toCaret(this->keycode).c_str(),
      this->event.hasValue() ? this->event.unwrap().toString().c_str() : "");
  return r;
}
```

`readCodePoint` / `readAndAppendByte` / `READ_AND_APPEND_BYTE` は `this->readByte` 経由に変更するだけ。シグナル到着時の EINTR、EOF、タイムアウトの扱いは従来と同じ。タイムアウト値（先頭 `-1`、継続バイト `100`、ESC シーケンス `this->timeout`）は `ReadDeadline::cap` で残り時間に上限化する。

### 4.4 `readDSRResponse`（`readInputUnit` をループ呼び出し）

DSR 応答 `\x1b[rows;cols R` は既存の CSI シーケンス収集ロジックがそのまま 1 単位として読み切るため、独自の `ESC [` 走査は不要。

```cpp
static bool parseCursorPosition(StringRef seq, CursorPosition &pos) {
  if (!seq.startsWith("\x1b[") || !seq.endsWith('R')) {
    return false;
  }
  seq = seq.slice(2, seq.size() - 1);
  // digits ';' digits の形式のみ受け付ける
  const auto sep = seq.find(';');
  if (sep == StringRef::npos || sep == 0 || sep + 1 >= seq.size()) {
    return false;
  }
  auto rows = convertToNum10<int>(seq.begin(), seq.begin() + sep);
  auto cols = convertToNum10<int>(seq.begin() + sep + 1, seq.end());
  if (!rows || !cols || rows.value <= 0 || cols.value <= 0) {
    return false;
  }
  pos = {rows.value, cols.value};
  return true;
}

static DSRStatus toDSRStatus(ssize_t r) {
  if (r == -2 || r == 0) {
    return DSRStatus::NO_REPLY; // タイムアウト or EOF
  }
  if (r == -1) {
    return errno == EINTR ? DSRStatus::INTERRUPTED : DSRStatus::ERROR;
  }
  return DSRStatus::OK;
}

DSRStatus KeyCodeReader::readDSRResponse(const AtomicSigSet &watchSigSet, int timeoutMSec,
                                         CursorPosition &pos) {
  const ReadDeadline dl(timeoutMSec);
  std::string deferred;
  while (true) {
    const int remain = dl.remainingMSec();
    if (remain == 0) {
      this->prependUnread(std::move(deferred));
      return DSRStatus::NO_REPLY;
    }
    const ssize_t r = this->readInputUnit(watchSigSet, remain);
    if (r <= 0) {
      const int errNum = errno;
      this->prependUnread(std::move(deferred));
      errno = errNum;
      return toDSRStatus(r);
    }
    if (parseCursorPosition(this->keycode, pos)) {
      this->prependUnread(std::move(deferred));
      return DSRStatus::OK;
    }
    deferred += this->keycode; // DSRでない入力は退避して待機継続
  }
}
```

パーサ仕様:

- `rows >= 1 && cols >= 1` のみ有効。行・列の桁数は上限（例: 各 5 桁）を設け、`int` オーバーフローを防ぐ。
- 不正な `ESC [` シーケンス（例: `\x1b[A`）は DSR と認識せず、`deferred` に退避して待機を継続する。
- 先行入力（`ls\r` など）は `deferred` 経由で `unread` に戻り、次の `fetch` で元の順序どおり取得できる。
- `ESC [ 1 R`（F3）は `;` がないため DSR と認識しない。`ESC [ 1 ; 5 R`（修飾付き F3）は DSR 形式に一致するが、これは「今まさに DSR 応答を待っている」文脈でのみ呼ばれるため応答として扱う（現行 `getCursorPosition` と同等の割り切り）。
- 未初期化バイトログの指摘11は、`buf[0..6]` を無条件に出力する旧コードを削除し、`parseCursorPosition` 成功時の `pos` ログに置き換えることで同時に解消する。

### 4.5 既存メソッドの変更

- `KeyCodeReader::fetch(watchSigSet)`（`src/keycode.cpp:900-970`）: `readInputUnit(watchSigSet, -1)` の薄いラッパーにする。`hasUnread()` が true のときは `waitForInputReady` を呼ばずにデコードへ進む（`readInputUnit` 内で処理）。
- `readCodePoint` / `readAndAppendByte` / `READ_AND_APPEND_BYTE`: `static` の fd 直読みから member の `readByte` / `readAndAppendByte` 経由に統一する。
- `intoBracketedPasteMode`（`src/keycode.h:257-319`）: `const` を外し、`readRetryWithTimeout(this->fd, ...)` を `this->readByte(..., this->timeout)` に置き換える。既存テスト（`test/edit/keycode_test.cpp:154-178`）の `ETIME` / `ENOMEM` 挙動は `readByte` が同じ `-2` / `-1` / `0` を返すため維持される。
- `clear()`: `keycode` と `event` のみクリアし、`unread` は保持する。`completeLine` から呼ばれる（`src/line_editor.cpp:1114`）ため、ここで unread を消すと DSR 待機中に退避した先行入力が失われる。

## 5. `line_editor` 側の変更

### 5.1 状態フィールド（`src/line_editor.h`）

```cpp
enum class DSRState : unsigned char {
  UNKNOWN,
  AVAILABLE,
  UNAVAILABLE,
};
```

`LineEditorObject` private に追加:

```cpp
DSRState dsrState{DSRState::UNKNOWN};
bool propertyChecked{false};
CharWidthProperties detectedPs;
```

### 5.2 クエリ・`preparePrompt`・`checkProperty`

旧 `getCursorPosition`（`src/line_editor.cpp:152-186`）を削除し、以下に置き換えます。

```cpp
static constexpr int DSR_REPLY_TIMEOUT_MSEC = 200;

static DSRStatus queryCursorPosition(const int ttyFd, KeyCodeReader &reader,
                                     const AtomicSigSet &watchSigSet, CursorPosition &pos) {
  constexpr char DSR[] = "\x1b[6n";
  if (!writeAll(ttyFd, DSR, sizeof(DSR) - 1)) {
    return DSRStatus::ERROR;
  }
  return reader.readDSRResponse(watchSigSet, DSR_REPLY_TIMEOUT_MSEC, pos);
}

static DSRStatus preparePrompt(const int ttyFd, KeyCodeReader &reader,
                               const AtomicSigSet &watchSigSet, DSRState &dsrState) {
  if (dsrState == DSRState::UNAVAILABLE) {
    return DSRStatus::OK; // 非対応端末では二度とクエリしない
  }
  CursorPosition pos;
  const DSRStatus st = queryCursorPosition(ttyFd, reader, watchSigSet, pos);
  if (st == DSRStatus::OK) {
    dsrState = DSRState::AVAILABLE;
    if (pos.cols > 1) {
      constexpr char data[] = "\x1b[7m%\x1b[0m\r\n";
      if (!writeAll(ttyFd, data, std::size(data) - 1)) {
        return DSRStatus::ERROR;
      }
    }
    return DSRStatus::OK;
  }
  if (st == DSRStatus::NO_REPLY) {
    dsrState = DSRState::UNAVAILABLE;
  }
  return st; // INTERRUPTED / ERROR はそのまま返す
}

static DSRStatus checkProperty(const int ttyFd, KeyCodeReader &reader,
                               const AtomicSigSet &watchSigSet,
                               CharWidthProperties &detectedPs, DSRState &dsrState) {
  if (underMultiplexer() || dsrState != DSRState::AVAILABLE) {
    return DSRStatus::OK;
  }
  for (auto &[p, str] : getCharWidthPropertyChecks()) {
    char buf[64];
    const int s = snprintf(buf, std::size(buf), "\x1b[?25l<%s>\x1b[1K\x1b[6n\r", str);
    assert(s > 0);
    assert(static_cast<size_t>(s) < std::size(buf));
    if (s < 0 || static_cast<size_t>(s) >= std::size(buf)) {
      return DSRStatus::ERROR;
    }
    // tcflush は行わない
    if (!writeAll(ttyFd, buf, static_cast<size_t>(s))) {
      return DSRStatus::ERROR;
    }
    CursorPosition pos;
    const DSRStatus st = reader.readDSRResponse(watchSigSet, DSR_REPLY_TIMEOUT_MSEC, pos);
    if (st == DSRStatus::OK) {
      const int len = pos.cols - 3;
      LOG(TRACE_EDIT, "char:<%s>, pos:%d, len:%d", str, pos.cols, len);
      if (len > 0) {
        detectedPs.setProperty(p, static_cast<std::size_t>(len));
      }
      continue;
    }
    if (st == DSRStatus::NO_REPLY) {
      dsrState = DSRState::UNAVAILABLE; // 残りのプロパティは問い合わせない
    }
    return st;
  }
  return DSRStatus::OK;
}
```

### 5.3 `editInRawMode` の初期化順（`src/line_editor.cpp:596-616`）

`KeyCodeReader` を `preparePrompt` / `checkProperty` より前に生成し、同じインスタンスをメインループでも使うことで `unread` を引き継ぎます。

```cpp
ssize_t LineEditorObject::editInRawMode(ARState &state, RenderingContext &ctx) {
  // ...
  HistRotator histRotate(this->history);

  KeyCodeReader reader(this->ttyFd); // ← 先頭へ移動
  const AtomicSigSet watchSigSet = toSigSet(state.sigVector);

  if (const DSRStatus st = preparePrompt(this->ttyFd, reader, watchSigSet, this->dsrState);
      st == DSRStatus::ERROR) {
    return -1;
  } else if (st == DSRStatus::INTERRUPTED) {
    if (!this->handleSignals(state) && state.hasError()) {
      errno = EAGAIN;
      return -1;
    }
  }

  if (!this->propertyChecked && this->dsrState == DSRState::AVAILABLE) {
    const DSRStatus st = checkProperty(this->ttyFd, reader, watchSigSet,
                                       this->detectedPs, this->dsrState);
    if (st != DSRStatus::INTERRUPTED) {
      this->propertyChecked = true; // NO_REPLY でも再試行しない
    }
    if (st == DSRStatus::ERROR) {
      return -1;
    }
    if (st == DSRStatus::INTERRUPTED) {
      if (!this->handleSignals(state) && state.hasError()) {
        errno = EAGAIN;
        return -1;
      }
    }
  }

  ctx.ps = this->detectedPs;
  ctx.ps.replaceInvalid = true;
  if (this->eaw != 0) { // 強制指定は従来どおり上書き
    ctx.ps.eaw = this->eaw == 1 ? AmbiguousCharWidth::HALF : AmbiguousCharWidth::FULL;
  }
  state.setGlobal(BuiltinVarOffset::EAW,
                  Value::createInt(ctx.ps.eaw == AmbiguousCharWidth::HALF ? 1 : 2));
  this->refreshLine(state, ctx);

  bool rotating = false;
  unsigned int yankedSize = 0;
  // KeyCodeReader reader(this->ttyFd); は削除
  while (true) {
    if (ssize_t r = reader.fetch(watchSigSet); r <= 0) {
      // 既存のシグナル処理
    }
    // ...
  }
}
```

ポイント:

- DSR 非対応端末では、初回プロンプトで `preparePrompt` が 1 回だけタイムアウトし、`dsrState = UNAVAILABLE` がキャッシュされる。以降のプロンプトでは `preparePrompt` / `checkProperty` の両方が即座に return するため、待ち時間は 0 になる。
- DSR 対応端末でも、プロパティ検出（`EAW` / `RGI` / `EMOJI_FLAG_SEQ` / `EMOJI_ZWJ_SEQ` の 4 回）はプロセス最初の 1 回のみ。2 回目以降のプロンプトのクエリは `preparePrompt` の `%` 判定 1 回だけになる。
- `checkProperty` が途中でタイムアウトした場合は、その場で `UNAVAILABLE` にして残りのプロパティを問い合わせない。検出できたプロパティは `detectedPs` に残る。
- `INTERRUPTED` のときは `propertyChecked` を立てず、次回プロンプトで再試行する。また、`readDSRResponse` が EINTR を返した時点でシグナルハンドラは実行済みで `pendingSigSet` に記録されているため、`handleSignals` を呼んでおかないと後続の `fetch` の `ppoll` が起きない（指摘9の回避にもなる）。
- `underMultiplexer()` のときは `checkProperty` は何もしないが、`preparePrompt` は従来どおり `%` 判定のためクエリを出す（挙動維持）。

### 5.4 入力破棄の停止

- `checkProperty` 内の `tcflush(ttyFd, TCIFLUSH)`（旧241行目）を削除する。
- `enableRawMode`（`src/line_editor.cpp:361`）と `disableRawMode`（372行目）の `tcsetattrWithRetry(this->ttyFd, TCSAFLUSH, ...)` を `TCSANOW`（または出力同期を重視するなら `TCSADRAIN`）に変更する。`tcflush` だけ外しても `editLine` が毎プロンプトで raw mode に入り直すため、`TCSAFLUSH` のままだと先行入力が失われる。

### 5.5 その他の同時修正

- `getCursorPosition` の未初期化ログ（旧175-176行目）は関数削除により解消。
- `checkProperty` の `snprintf` 戻り値チェックは `assert` に加えて実行時にも確認する（`assert` はリリースで消えるため）。
- `errno` の扱い: `readDSRResponse` は `ERROR` 時に保存した `errno` を復元する。`OK` / `NO_REPLY` では呼び出し側の `errno` に依存させない。`INTERRUPTED` は `handleSignals` が `errno = 0` でクリアする。

## 6. 共通化に伴う注意点

- **`unread` の順序**: 前述のとおり、DSR 待機中の非応答入力は `prependUnread` で `unread` の先頭へ戻す。
- **`keycode` のクリア**: `readInputUnit` の先頭で `keycode.clear()` と `event = {}` を行う。タイムアウト・エラー時に前回の `keycode` が残らないようにする。
- **部分シーケンスの扱い**: ESC シーケンスの途中でタイムアウトすると、`readInputUnit` は部分バイトを `keycode` に入れて `>0` を返す（既存 `fetch` と同じ）。DSR 待機中はこれを非 DSR として `deferred` に退避するので、後続の `fetch` で再解釈される。既存の `fetch` の部分シーケンス挙動は変わらない。
- **シグナル**: `readInputUnit` の待機で `watchSigSet` を渡すことで、DSR 待機中に到着したシグナルも `ppoll` の EINTR として即座に検出できる（`DSRStatus::INTERRUPTED` → `handleSignals`）。ただし待機**前**から `pendingSigSet` にあるシグナル（指摘9）は相変わらず `ppoll` を起きないため、`editInRawMode` で `ARState::hasSignals()` を先に確認する対策は別途必要。
- **待機の粒度**: 以前の一括 `readWith` と比べると 1 バイトずつ `read` する形になるが、DSR 応答はせいぜい十数バイトなのでコストは軽微。シグナルマスク・unread・ESC 収集を共有できる利点の方が大きい。

## 7. テスト方針

### 7.1 単体テスト（`test/edit/keycode_test.cpp`）

`Pipe` を使い、`KeyCodeReader::readDSRResponse` を直接検証する。

| ケース | 入力 | 期待 |
|---|---|---|
| 正常な応答 | `"\x1b[12;4R"` | `OK`, `rows=12`, `cols=4`, `unread` 空 |
| 先行入力付き | `"ls\r\x1b[12;4R"` | `OK`, `cols=4`、その後 `fetch` で `'l'`, `'s'`, `'\r'` が取得できる |
| 分割到着・unread 結合 | `prependUnread`/`pushBack` に `"\x1b[12;"`、fd に `"4R"` | `OK`, `cols=4` |
| 応答なし（タイムアウト） | 何もなし、短いタイムアウト | `NO_REPLY`、`unread` は変化なし |
| 先行入力のみ | `"abc"` のみ、短いタイムアウト | `NO_REPLY`、`unread == "abc"` |
| F3 シーケンス混在 | `"\x1b[1R"` のみ | `NO_REPLY`（DSR として解釈しない）、`unread` に残り `fetch` で `F3` になる |
| 不正形式の後に正常応答 | `"\x1b[12;R\x1b[3;7R"` | `OK`, `rows=3`, `cols=7`、不正分は退避されない |
| `clear()` 後の unread 保持 | unread にバイトを積み `clear()` 後 `fetch` | unread の内容が順に取得できる |
| タイムアウトのデッドライン | 分割シーケンスを遅延入力 | 総デッドラインを超えず `NO_REPLY` |
| `intoBracketedPasteMode` の unread 経由 | unread にペースト本文、fd に終端 | 従来と同一のコールバック列 |

### 7.2 対話テスト（`test/interactive/interactive_test4.cpp`）

- `this->screen.setReporter(nullptr);` で DSR 応答を無効化した状態でシェルを起動し、プロンプト表示とコマンド実行が短時間（例: `withTimeout(300)` 程度）で完了することを確認する。2 回目以降のプロンプトで追加の待ちが発生しないことを検証する。
- pty にプロンプト表示前の入力を先に送り込み、それが失われずに次の行編集で処理されることを確認する（`invokeImpl` の sleep を調整するか、pty への write タイミングを制御して再現）。
- 既存の `lineEditorEAW`（`interactive_test4.cpp:232-263`）が、初回検出のキャッシュ後も `eaw` の自動判定・強制指定ともに同じ結果になることを確認する。
- 既存の termios テスト（`interactive_test4.cpp:164-191`）が `TCSANOW` 変更後も成立することを確認する。

### 7.3 手動確認

- tmux/screen 内（`underMultiplexer()` でプロパティ検査スキップ）、tmux 外の実端末、SSH 越し、macOS の `pselect` 経路。

## 8. 設計上の注意点・確認事項

- **`DSR_REPLY_TIMEOUT_MSEC` の値**: 初回プロンプトのみの待ちになるため、ローカル端末想定で 200ms、SSH 遅延環境を重視するなら 500ms〜1000ms が候補。一度 `NO_REPLY` になったらセッション中（`LineEditorObject` のライフタイム中）は再試行しない方針で問題ないか。
- **`TCSAFLUSH` の変更範囲**: 先行入力保持の観点では `enableRawMode` / `disableRawMode` の両方で `TCSANOW` 化が必要。既存テストで raw mode 切替時の入力挙動に影響がないか要確認。
- **F3 との曖昧性**: `ESC [ 1 ; 5 R` のような修飾付き F3 は DSR 応答形式と一致する。DSR 待機中は応答として扱うため、プロンプト表示直前にユーザーが修飾 F3 を押す競合は吸い込まれるが、現行 `getCursorPosition` と同等の挙動であり許容とする。
- **`readDSRResponse` 中の `deferred` サイズ**: 先行入力が大量に来る環境ではデッドライン内で大きくなり得る。必要なら上限（例: 数 KB）を設け、超過時は `NO_REPLY` として全バイトを `unread` に戻す。
- **`intoBracketedPasteMode` の `errno` 扱い**: `readByte` は `unread` から読む場合 `errno` を更新しない。既存テストは fd からのタイムアウト（`-2`）で `ETIME` を期待しており、`unread` が空の通常経路では従来どおり `readRetryWithTimeout` が走るため影響はないが、`unread` 消費経路のエラー規約を統一しておくこと。
- **`readInputUnit` の部分読み取り**: 先頭バイト読み取り（`readCodePoint` の 1 バイト目）でタイムアウトした場合は `-2` を返して終了し、ESC シーケンスの継続バイトでタイムアウトした場合は `>0`（部分シーケンス）を返す。既存 `fetch` と同じ仕様を維持する。
- **`KeyCodeReader::fetch` の unread 対応後の既存挙動**: `getkey` は新しい `KeyCodeReader` を毎回生成し unread が空のため影響なし。`completeLine` が `reader.clear()` を呼んでも unread を保持する点をテストで担保する。
- **待機前 pending signal（指摘9）**: DSR 待機の EINTR は `readInputUnit` の `ppoll` で拾えるが、既に `pendingSigSet` に記録済みのシグナルで `ppoll` へ入ると起床しない。`preparePrompt` / `checkProperty` 実行前に `ARState::hasSignals()` を確認して `handleSignals` を呼ぶ、または `KeyCodeReader` 側に `pendingSigSet` チェックを入れる対策を別途検討する。

## 9. まとめ

`fetch` から待機・コードポイント読み取り・ESC シーケンス蓄積を `readInputUnit` として抽出し、DSR 応答読み取りはそれを総デッドライン付きでループ呼び出し、非 DSR 入力を `unread` に退避する形にする。

- DSR 応答を `KeyEvent` として扱う案は F3 との曖昧性・表現力不足・キーバインド経路への波及から採らない。
- `KeyCodeReader` に `unread` とタイムアウト付き `readInputUnit` を追加し、`readDSRResponse` は専用の戻り値型（`DSRStatus` / `CursorPosition`）を返す専用メソッドとして用意する。
- `line_editor` 側は `DSRState` と `detectedPs` をキャッシュし、`tcflush` を廃止、`TCSAFLUSH` を見直し、初回プロンプトのみプローブする。
- これにより DSR 非対応端末での待ち時間はプロセス寿命で最大 1 回のデッドラインに収まり、DSR 対応端末でもプロパティ検出は初回 1 回だけになり、先行入力も破棄されなくなる。
