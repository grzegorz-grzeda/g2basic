/**
 * @file test_g2basic.c
 * @brief Unit tests for the G2Basic interpreter.
 *
 * The interpreter source is included directly so that calloc and realloc can
 * be replaced with counting versions. That lets the tests fail the N-th
 * allocation and check that every out-of-memory path leaves the interpreter
 * usable. Run under AddressSanitizer to also catch leaks and invalid frees.
 *
 * The tests use only min and max among the built-in functions, so they pass
 * with every math backend; tests/check_math.py covers the others.
 *
 * Each test feeds lines to g2basic_parse() the way a console host would and
 * compares the exact output. Immediate errors are appended to the output as
 * "Error: message\n", like the interactive example prints them.
 *
 * @copyright SPDX-License-Identifier: MIT
 */
/*----------------------------------------------------------------------------*/
/* SPDX-License-Identifier: MIT */
/*----------------------------------------------------------------------------*/
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Allocation hooks: -1 never fails; N >= 0 lets N more allocations succeed. */
static long allocations_left = -1;
static long allocation_count = 0;

static int allocation_fails(void) {
    allocation_count++;
    if (allocations_left == 0) {
        return 1;
    }
    if (allocations_left > 0) {
        allocations_left--;
    }
    return 0;
}

static void* test_calloc(size_t count, size_t size) {
    return allocation_fails() ? NULL : calloc(count, size);
}

static void* test_realloc(void* pointer, size_t size) {
    return allocation_fails() ? NULL : realloc(pointer, size);
}

#define calloc test_calloc
#define realloc test_realloc
#include "g2basic.c"
#undef calloc
#undef realloc
/*----------------------------------------------------------------------------*/
/* Test harness */

static int failures = 0;
static int checks = 0;

static char output[16384];
static size_t output_len = 0;

static void capture(const char* text) {
    size_t len = strlen(text);
    if (output_len + len >= sizeof(output)) {
        len = sizeof(output) - output_len - 1;
    }
    memcpy(output + output_len, text, len);
    output_len += len;
    output[output_len] = '\0';
}

static void capture_printf(const char* format, ...) {
    char buffer[600];
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    capture(buffer);
}

/* Lines returned by the INPUT reader, in order. */
static const char* const* input_lines = NULL;
static int input_index = 0;
static int input_calls = 0;

static int read_line(char* buffer, size_t size) {
    input_calls++;
    if (input_lines == NULL || input_lines[input_index] == NULL) {
        return 1;  // End of input
    }
    snprintf(buffer, size, "%s", input_lines[input_index++]);
    return 0;
}

/* Break after this many checks; -1 never breaks. */
static long break_after = -1;
static long break_checks = 0;

static int should_break(void) {
    break_checks++;
    if (break_after >= 0 && break_checks > break_after) {
        return 1;
    }
    return 0;
}

static void reset(void) {
    allocations_left = -1;
    g2basic_init(capture);
    g2basic_set_input(read_line);
    g2basic_set_break_check(should_break);
    output_len = 0;
    output[0] = '\0';
    input_lines = NULL;
    input_index = 0;
    input_calls = 0;
    break_after = -1;
    break_checks = 0;
}

/* Feed one line and record its return value and any immediate error. */
static int feed(const char* line, double* result) {
    double value = -12345.0;
    const char* error = NULL;
    int ret = g2basic_parse(line, &value, &error);
    if (error != NULL) {
        capture_printf("Error: %s\n", error);
    }
    if (result != NULL) {
        *result = value;
    }
    return ret;
}

/* Feed every line of a script, separated by '\n'. */
static void feed_script(const char* script) {
    char line[512];
    const char* s = script;
    while (*s != '\0') {
        size_t len = strcspn(s, "\n");
        if (len >= sizeof(line)) {
            len = sizeof(line) - 1;
        }
        memcpy(line, s, len);
        line[len] = '\0';
        feed(line, NULL);
        s += len;
        if (*s == '\n') {
            s++;
        }
    }
}

static void check_true(int condition, const char* name, const char* detail) {
    checks++;
    if (!condition) {
        failures++;
        printf("FAIL: %s%s%s\n", name, detail ? ": " : "",
               detail ? detail : "");
    }
}

static void check_output(const char* name, const char* expected) {
    checks++;
    if (strcmp(output, expected) != 0) {
        failures++;
        printf(
            "FAIL: %s\n--- expected ---\n%s--- got ---\n%s----------------\n",
            name, expected, output);
    }
}

static void check_int(const char* name, long expected, long got) {
    char detail[96];
    snprintf(detail, sizeof(detail), "expected %ld, got %ld", expected, got);
    check_true(expected == got, name, detail);
}

static void check_double(const char* name, double expected, double got) {
    char detail[96];
    snprintf(detail, sizeof(detail), "expected %g, got %g", expected, got);
    check_true(expected == got, name, detail);
}

/* Reset, run a script, and compare its output. */
static void script(const char* name, const char* lines, const char* expected) {
    reset();
    feed_script(lines);
    check_output(name, expected);
}
/*----------------------------------------------------------------------------*/
/* Custom functions used by the tests */

static double fn_answer(double args[], int count) {
    (void)args;
    (void)count;
    return 42.0;
}

static double fn_sum(double args[], int count) {
    double sum = 0.0;
    for (int i = 0; i < count; i++) {
        sum += args[i];
    }
    return sum;
}

static double fn_nan(double args[], int count) {
    (void)args;
    (void)count;
    return NAN;
}

static int number_calls = 0;

static void print_integer(double value) {
    number_calls++;
    capture_printf("<%ld>", (long)value);
}
/*----------------------------------------------------------------------------*/
/* Tests */

