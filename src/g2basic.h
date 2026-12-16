/**
 * @file g2basic.h
 * @brief Public API of the G2Basic interpreter.
 *
 * Include this header to embed the interpreter in a host program. The language
 * itself is described in `docs/language.md`, and integration in
 * `docs/embedding.md`.
 *
 * @author Grzegorz Grzęda
 * @copyright SPDX-License-Identifier: MIT
 */

/*----------------------------------------------------------------------------*/
/* SPDX-License-Identifier: MIT */
/*----------------------------------------------------------------------------*/
#ifndef G2BASIC_H
#define G2BASIC_H
/*----------------------------------------------------------------------------*/
#include <stddef.h>
/*----------------------------------------------------------------------------*/
/**
 * @defgroup api Embedding API
 * @brief Functions a host program calls to run BASIC.
 *
 * The interpreter keeps a single global state: variables, registered functions,
 * the stored program, and the FOR and GOSUB stacks. It is not reentrant or
 * thread-safe. Call it from one execution context at a time, never from an
 * interrupt handler. State is allocated with `calloc` and released only by the
 * next g2basic_init() call.
 * @{
 */
/*----------------------------------------------------------------------------*/
/**
 * @defgroup api_setup Setup and output
 * @brief Resetting the interpreter and routing its output.
 * @{
 */
/**
 * @brief Reset the interpreter and set the text output callback.
 *
 * Frees all variables, registered functions (custom ones included), and stored
 * program lines, and clears the FOR and GOSUB stacks. It then registers the
 * built-in functions selected at build time (see @ref math_backends) and resets
 * the number formatter set by g2basic_set_number_output().
 *
 * Call it once before any other function, and again to start over. Custom
 * functions must be registered again after each call.
 *
 * @param print_func Receives all interpreter output as NUL-terminated strings:
 *                   PRINT values, separators, and newlines, LIST output, and
 *                   RUN error messages. Each string is valid only during the
 *                   call. `NULL` disables output.
 */
void g2basic_init(void (*print_func)(const char* str));
/**
 * @brief Replace the formatter for numbers printed by PRINT.
 *
 * By default each value is formatted with 15 significant digits (`%.15g`) and
 * passed to the text callback. With a formatter set, PRINT passes each value to
 * @p print_number instead; separators and newlines still go to the text
 * callback. The formatter is not called while the text callback is `NULL`.
 * g2basic_init() resets it.
 *
 * @param print_number Number formatter, or `NULL` to restore the default.
 */
void g2basic_set_number_output(void (*print_number)(double value));
/** @} */
/*----------------------------------------------------------------------------*/
/**
 * @defgroup api_terminal Input, keys, break, and random numbers
 * @brief Console hooks: INPUT lines, INKEY$ keys, stopping a program, RND.
 * @{
 */
/**
 * @brief Set the line reader used by the INPUT statement.
 *
 * INPUT prints its prompt through the text callback, then calls
 * @p read_line once per attempt. The reader blocks until the user finishes a
 * line, writes it to @p buffer as a NUL-terminated string, and returns 0. A
 * trailing CR or LF is removed by the interpreter. A nonzero return, for
 * example when the user presses Ctrl-C, stops INPUT with the error
 * `input interrupted`, which also stops a running program.
 *
 * The reader runs inside g2basic_parse() and must not call any `g2basic_`
 * function. Without a reader, INPUT fails with `INPUT not supported by host`.
 * g2basic_init() resets it.
 *
 * @param read_line Line reader, or `NULL` to disable INPUT. It receives a
 *                  buffer of @p size bytes (at least 2) owned by the
 *                  interpreter and valid only during the call.
 */
void g2basic_set_input(int (*read_line)(char* buffer, size_t size));
/**
 * @brief Set the callback that lets the host stop a running program.
 *
 * `RUN` calls @p should_break before every statement. When it returns
 * nonzero, the program stops and `Break in line N` is printed through the text
 * callback. A typical host returns nonzero when Ctrl-C (0x03) has arrived on
 * its console. The callback is also a convenient place to feed a watchdog or
 * yield to other tasks. g2basic_init() resets it.
 *
 * The callback runs inside g2basic_parse() and must not call any `g2basic_`
 * function.
 *
 * @param should_break Break check, or `NULL` to disable breaking.
 */
