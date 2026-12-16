# Language reference

G2Basic runs a small, numbers-only BASIC. This page describes what the current
implementation accepts. Host integration is covered in [embedding](embedding.md).

## Lines

Each input line is handled in one of three ways:

| Input | Effect |
| --- | --- |
| `LIST`, `RUN`, or `NEW` | Runs the command. Text after the command word is ignored. |
| Line number, then a statement | Stores the statement, replacing any line with that number. |
| Line number alone | Deletes that line. |
| Anything else | Runs the line immediately. |

Line numbers range from 0 to 65535. Stored text is kept as typed and is not
checked until it runs.

A line can hold several statements separated by `:`, as in
`10 A = 1: B = 2: PRINT A + B`. They run left to right. A `:` inside a string
literal does not separate statements, and `REM` runs to the end of the line.
Empty statements, such as a trailing `:`, are skipped.

An immediate line can use every statement, including loops and subroutines
within the line: `FOR I = 1 TO 3: PRINT I: NEXT I` works. `GOTO n` or `GOSUB n`
in an immediate line runs the stored program from line `n`, keeping the
variables and the FOR and GOSUB stacks, like `RUN` started at that line.

An immediate line starting with a digit is read as a line number, so `2 + 3`
stores line 2 as `+ 3`. Use `PRINT 2 + 3` or `(2 + 3)` for an immediate
calculation.

## Values and names

