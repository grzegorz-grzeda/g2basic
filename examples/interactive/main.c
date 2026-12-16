/**
 * @file main.c
 * @brief G2Basic Interactive Interpreter Main Program
 *
 * This file contains the main interactive REPL (Read-Eval-Print Loop) for
 * the G2Basic interpreter. It provides a command-line interface that allows
 * users to enter BASIC language statements interactively.
 *
 * Features:
 * - Interactive command-line interface
 * - Real-time BASIC statement execution
 * - Program line entry and management
 * - Immediate expression evaluation
 * - Error reporting and handling
 *
 * The program accepts both immediate statements (executed right away) and
 * numbered program lines (stored for later execution with RUN command).
 *
 * @author G2Basic Development Team
 * @version 0.0.1
 * @date 2025
 * @copyright SPDX-License-Identifier: MIT
 */

/*----------------------------------------------------------------------------*/
/* SPDX-License-Identifier: MIT */
/*----------------------------------------------------------------------------*/
#include <ctype.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "g2basic.h"

/*----------------------------------------------------------------------------*/

/** @brief Maximum length of input lines from user */
#define MAX_LINE_LENGTH 256

/** @brief Nonzero while g2basic_parse() runs */
static volatile sig_atomic_t interpreter_busy = 0;
/** @brief Set by Ctrl-C while the interpreter runs */
static volatile sig_atomic_t break_requested = 0;

/*----------------------------------------------------------------------------*/

/**
 * @brief Ctrl-C handler: stops a running program, or exits at the prompt
 */
static void on_interrupt(int signal_number) {
    (void)signal_number;
    if (!interpreter_busy) {
        _Exit(0);
    }
    break_requested = 1;
    signal(SIGINT, on_interrupt);
}

/*----------------------------------------------------------------------------*/

/**
 * @brief Break check passed to g2basic_set_break_check()
 */
static int basic_should_break(void) {
    if (break_requested) {
        break_requested = 0;
        return 1;
    }
    return 0;
}

/*----------------------------------------------------------------------------*/

/**
 * @brief Line reader passed to g2basic_set_input() for INPUT
 */
static int basic_read_line(char* buffer, size_t size) {
    fflush(stdout);
    if (!fgets(buffer, (int)size, stdin) || break_requested) {
        break_requested = 0;
        return 1;  // End of input or Ctrl-C stops INPUT
    }
    return 0;
}

/*----------------------------------------------------------------------------*/

/**
 * @brief Print function for BASIC program output
 *
 * This function is passed to the G2Basic interpreter to handle all output
 * from BASIC PRINT statements. It writes output to stdout and ensures
 * immediate display by flushing the output buffer.
 *
 * @param str The string to print (null-terminated)
 *
 * @note This function is called by the interpreter for all PRINT statements
 * @note Output is immediately flushed to ensure real-time display
 */
static void basic_print(const char* str) {
    printf("%s", str);
    fflush(stdout);  // Ensure immediate output
}

/*----------------------------------------------------------------------------*/

/** @brief Longest program line LOAD accepts, without the newline */
#define MAX_FILE_LINE 1023

/*----------------------------------------------------------------------------*/

/**
 * @brief Write one program line to a file; callback for g2basic_list()
 */
static void save_line(void* user, int number, const char* text) {
    fprintf((FILE*)user, "%d %s\n", number, text);
}

/*----------------------------------------------------------------------------*/

/**
 * @brief Recognize `WORD "name"` with nothing after the closing quote
 *
 * The word is matched in any letter case. On success, the file name is
 * copied into name, which holds size bytes.
 *
 * @return 1 if line has this form, 0 otherwise
 */
static int file_word(const char* line,
                     const char* word,
                     char* name,
                     size_t size) {
    while (isspace((unsigned char)*line)) {
        line++;
    }
    for (; *word != '\0'; word++, line++) {
        if (toupper((unsigned char)*line) != *word) {
            return 0;
        }
    }
    while (isspace((unsigned char)*line)) {
        line++;
    }
    const char* end = *line == '"' ? strchr(line + 1, '"') : NULL;
    if (end == NULL || (size_t)(end - line - 1) >= size || end == line + 1) {
        return 0;
    }
    for (const char* rest = end + 1; *rest != '\0'; rest++) {
        if (!isspace((unsigned char)*rest)) {
            return 0;
        }
    }
    memcpy(name, line + 1, (size_t)(end - line - 1));
    name[end - line - 1] = '\0';
    return 1;
}

/*----------------------------------------------------------------------------*/

/**
 * @brief SAVE "file": write every program line, reporting write errors
 */
static void save_program(const char* name) {
    FILE* file = fopen(name, "w");
    if (file == NULL) {
        printf("Error: cannot open %s\n", name);
        return;
    }
    int count = g2basic_list(save_line, file);
    int failed = ferror(file);
    if (fclose(file) != 0 || failed) {
        printf("Error: cannot write %s\n", name);
        return;
    }
    printf("Saved %d lines\n", count);
}