void g2basic_set_break_check(int (*should_break)(void));
/**
 * @brief Set the key reader used by `INKEY$`.
 *
 * Each time a program evaluates `INKEY$`, the interpreter calls
 * @p read_key once. It must not block: it returns the code of a key pressed
 * since the last call, from 1 to 255, or -1 when there is none. `INKEY$` is
 * then that one character, or `""`. Other values, 0 included, count as no
 * key. Without a reader, `INKEY$` is always `""`. g2basic_init() resets it.
 *
 * The reader runs inside g2basic_parse() and must not call any `g2basic_`
 * function. A host that also checks for Ctrl-C should take it out of the
 * same input before returning keys, so that it is not read twice.
 *
 * @param read_key Key reader, or `NULL` to disable keys.
 */
void g2basic_set_key_reader(int (*read_key)(void));
/**
 * @brief Seed the generator behind `RND`.
 *
 * The generator is deterministic: the same seed gives the same sequence.
 * g2basic_init() seeds it with 0, so call this after g2basic_init(), for
 * example with a hardware random number or the time of the first key press.
 * A BASIC program can also reseed it with `RND` of a negative number.
 *
 * @param seed Any value.
 */
void g2basic_set_random_seed(unsigned long seed);
/** @} */
/*----------------------------------------------------------------------------*/
/**
 * @defgroup api_functions Custom functions
 * @brief Making C functions callable from BASIC expressions.
 * @{
 */
/**
 * @brief Make a C function callable from BASIC expressions.
 *
 * BASIC code calls it as `name(arg, ...)`. The interpreter checks the argument
 * count before calling. It passes at most 8 arguments; more is the error
 * `too many function arguments`. There is no error channel for the result: a
 * NaN result is an ordinary value. Assigning NaN to a variable makes that
 * variable read as undefined.
 *
 * @param name      Name used in BASIC; the string is copied. Names are
 *                  case-sensitive, and the built-in functions are lowercase
 *                  (`sqrt`). It must be a valid identifier: a letter or
 *                  underscore, then letters, digits, or underscores.
 * @param arg_count Required number of arguments from 0 to 8, or -1 to accept
 *                  any number up to 8. A call with a different count fails
 *                  with the error "function 'name' expects N arguments,
 *                  got M".
 * @param func_ptr  Implementation. It receives the evaluated arguments and
 *                  their count and returns the result.
 *
 * @retval 0  The function is registered.
 * @retval -1 @p name or @p func_ptr is `NULL`, the name is not a valid
 *            identifier, is already registered (built-in functions
 *            included), is a reserved word (`AND`, `OR`, `NOT`, `MOD`,
 *            `ELSE`), is the name of a built-in function (`LEN`, `ASC`,
 *            `VAL`, `INSTR`, `RND`) in any letter case, or names an array
 *            created by `DIM`; @p arg_count is
 *            outside -1 to 8; or memory allocation failed. An existing
 *            function is never replaced.
 *
 * @code
 * static double square(double args[], int count) {
 *     (void)count;  // Checked by the interpreter: always 1.
 *     return args[0] * args[0];
 * }
 *
 * g2basic_register_function("square", 1, square);
 * // BASIC: PRINT square(5)  ->  25
 * @endcode
 */
int g2basic_register_function(const char* name,
                              int arg_count,
                              double (*func_ptr)(double[], int));
/** @} */
/*----------------------------------------------------------------------------*/
/**
 * @defgroup api_execution Execution
 * @brief Entering program lines, running statements, and running programs.
 * @{
 */
