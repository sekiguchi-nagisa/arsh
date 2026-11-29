# LSP 実装レビューと修正方針

`tools/analyzer` の LSP（Language Server Protocol）実装を対象とした、データ競合および不具合のレビュー結果と、その具体的な修正方針をまとめたものです。

- 対象: `tools/analyzer/*.cpp`, `tools/analyzer/*.h`, `tools/json/jsonrpc.*`, `src/misc/logger_base.hpp`, `src/io.cpp`
- レビュー日: 2026-11-29
- 状態: **指摘のみ（未修正）**

---

## 1. 前提となるスレッドモデルと所有権

修正方針の判断根拠になるため、まず現在のスレッド構成を整理します。

| スレッド | 生成箇所 | 役割 |
|---|---|---|
| main | `LSPServer::run()` | `Handler::dispatch` で受信、`ContextManager` の管理、`$/cancelRequest` の処理 |
| `rpcHandlerWorker`(1 本) | `SingleBackgroundWorker` | RPC メソッド本体の実行（`onCall` / `onNotify` / `onResponse`） |
| `worker`(1 本) | `AnalyzerWorker` | 解析（rebuild）、診断の発行、`finishedCallbacks` の kick |
| `client` | `TestClientServerDriver` | テスト用。サーバープロセスとパイプで通信 |

状態共有の設計は次のようになっています。

- `AnalyzerWorker::state`（`SourceManager` / `ModuleArchives` / `SymbolIndexes`）は `std::shared_mutex` で保護。書き手は worker スレッドのみ、読み手は `fetchStateWith` / `waitStateWith` 経由。
- `CancelPoint` は `std::atomic<bool>`。
- `CallbackMap` は `std::mutex`。
- `Source` / `SymbolIndex` / `ModuleArchive` は構築後不変（`shared_ptr<const ...>`）。

この整理から、**排他が抜けているのは出力 fd（transport）だけ**というのが本レビューの中心的な結論です。

---

## 2. 検出した問題の一覧

| # | 問題 | 対象 | 優先度 |
|---|---|---|---|
| 1 | transport 出力の排他なし（データ競合・フレーム破損） | `transport.cpp:55-85` | **P0** |
| 2 | `SymbolIndexes::remove` が同一性チェックをせず誤削除 | `index.cpp:286-294` | **P0** |
| 3 | `isImported` の null 参照・循環再帰 | `archive.cpp:716-726` | **P0** |
| 4 | `LSPServer` のメンバ破棄順による UAF の可能性 | `server.h:51-57` | **P0** |
| 5 | Task 用 `CancelPoint` が到達不能でキャンセル不能 | `analyzer_worker.cpp:80-81` | P1 |
| 6 | キャンセル時に `modifiedSrcIds` を残し無限ループ化 | `analyzer_worker.cpp:87-114` | P1 |
| 7 | `onNotify` に初期化ガードがなく `worker` を null 参照 | `server.cpp:60-67` | P1 |
| 8 | `LoggerBase::severity` の非アトミック読み書き | `logger_base.hpp:48` | P1 |
| 9 | `asyncStateWith` がロック保持中に I/O を実行 | `analyzer_worker.cpp:210-217` | P2 |
| 10 | 削除系の null 参照（潜在） | `source.cpp:166`, `analyzer.cpp:116` | P2 |
| 11 | `ContextManager` のリング 15 件でキャンセル取りこぼし | `context.h:56` | P2 |
| 12 | `exit()` の `std::exit` でスレッド未 join | `server.cpp:511-515` | P3 |
| 13 | 比較演算・I/O 堅牢性・性能の細目 | 各所 | P3 |

---

## 3. P0: データ競合・状態破損

### 3.1 transport 出力への複数スレッド同時書き込み

#### 問題

`LSPTransport::send`（`transport.cpp:55-85`）は `writevAll` で fd に書きますが、**mutex を一切持ちません**。ところが `send` は 3 スレッドから呼ばれます。