/*----------------------------------------------------------------------------*/

/**
 * @brief LOAD "file": replace the program with the numbered lines of a file
 *
 * The whole file is read and checked first, so a missing, unreadable, or
 * malformed file leaves the current program as it was. Every non-empty line
 * must start with a line number; nothing in the file is run.
 */
static void load_program(const char* name) {
    FILE* file = fopen(name, "r");
    if (file == NULL) {
        printf("Error: cannot open %s\n", name);
        return;
    }
    char** lines = NULL;
    size_t count = 0;
    size_t number = 0;
    const char* problem = NULL;
    char text[MAX_FILE_LINE + 2];
    while (problem == NULL && fgets(text, sizeof(text), file) != NULL) {
        number++;
        size_t len = strcspn(text, "\r\n");
        if (text[len] == '\0' && !feof(file)) {
            problem = "line too long";
            break;
        }
        text[len] = '\0';
        const char* start = text;
        while (isspace((unsigned char)*start)) {
            start++;
        }
        if (*start == '\0') {
            continue;
        }
        if (!isdigit((unsigned char)*start)) {
            problem = "line without a line number";
            break;
        }
        char** grown = realloc(lines, (count + 1) * sizeof(char*));
        char* copy = malloc(strlen(start) + 1);
        if (grown == NULL || copy == NULL) {
            free(copy);
            lines = grown != NULL ? grown : lines;
            problem = "out of memory";
            break;
        }
        lines = grown;
        lines[count++] = strcpy(copy, start);
    }
    if (problem == NULL && ferror(file)) {
        problem = "cannot read the file";
    }
    fclose(file);

    if (problem != NULL) {
        printf("Error: %s at line %zu of %s; program unchanged\n", problem,
               number, name);
    } else {
        double value;
        g2basic_parse("NEW", &value, NULL);
        for (size_t i = 0; i < count; i++) {
            const char* error = NULL;
            if (g2basic_parse(lines[i], &value, &error) == -1) {
                printf("Error: %s in \"%s\"\n", error, lines[i]);
            }
        }
        printf("Loaded %d lines\n", g2basic_list(NULL, NULL));
    }
    for (size_t i = 0; i < count; i++) {
        free(lines[i]);
    }
    free(lines);
}

/*----------------------------------------------------------------------------*/

/**
 * @brief Handle the host commands SAVE "file" and LOAD "file"
 *
 * The interpreter has no files; a host adds them on top of g2basic_list()
 * and g2basic_parse().
 *
 * @return 1 if the line was one of these commands, 0 otherwise
 */
static int file_command(const char* line) {
    char name[MAX_LINE_LENGTH];
    if (file_word(line, "SAVE", name, sizeof(name))) {
        save_program(name);
        return 1;
    }
    if (file_word(line, "LOAD", name, sizeof(name))) {
        load_program(name);
        return 1;
    }
    return 0;
}

/*----------------------------------------------------------------------------*/

/**
 * @brief Main program entry point
 *
 * Initializes the G2Basic interpreter and runs the interactive REPL
 * (Read-Eval-Print Loop). The program provides a command-line interface where
 * users can:
 *
 * - Enter immediate BASIC statements for execution
 * - Store numbered program lines for later execution
 * - Execute stored programs with the RUN command
 * - Manage and edit BASIC programs interactively
 *
 * The loop continues until the user terminates the program with Ctrl-C, Ctrl-D,
 * or Ctrl-Z. All errors are reported with descriptive messages to help users
 * debug their BASIC programs.
 *
 * @param argc Command line argument count (unused)
 * @param argv Command line argument vector (unused)
 * @return 0 on successful termination
 *
 * @note The program uses stdin for input and stdout for output
 * @note Lines longer than MAX_LINE_LENGTH are truncated
 * @note Empty lines are ignored and do not generate errors
 */
int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;
    char line[MAX_LINE_LENGTH];

    g2basic_init(basic_print);
    g2basic_set_input(basic_read_line);
    g2basic_set_break_check(basic_should_break);
    signal(SIGINT, on_interrupt);

    printf(
        "G2BASIC Interpreter with line numbers. SAVE \"file\" and LOAD "
        "\"file\" store programs.\nCtrl-C stops a program; Ctrl-C at the "
        "prompt or Ctrl-D exits.\n\n");

    while (1) {
        printf("> ");
        if (!fgets(line, sizeof(line), stdin))
            break;
        line[strcspn(line, "\r\n")] = 0;

        if (strlen(line) == 0) {
            continue;
        }

        if (file_command(line)) {
            continue;
        }

        double val;
        const char* error = NULL;
        break_requested = 0;
        interpreter_busy = 1;
        g2basic_parse(line, &val, &error);
        interpreter_busy = 0;
        if (error) {
            printf("Error: %s\n", error);
        }
    }

    return 0;
}
/*----------------------------------------------------------------------------*/
