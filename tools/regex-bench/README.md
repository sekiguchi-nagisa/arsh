# arsh regex-performance benchmark

Support for measuring the arsh regex engine with
[sekiguchi-nagisa/regex-performance](https://github.com/sekiguchi-nagisa/regex-performance), a fork
of [rust-leipzig/regex-performance](https://github.com/rust-leipzig/regex-performance). The fork
carries the SRELL / QuickJS / Hermes / Node.js adapters and the heap memory tracker, so this
directory only maintains the arsh-specific parts.

The upstream tool drives a fixed set of patterns against a large text file and reports the time,
compile (build) time, score, match count and memory usage of each registered engine. This
directory provides:

| file                      | description                                                             |
|---------------------------|-------------------------------------------------------------------------|
| `arsh.cpp` / `arsh.cmake` | adapter and build support for the arsh `regex` engine (`arsh` and `arsh-unopt`) |
| `run.arsh`                | script which fetches the fork, adds the arsh adapter and runs the benchmark |
| `rematch.cpp` + `rematch_*.{cpp,c,h}` | standalone matcher embedding the same engines (see "Standalone matcher") |
| `rematch_test.cpp`        | integration test for `rematch`                                          |
| `CMakeLists.txt`          | standalone project building `rematch` / `rematch_test`                  |
| `build_rematch.arsh`      | script which builds `rematch` from the fetched engines                  |
| `summary.arsh`            | script which renders the CSV results as a markdown job summary          |

Everything else — the `srell` / `quickjs` / `hermes` / `nodejs` / `pcre2` / `boost` adapters, their
`.cmake` files, `memory_tracker.{h,cpp}` and the `-e` / `-p` / compile-time-column / memory-column
support in the harness — lives in the fork and is used as-is. See its README for the engine list and
the compile time and memory measurement.

## Quick start

Build arsh first (the adapter links the static libraries from an existing arsh build), then run:

```sh
$ mkdir build && cd build && cmake .. -DCMAKE_BUILD_TYPE=Release && make -j4
$ cd ..
$ arsh tools/regex-bench/run.arsh --output results.csv
```

By default only the arsh engine is measured. To compare against other engines:

```sh
$ arsh tools/regex-bench/run.arsh --std-regex --srell --quickjs --hermes --pcre2 --nodejs --boost
```

* `--std-regex` adds `std::regex` (the C++ standard library, system compiler).
* `--srell` adds SRELL; the sources are cloned automatically (header-only).
* `--quickjs` adds QuickJS `libregexp`; the sources are cloned and compiled automatically.
* `--hermes` adds Hermes; the sources are cloned and the regex engine is built automatically.
* `--pcre2` adds PCRE2, both the interpreter (`pcre`) and the JIT (`pcre-jit`); the pinned
  release is downloaded and built automatically with JIT support.
* `--nodejs` adds the Node.js regexp engine (V8); it runs the `node` executable found on `PATH`,
  so Node.js has to be installed.
* `--boost` adds Boost.Regex; the latest Boost release is downloaded and built automatically.

Besides the arsh engine itself, the benchmark also exposes `arsh-unopt`, which is arsh with
its regex prefilter disabled. It always reports the same match counts as `arsh`, so comparing the
two rows isolates how much the prefilter contributes to each pattern:

```sh
$ arsh tools/regex-bench/run.arsh --target arsh --target arsh-unopt
```

To measure only some of the engines, or only some of the patterns, use `--target` and
`--pattern` (both repeatable):

```sh
$ arsh tools/regex-bench/run.arsh --target arsh --target srell
$ arsh tools/regex-bench/run.arsh --target arsh --pattern 'Twain' --pattern '\p{Sm}'
```

`--target NAME` restricts the measured engines to the given names; naming an engine also enables
it, so `--target hermes` fetches and builds Hermes just like `--hermes` does, and `--target
cppstd` / `--target pcre-jit` behave like `--std-regex` / `--pcre2`. The available names are
`arsh`, `arsh-unopt`, `cppstd`, `srell`, `quickjs`, `hermes`, `boost`, `pcre`, `pcre-jit`
and `nodejs`; an unknown name is rejected before anything is fetched. `--pattern PATTERN` replaces
the built-in pattern set with the given patterns, which is useful for iterating on a single
pattern without paying for the whole set. Without either option every engine compiled into
`regex_perf` is measured against the built-in patterns, as before.

### Pattern sets

The harness groups its patterns into named sets, and `--pattern-set NAME` (repeatable) selects
which ones are measured. By default `run.arsh` measures both built-in sets:

| set          | contents                                                                 |
|--------------|--------------------------------------------------------------------------|
| `default`    | the original 18-pattern set                                             |
| `ecmascript` | a newer Unicode / ECMAScript set of 28 patterns built on `\p{...}`, backreferences, lookaround and named groups |

```sh
$ arsh tools/regex-bench/run.arsh --pattern-set ecmascript            # the ECMAScript set only
$ arsh tools/regex-bench/run.arsh --pattern-set default --output d.csv
```

The `ecmascript` set targets the Unicode-aware engines (arsh, SRELL, QuickJS, Hermes, Node.js and
PCRE2); the ASCII-oriented ones (`std::regex`, most of Boost.Regex) cannot compile many of its
patterns and the harness reports those as unsupported (`999999`) instead of a discrepancy. When
`--output` is given and more than one set is measured, every set after the first writes to the
same path with a `-<set>` suffix (`results.csv`, `results-ecmascript.csv`), and `--perf BASE`
writes `BASE-<set>.data` / `BASE-<set>.report` for the same reason. An explicit `--pattern`
bypasses the sets entirely, so a single pattern is still measured exactly as given.

`run.arsh` performs the following steps:

1. clones `sekiguchi-nagisa/regex-performance` into `.regex-bench/regex-performance`,
2. copies the arsh adapter (`arsh.cpp` / `arsh.cmake`) into it,
3. builds the arsh `regex` libraries (and downloads/builds SRELL, QuickJS, Hermes, PCRE2 and Boost if requested),
4. builds `regex_perf`,
5. runs it once per selected pattern set against the bundled `3200.txt`.

`--repo-ref REF` checks out the given commit or branch of the fork (`master` by default), which is
how a specific revision can be pinned; `--repo URL` fetches from another clone of the fork, for
example a local checkout while working on the harness itself. A branch name is resolved to its
remote-tracking ref, so a reused work directory also picks up a newer upstream commit instead of
staying at the revision it was cloned at.

`--prepare` stops after step 3 for SRELL, QuickJS and Hermes (no arsh build and no `regex_perf`)
and prints their resolved locations. It is used by `build_rematch.arsh` to build the standalone
`rematch` tool from the same engine trees.

`--cxx` selects the C++ compiler used for the arsh libraries and for `regex_perf` (the C
compiler of the same toolchain is used as well, e.g. `clang++-18` selects `clang-18`):

```sh
$ arsh tools/regex-bench/run.arsh --cxx clang++
$ arsh tools/regex-bench/run.arsh --cxx g++-14 --std-regex --output gcc.csv
```

A compiler builds into its own directories (`arsh-build-gcc`, `regex-perf-build-gcc`, ...), so the
compilers do not overwrite each other's CMake cache and `g++`/`clang++` results can be produced
from the same work directory. Without `--cxx` the ambient compiler (the CMake default) is used and
the original directory names (`arsh-build`, `regex-perf-build`) are kept.

The comparison engines that `run.arsh` downloads and builds itself (Hermes, PCRE2, Boost) are
prepared once per work directory and shared, so both compiler runs measure the same engine
libraries.

## Profiling

`--perf BASE` runs the benchmark under `perf record` and writes the profile to `BASE.data` plus a
text summary to `BASE.report` (the `.data` suffix is stripped from `BASE` if given, and a
relative path is resolved against the current directory):

```sh
$ arsh tools/regex-bench/run.arsh --target arsh --pattern '[a-zA-Z]+ing' --perf profile
...
profile: /path/to/profile.data
report: /path/to/profile.report
$ head -20 profile.report
```

Combine it with `--target` / `--pattern` to keep the sampled region focused on the code you are
interested in: the harness measures every selected pattern, so profiling the whole 18-pattern set
mixes all of them in one profile. Sampling runs at 997 Hz so even a short run yields usable
samples.

`--perf-call-graph` additionally passes `-g` to `perf record` to record call graphs. This requires
`kernel.perf_event_paranoid <= 1` (usually root); the script checks the setting up front and
reports the current value instead of failing inside `perf`. Use `perf report -g` (or
`perf report --call-graph graph`) on the recorded `BASE.data` to view the graph.

The profile reflects the benchmark process as a whole, so it also covers engine startup and the
adapters' own work. To attribute time to a single engine, profile with `--target <engine>`.

## Markdown summary

`summary.arsh` renders the CSV files written by `--output` as markdown, which is what the CI
workflow appends to `$GITHUB_STEP_SUMMARY` so that the results appear on the Actions run page.
Each `--result NAME=FILE` pair becomes one section, which is how the g++ and clang++ runs of the
workflow are shown side by side:

```sh
$ arsh tools/regex-bench/summary.arsh \
      --result g++=gcc.csv --result clang++=clang.csv
```

The output starts with one table of the total time, compile time and score of every engine for both
results, then a table of their memory usage, then a per-pattern timing table, a per-pattern compile
time table and a per-pattern memory table per result. Every `--result` is its own section, so the
g++ and clang++ runs and the `default` and `ecmascript` pattern sets are shown side by side. The
compile time tables show the `[compile_ms]` values of the CSV (the time to build the pattern once),
and both memory tables show the `[mem_inst]` / `[mem_run]` values (the compiled instance and the
peak extra allocation of the scan) in binary units (`1.2 KiB`, `5.0 MiB`); the totals sum them over
the measured patterns, like the total line the harness prints itself. A pattern the engine failed
to compile, timed out on, or reported no matches for is shown as `n/a` and excluded from the
totals. A missing or empty CSV is rendered as "no result" instead of failing, so a run whose
second compiler step failed still shows the data of the first one. A CSV without the compile time
or memory groups (an older harness) is rendered without those columns.

## Standalone matcher

`rematch` is a small standalone program that embeds the SRELL / QuickJS / Hermes engines used
by the benchmark and selects one with `-e`. It is a version of the arsh `redump -m` dump tool
and prints the same output (`input: ...` followed by one `(offset=, size=)` line per capture
group, or `failed`), using UTF-8 byte offsets:

```
rematch -e <hermes|quickjs|srell> -m <input> <pattern> [modifiers]
```

The optional `modifiers` argument is the same flag string `redump` accepts (`u`, `v`, `i`,
`m`, `s`); the engines that do not implement `v` (unicode sets) fall back to the closest mode.
It is useful for cross-checking arsh against the other engines on a single pattern.

`rematch` is built as its own CMake project (`CMakeLists.txt` in this directory), separately
from the top-level arsh build. It reuses the engine sources prepared by `run.arsh` and the
arsh regex libraries of an existing arsh build. The convenience script
`build_rematch.arsh` performs the whole flow (prepare the engines, build the arsh libraries,
configure and build `rematch` and its `rematch_test` integration test):

```sh
$ arsh tools/regex-bench/build_rematch.arsh
prepare engines: tools/regex-bench/run.arsh --prepare
...
built: <repo>/build-rematch/rematch
```

When at least one engine is enabled, the `rematch_test` target is also built; it runs an
engine-independent case against every enabled engine. The test links the arsh test support
libraries (`test_common` / `process` / `platform`) and GoogleTest from the arsh build
directory, so those targets must exist there (the script builds them).

| option             | description                                                     |
|--------------------|-----------------------------------------------------------------|
| `--build DIR`      | rematch build directory (default: `build-rematch`)              |
| `--build-type T`   | CMake build type (default: `Release`)                           |
| `--work DIR`       | regex-bench work directory (default: `.regex-bench`)            |
| `--arsh-build DIR` | arsh build directory (default: `<work>/arsh-build`)             |
| `--no-prepare`     | skip the engine preparation step, reuse the current work tree   |
| `--srell-dir DIR`  | use an existing SRELL source directory                          |
| `--quickjs-dir DIR`| use an existing QuickJS source directory                        |
| `--hermes-dir DIR` | use an existing Hermes source directory                         |
| `--hermes-build-dir DIR` | use an existing Hermes build directory                    |

If an engine's sources are not found, that engine is skipped with a configuration warning. To
point at different locations, or to disable an engine, configure the project directly with the
same cache variables used by the benchmark:

```sh
cmake -S tools/regex-bench -B build-rematch \
      -DARSH_SOURCE_DIR=<arsh repo> -DARSH_BUILD_DIR=<arsh build> \
      -DREMATCH_ENABLE_SRELL=ON   -DSRELL_SOURCE_DIR=<srell/single-header> \
      -DREMATCH_ENABLE_QUICKJS=ON -DQUICKJS_SOURCE_DIR=<quickjs> \
      -DREMATCH_ENABLE_HERMES=ON  -DHERMES_SOURCE_DIR=<hermes> \
                                  -DHERMES_BUILD_DIR=<hermes-build>
cmake --build build-rematch --target rematch
```

Examples:

```sh
$ rematch -e srell   -m '12a' '(a)' ''
input: `12a'
(offset=2, size=1)
(offset=2, size=1)

$ rematch -e quickjs -m 'ABC' 'abc' 'i'
input: `ABC'
(offset=0, size=3)

$ rematch -e hermes  -m '' '.'
input: `'
failed
```

## Options

| option                | description                                              |
|-----------------------|----------------------------------------------------------|
| `--repeat N`          | number of repetitions (default: 5)                       |
| `--output F`          | write the measured data into a CSV file                  |
| `--input F`           | use a custom input file instead of `3200.txt`            |
| `--target NAME`       | measure only the specified engine (repeatable)           |
| `--pattern PATTERN`   | measure only the specified pattern (repeatable)          |
| `--pattern-set NAME`  | measure only the specified pattern set (repeatable, default: `default` + `ecmascript`) |
| `--perf BASE`         | profile the run with `perf record` (`BASE.data` / `BASE.report`) |
| `--perf-call-graph`   | record call graphs too (`perf record -g`, needs `perf_event_paranoid <= 1`) |
| `--build TYPE`        | arsh build type (default: `Release`)                     |
| `--cxx CXX`           | C++ compiler used to build arsh and the benchmark        |
| `--work DIR`          | working directory (default: `.regex-bench`)              |
| `--repo-ref REF`      | regex-performance commit/branch to fetch (default: `master`) |
| `--repo URL`          | regex-performance repository to fetch (default: the fork) |
| `--keep`              | keep the fetched work directory                          |
| `--setup`             | only fetch and prepare, do not build or run              |
| `--prepare`           | only fetch and build the comparison engines, then stop   |
| `--std-regex`         | add `std::regex` as a comparison target                  |
| `--srell`             | add SRELL as a comparison target                         |
| `--srell-dir DIR`     | use an existing SRELL source directory                   |
| `--quickjs`           | add QuickJS (`libregexp`) as a comparison target         |
| `--quickjs-dir DIR`   | use an existing QuickJS source directory                 |
| `--hermes`            | add Hermes as a comparison target                        |
| `--hermes-dir DIR`    | use an existing Hermes source directory                  |
| `--hermes-build-dir DIR` | use an existing Hermes build directory                |
| `--boost`             | add Boost.Regex as a comparison target                   |
| `--boost-dir DIR`     | use an existing Boost installation (`prefix`)            |
| `--boost-version VER` | Boost version to fetch (default: latest, e.g. `1.92.0`)  |
| `--pcre2`             | add PCRE2 (`pcre` and `pcre-jit`) as comparison targets  |
| `--pcre2-dir DIR`     | use an existing PCRE2 build directory                    |
| `--nodejs`            | add the Node.js regexp engine as a comparison target     |
| `--nodejs-bin FILE`   | use a specific Node.js executable (default: `node`)      |

When a Boost installation is already available, pass `--boost-dir $(brew --prefix boost)` (macOS)
or the `--prefix` used for `./b2 install`. SRELL builds from the bundled single-header variant, so
`--srell-dir <repo>/srell-src/single-header` works as well.

Hermes is large, so `--hermes` clones it and builds only the regex engine and the support
libraries it needs. When a Hermes tree is already available, pass both `--hermes-dir <source>` and
`--hermes-build-dir <build>` to skip the clone and the build.

`--pcre2` downloads the pinned PCRE2 release and builds the 8-bit static library with JIT support
and position independent code enabled (`PCRE2_STATIC_PIC=ON`, `--pcre2-dir <build>` reuses an
existing build). The PIC flag is required because `regex_perf` is linked as a PIE executable by
default, and an archive built without PIC fails to link in that case with
`relocation R_X86_64_32S ... can not be used when making a PIE object` (clang++ always links PIE,
so the failure shows up with `--cxx clang++`). A build directory whose cache lacks
`PCRE2_STATIC_PIC=ON` is discarded and rebuilt. It registers two targets: `pcre` (interpreter)
and `pcre-jit`. The patterns are compiled like the upstream harness (`PCRE2_MULTILINE`) plus
`PCRE2_UTF`, so the 8-bit code units are decoded as UTF-8; without `PCRE2_UTF` PCRE2 reads one byte
per character and silently drops the matches of multi-byte characters (e.g. `\u221E` for
`\p{Sm}`). In UTF mode `pcre2_match` re-validates the subject on every call, which would make the
per-match loop quadratic (`[a-zA-Z]+ing` on `3200.txt` takes ~285 s), so the subject is validated
once and the scan uses `PCRE2_NO_UTF_CHECK`; that option is only used when the subject is valid
UTF-8, and an invalid subject is still reported as an error. The interpreter is markedly slower
than the JIT on several patterns.

`--nodejs` runs the installed Node.js executable as a child process (`--nodejs-bin <file>` selects
a specific one), so Node.js must be present. The `node` executable is looked up on `PATH` with
`find_program`, so a mise-managed Node.js works as long as the shims are on `PATH`. Since the engine
lives in a separate process, its memory columns are always `0`.

## Compile time measurement

Every engine that is linked into the benchmark process reports how long it takes to build the
pattern into the engine's internal form (for `arsh` this is `Flag::parse`, the `Parser` and the
`CodeGen`, including the prefilter construction; for `pcre-jit` it includes the JIT compilation).
It is printed next to the timings and written to the CSV as `<engine> [compile_ms]`:

```cpp
TIME_TYPE compileStart, compileEnd;
GET_TIME(compileStart);
/* build the compiled regex */
GET_TIME(compileEnd);
res->compile_time = TIME_DIFF_IN_MS(compileStart, compileEnd);
```

The fork's adapters measure their own build step the same way, so the `compile_ms` rows are
comparable with `arsh`. The compile time is measured once per pattern (not repeated), so it is a
single sample rather than an average.

## Memory measurement

Every engine that is linked into the benchmark process reports its memory usage, split into two
numbers: `instance` (bytes of the compiled regex) and `runtime` (peak extra bytes allocated while
scanning). They are printed next to the timings and written to the CSV as
`<engine> [mem_inst]` / `<engine> [mem_run]`, in bytes. The Node.js engine runs out of process, so
its columns are always `0`.

The heap measurement itself (`memory_tracker.{h,cpp}`) lives in the fork, together with the
adapters that call it; the arsh adapter here uses the same API:

```cpp
const size_t base = memory_tracker_live();
/* build the compiled regex */
res->mem_instance = memory_tracker_live() - base;

memory_tracker_reset_peak();
const size_t scan_base = memory_tracker_live();
/* run all the matches */
res->mem_runtime = memory_tracker_peak() - scan_base;
```

The tracker only observes the heap, so memory that an engine keeps in an object on the stack is
invisible to it. arsh keeps the `regex::Regex` instance itself in a local `Optional<Regex>`, so
only the buffers it owns (`instSeq`, `matchers`, `named`, ...) are on the heap; the adapter adds
the in-frame part explicitly to make `instance` the full size of the compiled regex:

```cpp
res->mem_instance = memory_tracker_live() - base + sizeof(regex::Regex);
```

The fork's `cppstd` / `boost` / `srell` / `hermes` adapters do the same with their own regex
object (Hermes adds both its compiler object and the bytecode vector), so those rows are
comparable with `arsh`. QuickJS keeps the whole instance in the `lre_compile` result, so its heap
delta already is the full size.

Because the numbers are deltas around an engine's own calls, a one-time module-level cache
that a library initializes on first use is attributed to the first pattern that triggers it (for
example, the arsh Unicode property-name map, which is built the first time a `\p{...}` pattern is
compiled).

## CI

`.github/workflows/regex-bench.yml` builds and measures this directory (and the standalone
`rematch`) on GitHub Actions. It runs on `workflow_dispatch` and once a week (Friday 00:00 UTC),
and on each run it:

1. builds arsh and runs the regex suites (`regex_test` / `regex_e2e_test`),
2. fetches/builds the engines shared with `rematch` (`run.arsh --prepare`),
3. builds `rematch` and runs `rematch_test` (`build_rematch.arsh --no-prepare --arsh-build build`),
4. runs `run.arsh --std-regex --srell --quickjs --hermes` with `--cxx g++` and with
   `--cxx clang++`, each measuring both pattern sets (`default` and `ecmascript`),
5. verifies that every engine appears in every CSV and that each set measured at least one
   pattern in each compiler run,
6. renders the four CSVs (`g++`/`clang++` x `default`/`ecmascript`) with `summary.arsh` into
   `$GITHUB_STEP_SUMMARY`, so the totals and the per-pattern timings, compile time and memory
   usage of every compiler and pattern set are shown on the workflow run page,
7. uploads the four CSVs as one artifact.

The engine trees under `.regex-bench` are cached (keyed by `run.arsh`, which pins the engine
revisions), so only the first run pays for the Hermes clone and build. The benchmark itself takes
several minutes because the `cppstd` and arsh rows include patterns like `(.*?,){13}z`, and the
`ecmascript` set adds its own run per compiler.

## Manual integration

If you already have a checkout of the fork, only the arsh adapter has to be added:

```sh
$ cp /path/to/arsh/tools/regex-bench/arsh.cpp   src/
$ cp /path/to/arsh/tools/regex-bench/arsh.cmake src/

$ mkdir build && cd build
$ cmake .. \
      -DINCLUDE_ARSH=local -DARSH_SOURCE_DIR=/path/to/arsh -DARSH_BUILD_DIR=/path/to/arsh/build \
      -DINCLUDE_SRELL=local -DSRELL_SOURCE_DIR=/path/to/srell/single-header \
      -DINCLUDE_QUICKJS=local -DQUICKJS_SOURCE_DIR=/path/to/quickjs \
      -DINCLUDE_HERMES=local -DHERMES_SOURCE_DIR=/path/to/hermes \
                             -DHERMES_BUILD_DIR=/path/to/hermes/build \
      -DINCLUDE_BOOST=system -DBOOST_ROOT=/path/to/boost \
      -DINCLUDE_PCRE2=local -DPCRE2_BUILD_DIR=/path/to/pcre2/build \
      -DINCLUDE_NODEJS=local -DNODEJS_EXECUTABLE=/path/to/node \
      -DINCLUDE_CPPSTD=system \
      -DINCLUDE_RUST=disabled \
      -DINCLUDE_HYPERSCAN=disabled # ... any other engine you want to skip
$ make regex_perf
$ ./src/regex_perf -f ../3200.txt -o results.csv
$ ./src/regex_perf -f ../3200.txt -s ecmascript -o ecmascript.csv   # the ECMAScript pattern set
$ ./src/regex_perf -f ../3200.txt -e arsh -e srell -p 'Twain'   # only some engines/patterns
```

The fetched tree already contains `-e NAME` (repeatable, restrict the engines), `-p PATTERN`
(repeatable, replace the built-in pattern set) and `-s NAME` (repeatable, select a built-in pattern
set) together with the memory columns; `-h` lists the available engine names and pattern sets.

## Notes

* The arsh adapter maps the leading `(?i)` modifier (used by two benchmark patterns) to the arsh
  `i` flag, since arsh only accepts flags via `Flag::parse`.
* arsh only accepts the `u`/`v` modes; benchmark subjects are matched in Unicode (`u`) mode.
* Match counting emulates the global (`g`) flag with `regex::matchAll` and a counting consumer,
  which is the same semantics the other engines use (and the same scan the arsh regex API uses, so
  the adapter keeps no copy of it).
* SRELL, QuickJS `libregexp`, Hermes and the Node.js engine are the closest comparison targets for
  arsh here: all are ECMAScript-compatible Unicode engines, just like arsh. Boost.Regex
  additionally supports the
  `(?i)` and `\p{...}` syntax used by the benchmark patterns. `std::regex` rejects `(?i)` inline
  modifiers and is therefore reported as a failure (`999999`) for those patterns, matching
  upstream behavior.
* The `ecmascript` pattern set is the newer addition of the fork: 28 patterns built on the
  `\p{...}` property escapes plus backreferences (`\1`, `\k<name>`), lookaround and named groups.
  It exercises the Unicode property tables and the ECMAScript 2018+ syntax, which are exactly the
  features the arsh `regex` engine shares with SRELL / QuickJS / Hermes / Node.js, so it is
  measured in addition to the original `default` set.
* The QuickJS adapter compiles `libregexp.c` / `libunicode.c` from the QuickJS tree and provides
  the three `lre_*` callbacks that libregexp expects from its host. The subject is decoded from
  UTF-8 into UTF-16 once, before the measured region, and scanned with `cbuf_type = 1`, which is
  what QuickJS itself does because JavaScript strings are UTF-16.
* The SRELL adapter uses the UTF-8 traits (`srell::u8cregex` / `srell::u8csregex_iterator`) so the
  subject is decoded into code points; plain `srell::regex` reads one byte per character and loses
  the matches of multi-byte characters.
* All adapters therefore scan the same sequence of code points, which is why the match counts of
  e.g. `\p{Sm}` agree across them: only the Unicode table version and syntax support can still
  differ. Boost rejects a bare `\p{Sm}` (it accepts it only inside a character class) and
  `std::regex` rejects `\p{...}` and `(?i)`, so those two report a failure (`999999`) rather than
  a different count.
* The Hermes adapter compiles the pattern once with `UTF16RegexTraits` and executes it with
  `ASCIIRegexTraits` when the subject is 7-bit ASCII (or `UTF16RegexTraits` otherwise), mirroring
  what the VM does. Hermes' backtrack limit makes it report pattern `(.*?,){13}z` as a failure
  (`999999`), like the engines that cannot finish it. The adapter links the static libraries from
  an existing Hermes build tree and requires `HERMES_SOURCE_DIR` and `HERMES_BUILD_DIR`.
* The PCRE2 adapter (`pcre2.c`) replaces the one shipped with the harness so that the instance and
  the scan are measured with the heap tracker; it registers `pcre` and `pcre-jit` and requires
  `PCRE2_BUILD_DIR` pointing at a PCRE2 build with JIT support. On an empty match it advances the
  input by one UTF-8 code point, since the pattern is compiled with `PCRE2_UTF`.
* The Node.js adapter (`nodejs.cpp`) runs the `node` executable as a child process and parses the
  timings and the match count it prints; only the scan is timed, and its memory columns are `0`
  because the heap tracker cannot see the other process.
* The arsh adapter (`arsh.cpp`) registers two targets. `arsh` creates a fresh `MatchContext`
  for every scan, which mirrors normal use. `arsh-unopt` runs the same compiled regex with
  `MatchContext::setPrefilter(false)`, so the search layer stops skipping to the next candidate
  start position and the VM is retried at every code point instead. Match results are identical
  by construction; only the time differs, which makes the row a direct measurement of what the
  prefilter is worth for each pattern (e.g. `Twain` 3.7 ms vs 82.8 ms, `∞|✓` 6.3 ms vs 89.4 ms,
  while the prefilter cannot help `.{0,2}(Tom|Sawyer|Huckleberry|Finn)` since its first byte set
  is empty and `(.*?,){13}z` spends its time inside the VM). Its counts come from
  `regex::matchAll`, so they agree with the arsh regex API (`\B` on `ab` counts one match, not one
  per scan step).
* The `arsh` instance number includes `sizeof(regex::Regex)`: the object which holds the compiled
  program is a stack local in the adapter, so the heap tracker would otherwise report only the
  buffers it owns and under-state the instance by the size of that object.
* The `arsh` compile time covers `compilePattern`: the leading `(?ims)` translation,
  `regex::Flag::parse`, the `regex::Parser` and the `regex::CodeGen` (which also builds the
  prefilter), and is measured once per pattern like the other adapters.