- **main スレッド**: `Handler::dispatch` の `transport.reply(nullptr, std::move(error))`（`jsonrpc.cpp:193`）
- **rpcHandlerWorker スレッド**: `Transport::call` / `Transport::reply`（`jsonrpc.cpp:140`, `148`）。`onCall` の応答もここ
- **worker スレッド**:
  - `DiagnosticEmitter::exitModule` → `callback` → `publishDiagnostics` → `transport.notify`（`analyzer.cpp:291-308`, `server.h:220-222`）。この `callback` は `initialize` で渡される `[this](PublishDiagnosticsParams &&p) { this->publishDiagnostics(std::move(p)); }`（`server.cpp:369-373`）
  - `finishedCallbacks` の kick（`analyzer_worker.cpp:117-123`）→ `setAnalyzerFinishedCallback` の `this->reply(this->transport, ...)`（`server.h:130-138`）

`writevAll`（`io.cpp:140-163`）は部分書き込み時に `writev` を再発行するループを持つため、フレーム（`Content-Length` ヘッダ＋JSON 本体）の途中で別スレッドの書き込みが割り込むと **ストリームが壊れ、クライアント側で JSON-RPC パースエラーになります**。単発の `writev` でも `PIPE_BUF` を超える応答（大きな completion / diagnostics）では原子性が保証されません。

#### 修正方針

`LSPTransport` に専用 mutex を持たせ、**ヘッダ生成を含む 1 メッセージ分の書き込み全体**を排他します。`writevAll` が内部で再ループするため、ロックは `writevAll` の呼び出し全体を覆う必要があります（ヘッダだけのロックでは不十分）。受信は main スレッド専用なので変更不要です。

`transport.h`:

```cpp
class LSPTransport : public rpc::Transport {
private:
  int inputFd;
  int outputFd;
  std::mutex outMutex; // 追加

public:
  NON_COPYABLE(LSPTransport); // fd の二重 close 防止

  // 既存の宣言はそのまま
};
```

`transport.cpp`:

```cpp
ssize_t LSPTransport::send(size_t size, const char *data) {
  if (size == 0 || data == nullptr) {
    return 0;
  }
  if (size > SYS_LIMIT_INPUT_SIZE) {
    errno = ENOMEM;
    return -1;
  }

  std::string header;
  header.reserve(64);
  header += HEADER_LENGTH;
  header += std::to_string(size);
  header += "\r\n\r\n";

  // ヘッダ生成はロック外でよい。ヘッダ＋本体の書き込み全体を排他する
  std::scoped_lock guard(this->outMutex);
  iovec vec[] = {
      {.iov_base = header.data(), .iov_len = header.size()},
      {.iov_base = const_cast<char *>(data), .iov_len = size},
  };
  if (!writevAll(this->outputFd, vec, std::size(vec))) {
    return -1;
  }
  errno = 0;
  if (fsync(this->outputFd) != 0 && errno != EINVAL && errno != ENOTSUP) {
    return -1;
  }
  return static_cast<ssize_t>(size);
}
```

#### 補足・注意点

- `LSPTransport` はテスト用 `Client`（`client.h:53`）でも使われますが、`Client` は `LSPTransport transport;` を直接保持するため `NON_COPYABLE` 化の影響はありません。
- 6.2 の `writevAll` 無限ループ修正を同時に入れると、ロック保持が無限に続く事故を防げます。
- 長期的には「送信キュー＋専用スレッド」へ集約する設計も考えられますが、mutex 追加で実害はほぼ解消します。

---

### 3.2 `SymbolIndexes::remove` が同一性チェックをせず誤削除する

#### 問題

`index.cpp:286-294`:

```cpp
bool SymbolIndexes::remove(ModId id) {
  auto iter =
      std::lower_bound(this->indexes.begin(), this->indexes.end(), id, SymbolIndex::Compare());
  if (iter != this->indexes.end()) {
    this->indexes.erase(iter); // modId == id の確認がない
    return true;
  }
  return false;
}
```

`find`（`index.cpp:275-284`）は `ret->modId == modId` を検証していますが、`remove` は検証していません。対象 `ModId` の index が存在しない場合（パースエラー等で未構築のモジュールを閉じた場合など）、`lower_bound` が返す **より大きい `modId` を持つ別モジュールの index を削除**してしまいます。

#### 修正方針

```cpp
bool SymbolIndexes::remove(ModId id) {
  auto iter =
      std::lower_bound(this->indexes.begin(), this->indexes.end(), id, SymbolIndex::Compare());
  if (iter != this->indexes.end() && (*iter)->modId == id) {
    this->indexes.erase(iter);
    return true;
  }
  return false;
}
```

