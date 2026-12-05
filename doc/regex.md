# supported regular expression features (ECMAScript 2025)

| **feature**                         | **syntax** | **match** | **match (ignore case)** | **match (within look-behind)** |
|-------------------------------------|------------|-----------|-------------------------|--------------------------------|
| \1                                  | ✔️         | ✔️        | ✔️                      | ✔️                             |
| (pattern)                           | ✔️         | ✔️        | ✔️                      | ✔️                             |
| (pattern) (with quantifier)         | ✔️         | ✔️        | ✔️                      | ✔️                             |
| \d                                  | ✔️         | ✔️        | ✔️                      | ✔️                             |
| \D                                  | ✔️         | ✔️        | ✔️                      | ✔️                             |
| \w                                  | ✔️         | ✔️        | ✔️                      | ✔️                             |
| \W                                  | ✔️         | ✔️        | ✔️                      | ✔️                             |
| \s                                  | ✔️         | ✔️        | ✔️                      | ✔️                             |
| \S                                  | ✔️         | ✔️        | ✔️                      | ✔️                             |
| []                                  | ✔️         | ✔️        | ✔️                      | ✔️                             |
| [abc]                               | ✔️         | ✔️        | ✔️                      | ✔️                             |
| [A-Z]                               | ✔️         | ✔️        | ✔️                      | ✔️                             |
| [^]                                 | ✔️         | ✔️        | ✔️                      | ✔️                             |
| [^abc]                              | ✔️         | ✔️        | ✔️                      | ✔️                             |
| [^A-Z]                              | ✔️         | ✔️        | ✔️                      | ✔️                             |
| [operand1&&operand2]                | ✔️         | ✔️        | ✔️                      | ✔️                             |
| [operand1&&operand2] (with string)  | ✔️         | ✔️        | ✔️                      | ️✔️                            |
| [operand1--operand2]                | ✔️         | ✔️        | ✔️                      | ✔️                             |
| [operand1--operand2] (with string)  | ✔️         | ✔️        | ✔️                      | ️✔️                            |
| [^operand1&&operand2]               | ✔️         | ✔️        | ✔️                      | ✔️                             |
| [^operand1&&operand2] (with string) | ✔️         | ✔️        | ✔️                      | ✔️                             |
| [^operand1--operand2]               | ✔️         | ✔️        | ✔️                      | ✔️                             |
| [^operand1--operand2] (with string) | ✔️         | ✔️        | ✔️                      | ✔️                             |
| [\q{substring}]                     | ✔️         | ✔️        | ✔️                      | ✔️                             |
| [\q{substring}] (char only)         | ✔️         | ✔️        | ✔️                      | ✔️                             |
| \f                                  | ✔️         | ✔️        | ✔️                      | ✔️                             |
| \n                                  | ✔️         | ✔️        | ✔️                      | ✔️                             |
| \r                                  | ✔️         | ✔️        | ✔️                      | ✔️                             |
| \t                                  | ✔️         | ✔️        | ✔️                      | ✔️                             |
| \v                                  | ✔️         | ✔️        | ✔️                      | ✔️                             |
| \cA                                 | ✔️         | ✔️        | ✔️                      | ✔️                             |
| \0                                  | ✔️         | ✔️        | ✔️                      | ✔️                             |
| \xHH                                | ✔️         | ✔️        | ✔️                      | ✔️                             |
| \uHHHH                              | ✔️         | ✔️        | ✔️                      | ✔️                             |
| \u{HHH}                             | ✔️         | ✔️        | ✔️                      | ✔️                             |
| syntax escape                       | ✔️         | ✔️        | ✔️                      | ✔️                             |
| pattern1\|pattern2                  | ✔️         | ✔️        | -                       | -                              |
| ^                                   | ✔️         | ✔️        | ✔️                      | ✔️                             |
| ^ (multiline)                       | ✔️         | ✔️        | ✔️                      | ✔️                             |
| $                                   | ✔️         | ✔️        | ✔️                      | ✔️                             |
| $ (multiline)                       | ✔️         | ✔️        | ✔️                      | ✔️                             |
| abc                                 | ✔️         | ✔️        | ✔️                      | ✔️                             |
| (?=pattern)                         | ✔️         | ✔️        | -                       | ✔️                             |
| (?!pattern)                         | ✔️         | ✔️        | -                       | ✔️                             |
| (?\<=pattern)                       | ✔️         | ✔️        | -                       | ✔️                             |
| (?\<!pattern)                       | ✔️         | ✔️        | -                       | ✔️                             |
| (?ims-ims:pattern)                  | ✔️         | ✔️        | ✔️                      | ✔️                             |
| \k\<name>                           | ✔️         | ✔️        | ✔️                      | ✔️                             |
| (?\<name>pattern)                   | ✔️         | ✔️        | ✔️                      | ✔️                             |
| (?:pattern)                         | ✔️         | ✔️        | ✔️                      | ✔️                             |
| ?                                   | ✔️         | ✔️        | -                       | ✔️                             |
| *                                   | ✔️         | ✔️        | -                       | ✔️                             |
| +                                   | ✔️         | ✔️        | -                       | ✔️                             |
| {count}                             | ✔️         | ✔️        | -                       | ✔️                             |
| {min,}                              | ✔️         | ✔️        | -                       | ✔️                             |
| {min,max}                           | ✔️         | ✔️        | -                       | ✔️                             |
| ??                                  | ✔️         | ✔️        | -                       | ✔️                             |
| *?                                  | ✔️         | ✔️        | -                       | ✔️                             |
| +?                                  | ✔️         | ✔️        | -                       | ✔️                             |
| {count}?                            | ✔️         | ✔️        | -                       | ✔️                             |
| {min,}?                             | ✔️         | ✔️        | -                       | ✔️                             |
| {min,max}?                          | ✔️         | ✔️        | -                       | ✔️                             |
| \p{loneProperty}                    | ✔️         | ✔️        | ✔️                      | ✔️                             |
| \P{loneProperty}                    | ✔️         | ✔️        | ✔️                      | ✔️                             |
| \p{property=value}                  | ✔️         | ✔️        | ✔️                      | ✔️                             |
| \P{property=value}                  | ✔️         | ✔️        | ✔️                      | ✔️                             |
| \p{RGI_Emoji}                       | ✔️         | ✔️        | ✔️                      | ✔️                             |
| \p{RGI_Emoji} (in char class)       | ✔️         | ✔️        | ✔️                      | ✔️                             |
| .                                   | ✔️         | ✔️        | ✔️                      | ✔️                             |
| . (dot-all)                         | ✔️         | ✔️        | ✔️                      | ✔️                             |
| \b                                  | ✔️         | ✔️        | ✔️                      | ✔️                             |
| \B                                  | ✔️         | ✔️        | ✔️                      | ✔️                             |
| \X (extension)                      | ✔️         | ✔️        | ✔️                      | ✔️                             |