- **Two types.** A number is a C `double`. A string is up to 255 bytes of
  text; see [strings](#strings). A name ending in `$`, such as `A$`, holds a
  string, and every other name holds a number: `A` and `A$` are different
  variables. Using one type where the other is needed is the error
  `type mismatch`.
- **String literals** are written in double quotes: `"Hello"`. They have no
  escape sequences and cannot contain `"`; use `CHR$(34)` for a quote.
- **Numeric literals** follow C `strtod`: `12`, `3.5`, `.5`, `1e3`, `1e-2`.
  Hexadecimal such as `0x1F` is also accepted.
- **Identifiers** start with a letter or underscore, followed by letters,
  digits, or underscores. Variable and function names are case-sensitive: `x`
  and `X` are different variables. The built-in math functions are lowercase;
  the string functions accept any letter case.
- **Keywords** (`PRINT`, `INPUT`, `REM`, `DIM`, `IF`, `THEN`, `ELSE`,
  `FOR`, `TO`, `STEP`, `NEXT`, `GOTO`, `GOSUB`, `RETURN`, `END`, and the
  commands) are case-insensitive. A statement keyword must be followed by a
  space or the end of the line. `PRINT(1)` is read as a call to a function
  named `PRINT`.
- **Reserved words.** The operator words `AND`, `OR`, `NOT`, and `MOD`, and
  `ELSE`, cannot be used as variable or function names in any letter case; the
  error is `reserved word 'AND'`. Longer names that start with them, such as
  `ORDER` or `ELSEWHERE`, are fine.
- **Variables** are created by assignment. Reading one that was never assigned
  is the error `undefined variable 'name'`. A variable holding NaN also reads
  as undefined.

## Expressions

| Precedence | Operators |
| --- | --- |
| Highest | `( )`, function calls |
| | `^` (power, right-associative) |
| | unary `+` and `-` |
| | `*`, `/`, `MOD` |
| | `+`, `-` |
| | `=`, `<>`, `<`, `>`, `<=`, `>=` |
| | `NOT` |
| | `AND` |
| Lowest | `OR` |

Binary operators are left-associative except `^`. Operator words are
case-insensitive. Because `^` binds tighter than a unary sign, `-2 ^ 2` is -4,
while `2 ^ -1` is 0.5.

- **Division and `MOD`.** Division by zero, including `0 / 0` and `x MOD 0`, is
  the error `division by zero`. `a MOD b` is the remainder of `a / b` with the
  quotient truncated toward zero, so it has the sign of `a`: `-7 MOD 3` is -1,
  and `5.5 MOD 2` is 1.5. The result is exact for all finite operands, also
  for large ones such as `1e17 MOD 7`.
- **Powers.** An integer exponent is computed by repeated multiplication, so
  `2 ^ 10` is exactly 1024, `10 ^ -2` is 0.01, and no math functions are
  needed. Very large exponents give `inf`, 0, or 1 as expected. `0 ^ 0` is 1,
  and 0 raised to any negative power is `division by zero`. Any other exponent
  calls the `pow` function; without one the error is
  `fractional powers need pow()`.
- **Comparisons** are values: 1 when true, 0 when false. `PRINT 2 > 1` prints
  1, and `x = a = b` stores whether `a` equals `b`. Chained comparisons work
  left to right: `3 < 2 < 1` is `(3 < 2) < 1`, which is 1.
- **`AND`, `OR`, and `NOT`** are logical, not bitwise: any nonzero value is
  true, and the result is 1 or 0. Both sides are always evaluated. This differs
  from Microsoft BASIC, where true is -1 and these operators work on bits.
  `NOT` applies to everything after it up to the next `AND` or `OR`, also in
  the middle of an expression: `2 * NOT 0 + 1` is `2 * NOT (0 + 1)`, which is
  0.

Parentheses, unary signs, `^`, `NOT`, function calls, and `IF` branches can
nest up to `G2BASIC_MAX_NESTING` levels in one line: 32 in a standalone build,
8 by default when embedded, and whatever the host configures (4 on HomeCore's
8 KB board). Sibling groups do not add up: `((1)) + ((2))` nests two levels.

Function calls take up to 8 arguments: `name(arg, ...)`. The interpreter
checks the argument count. See [built-in functions](#built-in-functions).

## Statements

| Statement | Behavior |
| --- | --- |
| `name = expr` | Assigns a number variable (there is no `LET`). |
| `name$ = string` | Assigns a string variable. |
| `DIM a(n)[, b$(n, m) ...]` | Creates arrays; see [arrays](#arrays). |
| `a(i) = expr`, `a$(i, j) = string` | Assigns an array element. |
| `expr` | Evaluates an expression. |
| `PRINT item, ...` | Prints numbers and strings; see [printing](#printing). |
| `INPUT ["prompt";] v, ...` | Reads numbers and strings typed by the user into variables; see [input](#input). |
| `REM text` | Comment. Everything after `REM` to the end of the line is ignored, including `:`. |
| `GOTO n` | Continues at line `n`. |
| `GOSUB n` | Saves the next line as the return point and continues at line `n`. |
| `RETURN` | Continues at the most recent `GOSUB` return point. |
| `IF expr THEN n` | If `expr` is nonzero, continues at line `n`. |
| `IF expr THEN statement` | If `expr` is nonzero, runs one statement. It can be another `IF`. |
| `IF expr THEN a ELSE b` | Runs `a` if `expr` is nonzero, otherwise `b`. Each branch is a line number or one statement. |
| `FOR v = a TO b [STEP s]` | Starts a loop; see below. |
| `NEXT v` | Ends the innermost loop's body; `v` must name its variable. |
| `END` | Stops the program. |

The condition of `IF` is any expression; nonzero is true. Without `ELSE`, a
false condition skips the rest of the line, including statements after `:`. A
true one runs the `THEN` branch and continues with the statements after it:

```basic
10 IF X > 9 AND X < 100 THEN PRINT "two digits": X = 9
```

With `ELSE`, exactly one branch runs. A true condition runs the `THEN` branch
and skips the rest of the line; a false one runs the `ELSE` branch and
continues with the statements after it. This matches Microsoft BASIC, where the
statements after `ELSE` belong to the `ELSE` branch:

```basic
10 IF N = 0 THEN PRINT "zero" ELSE PRINT "nonzero": N = 0
20 IF A THEN IF B THEN 100 ELSE 200 ELSE 300
```

`ELSE` belongs to the nearest `IF` without one, so line 20 jumps to 100 when
both `A` and `B` are true, to 200 when only `A` is, and to 300 otherwise. The
whole `IF ... THEN ... ELSE ...` must be one statement: a `:` between `THEN`
and `ELSE` ends the `IF` early. A `REM` in the `THEN` branch turns the rest of
the line into a comment, `ELSE` included. The branch that does not run is not
checked, so a mistake in it shows only when it runs. `GOSUB` and `FOR` in a
`THEN` branch that has an `ELSE` resume on the next line, because the rest of
the line belongs to `ELSE`.

### Printing

`PRINT` takes number and string expressions, separated by `,` or `;`. A
comma prints one space; a semicolon prints nothing. `PRINT` ends with a
newline unless the statement ends with a separator, which keeps the cursor on
the same line for the next `PRINT` or `INPUT`:

```basic
10 PRINT "A = "; 6 * 7      : REM A = 42
20 PRINT 1, 2; 3            : REM 1 23
30 PRINT "no newline";
40 PRINT "!"                : REM continues the line above
```

`PRINT` alone prints an empty line.

Numbers print with up to 15 significant digits (`0.333333333333333`, `1e+16`,
`inf`). NaN prints as `nan` or `-nan`, depending on the C library. A host can
replace the formatter; see [embedding](embedding.md#output).

### Loops

`FOR` sets the variable to the start value. The body is every statement after
`FOR` up to `NEXT`, on the same line or on later lines. `NEXT` adds the step
(default 1). With a positive step the loop repeats while the variable is at
most the end value. With a zero or negative step it repeats while the variable
is at least the end value. The body always runs at least once.

```basic
10 FOR I = 10 TO 1 STEP -3
20 PRINT I
30 NEXT I
```

This prints 10, 7, 4, and 1. After a loop finishes, the variable keeps its last
value in range. `STEP 0` makes a loop end after one pass when the start is
below the end, and repeat forever otherwise.

### Subroutines

```basic
10 GOSUB 100
20 PRINT 2
30 END
100 PRINT 1
110 RETURN
```

This prints 1, then 2. `RETURN` continues with the statement after `GOSUB`,
on the same line if there is one: `10 GOSUB 100: PRINT 2` works. If `GOSUB` is
the last statement of the program, `RETURN` ends it. `GOTO`, `GOSUB`, and
`THEN` targets range from 0 to 65535.

### Input

`INPUT` prints a prompt, waits for a line from the host, and assigns the numbers
on it to the listed variables, in order:

```basic
10 INPUT "Width"; W         : REM prints "Width? "
20 INPUT "X, Y: ", X, Y     : REM a comma prints the prompt without "? "
30 INPUT Z                  : REM prints "? "
```

The user types the values separated by commas. Numbers follow the same rules
as numeric literals; NaN is rejected. A string variable (`INPUT N$`) takes the
text up to the next comma, without leading and trailing spaces; put it in
double quotes to keep spaces or include commas: `"Smith, John"`. A string
value longer than 255 bytes also makes `INPUT` ask again; that can only happen
when the host's line buffer is larger than the default. With too few, too many, or invalid
values, `INPUT` prints `?Redo from start` and asks again. At most 8 variables
fit in one `INPUT`, and a typed line can be up to 127 characters by default.
`INPUT` works only when the host provides a line reader; see
[embedding](embedding.md#input-and-break).

## Strings

String expressions are built from literals, string variables, string
functions, and `+`, which joins two strings:

```basic
10 NAME$ = "World"
20 GREETING$ = "Hello, " + NAME$ + "!"
30 PRINT GREETING$; " has"; LEN(GREETING$); " characters"
```

- A string is at most 255 bytes (`G2BASIC_MAX_STRING_LENGTH` when the library
  is compiled). Building a longer one is the error `string too long`. A
  literal printed on its own by `PRINT` is not limited.
- A string variable that was never assigned is `undefined variable 'A$'`, like
  a number variable. The empty string `""` is a value like any other.
- Comparisons work on strings and give a number: `A$ = "yes"`, `A$ <> B$`,
  `A$ < B$`. Strings compare byte by byte, so `"B" < "a"` and `"ab" < "abc"`.
  Both sides must be strings.
- Characters are bytes. `LEN`, `MID$`, and the other functions count bytes, so
  a UTF-8 character outside ASCII counts as two or more.
- Whether an expression is a string or a number is decided from its text
  before it runs: a string literal or a `$` name first, and no comparison,
  `AND`, `OR`, or `NOT` at its level. `("a" = B$) + 1` is therefore a number,
  and every part of an expression, custom function calls included, is
  evaluated exactly once.

| Function | Result |
| --- | --- |
| `LEN(s$)` | Length in bytes |
| `LEFT$(s$, n)` | First `n` bytes (all of `s$` if it is shorter) |
| `RIGHT$(s$, n)` | Last `n` bytes |
| `MID$(s$, start[, n])` | `n` bytes from position `start`, counted from 1; to the end without `n`. Past the end gives `""` |
| `INSTR(s$, find$)` | Position of the first `find$` in `s$`, counted from 1, or 0 |
| `ASC(s$)` | Code of the first byte, 0 to 255 |
| `CHR$(n)` | One byte with code `n`, from 1 to 255 |
| `VAL(s$)` | The number at the start of `s$`, after optional spaces and a sign, read like a numeric literal; 0 if there is none, also for words such as `inf` |
| `STR$(x)` | `x` formatted like `PRINT` does by default, without spaces |
| `INKEY$` | The key pressed since the last check, or `""`; it does not wait. Written without parentheses. Needs a key reader from the host |

String function names are case-insensitive (`left$` works), and they cannot
be assigned, read by `INPUT`, or created by `DIM`: `INKEY$ = "x"` is
`reserved word 'INKEY$'`. Counts and
positions are truncated toward zero to whole numbers, so `LEFT$(s$, 0.9)` is
`""`; a count below 0 or NaN, a start below 1, `CHR$` outside 1 to 255, and `ASC("")` are the error
`invalid argument`. A number variable may be called `LEN`, but `LEN`, `ASC`,
`VAL`, `INSTR`, and `RND` cannot be registered as custom functions or used as
array names.

## Arrays

`DIM` creates an array of numbers, or of strings when the name ends in `$`,
with one to three subscripts. Each subscript runs from 0 to the given
highest index, and every element starts as 0 or `""`:

```basic
10 DIM SCORE(9), NAME$(9), BOARD(7, 7)
20 SCORE(0) = 100: NAME$(0) = "Ann": BOARD(3, 4) = 1
30 FOR I = 0 TO 9: PRINT NAME$(I); SCORE(I): NEXT I
```

- An array must be created with `DIM` before use; reading or assigning an
  element of an unknown array is `unknown function 'A'` or
  `array 'A' not dimensioned`. There is no automatic `DIM` as in Microsoft
  BASIC, so a misspelled function name still fails instead of reading an
  empty array.
- `DIM` on an existing array replaces it with a new, cleared one, so a
  program that starts with `DIM` can be run again.
- Subscripts are expressions, truncated toward zero. A subscript below 0 or
  above the highest index is `subscript out of range`; the wrong number of
  subscripts is `wrong number of subscripts`. A negative highest index in
  `DIM` is also `subscript out of range`.
- An array may have at most 1,000,000 elements (`G2BASIC_MAX_ARRAY_ELEMENTS`
  when the library is compiled); more is `array too large`. Each number
  element takes 8 bytes, and each string element a pointer plus its text.
- Arrays, variables, and functions have separate names: `A`, `A$`, `A(1)`,
  and `A$(1)` can all exist at once. A name that is a function cannot be an
  array: `DIM sqrt(3)` is `'sqrt' is a function`. Arrays are kept between
  runs, like variables, and `INPUT` can read into elements: `INPUT A(I)`.

## Commands

| Command | Effect |
| --- | --- |
| `LIST` | Prints the stored lines in order as `number text`. |
| `RUN` | Runs the stored program from its lowest line. Variables are kept between runs; loop and subroutine state is cleared. |
| `NEW` | Deletes the stored program. Variables are kept. |

A runtime error stops `RUN` and prints `Error in line N: message`, where N is
the line that failed. A jump to a missing line reports `line M not found` the
same way. A host can stop a running program, typically on Ctrl-C; it then
prints `Break in line N` (`Break` for an immediate line).

## Built-in functions

The build configuration selects which functions exist; see
[development](development.md#build-options).

| Function | Arguments | Result |
| --- | --- | --- |
| `sin(x)`, `cos(x)`, `tan(x)` | 1 | Trigonometry in radians |
| `sqrt(x)` | 1 | Square root; NaN for negative `x` |
| `abs(x)` | 1 | Absolute value |
| `pow(x, y)` | 2 | `x` to the power `y` |
| `log(x)`, `log10(x)` | 1 | Natural and base-10 logarithm; NaN for `x <= 0` |
| `exp(x)` | 1 | `e` to the power `x` |
| `floor(x)`, `ceil(x)` | 1 | Round down or up |
| `RND(x)` | 1 | Pseudo-random number from 0 to below 1; see below |
| `min(...)`, `max(...)` | 0 to 8 | Smallest or largest argument; 0 with no arguments |

`RND(x)` gives a pseudo-random number from 0 up to but not including 1 when
`x` is positive, the previous number again when `x` is 0, and a number from a
new sequence seeded by `x` when `x` is negative, so `RND(-7)` always starts the
same sequence. `RND(0)` is 0 before the first number of a sequence, and
`RND` of NaN is `invalid argument`. The host seeds the generator; without
that, every start of the interpreter gives the same numbers. `RND` needs its
parentheses (a plain `RND` is a variable), works in every build without libm,
and its name is case-insensitive.

```basic
10 D = RND(1) * 6: D = D - D MOD 1 + 1: PRINT "You rolled"; D
```

`RND`, `min`, and `max` are always available. The others require
`G2BASIC_ENABLE_MATH_FUNCTIONS`. Without libm, they use approximations with
the limits described in [development](development.md#approximate-math).

## Not supported

`LET`, automatic `DIM`, `ON ... GOTO`, `STOP`/`CONT`, and `'` comments.
Saving and loading programs is up to the host; see
[embedding](embedding.md#saving-programs-keys-and-random-numbers).

## Error messages

Immediate statements return these messages to the host; during `RUN` they are
printed as `Error in line N: message`.

| Message | Cause |
| --- | --- |
| `expected number` | A value was expected, including after an operator or for a string literal outside `PRINT` and `INPUT`. |
| `expected ',' or ';' in PRINT` | Text after a `PRINT` item that is not `,`, `;`, or the end of the statement, as in `PRINT 1 2` or `PRINT 1 x`. |
| `unterminated string` | A string literal has no closing `"`. |
| `INPUT not supported by host` | The host did not set a line reader. |
| `expected variable name after INPUT`, `expected ';' or ',' after INPUT prompt` | Malformed `INPUT`. |
| `too many INPUT variables` | More than 8 variables in one `INPUT`. |
| `input interrupted` | The host's line reader failed, for example on Ctrl-C or end of input. |
| `reserved word 'AND'` | `AND`, `OR`, `NOT`, `MOD`, or `ELSE` used as a name. |
| `fractional powers need pow()` | `^` with a non-integer exponent when no `pow` function is registered. |
| `array 'A' not dimensioned` | Assigning to, or reading with `INPUT` into, an element of an array that `DIM` did not create. |
| `subscript out of range`, `wrong number of subscripts`, `too many subscripts` | A bad subscript; see [arrays](#arrays). |
| `array too large` | `DIM` with more than 1,000,000 elements. |
| `expected array name after DIM`, `'name' is a function` | Malformed `DIM`. |
| `type mismatch` | A string where a number is needed, or the other way round. |
| `string too long` | A string longer than 255 bytes. |
| `invalid argument` | A string function got a count, position, or code outside its range. |
| `out of memory` | Storing a line, creating a variable, or running a statement needed memory that was not available. |
| `line N not found` | `GOTO`, `GOSUB`, `THEN`, or `RETURN` targets a missing line. |
| `undefined variable 'name'` | The variable was never assigned, or holds NaN. |
| `unknown function 'name'` | No function with that exact name is registered. |
| `function 'name' expects N arguments, got M` | Wrong argument count. |
| `too many function arguments` | More than 8 arguments. |
| `expression too deeply nested` | More than `G2BASIC_MAX_NESTING` nested parentheses, unary signs, `^`, `NOT`, function calls, or `IF` branches. |
| `division by zero` | The divisor is zero. |
| `expected '('` / `expected ')'` | Unbalanced parentheses or a malformed call. |
| `Unexpected characters at end` | Extra text after a complete statement, such as `x = 2 3`. |
| `expected THEN after IF condition` | `IF` without `THEN`. |
| `GOTO requires a line number`, `GOSUB requires a line number` | The target is not a number. |
| `invalid GOTO line number`, and similar | The target is outside 0 to 65535. |
| `NEXT without matching FOR` | No active loop. |
| `NEXT variable doesn't match FOR variable` | `NEXT` names a different variable than the innermost loop. |
| `RETURN without matching GOSUB` | No active subroutine call. |

A `PRINT` that fails partway has already printed the values and separators
before the error. The error message follows on the same line.