#### 影響範囲

`AnalyzerWorker::State::remove`（`analyzer_worker.cpp:317-323`）経由で、ドキュメントを閉じた際に到達し得ます。誤削除されると goto-definition / hover / rename が該当モジュールで機能しなくなります。

---

### 3.3 `ModuleArchives::removeIfUnused` → `isImported` の null 参照

#### 問題

`archive.cpp:716-726`:

```cpp
static bool isImported(const ModuleArchives &archives, const ModuleArchive &archive, ModId id) {
  for (auto &e : archive.getImported()) {
    if (e.modId == id) {
      return true;
    }
    if (auto child = archives.find(e.modId); isImported(archives, *child, id)) { // null チェックなし
      return true;
    }
  }
  return false;
}
```

同じファイルの `isRevertedArchive`（`archive.cpp:696-702`）は `if (!child || ...)` と正しくガードしています。`ModuleArchives::revert` は `e.second = nullptr` を設定する（`archive.cpp:706-714`）ため、revert 済みの archive が残った状態で `removeIfUnused` が走ると **null ポインタ参照でクラッシュ**します。

併せて、`isImported` は訪問済み集合を持たないため、循環 import があると無限再帰（スタックオーバーフロー）になります。`revert` 側が訪問済み集合で打ち切っているのと非対称です。

#### 修正方針

```cpp
static bool isImported(const ModuleArchives &archives, const ModuleArchive &archive, ModId id,
                       std::unordered_set<ModId> &visited) {
  if (!visited.emplace(archive.getModId()).second) {
    return false; // 循環
  }
  for (auto &e : archive.getImported()) {
    if (e.modId == id) {
      return true;
    }
    if (auto child = archives.find(e.modId); child && isImported(archives, *child, id, visited)) {
      return true;
    }
  }
  return false;
}

bool ModuleArchives::removeIfUnused(ModId id) {
  std::unordered_set<ModId> visited;
  for (auto &e : this->values) {
    if (!e.second) {
      continue; // revert 済みはスキップ
    }
    visited.clear();
    if (isImported(*this, *e.second, id, visited)) {
      return false;
    }
  }
  for (auto iter = this->values.begin(); iter != this->values.end();) {
    if (iter->second && iter->second->getModId() == id) {
      this->values.erase(iter);
      return true;
    } else {
      ++iter;
    }
  }
  return false;
}
```

---

### 3.4 `LSPServer` のメンバ破棄順による UAF の可能性

#### 問題

`server.h:51-77` の宣言順は次のとおりです。

```
encoder, idGenerator, registrationMap, transport, rpcHandlerWorker,
testDir, worker, seed, defaultDebounceTime, init, ...
```

メンバは**宣言の逆順**で破棄されるため、実際の破棄順は `worker` → `rpcHandlerWorker` になります。`worker` が先に破棄された後、`rpcHandlerWorker` のデストラクタはキューに残ったタスクを実行（または破棄）します。残タスクが `this->worker` を参照していると **use-after-free** です。

#### 修正方針

`worker` を `rpcHandlerWorker` より**前**に宣言し、`rpcHandlerWorker` を先に join させます。

```cpp
class LSPServer : public Handler {
private:
  SemanticTokenEncoder encoder;
  IDGenerator idGenerator;
  RegistrationMap registrationMap;
  LSPTransport transport;
  const std::string testDir;
  std::unique_ptr<AnalyzerWorker> worker;  // 先に宣言 → 後に破棄
  SingleBackgroundWorker rpcHandlerWorker; // 後に宣言 → 先に join
  const uint64_t seed;
  const std::chrono::milliseconds defaultDebounceTime;
  ...
};
```

#### 注意点

- メンバ初期化子リスト（`server.h:72-77`）も宣言順に合わせてください（`-Wreorder` 対策）。`worker` は初期化子を持たないため、`rpcHandlerWorker(16)` の位置を調整するだけで済みます。
- この修正は「`worker` は rpc スレッドからのみ操作し、main スレッド（`tryCancel`）からは触らない」という現方針を破りません。

---

## 4. P1: キャンセル・ガード・原子的アクセス

### 4.1 Task 用 `CancelPoint` が到達不能でキャンセルが実質無効

#### 問題

`analyzer_worker.cpp:80-81`:

