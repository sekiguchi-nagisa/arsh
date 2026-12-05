# irx host for the arsh regex engine

[irx](https://github.com/robertmorelli/irx) is a regex fuzzer which tests an engine against a model
instead of against another engine. Each table starts from an accept string A and a reject string R,
irx derives a grammar over pairs of span relations on A and R, samples regexes that match all of A
and none of R *according to its model of ECMAScript semantics*, and reports every case where the
engine disagrees with that model. A disagreement is either an engine bug or a gap in the model, and
both are worth knowing about.

This directory contains the arsh side of irx's line protocol, plus the `target.toml` which tells irx
how to drive it.

| file | description |
|------|-------------|
| `arsh_host.cpp` | the protocol host (built as `arsh_host`) |
| `CMakeLists.txt` | builds `arsh_host` as part of the normal arsh build |
| `target.toml` | the irx target definition for arsh |

## Building

`arsh_host` is a regular target of this repository, so the usual build produces it:

```sh
$ mkdir build && cd build && cmake .. && make -j4
$ ./tools/irx/arsh_host interp < /dev/null
ready arsh-0.44.0-unstable mode=interp
```

It links the same `regex` library as the `Regex` builtin and drives it through the same calls
(`regex::Parser` -> `regex::CodeGen` -> `regex::match` / `regex::matchAll`), so it tests the engine
that actually ships. No part of the engine is re-implemented for the host.

## Running a campaign

Clone irx, drop the host into `hosts/bin/` and copy the target definition:

```sh
$ git clone https://github.com/robertmorelli/irx
$ cp <arsh>/build/tools/irx/arsh_host irx/hosts/bin/
$ mkdir -p irx/targets/arsh && cp <arsh>/tools/irx/target.toml irx/targets/arsh/
$ cd irx && tools/irx_target.py arsh --duration 600
```

The results land in `irx/findings/10m-arsh/` (and the `targets/arsh/README.md` result block is
refreshed). `--selfcheck-only` only runs the model self-check, which is a cheap way to confirm that
a new host is wired up correctly.

To use the host in place, point the `command` of `target.toml` at the built binary. `tools/irx_target.py`
expands `{root}` (the irx checkout) and `{home}`, and irx itself replaces `{mode}`:

```toml
[target]
command = "/path/to/build/tools/irx/arsh_host {mode}"
```

## Modes

The mode is passed as the host's single argument and picks the question irx asks:

| mode | question |
|------|----------|
| `interp`, `tierup`, `repeat` | does the pattern fully match A, and not fully match R? |
| `span`, `lspan` | span of the first match in A and R (8- or 16-bit positions) |
| `ospan`, `aspan` | the same, from a per-case start offset / anchored at that offset |
| `capture`, `lcapture` | the whole match and groups 1..6 in A and R |
| `gspan` | the first 4 matches of a global search in A and R |
| `bench` | the performance workload (reported as unsupported) |

`tierup`/`repeat` run each subject twice, so a disagreement between the two runs would show up as a
tier mismatch. arsh has a single engine, but the mode costs almost nothing and catches
non-determinism (for example a state leak between matches).

`bench` (the Shootout 2 performance workload) is reported as unsupported: it is not a correctness
question, and arsh's throughput is measured by `tools/regex-bench` instead.

## Notes on the model

* Positions are reported as **UTF-8 byte offsets** (arsh's native string unit), so the target sets
  `[span] units = "utf8"`.
* Only the `u`/`v` mode flag sets are used. arsh's non-`unicode` (BMP) mode matches by **code point**
  rather than by UTF-16 code unit, which is an intentional deviation from ECMA-262 (see
  [`doc/regex.md`](../../doc/regex.md#non-unicode-mode)), so it cannot be checked against the ES
  model.
* `[capture] loop = "reset"`: ECMAScript clears a loop body's captures at the start of each
  iteration, which is what arsh does.
* The offset mode uses arsh's match offset (`tryToCreateMatchContext`), which searches from that
  position with the earlier text still visible to `^`, `\b` and lookbehind. Sticky is emulated by
  checking that the first match starts exactly at the offset; the search tries that position first,
  so this is an exact anchored test.
* The host answers a case whose match exceeds a 250 ms wall-clock limit as **unsupported**
  (`0x40`). irx counts that as skipped, so a pathological case cannot turn into a false finding.

## Findings

Any mismatch is a bug in arsh or in the model, and both are worth a look. Minimized reproducers of
the JavaScript-engine findings which were already filed against arsh live in
`test/regex/cases/match/irx_js_findings.arsh`.