static void test_parse_contract(void) {
    double result = 0.0;
    reset();

    check_int("immediate statement returns 0", 0, feed("x = 5", &result));
    check_double("assignment value", 5.0, result);
    check_int("expression returns 0", 0, feed("(2 + 3) * x", &result));
    check_double("expression value", 25.0, result);
    check_int("PRINT returns 0", 0, feed("PRINT x", &result));
    check_double("PRINT value", 0.0, result);
    check_int("last statement value", 0, feed("a = 1: b = 7", &result));
    check_double("last statement value", 7.0, result);

    check_int("store line", 2, feed("10 PRINT x", &result));
    check_double("stored line number", 10.0, result);
    check_int("leading digit stores a line", 2, feed("2 + 3", &result));
    check_double("leading digit line number", 2.0, result);
    check_int("delete line", 1, feed("2", &result));
    check_double("deleted line number", 2.0, result);
    check_int("delete missing line", 1, feed("  3  ", &result));
    check_int("line 0 is valid", 2, feed("0 PRINT 0", &result));
    check_int("line 65535 is valid", 2, feed("65535 END", &result));

    const char* error = NULL;
    result = 99.0;
    check_int("line number too large", -1,
              g2basic_parse("65536 PRINT 1", &result, &error));
    check_true(error != NULL && strcmp(error, "line number out of range") == 0,
               "out-of-range line sets the error", error);
    check_double("out-of-range line keeps result", 99.0, result);
    error = NULL;
    check_int(
        "huge line number", -1,
        g2basic_parse("99999999999999999999999 PRINT 1", &result, &error));
    check_true(error != NULL, "huge line number sets the error", NULL);

    check_int("NULL result and error", 0, g2basic_parse("z = 3", NULL, NULL));
    check_int("NULL error on failure", -1,
              g2basic_parse("PRINT nope", NULL, NULL));
    error = NULL;
    check_int("NULL input", -1, g2basic_parse(NULL, &result, &error));
    check_true(error != NULL && strcmp(error, "no input") == 0,
               "NULL input error", error);
    output_len = 0;

    check_int("command returns 3", 3, feed("LIST", &result));
    check_double("command result", 0.0, result);
    check_int("empty line succeeds", 0, feed("   ", &result));
    check_int("error returns -1", -1, feed("y = nope", &result));
    check_int("NEW returns 3", 3, feed("NEW", NULL));
    check_int("RUN of a good program returns 3", 3, feed("RUN", NULL));
    feed("10 y = nope", NULL);
    error = NULL;
    result = 99.0;
    check_int("RUN returns -2 on failure", -2,
              g2basic_parse("RUN", &result, &error));
    check_true(error == NULL, "RUN failure sets no error", NULL);
    check_double("RUN failure keeps result", 99.0, result);
    check_int("immediate jump into a failing program returns -2", -2,
              feed("GOTO 10", NULL));
    check_int("immediate error before the jump returns -1", -1,
              feed("GOTO 11", NULL));

    reset();
    feed_script(
        "100 RETURN\n200 y = nope\n300 END\n400 INPUT a\n500 GOSUB 200");
    check_int("GOSUB into a failing line returns -2", -2,
              feed("GOSUB 200", NULL));
    check_int("failure after RETURN to the immediate line returns -1", -1,
              feed("GOSUB 100: PRINT nope", NULL));
    check_int("INPUT interrupted in the program returns -2", -2,
              feed("GOTO 400", NULL));
    check_int("INPUT interrupted at the prompt returns -1", -1,
              feed("INPUT a", NULL));
    check_int("GOTO to END returns 0", 0, feed("GOTO 300", NULL));
    check_int("failed program leaves no GOSUB return", -2,
              feed("GOTO 500", NULL));
    output_len = 0;
    check_int("RETURN after a failed program", -1, feed("RETURN", NULL));
    check_output("RETURN after a failed program",
                 "Error: RETURN without matching GOSUB\n");
    feed_script("10 GOSUB 100: y = nope\n100 RETURN");
    feed("FOR i = 1 TO 2", NULL);
    check_int("failed RUN", -2, feed("RUN", NULL));
    output_len = 0;
    feed_script("RETURN\nNEXT i");
    check_output("failed RUN leaves no loops or returns",
                 "Error: RETURN without matching GOSUB\nError: NEXT without "
                 "matching FOR\n");
}

static void test_program_editing(void) {
    script("LIST in line order, replace, delete",
           "30 PRINT 3\n10 PRINT 1\n20 PRINT 2\n40 PRINT 4\n20 PRINT 22\n"
           "10\n40\n25 PRINT  \"spaced\"\nLIST\nRUN",
           "20 PRINT 22\n25 PRINT  \"spaced\"\n30 PRINT 3\n22\nspaced\n3\n");

    script("NEW keeps variables", "x = 7\n10 PRINT 1\nNEW\nLIST\nRUN\nPRINT x",
           "7\n");

    script("commands are case-insensitive and ignore trailing text",
           "10 print 5\nlist all\nRun now", "10 print 5\n5\n");

    script("RUN of an empty program", "RUN", "");

    script("replace the first and a later line",
           "10 PRINT 1\n20 PRINT 2\n30 PRINT 3\n10 PRINT 11\n30 PRINT 33\nLIST",
           "10 PRINT 11\n20 PRINT 2\n30 PRINT 33\n");

    script(
        "RUN clears loops and subroutines left by immediate lines",
        "FOR I = 1 TO 2\n50 NEXT I\nRUN\nNEW\n70 END\nGOSUB 70\n60 RETURN\nRUN",
        "Error in line 50: NEXT without matching FOR\n"
        "Error in line 60: RETURN without matching GOSUB\n");
}

static void test_values_and_expressions(void) {
    script("number formats", "PRINT 1 / 3, 1e16, 0x1F, .5, 2.5e-3, -0",
           "0.333333333333333 1e+16 31 0.5 0.0025 -0\n");

    script(
        "operators and precedence",
        "PRINT 2 + 3 * 4, (2 + 3) * 4, 10 - 2 - 3, 8 / 2 / 2, -(-3), +4, 7 / 2",
        "14 20 5 2 3 4 3.5\n");

    script(
        "errors inside operands",
        "PRINT 2 * nope\nPRINT (nope)\nPRINT -nope\nPRINT min(1, nope)",
        "Error: undefined variable 'nope'\nError: undefined variable 'nope'\n"
        "Error: undefined variable 'nope'\nError: undefined variable 'nope'\n");

    script("variables are case-sensitive",
           "a = 1\nA = 2\nPRINT a, A\n_x1 = 3\nPRINT _x1", "1 2\n3\n");

    script("expression errors",
           "PRINT 1 / 0\nPRINT 0 / 0\nPRINT nope\nPRINT (1 + 2\nPRINT 1 +\n"
           "x = \"text\"\nx = 1 2\nPRINT 1 2\n= 3",
           "Error: division by zero\nError: division by zero\n"
           "Error: undefined variable 'nope'\nError: expected ')'\n"
           "Error: expected number\nError: type mismatch\n"
           "Error: Unexpected characters at end\n"
           "1Error: expected ',' or ';' in PRINT\nError: expected number\n");
}

static void test_functions(void) {
    reset();
    check_int("register function", 0,
              g2basic_register_function("answer", 0, fn_answer));
    check_int("register variadic", 0,
              g2basic_register_function("sum", -1, fn_sum));
    check_int("register NaN function", 0,
              g2basic_register_function("nan_", 0, fn_nan));
    check_int("duplicate custom name", -1,
              g2basic_register_function("answer", 1, fn_sum));
    check_int("built-in name is taken", -1,
              g2basic_register_function("min", 2, fn_sum));
    check_int("NULL name", -1, g2basic_register_function(NULL, 0, fn_sum));
    check_int("NULL function", -1, g2basic_register_function("f", 0, NULL));
    check_int("empty name", -1, g2basic_register_function("", 0, fn_sum));
    check_int("name starting with a digit", -1,
              g2basic_register_function("1f", 0, fn_sum));
    check_int("name with a space", -1,
              g2basic_register_function("f g", 0, fn_sum));
    check_int("argument count below -1", -1,
              g2basic_register_function("f", -2, fn_sum));
    check_int("argument count above 8", -1,
              g2basic_register_function("f", 9, fn_sum));
    check_int("argument count 8", 0,
              g2basic_register_function("_f8", 8, fn_sum));
    feed_script(
        "PRINT answer(), sum(), sum(1, 2, 3, 4, 5, 6, 7, 8)\n"
        "PRINT min(3, 1, 2), max(3, 1, 2), min(5), max(-5), min(), max()\n"
        "PRINT answer(1)\nPRINT sum(1, 2, 3, 4, 5, 6, 7, 8, 9)\n"
        "PRINT missing(1)\nx = nan_()\nPRINT x\nPRINT sum(1, 2\n"
        "PRINT ANSWER()");
    check_output("custom and built-in functions",
                 "42 0 36\n1 3 5 -5 0 0\n"
                 "Error: function 'answer' expects 0 arguments, got 1\n"
                 "Error: too many function arguments\n"
                 "Error: unknown function 'missing'\n"
                 "Error: undefined variable 'x'\n"
                 "Error: expected ')'\n"
                 "Error: unknown function 'ANSWER'\n");

    reset();
    check_int("functions are cleared by init", -1,
              feed("PRINT answer()", NULL));
}