```cpp
task = std::make_unique<Task>(..., std::make_shared<CancelPoint>());
```

この `CancelPoint` は生成直後に `Task` にしか保持されず、`LSPServer` / `Context` / `ContextManager` のどこにも公開されません。`$/cancelRequest` は `ContextManager::cancel` → `Context::cancel`（`context.cpp:41-49`）を止めるだけで、**解析中の `Task::run` は中断されません**（`analyzer_worker.cpp:374`, `383` の `isCanceled()` は常に false）。そのため `waitStateWith` はフル再ビルド完了まで待ち続け、`Analyzer::analyze` の `cancelToken`（`analyzer.cpp:197-199`）も機能しません。

#### 修正方針（低リスク案: 待機のみキャンセル）

リビルドは全リクエストで共有されるため、1 リクエストのキャンセルでリビルド全体を中断すると他の待機が延びます。まずは「リクエストの待機のみキャンセル」を実装します。

`analyzer_worker.h`:

```cpp
template <typename Reader, enable_when<reader_requirement_v<Reader>> = nullptr>
auto waitStateWith(Reader &&reader, const CancelToken &token)
    -> Optional<std::invoke_result_t<Reader, const State &>> {
  this->requestForceRebuild();
  std::shared_lock lock(this->mutex);
  while (!this->finishCond.wait_for(lock, std::chrono::milliseconds(50), [this] {
    return this->status == Status::FINISHED;
  })) {
    if (token.isCanceled()) {
      return {}; // 呼び出し側で RequestCancelled を返す
    }
  }
  if constexpr (std::is_void_v<std::invoke_result_t<Reader, const State &>>) {
    reader(this->state);
    return {};
  } else {
    return reader(this->state);
  }
}
```

`condition_variable_any` と `shared_lock` の組み合わせは既存コード（`analyzer_worker.h:104`, `152-153`）と同じで問題ありません。

呼び出し側（`server.cpp` の `gotoDefinition` / `findReference` / `documentHighlight` / `hover` / `rename` / `prepareRename`）は `this->currentCtx->getCancelPoint()` を渡し、空 `Optional` なら `newError(LSPErrorCode::RequestCancelled, "canceled")` を返します。

#### 上位設計（リビルド自体を中断する場合）

`Task` の `CancelPoint` を `Context` / `AnalyzerWorker` に公開して `$/cancelRequest` から到達可能にします。ただしこの場合は **必ず 4.2 とセットで実装**してください（単独で入れると無限ループになります）。

---

### 4.2 キャンセル時に `modifiedSrcIds` をクリアしない（潜在ハング）

#### 問題

`analyzer_worker.cpp:364-371` のループは `doAnalyze` が失敗（キャンセル）すると `break` するだけで、現在の要素を `erase` しません。続く `383-388` もキャンセル時は `clear()` しません。この結果 `task->state.modifiedSrcIds` が非空のまま残り、`analyzer_worker.cpp:97-99` で `status = RUNNING` に戻って `task->run()` を再実行する経路に入ります。

現在は 4.1 の理由で `cancelPoint` が発火しないため顕在化しませんが、**キャンセルを有効化した瞬間に無限ループ／`waitStateWith` の永久ブロック**になります。

#### 修正方針（merge 部）

`analyzer_worker.cpp:91-99` を次のように変更します。

```cpp
WRITER_LOCK(lock);
if (task->cancelPoint->isCanceled()) {
  // 解析結果（archives / indexes）は破棄し、ソース内容のみ最新化する
  task->state.mergeSources(this->state);
  for (auto id : task->state.modifiedSrcIds) {
    this->state.modifiedSrcIds.emplace(id);
  }
  this->status = this->state.modifiedSrcIds.empty() ? Status::FINISHED : Status::PENDING;
  if (this->status == Status::FINISHED) {
    tmpCallbacks.swap(this->finishedCallbacks);
    this->finishCond.notify_all();
  }
  LOG(LogLevel::INFO, "rebuild canceled, reschedule %u sources",
      static_cast<unsigned int>(this->state.modifiedSrcIds.size()));
  break;
}

task->state.mergeSources(this->state);
this->state.~State();
new (&this->state) State(task->state);
```

#### 併せて必要な修正（`Analyzer::analyze` の後始末）

