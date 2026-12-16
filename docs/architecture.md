# Architecture

G2Basic is a line-oriented tree-less interpreter: it parses and executes each
statement directly from its source text, every time the statement runs. There
is no tokenizer, bytecode, or syntax tree.

## Source layout

| Path | Responsibility |
| --- | --- |
| `src/g2basic.h` | Public API |
| `src/g2basic.c` | Line handling, program store, parser and evaluator, statements, runtime state |
| `src/g2basic_math.h` | Internal hook that registers the built-in functions |
| `src/g2basic_math.c` | Built-ins using libm |
| `src/g2basic_math_crude.c` | Built-ins using approximations, without libm |
| `src/g2basic_math_none.c` | Only `min` and `max` |
| `examples/interactive/` | Standard-input REPL used for manual and CI testing |
| `tests/check_math.py` | Accuracy and linkage checks for both math backends |
| `tests/check_nesting.py` | Nesting-limit checks through the interactive example |
| `tests/check_terminal.py` | Strings, `:`, `REM`, `INPUT`, errors, and break through the interactive example |
| `tests/test_g2basic.c` | Unit tests of the API and language, including allocation failures |
| `tests/make_badges.py` | Runs CTest and gcov and writes the README's test and coverage badges |
| `docs/` | Guides and the Doxygen main page, theme, and header |

CMake compiles `g2basic.c` and exactly one backend into the `g2basic` library.
The backend is chosen at configure time, not with preprocessor definitions.

## Processing a line

`g2basic_parse()` classifies each input line:

1. **Commands.** `LIST`, `RUN`, and `NEW` are matched case-insensitively as the
   first word and handled directly.
2. **Program lines.** A leading number is parsed with `strtol`. The rest of the
   line is copied into the program store, or the numbered line is deleted.
3. **Immediate lines.** Anything else runs through the same executor as `RUN`,
   as a temporary line with the internal number -3, so loops, subroutines,
   and jumps into the stored program work from the prompt.

The executor splits a line into statements at each `:` outside a string
literal (`REM` runs to the end of the line), copies one statement at a time into
a reusable heap buffer, and hands it to the statement parser, which is
recursive descent over that text:

```text
statement  := keyword-statement | assignment | expr
assignment := identifier '=' expr
expr       := and ('OR' and)*
and        := not ('AND' not)*
not        := 'NOT' not | relation
relation   := sum (('=' | '<>' | '<' | '>' | '<=' | '>=') sum)*
sum        := term (('+' | '-') term)*
term       := unary (('*' | '/' | 'MOD') unary)*
unary      := ('+' | '-') unary | power
power      := primary ['^' unary]
primary    := '(' expr ')' | identifier '(' args ')' | identifier | number
```

Keyword statements are dispatched from a table that pairs each keyword with
its parser function. Each parser evaluates as it parses: `PRINT` prints each
value as it is read, and `FOR` pushes its loop state immediately. Errors are
recorded as a message pointer in the parser state and unwind the recursion.

## Runtime state

All state is file-scope in `g2basic.c`, which is why there is one interpreter
per program.

| State | Structure | Notes |
| --- | --- | --- |
| Variables | Singly linked list of name and `double` | New names are inserted at the head. NaN marks "undefined". |
| Arrays | Singly linked list of name, bounds, and an element block | Created and replaced by `DIM`; string elements are heap copies, `NULL` meaning `""`. |
| String variables | Singly linked list of name (with `$`) and heap text | A `NULL` value marks "undefined"; `INPUT` creates such nodes before assigning. |
| Functions | Singly linked list of name, argument count, and C pointer | Duplicate names are rejected. |
| Program | Singly linked list sorted by line number | Each line holds a heap copy of its text. |
| FOR stack | Linked list of variable, bounds, step, and `FOR` position | Pushed by `FOR`, popped when `NEXT` finishes the loop. |
| GOSUB stack | Linked list of return positions | Each is a line number and a statement index in that line. |
| Jump target | Line number and statement index set by `GOTO`, `GOSUB`, `RETURN`, `IF ... THEN n`, `NEXT`, and `END` | Line -1 means none; -2 means stop. |
| Skip flag | Set by `IF` when its condition is false | The executor moves to the next line. |

Lookups are linear searches, so a program with many lines or variables slows
jumps and variable access proportionally.

## Running a program

`RUN` clears the FOR and GOSUB stacks, then hands the first program line to the
executor. Its position is a line and a statement index within that line.
Before each statement it calls the host's break check, if any, and stops with
`Break in line N` when it returns nonzero. After each statement it checks the
jump target: none moves to the next statement, -2 stops, and any other value
continues at that line and statement index, or reports `line N not found`. A
statement index past the end of a line continues with the next line, so
returning after the last statement of the program ends it.

Loops and subroutines are expressed with that jump target. `NEXT` jumps to the
statement after the recorded `FOR` while the loop continues. `GOSUB` records
the statement after itself, and `RETURN` jumps there. Statement positions are
found by scanning the line text again, so a jump costs time proportional to
the line length.

## Output

Output goes through the host's text callback. Formatted messages use a 512-byte
stack buffer and `vsnprintf`. PRINT formats numbers with `%.15g` unless the host
installed a number formatter.

## Memory

Every list node and string is allocated with `calloc` and freed when its line,
loop, or subroutine frame ends, or by `g2basic_init()`. There are no fixed
limits apart from 8 function arguments, the 0 to 65535 line-number range, and
64-byte buffers for formatted error messages. The parser's recursion depth is
bounded by `G2BASIC_MAX_NESTING`: `enter_nesting()` counts each parenthesis,
unary sign, `^`, `NOT`, function-call argument list, and `IF` branch, and fails
with
`expression too deeply nested` past the limit, so C stack use per line has a
fixed upper bound.

## Known issues

These are current behaviors, documented so hosts can plan for them:

- The no-math backend still registers `min` and `max`.