static void test_number_output(void) {
    reset();
    number_calls = 0;
    g2basic_set_number_output(print_integer);
    feed_script("PRINT 1.9, \"x\"; -2\n10 PRINT 3\nRUN");
    check_output("number formatter", "<1> x<-2>\n<3>\n");
    check_int("formatter calls", 3, number_calls);

    g2basic_set_number_output(NULL);
    output_len = 0;
    feed("PRINT 1.5", NULL);
    check_output("formatter restored with NULL", "1.5\n");

    g2basic_set_number_output(print_integer);
    reset();
    feed("PRINT 2.5", NULL);
    check_output("init resets the formatter", "2.5\n");

    number_calls = 0;
    g2basic_init(NULL);
    g2basic_set_number_output(print_integer);
    double result = 0.0;
    check_int("output disabled", 0,
              g2basic_parse("PRINT 1, \"a\"", &result, &(const char*){NULL}));
    check_int("formatter not called without output", 0, number_calls);
    check_int("LIST and RUN without output", 3,
              g2basic_parse("RUN", &result, &(const char*){NULL}));
}

static void test_print(void) {
    script("PRINT items and separators",
           "PRINT\nPRINT \"\"\nPRINT \"a\";\"b\", \"c\"\nPRINT 1;\nPRINT "
           "2,\nPRINT \"end\"\n"
           "PRINT \"semi: colon\"; \":\"",
           "\n\nab c\n12 end\nsemi: colon:\n");

    script("PRINT errors",
           "PRINT \"open\nPRINT 1, \"open\nPRINT ;\nPRINT 1,, 2\nPRINT \"a\" "
           "2\nPRINT 1 = 1 2\n"
           "10 PRINT 5 x\nRUN",
           "Error: unterminated string\n1 Error: unterminated string\n"
           "Error: expected number\n1 Error: expected number\n"
           "aError: expected ',' or ';' in PRINT\n1Error: expected ',' or ';' "
           "in PRINT\n"
           "5Error in line 10: expected ',' or ';' in PRINT\n");

    reset();
    static char long_text[700];
    memset(long_text, 'x', sizeof(long_text));
    memcpy(long_text, "PRINT \"", 7);
    long_text[sizeof(long_text) - 2] = '"';
    long_text[sizeof(long_text) - 1] = '\0';
    feed(long_text, NULL);
    // 691 characters between the quotes, then the newline.
    check_int("long string is printed whole", 691 + 1, (long)output_len);
}

static void test_statements_and_lines(void) {
    script("colon separators and empty statements",
           "PRINT 1:: PRINT 2 :\n:\n10 : PRINT 3 : : PRINT 4\nRUN",
           "1\n2\n3\n4\n");

    script(
        "REM",
        "REM nothing: PRINT 1\nPRINT 2: REM hidden: PRINT 3\nREM\nrem lower\n"
        "10 REM\n20 PRINT 5\nRUN\nREMARK = 1\nPRINT REMARK",
        "2\n5\n1\n");

    script("keywords need a following space",
           "PRINT(1)\nPRINT1 = 4\nPRINT PRINT1",
           "Error: unknown function 'PRINT'\n4\n");

    script("END stops the program",
           "10 PRINT 1: END: PRINT 2\n20 PRINT 3\nRUN\nPRINT 4: END: PRINT 5",
           "1\n4\n");
}

static void test_if(void) {
    script("all comparison operators",
           "IF 1 < 2 THEN PRINT 1\nIF 2 < 1 THEN PRINT 0\n"
           "IF 2 > 1 THEN PRINT 2\nIF 1 > 2 THEN PRINT 0\n"
           "IF 2 <= 2 THEN PRINT 3\nIF 3 <= 2 THEN PRINT 0\n"
           "IF 2 >= 2 THEN PRINT 4\nIF 1 >= 2 THEN PRINT 0\n"
           "IF 2 = 2 THEN PRINT 5\nIF 1 = 2 THEN PRINT 0\n"
           "IF 1 <> 2 THEN PRINT 6\nIF 2 <> 2 THEN PRINT 0\n"
           "IF 1 + 1 = 4 / 2 THEN PRINT 7\nif 1 = 1 then print 8",
           "1\n2\n3\n4\n5\n6\n7\n8\n");

    script("IF THEN line number and nested IF",
           "10 IF 1 = 1 THEN 40\n20 PRINT 0\n40 PRINT 40\n"
           "50 IF 1 = 1 THEN IF 2 = 2 THEN PRINT 50: PRINT 51\n"
           "60 IF 1 = 1 THEN IF 2 = 3 THEN PRINT 0: PRINT 0\n70 PRINT 70\nRUN",
           "40\n50\n51\n70\n");

    script(
        "IF errors",
        "IF 1 THEN PRINT 1\nIF 1 = 1 PRINT 1\nIF 1 = 1 THEN 70000\n"
        "IF nope = 1 THEN PRINT 1\nIF 1 = nope THEN PRINT 1\nIF 1 =< 2 THEN "
        "PRINT 1\n"
        "IF 1 = 2 THEN anything at all\n10 IF 1 = 1 THEN 99\nRUN",
        "1\n"
        "Error: expected THEN after IF condition\n"
        "Error: invalid IF-THEN line number\n"
        "Error: undefined variable 'nope'\nError: undefined variable 'nope'\n"
        "Error: expected number\n"
        "Error in line 10: line 99 not found\n");
}