`analyzer.cpp:197-199` の早期 return は `teardownASTDump` と `pass` / `emitter` の `exitModule` を呼びません。`ExtraChecker` / `SymbolIndexer` は `contexts` / `builders` をスタックとして使うため、モジュールコンテキストが不均衡なまま残り、以降の診断・index が誤ったモジュールに紐付きます。RAII で後始末してください。

```cpp
struct AnalyzeGuard {
  FrontEnd &frontEnd;
  AnalyzerAction &action;
  ~AnalyzeGuard() {
    frontEnd.teardownASTDump();
    action.pass && action.pass->exitModule(nullptr);
    action.emitter && action.emitter->exitModule();
  }
};
```

導入時は `analyzer.cpp:218-220` の正常経路の明示呼び出しを削除し、二重実行を避けてください。

---

### 4.3 `onNotify` に初期化ガードがない

#### 問題

`onCall` には `if (!this->init && q.method != "initialize")` のガードがありますが（`server.cpp:40-43`）、`onNotify`（`server.cpp:60-67`）にはありません。`didOpenTextDocument` / `didCloseTextDocument` / `didChangeTextDocument` は `this->worker->...` を直接呼ぶため（`server.cpp:537`, `542`, `548`）、`initialize` より前に通知が届くと **null デリファレンスで即クラッシュ**します。

#### 修正方針

通知には id がないため応答不要、ログのみとします。

```cpp
void LSPServer::onNotify(Request &&req) {
  if (req.method == "$/cancelRequest") {
    Handler::onNotify(std::move(req)); // cancelRequest bypass rpcHandlerWorker
    return;
  }
  this->rpcHandlerWorker.addNoreturnTask([this, q = std::move(req)]() mutable {
    if (!this->init || !this->worker) {
      LOG(LogLevel::ERROR, "ignore notification before initialize: %s", q.method.c_str());
      return;
    }
    Handler::onNotify(std::move(q));
  });
}
```

`!this->worker` の確認は `shutdown()` 後の遅延通知対策も兼ねます。

---

### 4.4 `LoggerBase::severity` の非アトミック読み書き

#### 問題

`logger_base.hpp:48` の `LogLevel severity` は plain な enum です。`setSeverity`（`logger_base.hpp:91`）は `loadConfigSetting`（`server.cpp:418-419`）から rpc スレッドで書かれ、`enabled()`（`logger_base.hpp:82-85`）は worker スレッドから `LOG` マクロ経由で読まれます。書き込みと読み出しが同期されておらず、形式的にデータ競合（UB）です。

#### 修正方針

```cpp
std::atomic<LogLevel> severity{LogLevel::FATAL};

bool enabled(LogLevel level) const {
  const auto sev = this->severity.load(std::memory_order_relaxed);
  return static_cast<unsigned int>(level) < static_cast<unsigned int>(LogLevel::NONE) &&
         static_cast<unsigned int>(level) >= static_cast<unsigned int>(sev);
}

void setSeverity(LogLevel level) { this->severity.store(level, std::memory_order_relaxed); }
```

`enabled()` はホットパスなので `relaxed` を明示してください。ヘッダオンリーのテンプレートなので ABI 影響はありませんが、`src/` と `tools/` の両方のリビルドが必要です。

---

## 5. P2: ロック保持時間・ライフサイクル

### 5.1 `asyncStateWith` が shared lock 保持中にコールバックを実行

#### 問題

`analyzer_worker.cpp:210-217`:

```cpp
READER_LOCK(lock);
if (this->status == Status::FINISHED) {
  callback(this->state); // ロック保持中に実行
  return;
}
```

この `callback` は `setAnalyzerFinishedCallback` のラムダで、`func(state)`（document symbol 生成など）と `this->reply(...)`（transport 書き込み）を行います。書き込みがパイプ詰まり等でブロックすると shared lock を保持し続け、worker スレッドが `WRITER_LOCK`（`analyzer_worker.cpp:92`）を取得できず**解析が停止**します。

#### 修正方針

コールバックを「計算」と「送信」に分割し、送信はロック解放後に実行します。

```cpp
// analyzer_worker.h
template <typename Reader>
void asyncStateWith(Reader &&reader, std::function<void(ReplyImpl &&)> &&reply);
```