/**
 * @brief Process one line of input.
 *
 * The line is classified in this order:
 *
 * 1. `LIST`, `RUN`, or `NEW` as the first word, in any letter case, runs that
 *    command. Any text after the command is ignored.
 * 2. A line starting with a digit begins with a line number from 0 to 65535.
 *    With nothing after it, the numbered line is deleted. Otherwise the rest
 *    of the line is stored, replacing any line with that number. Stored text
 *    is not checked until it runs.
 * 3. Anything else is executed immediately. A line can hold several
 *    statements separated by `:`; they run in order and stop at the first
 *    error or at an `IF` whose condition is false.
 *
 * Because of rule 2, an immediate expression cannot start with a digit:
 * `2 + 3` stores line 2. Write `PRINT 2 + 3` or `(2 + 3)` instead.
 *
 * `RUN` executes the stored lines in line-number order. A runtime error stops
 * the program and is reported through the text callback as
 * `Error in line N: message`, and g2basic_parse() returns -2. The break check
 * set by g2basic_set_break_check() can stop it between statements, with the
 * same return value. An immediate line that jumps into the stored program
 * with `GOTO` or `GOSUB` behaves the same way.
 *
 * @param input      NUL-terminated line without a line terminator. It is not
 *                   modified or retained. `NULL` fails with `no input`.
 * @param[out] result Receives the statement's value for return value 0 (the
 *                   value of the last expression or assignment, otherwise 0),
 *                   the line number for 1 and 2, and 0 for 3. Unchanged for -1
 *                   and -2. May be `NULL`.
 * @param[out] error Set only for return value -1, so initialize the
 *                   pointed-to value to `NULL` before the call. The message is
 *                   static and must not be freed. Some messages are rewritten
 *                   by the next call. May be `NULL`.
 *
 * @retval 0  An immediate statement ran successfully.
 * @retval 1  A program line was deleted, or did not exist.
 * @retval 2  A program line was stored.
 * @retval 3  `LIST`, `RUN`, or `NEW` ran.
 * @retval -1 The immediate line failed, the line number is outside 0 to
 *            65535 (`line number out of range`), or a program line could not
 *            be stored because memory ran out (`out of memory`; the program
 *            is unchanged). @p error holds the message.
 * @retval -2 A runtime error stopped the stored program, or a break stopped
 *            the program or the immediate line. The message was already
 *            printed through the text callback, and @p error is not set.
 *
 * @code
 * double result;
 * const char* error = NULL;
 *
 * g2basic_parse("10 FOR I = 1 TO 3", &result, &error);  // 2: stored
 * g2basic_parse("20 PRINT I", &result, &error);         // 2: stored
 * g2basic_parse("30 NEXT I", &result, &error);          // 2: stored
 * g2basic_parse("RUN", &result, &error);                // 3: prints 1, 2, 3
 *
 * if (g2basic_parse("y = undefined_name", &result, &error) == -1) {
 *     printf("Error: %s\n", error);  // undefined variable 'undefined_name'
 * }
 * @endcode
 */
int g2basic_parse(const char* input, double* result, const char** error);
/**
 * @brief Pass every stored program line to a callback, in line order.
 *
 * Use it to save a program: write each line as `number text`, and load it
 * later by passing `NEW` and then each saved line to g2basic_parse(). The
 * text is what was typed after the line number, so it reads back unchanged.
 *
 * @code
 * static void save_line(void* user, int number, const char* text) {
 *     fprintf((FILE*)user, "%d %s\n", number, text);
 * }
 *
 * g2basic_list(save_line, file);
 * @endcode
 *
 * @param line_func Called once per line with @p user, the line number, and
 *                  its text, valid only during the call. It must not call
 *                  any `g2basic_` function. `NULL` only counts the lines.
 * @param user      Passed unchanged to @p line_func; may be `NULL`.
 *
 * @return The number of lines.
 */
int g2basic_list(void (*line_func)(void* user, int number, const char* text),
                 void* user);
/** @} */
/*----------------------------------------------------------------------------*/
/** @} */
/*----------------------------------------------------------------------------*/
#endif  // G2BASIC_H
