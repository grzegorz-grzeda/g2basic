# Changelog

All notable changes to G2Basic are recorded here. The format is based on
[Keep a Changelog 1.1.0](https://keepachangelog.com/en/1.1.0/), and versions
follow [Semantic Versioning 2.0.0](https://semver.org/spec/v2.0.0.html) as
described in [versioning](docs/versioning.md).

## [0.8.0] - 2026-12-16

### Added
- `g2basic_list()` passes every program line to a host callback, for saving
  programs. The interactive example uses it for `SAVE "file"` and
  `LOAD "file"`.
- `RND(x)`, a deterministic pseudo-random generator without libm, seeded by
  the host with `g2basic_set_random_seed()` or by `RND` of a negative number.
- `INKEY$`, the key pressed since the last check, through a non-blocking key
  reader set with `g2basic_set_key_reader()`.

### Changed
- **Breaking:** `RND` is built-in, so `g2basic_register_function()` and `DIM`
  reject it in any letter case.
- **Breaking:** String function names, such as `INKEY$` and `LEFT$`, can no
  longer be assigned or read by `INPUT` (`reserved word 'INKEY$'`), and
  reading `INKEY$` calls the key reader instead of reading a variable.

## [0.7.0] - 2026-12-16

### Added
- `DIM` creates number and string arrays with up to three subscripts, each
  from 0 to the given highest index. Elements can be read, assigned, and read
  by `INPUT`. `DIM` on an existing array replaces it.
- Arrays are limited to `G2BASIC_MAX_ARRAY_ELEMENTS` (1,000,000) elements.

### Changed
- **Breaking:** `DIM` is a statement keyword, so a line starting with a
  variable named `DIM` is now a `DIM` statement.

## [0.6.0] - 2026-12-16

### Added
- String variables (`A$`), string expressions joined with `+`, and string
  comparisons, which give 1 or 0. Strings hold up to 255 bytes
  (`G2BASIC_MAX_STRING_LENGTH`).
- String functions `LEN`, `LEFT$`, `RIGHT$`, `MID$`, `INSTR`, `ASC`, `CHR$`,
  `VAL`, and `STR$`, with case-insensitive names.
- `PRINT` prints any string expression, and `INPUT` reads string variables;
  a quoted value may contain commas.

### Changed
- **Breaking:** `LEN`, `ASC`, `VAL`, and `INSTR` are built-in, so
  `g2basic_register_function()` rejects these names in any letter case, and a
  call such as `LEN(x)` no longer reaches a custom function.
- Using a string where a number is needed fails with `type mismatch` instead
  of `expected number`.

## [0.5.0] - 2026-12-16

### Added
- `^` (power, right-associative), `MOD`, and the logical operators `AND`, `OR`,
  and `NOT`. Integer powers need no math functions.
- Comparisons are expressions with the value 1 or 0, usable anywhere:
  `PRINT 2 > 1`, `x = a = b`.
- `IF expr THEN a ELSE b`, where each branch is a line number or a statement.

### Changed
- **Breaking:** `AND`, `OR`, `NOT`, `MOD`, and `ELSE` are reserved and can no
  longer be variable or function names (`reserved word 'AND'`).
- **Breaking:** `PRINT` items may contain comparisons, so `PRINT 1 = 1` prints
  1 instead of failing.
- The condition of `IF` can be any expression; `IF X THEN` no longer fails with
  `expected comparison operator`.

## [0.4.2] - 2026-12-16

### Added
- `G2BASIC_STRICT_WARNINGS` CMake option, on in standalone builds and off when
  embedded. It compiles the library, example, and tests with
  `-Wall -Wextra -Wpedantic -Werror`. Previously these flags reached only the
  example, and an embedding host's build is unchanged.

### Fixed
- `.clang-format` is a valid configuration (80 columns, newline at end of
  file); CI checks formatting and builds with Clang as well as GCC.

## [0.4.1] - 2026-12-16

### Fixed
- Text after a `PRINT` item that is not `,`, `;`, or the end of the statement,
  as in `PRINT 1 2` or `PRINT 2 ^ 3`, fails with `expected ',' or ';' in PRINT`
  right after the items printed so far. It used to print a newline first and
  then fail with `Unexpected characters at end`, so the error appeared on a
  line of its own after complete-looking output.

## [0.4.0] - 2026-12-16

### Changed
- **Breaking:** `g2basic_parse()` returns -2 when a running program stops on a
  runtime error or a break, for `RUN` and for an immediate line that jumps into
  the program, and when a break stops an immediate line. It returned 3 (`RUN`)
  or 0 (immediate line), so hosts could not tell that the program failed. -2
  does not set `error`: a host that prints `error` for every negative return
  value must check for -1 instead.
- A program stopped by an error or a break leaves no FOR loops or GOSUB
  returns behind, so a later `RETURN` at the prompt fails with
  `RETURN without matching GOSUB` instead of jumping back into it.
- **Breaking:** `g2basic_register_function()` rejects a `NULL` name or
  function, a name that is not a valid identifier, and an argument count
  outside -1 to 8, returning -1. Such functions were registered before but
  could not be called correctly.

### Fixed
- A line number outside 0 to 65535 sets the error `line number out of range`.
- `g2basic_parse()` accepts `NULL` for `result` and `error`, and fails with
  `no input` for a `NULL` line, instead of crashing.

## [0.3.1] - 2026-12-16

### Fixed
- Replacing a program line when memory runs out keeps the old line;
  previously it was deleted. Storing a line that does not fit now fails with
  `out of memory` (return value -1) instead of reporting success.
- Assignments, `FOR`, and `INPUT` fail with `out of memory` when a new variable
  cannot be allocated, instead of silently leaving it undefined. A failed
  `INPUT` assigns none of its variables.

### Changed
- Every allocation failure reports `out of memory`; the previous messages,
  such as `memory allocation failed for FOR loop`, are gone.

## [0.3.0] - 2026-12-16

### Changed
- **Breaking:** `min()` and `max()` without arguments return 0 with every math
  backend. The libm and approximation backends returned NaN, so the result
  depended on the build configuration; embedded builds without math functions
  already returned 0.

## [0.2.0] - 2026-12-16

### Added
- Several statements per line, separated by `:`. Jumps now target a statement
  within a line, so `FOR`/`NEXT` and `GOSUB`/`RETURN` work inside one line,
  also in immediate mode.
- String literals in `PRINT`, and `;` as a separator that prints nothing. A
  trailing `,` or `;` suppresses the newline.
- `INPUT ["prompt";|,] var, ...` reading numbers through a host line reader set
  with `g2basic_set_input()`. Invalid input prints `?Redo from start`.
- `REM` comments.
- `g2basic_set_break_check()`: a host callback checked before every statement
  that stops a running program with `Break in line N`, for example on Ctrl-C.
- The interactive example supports `INPUT` and stops programs on Ctrl-C.
- `tests/check_terminal.py`, run in the Linux CI workflow.

### Changed
- **Breaking:** `INPUT` and `REM` are keywords, so they can no longer be used
  as variable names.
- **Breaking:** A trailing `,` in `PRINT` now prints a space and keeps the line
  open instead of printing a newline.
- **Breaking:** An `IF` whose condition is false now also skips the statements
  after `:` on its line.
- **Breaking:** A jump to a missing line is reported as
  `Error in line N: line M not found` instead of `Error: line M not found`.
- **Breaking:** An immediate `GOTO n` or `GOSUB n` now runs the stored program
  from line `n` instead of doing nothing.
- An empty immediate line now succeeds instead of failing with
  `expected number`.

### Fixed
- A `PRINT` whose expression fails reports the error through the output
  callback (`Error in line N: ...` or the immediate error) instead of writing
  `!` to `stdout` with `printf`.
- `g2basic.c` compiles without warnings under `-Wall -Wextra -Wpedantic`.

## [0.1.1] - 2026-09-29

### Fixed
- Deeply nested expressions no longer overflow the C stack. Nesting of
  parentheses, unary signs, function calls, and `IF ... THEN` statements is
  limited per line, and deeper lines fail with `expression too deeply nested`.
  Previously each level recursed without bound, so a single long line could
  corrupt memory on a microcontroller.

### Added
- `G2BASIC_MAX_NESTING` CMake option for that limit: 32 in a standalone build,
  8 by default when embedded.
- `tests/check_nesting.py`, run in the Linux CI workflow.

## [0.1.0] - Baseline

Baseline for this changelog, when the versioning policy was adopted. Earlier
changes are recorded only in the git history. This version provides:

- Line-numbered programs with `LIST`, `RUN`, and `NEW`, and immediate
  statements.
- Assignments, arithmetic expressions, `PRINT`, `IF ... THEN`, `FOR ... NEXT`
  with `STEP`, `GOTO`, `GOSUB` and `RETURN`, and `END`.
- Custom C functions, and built-in math functions backed by libm,
  approximations, or omitted, selected by CMake options.
- Host output callbacks for text and numbers.