static void test_operators(void) {
    script("comparisons are values",
           "PRINT 1 < 2, 2 < 1, 2 = 2, 1 <> 1, 3 >= 3, 2 <= 1, 5 > 4\n"
           "x = 2 = 2\nPRINT x\nPRINT 1 + 1 = 2, 3 < 2 < 1",
           "1 0 1 0 1 0 1\n1\n1 1\n");

    script("AND, OR, NOT",
           "PRINT 1 AND 1, 1 AND 0, 0 OR 0, 0 OR 5, NOT 0, NOT 7, NOT NOT 3\n"
           "PRINT 1 < 2 AND 3 < 4, 1 OR 0 AND 0, NOT 1 = 2\n"
           "a = 3\nIF a > 1 AND a < 5 THEN PRINT \"in\"\n"
           "IF NOT a = 3 OR a = 4 THEN PRINT \"no\"\n"
           "print 1 and 0 Or 1, not(0)\nPRINT -1 AND 2",
           "1 0 0 1 1 0 1\n1 1 1\nin\n1 1\n1\n");

    script("operator words need word boundaries",
           "ORDER = 2\nANDY = 3\nNOTE = 4\nMODE = 5\n"
           "PRINT ORDER + ANDY + NOTE + MODE\nPRINT 7MOD 4\nAND = 1\n"
           "PRINT or\nFOR mod = 1 TO 2\nINPUT else\nNEXT Not",
           "14\n3\nError: reserved word 'AND'\nError: reserved word 'OR'\n"
           "Error: reserved word 'MOD'\nError: reserved word 'ELSE'\n"
           "Error: reserved word 'NOT'\n");
    check_int("reserved function name", -1,
              g2basic_register_function("Or", 0, fn_answer));

    script("MOD",
           "PRINT 10 MOD 3, -7 MOD 3, 7 MOD -3, 5.5 MOD 2, 6 MOD 3, "
           "2 + 7 mod 4 * 2\nPRINT 1 MOD 0\nPRINT 1e300 MOD 7 < 7",
           "1 -1 1 1.5 0 8\nError: division by zero\n1\n");

    script("powers",
           "PRINT 2 ^ 10, 2 ^ -1, -2 ^ 2, (-2) ^ 3, 2 ^ 3 ^ 2, 2 * 3 ^ 2, "
           "10 ^ 0, 0 ^ 0\nPRINT (-4) ^ 1, 2 ^ -2 ^ 1, 2^1e3 > 1e300\n"
           "PRINT 0 ^ -1\nPRINT 2 ^\nPRINT 1e-200 ^ -2 > 1e300",
           "1024 0.5 -4 -8 512 18 1 1\n-4 0.25 1\nError: division by zero\n"
           "Error: expected number\n1\n");

    reset();
    if (find_function("pow") != NULL) {
        feed("PRINT 4 ^ 0.5, 0 ^ 0.5", NULL);
        check_output("fractional powers use pow()", "2 0\n");
    }

    reset();
    clear_all_functions();  // No pow() registered
    feed_script("PRINT 3 ^ 2, 2 ^ -1\nPRINT 4 ^ 0.5");
    check_output("integer powers without pow()",
                 "9 0.5\nError: fractional powers need pow()\n");

    script("ELSE",
           "IF 1 THEN PRINT \"a\" ELSE PRINT \"b\"\n"
           "IF 0 THEN PRINT \"a\" ELSE PRINT \"b\"\n"
           "IF 1 THEN PRINT \"a\" ELSE PRINT \"b\": PRINT \"rest\"\n"
           "IF 0 THEN PRINT \"a\" ELSE PRINT \"b\": PRINT \"rest\"\n"
           "IF 1 THEN IF 0 THEN PRINT 1 ELSE PRINT 2 ELSE PRINT 3\n"
           "IF 0 THEN IF 1 THEN PRINT 1 ELSE PRINT 2 ELSE PRINT 3\n"
           "IF 0 THEN PRINT 1 ELSE IF 0 THEN PRINT 2 ELSE PRINT 4\n"
           "if 0 then print 1 else print \"x else y\"\n"
           "IF 1 THEN PRINT \"ELSE\" ELSE PRINT 0\n"
           "ELSEWHERE = 9: IF 1 THEN PRINT ELSEWHERE ELSE PRINT 0\n"
           "IF 1 THEN x = 5 ELSE x = 6\nPRINT x",
           "a\nb\na\nb\nrest\n2\n3\n4\nx else y\nELSE\n9\n5\n");

    script("GOSUB and FOR in a THEN branch with ELSE resume on the next line",
           "10 IF 1 THEN GOSUB 100 ELSE PRINT 2: PRINT \"else\"\n"
           "20 IF 1 THEN FOR I = 1 TO 2 ELSE PRINT 9: PRINT \"else\"; I\n"
           "30 NEXT I\n40 IF 0 THEN PRINT 0 ELSE GOSUB 100: PRINT \"after\"\n"
           "50 END\n100 PRINT 100: RETURN\nRUN",
           "100\n100\nafter\n");

    script("ELSE after a number, and REM hides ELSE",
           "IF 0 THEN X = 1ELSE PRINT 2\nIF 1 THEN X = 1ELSE PRINT 2\nPRINT X\n"
           "IF 0 THEN REM x ELSE PRINT 8\nIF 1 THEN REM x ELSE PRINT 8",
           "2\n1\n");

    script("NOT as an operand",
           "PRINT 1 + NOT 0, -NOT 0, 2 ^ NOT 0, 2 * NOT 0 + 1\nX = 1 = NOT 0\n"
           "PRINT X",
           "2 -1 2 0\n1\n");

    script("exact MOD",
           "PRINT 1e17 MOD 7, 123456789012345678 MOD 1000, 1e16 MOD 3, "
           "1e19 MOD 3\nPRINT 1e308 MOD 1e-308 < 1e-308, 2.5 MOD 0.5, "
           "-1e17 MOD 7",
           "5 680 1 1\n1 0 -5\n");

    reset();
    clear_all_functions();  // No pow() registered
    feed_script(
        "PRINT 10 ^ -2 = 0.01, 2 ^ 1e19 > 1e300, 0.5 ^ 1e19, "
        "(-1) ^ 1e19\nPRINT 2 ^ -1e19, 1e-200 ^ -3 > 1e300, "
        "(-1e-200) ^ -3 < -1e300\nPRINT 0 ^ -0.5\nPRINT 0 ^ 0.5");
    check_output("power edge cases without pow()",
                 "1 1 0 1\n0 1 1\nError: division by zero\n"
                 "Error: fractional powers need pow()\n");

    script("ELSE with line numbers",
           "10 IF n THEN 40 ELSE 30\n20 END\n"
           "30 PRINT \"zero\": n = 1: GOTO 10\n40 PRINT \"one\"\nn = 0\nRUN",
           "zero\none\n");

    script("ELSE errors",
           "IF 1 THEN PRINT 1 2 ELSE PRINT 3\nIF 1 THEN 10 20 ELSE 30\n"
           "IF 0 THEN 1 ELSE 70000\nIF 1 THEN PRINT 1 ELSE\n"
           "IF 0 THEN PRINT 1 ELSE\nELSE PRINT 1",
           "1Error: expected ',' or ';' in PRINT\n"
           "Error: Unexpected characters at end\n"
           "Error: invalid IF-THEN line number\n"
           "1\nError: expected number\nError: reserved word 'ELSE'\n");
}
/*----------------------------------------------------------------------------*/
static void test_strings(void) {
    script("string variables and concatenation",
           "A$ = \"Hello\"\nB$ = A$ + \", \" + \"world\"\nPRINT B$\n"
           "a$ = \"lower\"\nPRINT a$; A$\nA = 5\nPRINT A; A$\n"
           "E$ = \"\"\nPRINT \"[\"; E$; \"]\"\nPRINT (A$ + \"!\")\n"
           "A$ = A$ + A$: PRINT A$",
           "Hello, world\nlowerHello\n5Hello\n[]\nHello!\nHelloHello\n");

    script(
        "string comparisons",
        "A$ = \"abc\"\nPRINT A$ = \"abc\", A$ <> \"abc\", \"abc\" < \"abd\", "
        "\"b\" > \"abc\", \"ab\" < \"abc\", \"\" < \"a\", \"a\" <= \"a\", "
        "\"a\" >= \"b\"\n"
        "IF A$ = \"abc\" AND 1 THEN PRINT \"yes\"\n"
        "IF NOT A$ = \"x\" THEN PRINT \"not x\"\n"
        "X = A$ + \"d\" = \"abcd\"\nPRINT X\n"
        "PRINT (A$ = \"abc\") + 1, (\"a\" + \"b\" = \"ab\")\n"
        "IF A$ = \"x\" THEN PRINT 1 ELSE PRINT \"else\"\n"
        "PRINT \"B\" < \"a\"",
        "1 0 1 1 1 1 1 0\nyes\nnot x\n1\n2 1\nelse\n1\n");

    script(
        "string functions",
        "S$ = \"BASIC\"\nPRINT LEN(S$), LEN(\"\"), ASC(S$), ASC(\"a\")\n"
        "PRINT LEFT$(S$, 2); \"|\"; RIGHT$(S$, 3); \"|\"; MID$(S$, 2, 3); "
        "\"|\"; MID$(S$, 3)\n"
        "PRINT LEFT$(S$, 0); \"|\"; LEFT$(S$, 99); \"|\"; RIGHT$(S$, 9); "
        "\"|\"; MID$(S$, 9); \"|\"; MID$(S$, 1, 0); \"|\"; MID$(S$, 2.9, 1.9)\n"
        "PRINT CHR$(65) + CHR$(98), STR$(1 / 4), STR$(-3), STR$(1e20)\n"
        "PRINT VAL(\"12.5abc\"), VAL(\"abc\"), VAL(\" -3\"), VAL(\"nan\"), "
        "VAL(STR$(42)) + 1\n"
        "PRINT INSTR(S$, \"SIC\"), INSTR(S$, \"x\"), INSTR(S$, \"\")\n"
        "print len(S$), left$(\"abc\", 1), Mid$(\"abc\", 2)\n"
        "PRINT LEN(LEFT$(S$ + S$, 7))",
        "5 0 66 97\nBA|SIC|ASI|SIC\n|BASIC|BASIC|||A\n"
        "Ab 0.25 -3 1e+20\n12.5 0 -3 0 43\n3 0 1\n5 a bc\n7\n");

    script(
        "string errors",
        "PRINT LEN(5)\nA$ = 5\nA = \"x\"\nPRINT \"a\" + 1\nPRINT 1 + \"a\"\n"
        "PRINT \"a\" AND 1\nPRINT CHR$(0)\nPRINT CHR$(256)\nPRINT ASC(\"\")\n"
        "PRINT LEFT$(\"a\", -1)\nPRINT MID$(\"abc\", 0)\nPRINT NOPE$\n"
        "PRINT FOO$(1)\nFOR A$ = 1 TO 2\nNEXT A$\nPRINT LEFT$(\"a\")\n"
        "PRINT LEN(\"a\", 1)\nPRINT 1 + A$ = \"x\"\nX$ = \"a\" \"b\"\n"
        "PRINT \"a\" * 2",
        "Error: type mismatch\nError: type mismatch\nError: type mismatch\n"
        "Error: type mismatch\nError: type mismatch\nError: type mismatch\n"
        "Error: invalid argument\nError: invalid argument\n"
        "Error: invalid argument\nError: invalid argument\n"
        "Error: invalid argument\nError: undefined variable 'NOPE$'\n"
        "Error: unknown function 'FOO$'\nError: type mismatch\n"
        "Error: type mismatch\nError: expected ','\nError: expected ')'\n"
        "Error: type mismatch\nError: Unexpected characters at end\n"
        "Error: type mismatch\n");

    reset();
    static char long_line[300];
    snprintf(long_line, sizeof(long_line), "A$ = \"%0*d\"",
             G2BASIC_MAX_STRING_LENGTH, 0);
    check_int("longest string", 0, feed(long_line, NULL));
    feed_script("PRINT LEN(A$)\nB$ = A$ + \"x\"\nPRINT LEN(A$ + \"\")");
    char expected[64];
    snprintf(expected, sizeof(expected), "%d\nError: string too long\n%d\n",
             G2BASIC_MAX_STRING_LENGTH, G2BASIC_MAX_STRING_LENGTH);
    check_output("string length limit", expected);

    script("failed string assignment keeps the old value",
           "A$ = \"old\"\nA$ = \"new\" + NOPE$\nPRINT A$",
           "Error: undefined variable 'NOPE$'\nold\n");

    script("string variables in programs and IF",
           "10 N$ = \"\"\n20 FOR I = 1 TO 3\n30 N$ = N$ + CHR$(64 + I)\n"
           "40 NEXT I\n50 IF LEN(N$) = 3 THEN PRINT N$ ELSE PRINT \"?\"\nRUN",
           "ABC\n");

    static const char* const answers[] = {
        "Ann, 42", "  Bob  ", "\"a, b\", 1", "\"open", "x,y", "\"x,y\"", NULL};
    reset();
    input_lines = answers;
    feed_script(
        "INPUT \"Name, age\"; N$, AGE: PRINT N$; \"/\"; AGE\n"
        "INPUT S$: PRINT \"[\"; S$; \"]\"\n"
        "INPUT Q$, Z: PRINT \"[\"; Q$; \"]\"; Z\nINPUT T$: PRINT T$");
    check_output("INPUT strings",
                 "Name, age? Ann/42\n? [Bob]\n? [a, b]1\n"
                 "? ?Redo from start\n? ?Redo from start\n? x,y\n");

    reset();
    check_int("LEN is a built-in", -1,
              g2basic_register_function("len", 1, fn_sum));
    check_int("Instr is a built-in", -1,
              g2basic_register_function("Instr", 1, fn_sum));
    feed_script("LEN = 3\nPRINT LEN, LEN(\"ab\")");
    check_output("a number variable may be called LEN", "3 2\n");
}
/*----------------------------------------------------------------------------*/
static int counted_calls = 0;