```cpp
// 実装（ロック保持中は計算のみ）
ReplyImpl ret = reader(this->state);
// ロック解放後
reply(std::move(ret));
```

`server.h:128-140` の `setAnalyzerFinishedCallback` を「`func(state)` を返すラムダ」と「`replyCancelError` / `reply` を行う送信ラムダ」に分割してください。

計算自体が重い場合に `State::deepCopy()` を取ってロック外で実行する案もありますが、`deepCopy` はコストが高いため、まずは「送信だけロック外」を推奨します。

---

### 5.2 削除系の null 参照（潜在）

#### `SourceManager::remove`

`source.cpp:166-180` は `entries[index]` が既に null の場合 `tmp->getPath()` でクラッシュします。同じ `ModId` に対する二重 remove を防ぐガードが必要です。

```cpp
SourcePtr SourceManager::remove(ModId id) {
  if (auto v = toUnderlying(id); v > 0 && static_cast<unsigned int>(v - 1) < this->entries.size()) {
    const unsigned int index = v - 1;
    SourcePtr tmp = this->entries[index];
    if (!tmp) {
      return nullptr; // 既に削除済み
    }
    this->entries[index].reset();
    if (index == this->entries.size() - 1) {
      this->entries.pop_back();
    } else {
      this->unusedIndexSet.emplace(index);
    }
    this->indexMap.erase(tmp->getPath());
    return tmp;
  }
  return nullptr;
}
```

#### `Analyzer::load`

`analyzer.cpp:116-118` は `this->srcMan.find(fullPath)` の結果を確認せず `src->getVersion()` を呼びます。`addNewModEntry` が作った dummy が既に削除されている場合に到達し得ます。

```cpp
auto src = this->srcMan.find(fullPath);
src = this->srcMan.update(fullPath, src ? src->getVersion() : 0, std::move(content),
                          SourceAttr::FROM_DISK);
if (!src) {
  return ModLoadingError(ModLoadingError::MOD_LIMIT);
}
```

---

### 5.3 `ContextManager` のリングが 15 件で古いリクエストをキャンセルできない

#### 問題

`context.h:56` の `RingBuffer<std::shared_ptr<Context>> ring{15}` は 15 件で古いものを捨てます。16 件以上前のリクエストに対する `$/cancelRequest` は対象が見つからず**黙って無視**されます（`context.cpp:41-49`）。ログも出ないため診断が困難です。

#### 修正方針

リングを拡大し、見つからなかった場合に警告ログを出します。

```cpp
class ContextManager {
private:
  RingBuffer<std::shared_ptr<Context>> ring{64};

public:
  bool cancel(const JSON &id) const; // 戻り値を bool に
};
```

```cpp
void LSPServer::tryCancel(const CancelParams &param) {
  auto id = cancelIdToJSON(param.id);
  LOG(LogLevel::INFO, "try cancel: request id=%s", toStringCancelId(id).c_str());
  if (!this->contextMan.cancel(id)) {
    LOG(LogLevel::WARNING, "cannot cancel unknown request id=%s", toStringCancelId(id).c_str());
  }
}
```

---

## 6. P3: 軽微な正確性・堅牢性・性能

### 6.1 比較演算の off-by-one とアンダーフロー

`index.cpp:196-216` の `pos <= endPos()` は `Range.end` が exclusive である規約と不整合です。識別子直後の位置が手前の識別子に解決され得ます。

```cpp
// index.cpp
if (pos >= decl.getToken().pos && pos < decl.getToken().endPos()) { ... }
if (pos >= symbol.getToken().pos && pos < symbol.getToken().endPos()) { ... }
```

`index.h:243-249` / `339-343` / `357-366` の `endPos() - 1` はゼロ長トークンでアンダーフローします。安全な最終位置を用意してください。

```cpp
// index.h
static unsigned int lastPos(Token t) { return t.pos + (t.size > 0 ? t.size - 1 : 0); }
```

### 6.2 `writevAll` が 0 を返し続けると無限ループ

`io.cpp:150-160` は `n == 0` のとき `vec[0]` を消費せず再試行します。

```cpp
if (n == 0) {
  return false; // これ以上進めない
}
```

### 6.3 `readLine` の EAGAIN ビジーループ

`transport.cpp:107-112` は非ブロッキング stdin で `EAGAIN` を `continue` するため CPU を焼きます。`EINTR` のみリトライしてください。

