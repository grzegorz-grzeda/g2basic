# Embedding

G2Basic is a C library with one public header, `g2basic.h`. This guide covers
adding it to a build and using the API safely. The
[API reference](https://grzegorz-grzeda.github.io/g2basic/) documents each
function; the language is in the [language reference](language.md).

## Adding the library

Add the repository to your project, for example as a submodule under
`external/g2basic`, then link the `g2basic` target:

```cmake
add_subdirectory(external/g2basic)
target_link_libraries(your_app PRIVATE g2basic)
```

The target exports `src/` as its include directory, so code includes
`"g2basic.h"`. When added this way, examples and the built-in math functions
are off, leaving only `min` and `max`. To get the math functions without libm,
set both options before `add_subdirectory()`:

```cmake
set(G2BASIC_ENABLE_MATH_FUNCTIONS ON CACHE BOOL "" FORCE)
set(G2BASIC_ENABLE_MATH OFF CACHE BOOL "" FORCE)
```

See [build options](development.md#build-options) for all combinations. The
optional `docs` target is defined only in standalone builds, so it does not
clash with a host project's targets.

Without CMake, compile `src/g2basic.c` and exactly one backend:
`src/g2basic_math.c` (link libm), `src/g2basic_math_crude.c`, or
`src/g2basic_math_none.c`. No preprocessor definitions are needed.

## Lifecycle

```c
#include <stdio.h>
#include "g2basic.h"

static void print_text(const char* text) {
    fputs(text, stdout);
}

void run_line(const char* line) {
    double result;
    const char* error = NULL;

    if (g2basic_parse(line, &result, &error) == -1) {
        printf("Error: %s\n", error);
    }
}

int main(void) {
    g2basic_init(print_text);
    run_line("10 PRINT 6 * 7");
    run_line("RUN");  // prints 42
    return 0;
}
```

1. Call `g2basic_init()` before anything else. Calling it again frees the
   program, variables, and all registered functions, then registers the
   built-ins again.
2. Register custom functions after each `g2basic_init()`.
3. Pass one line at a time to `g2basic_parse()`.

There is no shutdown function. Memory is released only by the next
`g2basic_init()` call.

## The parse contract

| Return | Meaning | `result` |
| --- | --- | --- |
| 0 | Immediate line succeeded | Value of its last statement (0 for statements without one) |
| 1 | Line deleted (or did not exist) | Line number |
| 2 | Line stored | Line number |
| 3 | `LIST`, `RUN`, or `NEW` ran | 0 |
| -1 | Error in the line itself; `error` holds the message | Unchanged |
| -2 | A runtime error stopped the stored program, or a break stopped the program or the immediate line | Unchanged |

- `result` and `error` may be `NULL` when you do not need them. A `NULL`
  `input` fails with `no input`.
- `error` is written only for -1. Set it to `NULL` before each call, as above.
- Error strings are static. Some are rebuilt by the next call, so copy a message
  if you need it later. Never free them.
- A program that stops on a runtime error or a break prints
  `Error in line N: message` or `Break in line N` through the output callback
  and returns -2 without setting `error`. This applies to `RUN` and to an
  immediate line that jumps into the stored program with `GOTO` or `GOSUB`. A
  break in the immediate line itself prints `Break` and also returns -2. After
  -2, the FOR and GOSUB stacks are empty, so a later `NEXT` or `RETURN` cannot
  continue the stopped program.
- Pass lines without the line terminator. A trailing newline is stored as part
  of a program line and printed again by `LIST`.

## Output

All output goes through the callback passed to `g2basic_init()`: PRINT values,
separators and newlines, `LIST`, and `RUN` errors. Strings are valid only during
the callback. Messages longer than 511 bytes are truncated. `NULL` disables
output.

`g2basic_set_number_output()` replaces number formatting, for example on a
target whose `printf` lacks floating-point support:

```c
static void print_number(double value) {
    char text[24];
    snprintf(text, sizeof(text), "%ld", (long)value);  // integers only
    print_text(text);
}

g2basic_init(print_text);
g2basic_set_number_output(print_number);
```

The formatter receives only PRINT values; separators and newlines still go to
the text callback. `g2basic_init()` resets it.

A `PRINT` whose expression fails reports the error like any other statement,
after the values it already printed.

## Input and break

A host with a console, such as a serial terminal or a telnet session, can
support `INPUT` and stop runaway programs:

```c
static int read_line(char* buffer, size_t size) {
    // Block until the user presses Enter; echo and Backspace are up to you.
    return console_read_line(buffer, size) ? 0 : 1;  // nonzero: interrupted
}

static int should_break(void) {
    return console_ctrl_c_pending();  // checked before every statement
}

g2basic_init(print_text);
g2basic_set_input(read_line);
g2basic_set_break_check(should_break);
```

- `read_line` receives a buffer of `G2BASIC_INPUT_BUFFER_SIZE` bytes (128 by
  default; define it when compiling `g2basic.c` to change it). It returns 0 with
  a NUL-terminated line, or nonzero to stop `INPUT` with `input interrupted`,
  which also stops a running program. A trailing `\r` or `\n` is removed.
- `should_break` runs before every statement of a running program and of an
  immediate line. Returning nonzero stops it with `Break in line N`. Keep it
  cheap. On an RTOS it is also a good place to feed a watchdog or yield.
- Neither callback may call a `g2basic_` function. `g2basic_init()` clears
  both.
- The interpreter does no line editing. The host echoes typed characters and
  handles Backspace, which a VT100-style terminal sends as DEL (0x7F) or
  BS (0x08), by erasing with `\b \b`.

## Saving programs, keys, and random numbers

The interpreter has no files, clock, or keyboard of its own. These hooks let a
host add them:

```c
static void save_line(void* user, int number, const char* text) {
    fprintf((FILE*)user, "%d %s\n", number, text);
}

static int read_key(void) {
    return console_key_available() ? console_read_key() : -1;
}

g2basic_list(save_line, file);              // SAVE: every line, in order
g2basic_set_key_reader(read_key);           // INKEY$
g2basic_set_random_seed(hardware_random()); // RND
```

- **Saving and loading.** g2basic_list() passes each stored line to the
  callback as its number and text. To load, pass `NEW` and then each saved
  line to g2basic_parse(). The interactive example implements
  `SAVE "file"` and `LOAD "file"` this way; on a microcontroller the same
  works with a file system such as LittleFS.
- **Keys.** `INKEY$` calls the key reader once per use. It must return at
  once: a key code from 1 to 255, or -1 when no key is waiting. If the same
  console input also delivers Ctrl-C for the break check, take Ctrl-C out
  before returning keys.
- **Random numbers.** `RND` uses a small deterministic generator. Seed it
  after g2basic_init() from something that differs between runs, such as a
  hardware random number generator, an uninitialized timer, or the time until
  the first key press.

## Custom functions

```c
static double clamp(double args[], int count) {
    (void)count;  // The interpreter guarantees 3.
    double value = args[0];
    return value < args[1] ? args[1] : (value > args[2] ? args[2] : value);
}

g2basic_register_function("clamp", 3, clamp);  // BASIC: PRINT clamp(x, 0, 10)
```

- `arg_count` is the exact number of arguments (0 to 8), or -1 for any number
  up to 8. Calls with the wrong count fail before your function runs.
- Names are copied and case-sensitive, and must be valid identifiers.
- Registration returns -1 for a `NULL` name or function, a name that is not an
  identifier or is already registered, an `arg_count` outside -1 to 8, or when
  memory runs out. Built-ins cannot be replaced.
- There is no error channel. A NaN result is an ordinary value, and a variable
  assigned NaN then reads as undefined.

Functions are the way to reach hardware from BASIC. HomeCore, for example,
registers `millis()` to read its uptime clock.

## Constraints for embedded hosts

- **One interpreter.** State is global, so the API is not reentrant or
  thread-safe. Do not call it from interrupt handlers.
- **Heap use.** Variables, functions, program lines, and loop and subroutine
  frames are allocated with `calloc`. Nothing limits their number except
  memory. When an allocation fails, the line or statement fails with
  `out of memory` and existing state stays as it was: replacing a program line
  keeps the old line, a failed assignment leaves the variable undefined, and a
  failed `INPUT` assigns none of its variables.
- **Stack use.** Expressions are parsed recursively. `G2BASIC_MAX_NESTING`
  (default 8 when embedded, 32 standalone) bounds the nesting of parentheses,
  unary signs, `^`, `NOT`, function calls, and `IF` branches per line; deeper
  lines fail with `expression too deeply nested`. Measured on Cortex-M3 with
  GCC in a Debug build of version 0.4, BASIC needs about 910 bytes of stack at
  depth 0 (including a 512-byte output buffer) plus up to about 230 bytes per
  level, for nested function calls. Since 0.5.0 a level passes through one
  more parser function; on x86-64 that costs about 15% more, so plan for about
  270 bytes per level and measure on your target. An operator chain that mixes
  several precedence levels inside one nesting level (`a OR b AND c = d + e * f`)
  adds up to five more small frames. Size the stack for that and set the
  option to match:

  ```cmake
  set(G2BASIC_MAX_NESTING 4 CACHE STRING "" FORCE)
  add_subdirectory(external/g2basic)
  ```
- **Blocking.** `RUN` and `INPUT` do not return until the program ends or the
  host's reader returns. A program that loops forever, such as `10 GOTO 10`,
  stops only through the break check; without one it never returns.
- **Strings.** String variables and intermediate values live on the heap, at
  most `G2BASIC_MAX_STRING_LENGTH` bytes each (255 by default; define it when
  compiling `g2basic.c`). While an expression runs, each pending string
  operand (the left side of `+` or of a comparison, or a string argument of
  `LEFT$`, `MID$`, and the like) holds up to that many bytes, so a deeply
  nested string expression can hold roughly `G2BASIC_MAX_NESTING` times
  256 to 512 bytes of heap at once.
- **Arrays.** `DIM` allocates all elements at once: 8 bytes per number and a
  pointer per string element, plus each string's text. The total is limited
  to `G2BASIC_MAX_ARRAY_ELEMENTS` (1,000,000 by default; define it when
  compiling `g2basic.c`), but on a microcontroller memory usually runs out
  first, which `DIM` reports as `out of memory`. Replacing an array with `DIM`
  builds the new one before freeing the old one, so it briefly needs memory
  for both. Where `size_t` is narrower, as on 16-bit targets, the limit is
  lowered so that element counts cannot overflow.
- **Statement buffer.** Each statement is copied into a heap buffer before it
  runs. The buffer grows to the longest statement and is freed by
  `g2basic_init()`. If it cannot grow, the statement fails with
  `out of memory`. `INPUT` adds its line buffer to the C stack.
- **Floating point.** All values are `double`. On targets with software
  floating point, arithmetic is correspondingly slow.