static double fn_counted(double args[], int count) {
    (void)count;
    counted_calls++;
    return args[0];
}

/* Nests 7 levels: parentheses, LEFT$ arguments, and comparisons. */
static const char deep_left[] =
    "X = (LEFT$(\"a\", (LEFT$(\"a\", (LEFT$(\"a\", f(1)) = \"a\")) = "
    "\"a\")) = \"a\")";

static void test_strings_evaluate_once(void) {
    reset();
    g2basic_register_function("f", 1, fn_counted);
    static const char* const lines[] = {
        "PRINT LEFT$(\"a\", f(1)) = \"a\"",
        "PRINT (LEFT$(\"a\", f(1)) = \"a\")",
        G2BASIC_MAX_NESTING >= 8 ? deep_left : "X = f(1)",
        "PRINT LEFT$(\"abc\", f(2)); MID$(\"abc\", f(2), f(1))",
        "IF NOT (LEFT$(\"a\", f(1)) + \"b\" = \"x\") THEN A$ = "
        "LEFT$(\"q\", f(1))",
        NULL};
    static const int expected_calls[] = {1, 1, 1, 3, 2};
    for (int i = 0; lines[i] != NULL; i++) {
        counted_calls = 0;
        feed(lines[i], NULL);
        check_int(lines[i], expected_calls[i], counted_calls);
    }
    check_output("results of the evaluate-once lines", "1\n1\nabb\n");

    script("type errors around strings",
           "PRINT (\"a\"\nPRINT (\"a\" + (\"b\" = \"b\"))\nA$ = \"x\" - 1\n"
           "A$ = \"x\" * 2\nA$ = \"b\" = \"c\"\nA$ = \"x\" AND 1\nA$ = (1)\n"
           "PRINT VAL(\"inf\"), VAL(\" nan\"), VAL(\"-.5x\"), VAL(\"+2\")",
           "Error: expected ')'\nError: type mismatch\nError: type mismatch\n"
           "Error: type mismatch\nError: type mismatch\nError: type mismatch\n"
           "Error: type mismatch\n0 0 -0.5 2\n");
}
/*----------------------------------------------------------------------------*/
static void test_arrays(void) {
    script("number arrays",
           "DIM A(5)\nPRINT A(0), A(5)\nA(2) = 7: A(5) = A(2) * 2\n"
           "PRINT A(2); A(5)\nFOR I = 0 TO 5: A(I) = I * I: NEXT I\n"
           "PRINT A(3), A(1 + 1), A(2.9)\nA (1) = 9\nPRINT A (1)\n"
           "A = 4\nPRINT A, A(A)",
           "0 0\n714\n9 4 4\n9\n4 16\n");

    script("several dimensions and DIM lists",
           "DIM M(2, 3), C(1, 1, 1), B$(2)\nM(2, 3) = 23: M(1, 0) = 10\n"
           "PRINT M(2, 3); \" \"; M(1, 0); \" \"; M(0, 3)\n"
           "C(1, 1, 1) = 111: C(1, 0, 1) = 101\nPRINT C(1, 1, 1), C(1, 0, 1)\n"
           "B$(1) = \"one\": B$(2) = B$(1) + \"!\"\n"
           "PRINT \"[\"; B$(0); \"]\"; B$(2); LEN(B$(1))",
           "23 10 0\n111 101\n[]one!3\n");

    script("arrays in programs",
           "10 DIM F(10)\n20 F(0) = 0: F(1) = 1\n"
           "30 FOR I = 2 TO 10: F(I) = F(I - 1) + F(I - 2): NEXT I\n"
           "40 PRINT F(10)\nRUN\nRUN",
           "55\n55\n");

    script("DIM again replaces the array",
           "DIM A(3)\nA(3) = 5\nDIM A(1)\nPRINT A(0)\nPRINT A(3)\n"
           "DIM S$(1): S$(1) = \"x\": DIM S$(2): PRINT \"[\"; S$(1); \"]\"",
           "0\nError: subscript out of range\n[]\n");

    script("array errors",
           "PRINT Z(1)\nZ(1) = 2\nDIM A(2)\nPRINT A(3)\nPRINT A(-1)\n"
           "PRINT A(1, 1)\nDIM T(1, 1, 1, 1)\nDIM B(2000000)\n"
           "DIM C(1000, 1000, 1000)\nDIM\nDIM 5\nDIM X\nDIM min(3)\n"
           "DIM LEFT$(2)\nA$(1) = \"x\"\nDIM D$(1)\nD$(1) = 5\nD(1) = 1\n"
           "PRINT A(nope)\nA(1) = \"x\"\nPRINT A(0/0)",
           "Error: unknown function 'Z'\n"
           "Error: array 'Z' not dimensioned\n"
           "Error: subscript out of range\nError: subscript out of range\n"
           "Error: wrong number of subscripts\nError: too many subscripts\n"
           "Error: array too large\nError: array too large\n"
           "Error: expected array name after DIM\n"
           "Error: expected array name after DIM\nError: expected '('\n"
           "Error: 'min' is a function\nError: 'LEFT$' is a function\n"
           "Error: array 'A$' not dimensioned\nError: type mismatch\n"
           "Error: array 'D' not dimensioned\n"
           "Error: undefined variable 'nope'\nError: type mismatch\n"
           "Error: division by zero\n");

    reset();
    g2basic_register_function("f", 1, fn_counted);
    feed_script("DIM A(3)");
    counted_calls = 0;
    feed_script("A(f(1)) = f(2)\nPRINT A(f(1))");
    check_int("subscripts are evaluated once", 3, counted_calls);
    check_output("element assigned through function calls", "2\n");

    static const char* const answers[] = {"4, x y", NULL};
    reset();
    input_lines = answers;
    feed_script(
        "DIM N(2), S$(2)\nINPUT N(1), S$(2)\nPRINT N(1); S$(2)\n"
        "INPUT N(3)");
    check_output("INPUT into array elements",
                 "? 4x y\nError: subscript out of range\n");
    check_int("bad subscript reads no input", 1, input_calls);

    reset();
    feed_script("DIM g(2): g(1) = 5");
    check_int("a function cannot hide an array", -1,
              g2basic_register_function("g", 1, fn_counted));
    feed_script("PRINT g(1)\nDIM h(-1)");
    check_output("array kept, negative bound refused",
                 "5\nError: subscript out of range\n");

    script("names of arrays, variables, and functions",
           "DIM X(2)\nX = 1: X$ = \"s\": X(1) = 2\nPRINT X; X$; X(1)\n"
           "DIM dim_ok(1)\ndim_ok(1) = 3: PRINT dim_ok(1)",
           "1s2\n3\n");
}
/*----------------------------------------------------------------------------*/
static int keys[8];
static int key_count = 0;
static int key_index = 0;