```cpp
if (readSize <= 0) {
  if (readSize == -1 && errno == EINTR) {
    continue;
  }
  return false;
}
```

### 6.4 送信結果が無視される

`Transport::call` / `Transport::reply`（`jsonrpc.cpp:140`, `148`）は `send` の戻り値を無視しており、失敗時に応答が黙って消えます。戻り値を確認して `ERROR` ログを出してください。フレーミング破損は復旧不能のため `willExit` を立てることも検討します。

### 6.5 毎メッセージの `fsync`

`transport.cpp:80-83` の `fsync` はパイプ以外（ファイルリダイレクト等）で大きな性能低下になります。`fstat` で FIFO / ソケットを判定して限定するか、削除を検討してください。

### 6.6 `LSPTransport` がコピー可能

`transport.h:26-45` はデストラクタで `close` するため、コピーされると fd の二重 close になります。`NON_COPYABLE` 化してください（3.1 の修正に含めるのが自然です）。

### 6.7 `Task::run` のデッドコード

`analyzer_worker.cpp:344-371` は fast path で `modifiedSrcIds.clear()` 済みのため、続く for 文が空回りします。意図を確認し、不要なら削除、必要なら `clear()` の位置を見直してください。

### 6.8 セマンティックトークンの前提

- `semantic_token.cpp:145-156` の `assert` はトークン順序（単一行・昇順）に依存し、リリースビルドでは無効です。順序が崩れた場合はそのトークンをスキップする防御を入れてください。
- `splitTokenByNewline`（`semantic_token.cpp:124-143`）はゼロ長トークンで空トークンを 1 個 emit します。`if (subRef.empty()) { return; }` を追加してください。

### 6.9 補完ごとの `TypePool` 再構築（性能）

`analyzer.cpp:481-507` と `61-68` はキーストロークごとに `bindBuiltins` と embed スクリプト解析を行います。`AnalyzerContext` の `TypePool` をキャッシュし、対象ソースが未変更なら再利用する最適化を検討してください。

### 6.10 `exit()` の扱い

`server.cpp:511-515` の `std::exit(s)` は `LSPServer` / `AnalyzerWorker` のデストラクタを走らせません。そのため worker スレッドは join されず、`LSPTransport` の fd も閉じられません。LSP 仕様上 `exit` はプロセス終了でよいため、短期は「意図的な即時終了であること」を明示し、ログをフラッシュします。

```cpp
void LSPServer::exit() {
  int s = this->willExit ? 0 : 1;
  LOG(LogLevel::INFO, "exit server: %d", s);
  fflush(stderr);
  std::exit(s); // 意図的な即時終了（join しない）
}
```

長期的には `exitRequested` フラグを立て、`run()`（`server.cpp:108-115`）を `waitForInputReady`（`io.h:40`）のタイムアウト付きポーリングに変えて正常終了させます。この場合、3.4 の宣言順修正が前提になります。

---

## 7. 問題ないと確認した点

修正対象から除外してよいと判断した箇所です。

- `AnalyzerWorker::state` / `status` / `modifiedSrcIds` / `closingSrcIds` は `shared_mutex` の下で一貫して保護されている（writer は worker スレッドのみ、reader は `fetchStateWith` / `waitStateWith`）。
- `CancelPoint`（`context.h:31-39`）は `std::atomic<bool>` で、main スレッドからの `cancel` と rpc / worker スレッドからの `isCanceled` は安全。
- `CallbackMap`（`jsonrpc.h:201-228`）の `add` / `take` は mutex で保護されている。
- `Source` / `SymbolIndex` / `ModuleArchive` は構築後不変（`shared_ptr<const ...>`）で、`deepCopy` は shared_ptr 共有のみ。読み取り専用参照の受け渡しは安全。
- `ContextManager` は main スレッド専用（`addNew` は `onCall`、`cancel` は `$/cancelRequest` のバイパス経路）で、同一スレッドからのみ触られる。

---

## 8. 作業順序と検証計画

### 8.1 作業順序