## Non-unicode mode

Without `u`/`v` (BMP mode) arsh matches by code point, while ECMA-262 defines the mode in terms of
UTF-16 code units; arsh also uses the simple case folding of its `u`/`v` modes instead of ECMA-262's
uppercase canonicalization. The following results are therefore intentional.

| pattern | input | arsh | ECMA-262 |
|---------|-------|------|----------|
| `^[\uD83D\uDE00]$` | `😀` (U+1F600) | match | no match |
| `^[\uD83D\uDE00]$` | `\uD83D` (lone high) | no match | match |
| `^..$` | `😀` | no match | match |
| `^.$` | `😀` | match | no match |
| `^[^]$` | `😀` | match | no match |
| `^s$`, `i` | `ſ` (U+017F) | match | no match |
| `^[a-z]$`, `i` | `K` (U+212A) | match | no match |
| `^\w$`, `i` | `ſ` (U+017F) | match | no match |

- **Surrogate pairs**: a high+low escape pair such as `\uD83D\uDE00` folds to the single code point
  U+1F600 inside a character class too, so the class matches `😀` and neither lone surrogate. In
  ECMA-262 the class holds the two code units instead, so it matches each half and not U+1F600.
- **Dot**: `.` consumes one code point, so `^.$` takes all of `😀` and `^..$` cannot split it. `[^]`
  behaves the same way. The line terminator set is unchanged: `.` still excludes LF, CR, U+2028 and
  U+2029 unless `s` is given, while `[^]` accepts them.
- **Ignore-case**: `i` folds a non-ASCII code point onto an ASCII one wherever the Unicode data says
  so, and the folded characters become word characters. ECMA-262 only uppercases, and leaves `ſ`
  alone because its uppercase form `S` is ASCII, and `K` alone because it is already uppercase.

## Testing

`test/regex/cases` holds the golden output tests (`redump`) and
`test/regex/test262regex` runs the ECMAScript Test262 regex cases.
`test/regex/cases/match/irx_js_findings.arsh` pins the minimized reproducers of the
JavaScript-engine findings in the [irx bug ledger](https://github.com/robertmorelli/irx), with the
result ECMA-262 requires. Where arsh intentionally deviates, the file pins the arsh result instead
and the case says so.

The engine is additionally checked by a differential test against the regexp engine used by Node.js
(V8), which serves as the reference implementation of the ECMAScript RegExp semantics. It runs the
same patterns and subjects through both engines, only in the Unicode (`u`) and Unicode sets (`v`)
modes, and translates the UTF-16 offsets reported by JavaScript into the UTF-8 byte offsets arsh
reports. See `test/regex/difftest/README.md` for the corpus format and how cases that depend on the
Unicode data version or on newer syntax are handled.

The test requires Node.js 26 or newer (it can be changed with `-DNODE_MIN_VERSION=<version>`); an
older `node` is treated like a missing one, so the test is not built at all.

```sh
$ ctest -R regex_difftest --output-on-failure
```

[irx](https://github.com/robertmorelli/irx) can also drive the engine directly: it does not compare
engines with each other but derives, from a model of ECMAScript, patterns that must fully match one
subject and must not fully match another, so a disagreement is a bug even when every engine shares
it. `tools/irx/arsh_host.cpp` is the protocol host it talks to, built as `arsh_host` by the normal
build. It links the same engine as the `Regex` builtin, and the target definition in
`tools/irx/target.toml` enables the full-match, span, capture, offset and global checks. See
`tools/irx/README.md` for how to run a campaign.

```sh
$ build/tools/irx/arsh_host interp < /dev/null   # speak the protocol on stdin/stdout
```