static int read_key(void) {
    return key_index < key_count ? keys[key_index++] : -1;
}

static void collect_line(void* user, int number, const char* text) {
    capture_printf("%s|%d|%s\n", (const char*)user, number, text);
}

static void test_host_hooks(void) {
    reset();
    feed_script("30 PRINT \"c: d\"\n10 REM first\n20 x = 1");
    check_int("list counts lines", 3, g2basic_list(collect_line, "u"));
    check_output("list passes lines in order",
                 "u|10|REM first\nu|20|x = 1\nu|30|PRINT \"c: d\"\n");
    check_int("list without a callback", 3, g2basic_list(NULL, NULL));
    feed("NEW", NULL);
    check_int("list of an empty program", 0, g2basic_list(collect_line, "u"));

    reset();
    g2basic_set_random_seed(42);
    feed("a = RND(1): b = RND(1): c = RND(0)", NULL);
    g2basic_set_random_seed(42);
    feed_script(
        "PRINT a = RND(1), b = RND(1), c = b, a <> b\n"
        "x = rnd(-3): y = RND(1): z = RND(-3): PRINT x = z\n"
        "n = 0: FOR i = 1 TO 1000: r = RND(1): n = n + (r < 0 OR r >= 1): "
        "NEXT i: PRINT n\n"
        "PRINT RND(0/0)\nPRINT RND()\nRND = 5: PRINT RND");
    check_output("RND",
                 "1 1 1 1\n1\n0\nError: division by zero\n"
                 "Error: expected number\n5\n");
    check_int("RND is a built-in", -1,
              g2basic_register_function("Rnd", 1, fn_sum));

    reset();
    double first = 0.0;
    double again = 0.0;
    feed("q = RND(1)", &first);
    reset();
    feed("q = RND(1)", &again);
    check_true(first == again && first >= 0.0 && first < 1.0,
               "init seeds RND the same way", NULL);

    reset();
    feed("PRINT \"[\"; INKEY$; \"]\"", NULL);
    keys[0] = 'a';
    keys[1] = 0;
    keys[2] = 300;
    keys[3] = 'z';
    key_count = 4;
    key_index = 0;
    g2basic_set_key_reader(read_key);
    feed_script(
        "k$ = INKEY$ + inkey$ + INKEY$ + INKEY$ + INKEY$\n"
        "PRINT \"[\"; k$; \"]\"; LEN(k$)\nINKEY$ = \"x\"\nINPUT INKEY$\n"
        "DIM INKEY$(2)\nPRINT INKEY$(1)");
    check_output(
        "INKEY$",
        "[]\n[az]2\nError: reserved word 'INKEY$'\n"
        "Error: reserved word 'INKEY$'\nError: 'INKEY$' is a function\n"
        "Error: unknown function 'INKEY$'\n");
    check_int("INKEY$ reads one key per use", 4, key_index);
    g2basic_init(capture);
    output_len = 0;
    feed("PRINT LEN(INKEY$)", NULL);
    check_output("init clears the key reader", "0\n");
}
/*----------------------------------------------------------------------------*/
static void test_goto_gosub(void) {
    script(
        "GOTO and GOSUB errors",
        "GOTO x\nGOTO 70000\nGOSUB x\nGOSUB 70000\nRETURN\nGOTO 5\nGOSUB 5\n"
        "10 GOSUB 99\nRUN",
        "Error: GOTO requires a line number\nError: invalid GOTO line number\n"
        "Error: GOSUB requires a line number\nError: invalid GOSUB line "
        "number\n"
        "Error: RETURN without matching GOSUB\n"
        "Error: line 5 not found\nError: line 5 not found\n"
        "Error in line 10: line 99 not found\n");

    script("nested GOSUB and RETURN at the end of the program",
           "10 GOSUB 100: PRINT \"a\"\n20 GOSUB 200\n30 END\n100 GOSUB 200: "
           "RETURN\n"
           "200 PRINT \"s\": RETURN\nRUN",
           "s\na\ns\n");

    script("backward GOTO loop",
           "10 i = 0\n20 i = i + 1: IF i < 3 THEN 20\n30 PRINT i\nRUN", "3\n");

    script("immediate GOSUB returns to the immediate line",
           "100 PRINT \"in\": RETURN\nGOSUB 100: PRINT \"out\": GOSUB 100",
           "in\nout\nin\n");
}

