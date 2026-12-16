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

- **Numbers only.** Every value is a C `double`. String literals in double
  quotes exist only in `PRINT` and as the `INPUT` prompt; there are no string
  variables, string expressions, or arrays. A string has no escape sequences
  and cannot contain `"`.
- **Numeric literals** follow C `strtod`: `12`, `3.5`, `.5`, `1e3`, `1e-2`.
  Hexadecimal such as `0x1F` is also accepted.
- **Identifiers** start with a letter or underscore, followed by letters,
  digits, or underscores. Variable and function names are case-sensitive: `x`
  and `X` are different variables, and the built-in functions are lowercase.
- **Keywords** (`PRINT`, `INPUT`, `REM`, `IF`, `THEN`, `FOR`, `TO`, `STEP`,
  `NEXT`, `GOTO`, `GOSUB`, `RETURN`, `END`, and the commands) are case-insensitive. A keyword
  must be followed by a space or the end of the line. `PRINT(1)` is read as a
  call to a function named `PRINT`.
- **Variables** are created by assignment. Reading one that was never assigned
  is the error `undefined variable 'name'`. A variable holding NaN also reads
  as undefined.

## Expressions

| Precedence | Operators |
| --- | --- |
| Highest | `( )`, function calls, unary `+` and `-` |
| | `*`, `/` |
| Lowest | `+`, `-` |

Binary operators are left-associative. There is no power operator (use
`pow(a, b)`), no `MOD`, and no logical operators. Division by zero, including
`0 / 0`, is the error `division by zero`.

Parentheses, unary signs, function calls, and `IF ... THEN` statements can
nest up to `G2BASIC_MAX_NESTING` levels in one line: 32 in a standalone build,
8 by default when embedded, and whatever the host configures (4 on HomeCore's
8 KB board). Sibling groups do not add up: `((1)) + ((2))` nests two levels.

Function calls take up to 8 arguments: `name(arg, ...)`. The interpreter
checks the argument count. See [built-in functions](#built-in-functions).

## Statements

| Statement | Behavior |
| --- | --- |
| `name = expr` | Assigns a variable (there is no `LET`). |
| `expr` | Evaluates an expression. |
| `PRINT item, ...` | Prints numbers and string literals; see [printing](#printing). |
| `INPUT ["prompt";] v, ...` | Reads numbers typed by the user into variables; see [input](#input). |
| `REM text` | Comment. Everything after `REM` to the end of the line is ignored, including `:`. |
| `GOTO n` | Continues at line `n`. |
| `GOSUB n` | Saves the next line as the return point and continues at line `n`. |
| `RETURN` | Continues at the most recent `GOSUB` return point. |
| `IF a op b THEN n` | If the comparison is true, continues at line `n`. |
| `IF a op b THEN statement` | If the comparison is true, runs one statement. It can be another `IF`. |
| `FOR v = a TO b [STEP s]` | Starts a loop; see below. |
| `NEXT v` | Ends the innermost loop's body; `v` must name its variable. |
| `END` | Stops the program. |

`IF` compares two expressions with `=`, `<>`, `<`, `>`, `<=`, or `>=`.
Comparisons exist only in `IF`; they are not values. When the comparison is
false, the rest of the line is skipped, including statements after `:`. When it
is true, the `THEN` statement runs and execution continues with the statements
after it:

```basic
10 IF X > 9 THEN PRINT "big": X = 9
```

### Printing

`PRINT` takes numbers (any expression) and string literals, separated by `,` or
`;`. A comma prints one space; a semicolon prints nothing. `PRINT` ends with a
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

The user types the numbers separated by commas. Numbers follow the same rules
as numeric literals; NaN is rejected. With too few, too many, or invalid
values, `INPUT` prints `?Redo from start` and asks again. At most 8 variables
fit in one `INPUT`, and a typed line can be up to 127 characters by default.
`INPUT` works only when the host provides a line reader; see
[embedding](embedding.md#input-and-break).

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
| `min(...)`, `max(...)` | 0 to 8 | Smallest or largest argument; 0 with no arguments |

`min` and `max` are always available. The others require
`G2BASIC_ENABLE_MATH_FUNCTIONS`. Without libm, they use approximations with
the limits described in [development](development.md#approximate-math).

## Not supported

String variables and string expressions, `LET`, arrays (`DIM`), `ELSE`,
`AND`/`OR`/`NOT`, `^`, `MOD`, `ON ... GOTO`, `STOP`/`CONT`, `'` comments, and
saving or loading programs.

## Error messages

Immediate statements return these messages to the host; during `RUN` they are
printed as `Error in line N: message`.

| Message | Cause |
| --- | --- |
| `expected number` | A value was expected, including after an operator or for a string literal outside `PRINT` and `INPUT`. |
| `expected ',' or ';' in PRINT` | Text after a `PRINT` item that is not `,`, `;`, or the end of the statement, as in `PRINT 1 2` or `PRINT 2 ^ 3`. |
| `unterminated string` | A string literal has no closing `"`. |
| `INPUT not supported by host` | The host did not set a line reader. |
| `expected variable name after INPUT`, `expected ';' or ',' after INPUT prompt` | Malformed `INPUT`. |
| `too many INPUT variables` | More than 8 variables in one `INPUT`. |
| `input interrupted` | The host's line reader failed, for example on Ctrl-C or end of input. |
| `out of memory` | Storing a line, creating a variable, or running a statement needed memory that was not available. |
| `line N not found` | `GOTO`, `GOSUB`, `THEN`, or `RETURN` targets a missing line. |
| `undefined variable 'name'` | The variable was never assigned, or holds NaN. |
| `unknown function 'name'` | No function with that exact name is registered. |
| `function 'name' expects N arguments, got M` | Wrong argument count. |
| `too many function arguments` | More than 8 arguments. |
| `expression too deeply nested` | More than `G2BASIC_MAX_NESTING` nested parentheses, unary signs, function calls, or `IF ... THEN` statements. |
| `division by zero` | The divisor is zero. |
| `expected '('` / `expected ')'` | Unbalanced parentheses or a malformed call. |
| `Unexpected characters at end` | Extra text after a complete statement, such as `x = 2 ^ 3`. |
| `expected comparison operator` | `IF` without `=`, `<>`, `<`, `>`, `<=`, or `>=`. |
| `expected THEN after IF condition` | `IF` without `THEN`. |
| `GOTO requires a line number`, `GOSUB requires a line number` | The target is not a number. |
| `invalid GOTO line number`, and similar | The target is outside 0 to 65535. |
| `NEXT without matching FOR` | No active loop. |
| `NEXT variable doesn't match FOR variable` | `NEXT` names a different variable than the innermost loop. |
| `RETURN without matching GOSUB` | No active subroutine call. |

A `PRINT` that fails partway has already printed the values and separators
before the error. The error message follows on the same line.