1. **3.2 / 3.3 / 3.4 をまとめて修正**。3 件は相互に独立でリスクが低い。
2. **3.1（transport 排他）を修正**し、6.2 / 6.3 / 6.6 も同時に入れる。
3. **4.3 / 4.4 を修正**（初期化ガードと atomic 化）。
4. **4.1 / 4.2 / 5.1 をセットで修正**（キャンセル有効化・後始末・ロック外送信）。
5. **5.2 / 5.3 / 6 章** を段階的に。性能系（`fsync`、`TypePool` キャッシュ）は別 PR に分離する。

### 8.2 検証計画

- **ThreadSanitizer**: ルートの `CMakeLists.txt:72` の `SANITIZER` キャッシュ変数を利用します。

  ```sh
  cmake -B build-tsan -DSANITIZER=thread -DCMAKE_BUILD_TYPE=Debug
  cmake --build build-tsan -j
  ctest --test-dir build-tsan -R "lsp_test|analyzer_test|index_test|archive_test|worker_test"
  ```

- **AddressSanitizer**: 3.3 / 5.2 / 3.4 の null 参照・UAF 検出に有効です。

  ```sh
  cmake -B build-asan -DSANITIZER=address -DCMAKE_BUILD_TYPE=Debug
  ```

- **追加すべき回帰テスト**:
  - `index_test`: 存在しない `ModId` を `remove` しても他の index が消えないこと（3.2）。
  - `archive_test`: revert 済み archive を含む状態で `removeIfUnused` を呼んでもクラッシュしないこと、A→B→A の循環 import で無限再帰しないこと（3.3）。
  - `lsp_test` / `cases`: `initialize` 前に `textDocument/didOpen` を送ってもクラッシュしないこと（4.3）。
  - `worker_test`: `waitStateWith` がキャンセルで早期復帰すること（4.1）。
  - ストレス: 大きな completion 応答と diagnostics 連発を同時に発生させ、フレーム破損と TSan 警告が出ないこと（3.1）。`$/sleep` を併用するとタイミングを作りやすい。
  - `cancel.test` / `change_slowpath.test` の回帰（4.2）。

---

## 9. 設計上の推奨

- **出力の単一書き手化**: 長期的には transport への書き込みを「送信キュー＋専用スレッド」に集約すると、ロック保持時間とブロッキングの影響を切り離せます。ただし 3.1 の mutex 追加で実害はほぼ解消するため、まずはこれで十分です。
- **キャンセルの意味論**: 「リクエストの待機キャンセル」と「リビルド自体の中断」は別物として扱ってください。前者は安価で安全（4.1 の低リスク案）。後者は共有状態の巻き戻し（4.2）と必ずセットにします。
- **`LSPServer` の所有権**: `worker` は rpc スレッドからのみ操作する現方針を維持し、main スレッド（`tryCancel`）からは触らないこと。3.4 はその前提を破らずに解決できます。

---

## 付録: 参照したファイル

| ファイル | 主な確認内容 |
|---|---|
| `tools/analyzer/server.h` / `server.cpp` | RPC エントリ、スレッド投入、メンバ宣言順、`shutdown` / `exit` |
| `tools/analyzer/analyzer_worker.h` / `analyzer_worker.cpp` | `shared_mutex`、`waitStateWith`、`asyncStateWith`、rebuild ループ |
| `tools/analyzer/transport.h` / `transport.cpp` | `send` / `recv`、フレーミング |
| `tools/analyzer/worker.h` / `worker.cpp` | 単一バックグラウンドワーカー |
| `tools/analyzer/context.h` / `context.cpp` | `CancelPoint`、`ContextManager` |
| `tools/analyzer/index.h` / `index.cpp` | 比較演算、`SymbolIndexes` |
| `tools/analyzer/archive.h` / `archive.cpp` | `revert` / `removeIfUnused` / `isImported` |
| `tools/analyzer/source.h` / `source.cpp` | `SourceManager::update` / `remove` |
| `tools/analyzer/analyzer.h` / `analyzer.cpp` | `DiagnosticEmitter`、`Analyze` ループ、補完 |
| `tools/analyzer/semantic_token.h` / `semantic_token.cpp` | トークン delta、改行分割 |
| `tools/json/jsonrpc.h` / `jsonrpc.cpp` | `Handler`、`CallbackMap`、送信経路 |
| `src/misc/logger_base.hpp` | `severity` のアクセス |
| `src/io.cpp` | `writevAll` |
| `src/frontend.h` / `frontend.cpp` | モジュール enter / exit の対応 |