static void test_for_next(void) {
    script("FOR with STEP",
           "FOR I = 10 TO 1 STEP -3: PRINT I;: NEXT I: PRINT\n"
           "FOR I = 0 TO 1 STEP 0.25: PRINT I;\",\";: NEXT I: PRINT\n"
           "FOR I = 5 TO 1: PRINT I: NEXT I\nPRINT I\n"
           "for j = 1 to 2 step 1: print j: next j",
           "10741\n0,0.25,0.5,0.75,1,\n5\n5\n1\n2\n");

    script(
        "FOR with expressions and nested loops across lines",
        "n = 2\n10 FOR A = n - 1 TO n * 1\n20 FOR B = A TO 2\n30 PRINT A; B\n"
        "40 NEXT B\n50 NEXT A\n60 PRINT \"done\"\nRUN",
        "11\n12\n22\ndone\n");

    script("FOR as the last statement of the program",
           "10 PRINT 1: FOR I = 1 TO 3\nRUN\n20 NEXT I\nRUN", "1\n1\n");

    reset();
    g2basic_register_function("nan_", 0, fn_nan);
    feed_script(
        "FOR 1 = 2 TO 3\nFOR I 1 TO 3\nFOR I = 1 3\nFOR I = nope TO 3\n"
        "FOR I = 1 TO nope\nFOR I = 1 TO 3 STEP nope\nNEXT\nNEXT I\n"
        "FOR I = 1 TO 2: FOR J = 1 TO 2: NEXT I\n"
        "FOR K = 1 TO 2: K = nan_(): NEXT K");
    check_output(
        "FOR and NEXT errors",
        "Error: expected variable name after FOR\n"
        "Error: expected '=' after FOR variable\n"
        "Error: expected TO after FOR start value\n"
        "Error: undefined variable 'nope'\nError: undefined variable 'nope'\n"
        "Error: undefined variable 'nope'\n"
        "Error: expected variable name after NEXT\n"
        "Error: NEXT without matching FOR\n"
        "Error: NEXT variable doesn't match FOR variable\n"
        "Error: FOR variable not found\n");
}

static void test_input(void) {
    static const char* const values[] = {"3", "4, 5\r\n", NULL};
    reset();
    input_lines = values;
    feed("INPUT a: INPUT \"b, c\"; b, c: PRINT a + b + c", NULL);
    check_output("INPUT values", "? b, c? 12\n");

    static const char* const retries[] = {
        "",     "1",  "1, 2, 3",           "1 2", "nan",
        "x, 2", "1,", "  -1.5e1 , 0x10  ", NULL};
    reset();
    input_lines = retries;
    feed("INPUT \"p\", x, y: PRINT x; y", NULL);
    check_output("INPUT retries invalid lines",
                 "p?Redo from start\np?Redo from start\np?Redo from start\n"
                 "p?Redo from start\np?Redo from start\np?Redo from start\n"
                 "p?Redo from start\np-1516\n");

    static const char* const long_line[] = {
        "1234567890123456789012345678901234567890123456789012345678901234567890"
        "123456789012345678901234567890123456789012345678901234567890123456789"
        "0",
        "7", NULL};
    reset();
    input_lines = long_line;
    feed("INPUT x: PRINT x", NULL);
    // The reader gets G2BASIC_INPUT_BUFFER_SIZE bytes, so the line is cut to
    // 127 digits, which still form a valid number.
    check_output("INPUT line longer than the buffer is cut",
                 "? 1.23456789012346e+126\n");

    script("INPUT syntax errors",
           "INPUT\nINPUT 1\nINPUT \"p\" x\nINPUT \"p\nINPUT x,\n"
           "INPUT a, b, c, d, e, f, g, h, i",
           "Error: expected variable name after INPUT\n"
           "Error: expected variable name after INPUT\n"
           "Error: expected ';' or ',' after INPUT prompt\n"
           "Error: unterminated string\n"
           "Error: expected variable name after INPUT\n"
           "Error: too many INPUT variables\n");
    check_int("syntax errors never read input", 0, input_calls);

    script("INPUT interrupted in a program",
           "x = 1\n10 INPUT x\n20 PRINT \"no\"\nRUN\nPRINT x",
           "? Error in line 10: input interrupted\n1\n");

    reset();
    g2basic_set_input(NULL);
    feed("INPUT x", NULL);
    check_output("INPUT without a reader",
                 "Error: INPUT not supported by host\n");

    reset();
    input_lines = values;
    g2basic_init(capture);
    feed("INPUT x", NULL);
    check_output("init clears the reader",
                 "Error: INPUT not supported by host\n");
}

static void test_break(void) {
    reset();
    break_after = 5;
    feed_script("10 x = 0\n20 x = x + 1: GOTO 20\nRUN");
    break_after = -1;
    feed("PRINT x", NULL);
    check_output("break stops a program", "Break in line 20\n2\n");

    reset();
    break_after = 3;
    feed("FOR i = 1 TO 10: PRINT i;: NEXT i", NULL);
    check_output("break stops an immediate line", "1Break\n");

    reset();
    break_after = 0;
    feed("10 PRINT 1", NULL);
    check_int("RUN stopped by break returns -2", -2, feed("RUN", NULL));
    check_int("immediate line stopped by break returns -2", -2,
              feed("PRINT 2", NULL));
    check_output("break before the first statement",
                 "Break in line 10\nBreak\n");

    reset();
    feed("100 PRINT 1: RETURN", NULL);
    break_after = 1;
    check_int("break after GOSUB into the program", -2,
              feed("GOSUB 100", NULL));
    check_output("break after GOSUB into the program", "Break in line 100\n");

    reset();
    feed_script("10 FOR i = 1 TO 3: NEXT i\nRUN");
    // FOR, then NEXT three times: NEXT jumps back to itself, not to FOR.
    check_int("break checked before every statement", 4, break_checks);

    reset();
    break_after = 0;
    g2basic_set_break_check(NULL);
    feed("PRINT 3", NULL);
    check_output("break check disabled with NULL", "3\n");

    reset();
    break_after = 0;
    g2basic_init(capture);
    feed("PRINT 4", NULL);
    check_output("init clears the break check", "4\n");
}

/* Build a line that nests one construct depth levels deep. */
static const char* nested_line(const char* kind, int depth) {
    static char line[1024];
    size_t len = 0;
    if (strcmp(kind, "if") == 0) {
        for (int i = 0; i < depth; i++) {
            len += (size_t)snprintf(line + len, sizeof(line) - len,
                                    "IF 1 = 1 THEN ");
        }
        snprintf(line + len, sizeof(line) - len, "PRINT 7");
        return line;
    }
    const char* open = strcmp(kind, "parentheses") == 0 ? "("
                       : strcmp(kind, "unary") == 0     ? "- "
                       : strcmp(kind, "not") == 0       ? "NOT "
                       : strcmp(kind, "power") == 0     ? "1 ^ "
                                                        : "min(";
    const char* close =
        strcmp(kind, "parentheses") == 0 || strcmp(kind, "calls") == 0 ? ")"
                                                                       : "";
    len = (size_t)snprintf(line, sizeof(line), "PRINT ");
    for (int i = 0; i < depth; i++) {
        len += (size_t)snprintf(line + len, sizeof(line) - len, "%s", open);
    }
    len += (size_t)snprintf(line + len, sizeof(line) - len, "7");
    for (int i = 0; i < depth; i++) {
        len += (size_t)snprintf(line + len, sizeof(line) - len, "%s", close);
    }
    return line;
}

static void test_nesting_limit(void) {
    static const char* const kinds[] = {"parentheses", "unary", "calls",
                                        "if",          "not",   "power"};
    for (size_t i = 0; i < sizeof(kinds) / sizeof(kinds[0]); i++) {
        reset();
        check_int(kinds[i], 0,
                  feed(nested_line(kinds[i], G2BASIC_MAX_NESTING), NULL));
        check_int(kinds[i], -1,
                  feed(nested_line(kinds[i], G2BASIC_MAX_NESTING + 1), NULL));
        check_true(
            strstr(output, "Error: expression too deeply nested\n") != NULL,
            kinds[i], output);
    }
}

/* Run a scenario with the N-th allocation failing, for every N until the
 * scenario completes without a failure. The interpreter must never crash and
 * must work normally afterwards. */
static void test_allocation_failures(void) {
    static const char* const scenario[] = {
        "10 FOR i = 1 TO 2: GOSUB 100: NEXT i",
        "20 INPUT \"v\"; value, other, word$",
        "30 PRINT \"sum\"; value + other + total; LEFT$(word$ + \"!\", 9)",
        "40 s$ = word$ + MID$(word$, 2): IF s$ <> \"\" THEN t$ = s$",
        "50 DIM q$(2), r(1, 3): q$(1) = s$: r(1, 2) = LEN(q$(1)): DIM q$(3)",
        "100 total = total + i: RETURN",
        "total = 0",
        "RUN",
        "a_rather_long_variable_name_for_allocation = 1",
        "PRINT a_rather_long_variable_name_for_allocation; max(4, 2)",
        NULL};
    static const char* const answers[] = {"1, 2, xyz", NULL};

    long needed = -1;
    for (long fail_at = 0; fail_at < 1000; fail_at++) {
        reset();
        g2basic_register_function("answer", 0, fn_answer);
        input_lines = answers;
        allocation_count = 0;
        allocations_left = fail_at;
        for (int i = 0; scenario[i] != NULL; i++) {
            feed(scenario[i], NULL);
        }
        int exhausted = allocations_left == 0;
        allocations_left = -1;

        // Whatever failed, the interpreter still runs new lines.
        output_len = 0;
        feed("PRINT 6 * 7: z = answer()", NULL);
        if (strncmp(output, "42\n", 3) != 0) {
            check_true(0, "interpreter usable after allocation failure",
                       output);
            return;
        }
        if (!exhausted) {
            needed = fail_at;
            break;
        }
    }
    check_true(needed > 10, "allocation sweep reached the end of the scenario",
               NULL);

    // Specific failures that must be reported, not ignored.
    reset();
    allocations_left = 0;
    feed("PRINT 1", NULL);
    check_output("statement buffer allocation failure",
                 "Error: out of memory\n");

    reset();
    feed("PRINT 1", NULL);  // Allocates the statement buffer
    output_len = 0;
    allocations_left = 0;
    feed("x1 = 1", NULL);
    check_output("identifier allocation failure", "Error: out of memory\n");

    reset();
    feed("PRINT 1", NULL);
    output_len = 0;
    allocations_left = 0;
    feed("PRINT abc", NULL);
    check_output("identifier allocation failure in an expression",
                 "Error: out of memory\n");

    reset();
    feed("PRINT 1", NULL);
    output_len = 0;
    allocations_left = 1;  // The FOR variable name succeeds, the loop fails
    feed("FOR i = 1 TO 2", NULL);
    check_output("FOR allocation failure", "Error: out of memory\n");

    reset();
    feed("PRINT 1", NULL);
    output_len = 0;
    allocations_left = 2;  // Name and loop succeed, the loop's name copy fails
    feed("FOR i = 1 TO 2", NULL);
    check_output("FOR variable allocation failure", "Error: out of memory\n");

    reset();
    feed("100 RETURN", NULL);
    feed("PRINT 1", NULL);
    output_len = 0;
    allocations_left = 0;
    feed("GOSUB 100", NULL);
    check_output("GOSUB allocation failure", "Error: out of memory\n");

    // Storing or replacing a line never loses the old line.
    for (long left = 0; left <= 1; left++) {
        reset();
        feed_script("10 PRINT 1\n20 PRINT 2");
        allocations_left = left;
        double result = 0.0;
        check_int("line store allocation failure", -1,
                  feed("10 PRINT 99", &result));
        check_int("new line allocation failure", -1,
                  feed("15 PRINT 15", &result));
        allocations_left = -1;
        feed("LIST", NULL);
        check_output("program unchanged after allocation failure",
                     "Error: out of memory\nError: out of memory\n10 PRINT "
                     "1\n20 PRINT 2\n");
    }

    // Assignments report failure and leave the variable undefined.
    for (long left = 1; left <= 2; left++) {
        reset();
        feed("PRINT 1", NULL);
        output_len = 0;
        allocations_left = left;  // The identifier copy succeeds
        check_int("assignment allocation failure", -1, feed("x = 5", NULL));
        allocations_left = -1;
        feed("PRINT x", NULL);
        check_output("variable not created",
                     "Error: out of memory\nError: undefined variable 'x'\n");
    }
    reset();
    feed("x = 1: PRINT 1", NULL);
    output_len = 0;
    allocations_left = 1;  // Only the identifier copy: x already exists
    check_int("assignment to an existing variable needs no new memory", 0,
              feed("x = 5", NULL));
    allocations_left = -1;
    feed("PRINT x", NULL);
    check_output("existing variable assigned", "5\n");

    reset();
    feed("PRINT 1", NULL);
    output_len = 0;
    allocations_left =
        3;  // Name, loop, and loop name succeed; the variable fails
    feed("FOR i = 1 TO 2", NULL);
    allocations_left = -1;
    feed("NEXT i", NULL);
    check_output("FOR variable failure pushes no loop",
                 "Error: out of memory\nError: NEXT without matching FOR\n");

    static const char* const one_value[] = {"7", NULL};
    reset();
    input_lines = one_value;
    feed("PRINT 1", NULL);
    output_len = 0;
    allocations_left =
        1;  // The INPUT variable name succeeds, the variable fails
    feed("INPUT v", NULL);
    check_output("INPUT variable allocation failure",
                 "? Error: out of memory\n");

    static const char* const two_values[] = {"1, 2", NULL};
    for (long left = 2; left <= 5; left++) {
        reset();
        input_lines = two_values;
        feed("PRINT 1", NULL);
        output_len = 0;
        allocations_left = left;  // Both names succeed, p or q fails
        feed("INPUT p, q", NULL);
        allocations_left = -1;
        feed("PRINT p", NULL);
        check_output("failed INPUT assigns none of its variables",
                     "? Error: out of memory\nError: undefined variable 'p'\n");
    }

    reset();
    allocations_left = 0;
    check_int("function allocation failure", -1,
              g2basic_register_function("f", 0, fn_answer));
    allocations_left = 1;
    check_int("function name allocation failure", -1,
              g2basic_register_function("f", 0, fn_answer));
    allocations_left = -1;
    check_int("register after failures", 0,
              g2basic_register_function("f", 0, fn_answer));
}

/*----------------------------------------------------------------------------*/
int main(void) {
    test_parse_contract();
    test_program_editing();
    test_values_and_expressions();
    test_functions();
    test_number_output();
    test_print();
    test_statements_and_lines();
    test_if();
    test_operators();
    test_strings();
    test_strings_evaluate_once();
    test_arrays();
    test_host_hooks();
    test_goto_gosub();
    test_for_next();
    test_input();
    test_break();
    test_nesting_limit();
    test_allocation_failures();

    g2basic_init(NULL);  // Release program, variables, and functions
    free(statement_buffer);
    statement_buffer = NULL;

    if (failures != 0) {
        printf("%d of %d checks failed\n", failures, checks);
        return 1;
    }
    printf("PASS: %d checks\n", checks);
    return 0;
}
/*----------------------------------------------------------------------------*/
