/**
 * @file g2basic.c
 * @brief G2Basic BASIC Language Interpreter Implementation
 *
 * This file contains the core implementation of the G2Basic interpreter,
 * a lightweight BASIC language interpreter designed for microcontrollers and
 * embedded systems with dynamic memory management.
 *
 * Key features implemented:
 * - Dynamic linked-list based data structures (no fixed limits)
 * - Recursive descent expression parser
 * - Full BASIC language support including:
 *   - Variables and mathematical expressions
 *   - Control flow: IF/THEN, FOR/NEXT loops with proper nesting
 *   - Program flow: GOTO, GOSUB/RETURN with unlimited nesting
 *   - Built-in mathematical functions (sin, cos, sqrt, pow, etc.)
 *   - PRINT statements with configurable output
 *   - Line-based program storage and execution
 * - Memory-safe operations with proper cleanup
 * - Error handling and reporting
 *
 * Architecture:
 * - All data structures use dynamic linked lists (variables, functions, program
 * lines, stacks)
 * - No arbitrary limits on nesting depth or program size (memory permitting)
 * - Configurable output system for different environments
 * - Thread-safe design for single-threaded usage
 *
 * @author Grzegorz Grzęda
 * @version 0.0.1
 * @date 2025
 * @copyright SPDX-License-Identifier: MIT
 */

/*----------------------------------------------------------------------------*/
/* SPDX-License-Identifier: MIT */
/*----------------------------------------------------------------------------*/
#include "g2basic.h"
#include <ctype.h>
#include <float.h>
#include <math.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "g2basic_math.h"
/*----------------------------------------------------------------------------*/

/** @brief Maximum number of arguments allowed for registered functions */
#define MAX_FUNC_ARGS 8

/* Maximum nesting of parentheses, unary signs, function calls, and IF-THEN
 * statements in one line. Parsing recurses once per level, so this bounds C
 * stack use; CMake sets it from G2BASIC_MAX_NESTING. */
#ifndef G2BASIC_MAX_NESTING
#define G2BASIC_MAX_NESTING 32
#endif

/* Size of the line buffer INPUT passes to the host's line reader. It lives on
 * the C stack while INPUT runs; override with -DG2BASIC_INPUT_BUFFER_SIZE. */
#ifndef G2BASIC_INPUT_BUFFER_SIZE
#define G2BASIC_INPUT_BUFFER_SIZE 128
#endif

/* Longest string value in bytes. Strings live on the heap; this bounds how
 * much one value or one concatenation can allocate. Override with
 * -DG2BASIC_MAX_STRING_LENGTH. */
#ifndef G2BASIC_MAX_STRING_LENGTH
#define G2BASIC_MAX_STRING_LENGTH 255
#endif

/** @brief Maximum number of subscripts of an array */
#define MAX_ARRAY_DIMS 3
/* Most elements one array may have. DIM fails with "array too large" above
 * it, before allocating; on a microcontroller, memory usually runs out much
 * earlier. Override with -DG2BASIC_MAX_ARRAY_ELEMENTS. */
#ifndef G2BASIC_MAX_ARRAY_ELEMENTS
#define G2BASIC_MAX_ARRAY_ELEMENTS 1000000
#endif

/** @brief Maximum number of variables one INPUT statement can read */
#define MAX_INPUT_VARS 8

/* Jump targets: -1 means no jump and -2 ends the program. The immediate line
 * uses its own line number, outside the 0 to 65535 range of program lines. */
#define NO_JUMP (-1)
#define END_OF_PROGRAM (-2)
#define IMMEDIATE_LINE_NUMBER (-3)

/*----------------------------------------------------------------------------*/
/* BASIC Language Keywords - These define the supported BASIC language elements
 */

/** @brief IF statement keyword for conditional execution */
#define G2BASIC_KEYWORD_IF "IF"
/** @brief THEN statement keyword for conditional execution */
#define G2BASIC_KEYWORD_THEN "THEN"
/** @brief FOR statement keyword for loop initialization */
#define G2BASIC_KEYWORD_FOR "FOR"
/** @brief TO keyword for FOR loop range specification */
#define G2BASIC_KEYWORD_TO "TO"
/** @brief NEXT statement keyword for loop iteration */
#define G2BASIC_KEYWORD_NEXT "NEXT"
/** @brief GOTO statement keyword for unconditional jump */
#define G2BASIC_KEYWORD_GOTO "GOTO"
/** @brief GOSUB statement keyword for subroutine call */
#define G2BASIC_KEYWORD_GOSUB "GOSUB"
/** @brief PRINT statement keyword for output */
#define G2BASIC_KEYWORD_PRINT "PRINT"
/** @brief RETURN statement keyword for subroutine return */
#define G2BASIC_KEYWORD_RETURN "RETURN"
/** @brief END statement keyword for program termination */
#define G2BASIC_KEYWORD_END "END"
/** @brief INPUT statement keyword for reading numbers from the host */
#define G2BASIC_KEYWORD_INPUT "INPUT"
/** @brief DIM statement keyword for creating arrays */
#define G2BASIC_KEYWORD_DIM "DIM"
/** @brief ELSE keyword for the alternative branch of IF */
#define G2BASIC_KEYWORD_ELSE "ELSE"
/** @brief REM statement keyword for comments */
#define G2BASIC_KEYWORD_REM "REM"

/*----------------------------------------------------------------------------*/

/**
 * @brief Variable storage structure
 *
 * Represents a single variable in the BASIC program. Variables are stored
 * in a dynamically allocated linked list with no arbitrary limits on the
 * number of variables that can be created.
 *
 * All variable names are dynamically allocated and must be freed when the
 * variable is destroyed. Variable values are stored as double precision
 * floating point numbers, supporting both integer and decimal arithmetic.
 *
 * @note Variables are case-sensitive
 * @note Variable names must start with a letter and contain only alphanumeric
 * characters and underscores
 */
typedef struct Variable {
    char* name;            /**< Dynamically allocated variable name string */
    double value;          /**< Variable value (double precision float) */
    struct Variable* next; /**< Pointer to next variable in linked list */
} Variable;
/*----------------------------------------------------------------------------*/
/**
 * @brief String variable: a name ending in '$' and its value
 *
 * A NULL value marks a variable that exists but is undefined; INPUT creates
 * such nodes first so that assigning several values cannot fail halfway.
 */
typedef struct StringVariable {
    char* name;                  /**< Name including the trailing '$' */
    char* value;                 /**< Heap copy of the value, or NULL */
    struct StringVariable* next; /**< Next string variable */
} StringVariable;
/*----------------------------------------------------------------------------*/
/**
 * @brief Array created by DIM: number or string elements, indexed from 0
 */
typedef struct Array {
    char* name;                    /**< Name, with '$' for a string array */
    int dims;                      /**< Number of subscripts, 1 to 3 */
    size_t bounds[MAX_ARRAY_DIMS]; /**< Highest index in each dimension */
    size_t count;                  /**< Number of elements */
    double* numbers;               /**< Elements of a number array */
    char** strings;     /**< Elements of a string array; NULL is "" */
    struct Array* next; /**< Next array */
} Array;

/*----------------------------------------------------------------------------*/

/**
 * @brief Function registration structure
 *
 * Represents a registered function that can be called from BASIC expressions.
 * Functions are stored in a dynamically allocated linked list, allowing
 * unlimited number of custom functions to be registered.
 *
 * Functions can have a fixed number of arguments or be variadic. The function
 * pointer must implement the signature: double func(double[], int)
 *
 * @note Function names are case-sensitive
 * @note Function names must be valid identifiers (alphanumeric + underscore,
 * starting with letter)
 */
typedef struct Function {
    char* name;    /**< Dynamically allocated function name string */
    int arg_count; /**< Number of arguments expected (-1 for variadic functions)
                    */
    double (*func_ptr)(double args[],
                       int count); /**< Pointer to implementing C function */
    struct Function* next; /**< Pointer to next function in linked list */
} Function;

/*----------------------------------------------------------------------------*/

/**
 * @brief Program line storage structure
 *
 * Represents a single line of BASIC program code. Program lines are stored
 * in a dynamically allocated linked list, sorted by line number for proper
 * execution order.
 *
 * Each line contains the original text of the BASIC statement, which is
 * parsed and executed when the program runs. Line numbers must be positive
 * integers and are used for program flow control (GOTO, GOSUB, etc.).
 *
 * @note Line numbers must be unique within a program
 * @note Lines are automatically sorted by line number
 * @note Line text is dynamically allocated and must be freed when destroyed
 */
typedef struct ProgramLine {
    int line_number; /**< Line number for this program line (must be positive)
                      */
    char* text;      /**< Dynamically allocated program line text */
    struct ProgramLine*
        next; /**< Pointer to next program line in sorted linked list */
} ProgramLine;

/*----------------------------------------------------------------------------*/

/**
 * @brief FOR loop state structure
 *
 * Represents the state of a single FOR loop during program execution.
 * FOR loops are stored in a stack implemented as a linked list, allowing
 * unlimited nesting depth of FOR loops.
 *
 * The structure maintains all information needed to properly iterate the
 * loop and return to the correct program location for each iteration.
 * Loop variables are dynamically allocated and automatically managed.
 *
 * @note FOR loops support both positive and negative step values
 * @note Loop variables are automatically created and managed
 * @note Nested FOR loops are fully supported with proper scoping
 */
typedef struct ForLoop {
    char* var_name;      /**< Dynamically allocated loop variable name */
    double start_value;  /**< Starting value for the loop */
    double end_value;    /**< Ending value for the loop */
    double step_value;   /**< Step increment (default 1, can be negative) */
    int for_line_number; /**< Line number of the FOR statement */
    int for_stmt_index;  /**< Index of the FOR statement within its line */
    struct ForLoop*
        next; /**< Pointer to next loop in the stack (linked list) */
} ForLoop;
/*----------------------------------------------------------------------------*/

/**
 * @brief GOSUB call stack entry structure
 *
 * Represents a single GOSUB subroutine call on the call stack. GOSUB calls
 * are stored in a stack implemented as a linked list, allowing unlimited
 * nesting depth of subroutine calls.
 *
 * Each entry stores the line number to return to when the corresponding
 * RETURN statement is executed. The stack maintains proper nesting order
 * for nested GOSUB calls.
 *
 * @note GOSUB calls support unlimited nesting depth
 * @note Each GOSUB must have a corresponding RETURN statement
 * @note Returning past the last statement of the program ends it
 */
typedef struct GosubStackEntry {
    int return_line_number; /**< Line number to return to after RETURN statement
                             */
    int return_stmt_index; /**< Statement index within that line to resume at */
    struct GosubStackEntry*
        next; /**< Pointer to next entry in the stack (linked list) */
} GosubStackEntry;

/*----------------------------------------------------------------------------*/
/* Global Variables - Internal interpreter state */

static Variable* variables_head = NULL; /**< Head of variables linked list */
static StringVariable* string_variables_head = NULL; /**< String variables */
static Array* arrays_head = NULL;                    /**< Arrays from DIM */
static Function* functions_head = NULL; /**< Head of functions linked list */
static ProgramLine* program_head =
    NULL;                         /**< Head of program lines linked list */
static int goto_target = NO_JUMP; /**< Target line of a pending jump */
static int goto_stmt = 0;         /**< Statement index within the target line */
static bool skip_rest_of_line = false; /**< Set by a false IF condition */
/** True while the THEN branch of an IF with ELSE runs. GOSUB and FOR there
 * resume at the next line, because the rest of this line belongs to ELSE. */
static bool in_then_before_else = false;
/** Statement index that is past the end of any line: resume at the next one */
#define NEXT_LINE_STATEMENT (1 << 29)
static ForLoop* for_stack_head =
    NULL; /**< Head of FOR loops stack (linked list) */
static int current_line_index = -1; /**< Current executing line number */
static int current_stmt_index = 0;  /**< Current statement within that line */
static GosubStackEntry* gosub_stack_head =
    NULL; /**< Head of GOSUB stack (linked list) */

// Print function pointer for output
static void (*print_function)(const char* str) =
    NULL; /**< User-provided print function for output */
static int (*input_function)(char* buffer, size_t size) =
    NULL; /**< User-provided line reader for INPUT */
static int (*break_function)(void) =
    NULL; /**< User-provided check that stops a running program */
static int (*key_function)(void) = NULL;    /**< Key reader for INKEY$ */
static unsigned long long random_state = 0; /**< RND generator state */
static double random_last = 0.0;            /**< Last value from RND */

static char* statement_buffer = NULL; /**< Copy of the statement being run */
static size_t statement_capacity = 0; /**< Allocated size of that buffer */

/*----------------------------------------------------------------------------*/

/**
 * @brief Expression parser state structure
 *
 * Maintains the state of the recursive descent parser during expression
 * evaluation and statement parsing. The parser works by advancing through
 * the input string character by character, maintaining position and error
 * state.
 *
 * The parser supports:
 * - Mathematical expressions with operator precedence
 * - Variable references and assignments
 * - Function calls with arguments
 * - BASIC language statements and control flow
 * - Error reporting with position information
 *
 * @note The parser temporarily modifies the input string during parsing
 * @note Error messages are statically allocated string literals
 */
typedef struct {
    const char*
        start;    /**< Beginning of the input string (for position reporting) */
    char* buffer; /**< Mutable copy of the statement that start points to */
    const char* s;   /**< Current parsing cursor position */
    const char* err; /**< Error message string (NULL if no error) */
    unsigned depth;  /**< Current nesting level, at most G2BASIC_MAX_NESTING */
} Parser;
/*----------------------------------------------------------------------------*/
/** @brief A string value under evaluation: heap text and its length */
typedef struct {
    char* text; /**< NUL-terminated heap copy, owned by the holder */
    size_t len; /**< Length in bytes, at most G2BASIC_MAX_STRING_LENGTH */
} Str;

static void str_free(Str* str);
static bool operand_is_string(const char* s);
static bool expression_is_string(const char* s, bool group);
static bool string_followed_by_operator(Parser* p);
static double read_number_element(Parser* p, const char* name);
static bool is_builtin_name(const char* name);
static bool read_string_element(Parser* p, const char* name, Str* out);
static bool parse_element(Parser* p,
                          const char* name,
                          Array** array,
                          size_t* offset);
static bool parse_string_expr(Parser* p, Str* out);
static bool parse_name(Parser* p, char** name, bool* is_string);
static bool call_string_number_function(Parser* p,
                                        const char* name,
                                        double* result);
/*----------------------------------------------------------------------------*/
/* Enter one nesting level; fails with an error instead of recursing deeper.
 * Pair each successful call with leave_nesting() on the success path. Error
 * paths may skip it: a parser with err set is never used again. */
static bool enter_nesting(Parser* p) {
    if (p->depth >= G2BASIC_MAX_NESTING) {
        p->err = "expression too deeply nested";
        return false;
    }
    p->depth++;
    return true;
}
/*----------------------------------------------------------------------------*/
static void leave_nesting(Parser* p) {
    p->depth--;
}
/*----------------------------------------------------------------------------*/
typedef struct Keyword {
    const char* word;
    double (*parser_func)(Parser* p);
} Keyword;
/*----------------------------------------------------------------------------*/
/* Forward declarations (grammar):
   statement := assignment | print_stmt | input_stmt | rem_stmt | dim_stmt |
   goto_stmt | gosub_stmt | return_stmt | if_stmt | for_stmt | next_stmt |
   end_stmt | expr
   line := statement (':' statement)*   (':' inside a string does not split)
   print_stmt := 'PRINT' [print_item ((',' | ';') print_item)* [',' | ';']]
   print_item := STRING | expr
   input_stmt := 'INPUT' [STRING (';' | ',')] target (',' target)*
   target := NAME ['(' subscripts ')'] | NAME$ ['(' subscripts ')']
   rem_stmt := 'REM' any text up to the end of the line
   dim_stmt := 'DIM' NAME '(' expr (',' expr)* ')' (',' NAME '(' ... ')')*
   assignment := NAME ['(' subscripts ')'] '=' expr
               | NAME$ ['(' subscripts ')'] '=' string_expr
   goto_stmt := 'GOTO' NUMBER
   gosub_stmt := 'GOSUB' NUMBER
   return_stmt := 'RETURN'
   if_stmt := 'IF' expr 'THEN' branch ['ELSE' branch]
   branch := NUMBER | statement
   for_stmt := 'FOR' VARIABLE '=' expr 'TO' expr ['STEP' expr]
   next_stmt := 'NEXT' VARIABLE
   expr := and ('OR' and)*
   and := not ('AND' not)*
   not := 'NOT' not | relation
   relation := sum (('='|'<>'|'<'|'>'|'<='|'>=') sum)*
   sum := term (('+'|'-') term)*
   term := unary (('*'|'/'|'MOD') unary)*
   unary := ('+'|'-') unary | power
   power := primary ['^' unary]
   primary := NUMBER | VARIABLE | VARIABLE '(' subscripts ')' |
              function_call | '(' expr ')'
             | 'NOT' binary | string_expr relop string_expr
   string_expr := string_term ('+' string_term)*
   string_term := STRING | NAME$ | NAME$ '(' args ')' | '(' string_expr ')'
   function_call := IDENTIFIER '(' arg_list ')'
   arg_list := expr (',' expr)*
*/
/*----------------------------------------------------------------------------*/
static int g2basic_eval(char* expr, double* result, const char** error);
/*----------------------------------------------------------------------------*/
static double parse_expr(Parser* p);
/*----------------------------------------------------------------------------*/
static double parse_statement(Parser* p);
/*----------------------------------------------------------------------------*/
static const char* skip_ws(const char* p);
/*----------------------------------------------------------------------------*/
static const char* skip_word(const char* p, const char* word);
/*----------------------------------------------------------------------------*/
static double parse_print_statement(Parser* p);
/*----------------------------------------------------------------------------*/
static double parse_goto_statement(Parser* p);
/*----------------------------------------------------------------------------*/
static double parse_if_statement(Parser* p);
/*----------------------------------------------------------------------------*/
static double parse_for_statement(Parser* p);
/*----------------------------------------------------------------------------*/
static double parse_next_statement(Parser* p);
/*----------------------------------------------------------------------------*/
static double parse_gosub_statement(Parser* p);
/*----------------------------------------------------------------------------*/
static double parse_return_statement(Parser* p);
/*----------------------------------------------------------------------------*/
static double parse_end_statement(Parser* p);
/*----------------------------------------------------------------------------*/
static double parse_input_statement(Parser* p);
/*----------------------------------------------------------------------------*/
static double parse_rem_statement(Parser* p);
/*----------------------------------------------------------------------------*/
static double parse_dim_statement(Parser* p);
/*----------------------------------------------------------------------------*/
static const Keyword keywords[] = {
    {G2BASIC_KEYWORD_PRINT, parse_print_statement},
    {G2BASIC_KEYWORD_GOTO, parse_goto_statement},
    {G2BASIC_KEYWORD_IF, parse_if_statement},
    {G2BASIC_KEYWORD_FOR, parse_for_statement},
    {G2BASIC_KEYWORD_NEXT, parse_next_statement},
    {G2BASIC_KEYWORD_GOSUB, parse_gosub_statement},
    {G2BASIC_KEYWORD_RETURN, parse_return_statement},
    {G2BASIC_KEYWORD_END, parse_end_statement},
    {G2BASIC_KEYWORD_INPUT, parse_input_statement},
    {G2BASIC_KEYWORD_REM, parse_rem_statement},
    {G2BASIC_KEYWORD_DIM, parse_dim_statement},
    {NULL, NULL}  // Sentinel
};
/*----------------------------------------------------------------------------*/
static void (*number_output)(double value) = NULL;

static void safe_print(const char* str) {
    if (print_function != NULL) {
        print_function(str);
    }
}
/*----------------------------------------------------------------------------*/
static void safe_printf(const char* format, ...) {
    if (print_function != NULL) {
        char buffer[512];
        va_list args;
        va_start(args, format);
        vsnprintf(buffer, sizeof(buffer), format, args);
        va_end(args);
        print_function(buffer);
    }
}
/*----------------------------------------------------------------------------*/
/* Print len bytes of text that need not be NUL-terminated, in chunks small
 * enough for a stack buffer. */
static void print_span(const char* text, size_t len) {
    char chunk[64];
    while (len > 0) {
        size_t n = len < sizeof(chunk) - 1 ? len : sizeof(chunk) - 1;
        memcpy(chunk, text, n);
        chunk[n] = '\0';
        safe_print(chunk);
        text += n;
        len -= n;
    }
}
/*----------------------------------------------------------------------------*/
static void print_number_value(double value) {
    if (print_function != NULL && number_output != NULL) {
        number_output(value);
    } else {
        safe_printf("%.*g", 15, value);
    }
}
/*----------------------------------------------------------------------------*/
static int is_alpha_or_underscore(char c) {
    return isalpha((unsigned char)c) || c == '_';
}
/*----------------------------------------------------------------------------*/
static int is_alnum_or_underscore(char c) {
    return isalnum((unsigned char)c) || c == '_';
}
/*----------------------------------------------------------------------------*/
/* Case-insensitive comparison of a name with an upper-case built-in name. */
static bool name_is(const char* name, const char* builtin) {
    while (*builtin != '\0') {
        if (toupper((unsigned char)*name) != *builtin) {
            return false;
        }
        name++;
        builtin++;
    }
    return *name == '\0';
}
/*----------------------------------------------------------------------------*/
/* Match an operator word such as AND, in any letter case, that is not the
 * start of a longer identifier. */
static bool match_word(const char* s, const char* word) {
    size_t len = strlen(word);
    for (size_t i = 0; i < len; i++) {
        if (toupper((unsigned char)s[i]) != word[i]) {
            return false;
        }
    }
    return !is_alnum_or_underscore(s[len]);
}
/*----------------------------------------------------------------------------*/
/* Words that cannot be variable or function names. */
static const char* const reserved_words[] = {"AND", "OR",   "NOT",
                                             "MOD", "ELSE", NULL};
/*----------------------------------------------------------------------------*/
/* Copy the identifier at p->s. Returns NULL with p->err set for a reserved
 * word, or NULL with p->err unset when memory runs out. */
static char* parse_identifier(Parser* p) {
    if (!is_alpha_or_underscore(*p->s)) {
        return NULL;
    }
    for (const char* const* word = reserved_words; *word != NULL; word++) {
        if (match_word(p->s, *word)) {
            static char msg[32];
            snprintf(msg, sizeof(msg), "reserved word '%s'", *word);
            p->err = msg;
            return NULL;
        }
    }

    const char* start = p->s;
    const char* end = p->s;
    while (is_alnum_or_underscore(*end)) {
        end++;
    }

    int len = end - start;
    if (len == 0) {
        return NULL;
    }

    char* identifier = (char*)calloc(len + 1, sizeof(char));
    if (identifier == NULL) {
        return NULL;
    }

    strncpy(identifier, start, len);
    identifier[len] = '\0';
    p->s = end;

    return identifier;
}
/*----------------------------------------------------------------------------*/
static double get_variable(const char* name) {
    Variable* current = variables_head;
    while (current != NULL) {
        if (strcmp(current->name, name) == 0) {
            return current->value;
        }
        current = current->next;
    }
    return NAN;
}
/*----------------------------------------------------------------------------*/
/* Assign a variable, creating it if needed. Returns false, leaving all
 * variables unchanged, when a new variable cannot be allocated. */
static bool set_variable(const char* name, double value) {
    Variable* current = variables_head;
    while (current != NULL) {
        if (strcmp(current->name, name) == 0) {
            current->value = value;
            return true;
        }
        current = current->next;
    }

    Variable* new_var = (Variable*)calloc(1, sizeof(Variable));
    if (new_var == NULL) {
        return false;
    }

    // Allocate memory for name
    new_var->name = (char*)calloc(strlen(name) + 1, sizeof(char));
    if (new_var->name == NULL) {
        free(new_var);
        return false;
    }

    strcpy(new_var->name, name);
    new_var->value = value;
    new_var->next = variables_head;  // Insert at head
    variables_head = new_var;
    return true;
}

/*----------------------------------------------------------------------------*/
/* MEMORY MANAGEMENT FUNCTIONS */
/*----------------------------------------------------------------------------*/

/**
 * @brief Clear all variables from memory
 *
 * Frees all dynamically allocated variables and their associated memory.
 * This includes freeing the variable name strings and the variable structures
 * themselves. After calling this function, the variables list will be empty.
 *
 * @note This function is called during interpreter initialization and cleanup
 * @note All variable values are lost when this function is called
 */
static void free_array(Array* array) {
    if (array->strings != NULL) {
        for (size_t i = 0; i < array->count; i++) {
            free(array->strings[i]);
        }
    }
    free(array->strings);
    free(array->numbers);
    free(array->name);
    free(array);
}
/*----------------------------------------------------------------------------*/
static Array* find_array(const char* name) {
    for (Array* a = arrays_head; a != NULL; a = a->next) {
        if (strcmp(a->name, name) == 0) {
            return a;
        }
    }
    return NULL;
}
/*----------------------------------------------------------------------------*/
static void clear_all_variables(void) {
    Variable* current = variables_head;
    while (current != NULL) {
        Variable* to_delete = current;
        current = current->next;
        free(to_delete->name);
        free(to_delete);
    }
    variables_head = NULL;

    StringVariable* string_var = string_variables_head;
    while (string_var != NULL) {
        StringVariable* to_delete = string_var;
        string_var = string_var->next;
        free(to_delete->name);
        free(to_delete->value);
        free(to_delete);
    }
    string_variables_head = NULL;

    Array* array = arrays_head;
    while (array != NULL) {
        Array* to_delete = array;
        array = array->next;
        free_array(to_delete);
    }
    arrays_head = NULL;
}
/*----------------------------------------------------------------------------*/
static StringVariable* find_string_variable(const char* name) {
    for (StringVariable* v = string_variables_head; v != NULL; v = v->next) {
        if (strcmp(v->name, name) == 0) {
            return v;
        }
    }
    return NULL;
}
/*----------------------------------------------------------------------------*/
/* Find or create a string variable; a new one is undefined (NULL value).
 * Returns NULL when memory runs out. */
static StringVariable* ensure_string_variable(const char* name) {
    StringVariable* v = find_string_variable(name);
    if (v != NULL) {
        return v;
    }
    v = (StringVariable*)calloc(1, sizeof(StringVariable));
    if (v == NULL) {
        return NULL;
    }
    v->name = (char*)calloc(strlen(name) + 1, sizeof(char));
    if (v->name == NULL) {
        free(v);
        return NULL;
    }
    strcpy(v->name, name);
    v->next = string_variables_head;
    string_variables_head = v;
    return v;
}

/**
 * @brief Clear all registered functions from memory
 *
 * Frees all dynamically allocated function registrations and their associated
 * memory. This includes freeing the function name strings and the function
 * structures themselves. Built-in functions will be re-registered during
 * interpreter initialization.
 *
 * @note This function is called during interpreter initialization
 * @note All custom registered functions are lost when this function is called
 */
static void clear_all_functions(void) {
    Function* current = functions_head;
    while (current != NULL) {
        Function* to_delete = current;
        current = current->next;
        free(to_delete->name);
        free(to_delete);
    }
    functions_head = NULL;
}

/**
 * @brief Clear all program lines from memory
 *
 * Frees all stored BASIC program lines and their associated memory.
 * This includes freeing the program line text strings and the program line
 * structures themselves. After calling this function, no program will be
 * stored in memory.
 *
 * @note This function is called during interpreter initialization
 * @note The entire stored BASIC program is lost when this function is called
 */
static void clear_all_program_lines(void) {
    ProgramLine* current = program_head;
    while (current != NULL) {
        ProgramLine* to_delete = current;
        current = current->next;
        free(to_delete->text);
        free(to_delete);
    }
    program_head = NULL;
}

/**
 * @brief Clear all FOR loop state from memory
 *
 * Frees all FOR loop state structures and their associated memory.
 * This includes freeing the loop variable name strings and the loop
 * structures themselves. This effectively resets all FOR loop nesting.
 *
 * @note This function is called during interpreter initialization and program
 * execution
 * @note All nested FOR loops are terminated when this function is called
 */
static void clear_all_for_loops(void) {
    ForLoop* current = for_stack_head;
    while (current != NULL) {
        ForLoop* next = current->next;
        if (current->var_name != NULL) {
            free(current->var_name);
        }
        free(current);
        current = next;
    }
    for_stack_head = NULL;
}

/**
 * @brief Clear all GOSUB call stack from memory
 *
 * Frees all GOSUB subroutine call stack entries and their associated memory.
 * This effectively clears all pending RETURN addresses and resets the
 * subroutine call stack to empty.
 *
 * @note This function is called during interpreter initialization and program
 * execution
 * @note All nested GOSUB calls are cleared when this function is called
 */
static void clear_all_gosub_stack(void) {
    GosubStackEntry* current = gosub_stack_head;
    while (current != NULL) {
        GosubStackEntry* next = current->next;
        free(current);
        current = next;
    }
    gosub_stack_head = NULL;
}
/*----------------------------------------------------------------------------*/
static ProgramLine* find_program_line(int line_number) {
    ProgramLine* current = program_head;
    while (current != NULL) {
        if (current->line_number == line_number) {
            return current;
        }
        current = current->next;
    }
    return NULL;
}
/*----------------------------------------------------------------------------*/
/* Store a program line, replacing any line with the same number. Returns
 * false, leaving the program unchanged, when memory runs out. */
static bool insert_program_line_sorted(int line_number, const char* text) {
    ProgramLine* new_line = (ProgramLine*)calloc(1, sizeof(ProgramLine));
    if (new_line == NULL) {
        return false;
    }
    new_line->line_number = line_number;
    new_line->text = (char*)calloc(strlen(text) + 1, sizeof(char));
    if (new_line->text == NULL) {
        free(new_line);
        return false;
    }
    strcpy(new_line->text, text);

    // Find the link that points at the first line not below line_number
    ProgramLine** link = &program_head;
    while (*link != NULL && (*link)->line_number < line_number) {
        link = &(*link)->next;
    }
    if (*link != NULL && (*link)->line_number == line_number) {
        ProgramLine* existing = *link;
        new_line->next = existing->next;
        free(existing->text);
        free(existing);
    } else {
        new_line->next = *link;
    }
    *link = new_line;
    return true;
}
/*----------------------------------------------------------------------------*/
static Function* find_function(const char* name) {
    Function* current = functions_head;
    while (current != NULL) {
        if (strcmp(current->name, name) == 0) {
            return current;
        }
        current = current->next;
    }
    return NULL;
}

/*----------------------------------------------------------------------------*/

/**
 * @brief Register a custom function with the expression evaluator
 *
 * @copydetails g2basic_register_function()
 */
int g2basic_register_function(const char* name,
                              int arg_count,
                              double (*func_ptr)(double[], int)) {
    if (name == NULL || func_ptr == NULL || arg_count < -1 ||
        arg_count > MAX_FUNC_ARGS || !is_alpha_or_underscore(name[0])) {
        return -1;
    }
    for (const char* c = name; *c != '\0'; c++) {
        if (!is_alnum_or_underscore(*c)) {
            return -1;
        }
    }
    for (const char* const* word = reserved_words; *word != NULL; word++) {
        if (match_word(name, *word)) {
            return -1;
        }
    }
    // Built-in string functions take precedence in calls, so a function
    // with one of their names could never be called.
    static const char* const string_number_functions[] = {"LEN",   "ASC", "VAL",
                                                          "INSTR", "RND", NULL};
    for (const char* const* builtin = string_number_functions; *builtin != NULL;
         builtin++) {
        if (name_is(name, *builtin)) {
            return -1;
        }
    }
    if (find_function(name) != NULL || find_array(name) != NULL) {
        return -1;  // A function would hide the array of the same name
    }

    Function* new_func = (Function*)calloc(1, sizeof(Function));
    if (new_func == NULL) {
        return -1;
    }

    new_func->name = (char*)calloc(strlen(name) + 1, sizeof(char));
    if (new_func->name == NULL) {
        free(new_func);
        return -1;
    }

    strcpy(new_func->name, name);
    new_func->arg_count = arg_count;
    new_func->func_ptr = func_ptr;
    new_func->next = NULL;

    new_func->next = functions_head;
    functions_head = new_func;

    return 0;
}
/*----------------------------------------------------------------------------*/
static void delete_program_line(int line_number) {
    ProgramLine* to_delete = find_program_line(line_number);
    if (to_delete == NULL) {
        return;  // Line not found
    }

    if (to_delete == program_head) {
        program_head = to_delete->next;
    } else {
        ProgramLine* prev = program_head;
        while (prev->next != to_delete) {
            prev = prev->next;
        }
        prev->next = to_delete->next;
    }

    free(to_delete->text);
    free(to_delete);
}
/*----------------------------------------------------------------------------*/
static void clear_program(void) {
    clear_all_program_lines();
}
/*----------------------------------------------------------------------------*/
static void list_program(void) {
    ProgramLine* current = program_head;
    while (current != NULL) {
        safe_printf("%d %s\n", current->line_number, current->text);
        current = current->next;
    }
}
/*----------------------------------------------------------------------------*/
static bool insert_program_line(int line_number, const char* text) {
    return insert_program_line_sorted(line_number, text);
}
/*----------------------------------------------------------------------------*/
static bool is_keyword(const char* input, const char* command);
/*----------------------------------------------------------------------------*/
/* Return the end of the statement starting at s: the next ':' outside a
 * string, or the end of the line. REM runs to the end of the line. */
static const char* statement_end(const char* s) {
    if (is_keyword(s, G2BASIC_KEYWORD_REM)) {
        return s + strlen(s);
    }
    bool in_string = false;
    while (*s != '\0' && (in_string || *s != ':')) {
        if (*s == '"') {
            in_string = !in_string;
        }
        s++;
    }
    return s;
}
/*----------------------------------------------------------------------------*/
/* Find statement number index (from 0) in a line. Returns its start and sets
 * *end, or returns NULL when the line has fewer statements. */
static const char* find_statement(const char* text,
                                  int index,
                                  const char** end) {
    const char* s = text;
    for (int i = 0;; i++) {
        s = skip_ws(s);
        if (*s == '\0') {
            return NULL;
        }
        const char* e = statement_end(s);
        if (i == index) {
            *end = e;
            return s;
        }
        if (*e == '\0') {
            return NULL;
        }
        s = e + 1;  // Skip ':'
    }
}
/*----------------------------------------------------------------------------*/
/* Copy one statement into the reusable statement buffer. */
static char* copy_statement(const char* start, size_t len) {
    if (len + 1 > statement_capacity) {
        size_t capacity = len + 1 < 64 ? 64 : len + 1;
        char* buffer = (char*)realloc(statement_buffer, capacity);
        if (buffer == NULL) {
            return NULL;
        }
        statement_buffer = buffer;
        statement_capacity = capacity;
    }
    memcpy(statement_buffer, start, len);
    statement_buffer[len] = '\0';
    return statement_buffer;
}
/*----------------------------------------------------------------------------*/
/* Run statements from statement stmt of line, following jumps, until the end
 * of the program or an END. immediate is the line typed without a line number,
 * or NULL during RUN.
 *
 * Returns 0 on success, -1 for an error in the immediate line (*error set),
 * or 1 when an error or break was already reported through the output. */
static int execute_from(ProgramLine* line,
                        int stmt,
                        ProgramLine* immediate,
                        double* last_value,
                        const char** error) {
    goto_target = NO_JUMP;
    goto_stmt = 0;
    skip_rest_of_line = false;

    while (line != NULL) {
        const char* end = NULL;
        const char* start = find_statement(line->text, stmt, &end);
        if (start == NULL) {
            line = line->next;
            stmt = 0;
            continue;
        }

        if (break_function != NULL && break_function()) {
            if (line == immediate) {
                safe_print("Break\n");
            } else {
                safe_printf("Break in line %d\n", line->line_number);
            }
            return 1;
        }

        current_line_index = line->line_number;
        current_stmt_index = stmt;

        if (end > start) {
            char* text = copy_statement(start, (size_t)(end - start));
            const char* message = NULL;
            double value = 0.0;
            if (text == NULL) {
                message = "out of memory";
            } else if (g2basic_eval(text, &value, &message) != 0) {
                if (message == NULL) {
                    message = "Unknown error";
                }
            } else {
                *last_value = value;
            }

            if (message != NULL) {
                if (line == immediate) {
                    *error = message;
                    return -1;
                }
                safe_printf("Error in line %d: %s\n", line->line_number,
                            message);
                return 1;
            }
        }

        if (goto_target != NO_JUMP) {
            if (goto_target == END_OF_PROGRAM) {
                goto_target = NO_JUMP;
                return 0;
            }

            ProgramLine* target = NULL;
            if (immediate != NULL && goto_target == immediate->line_number) {
                target = immediate;
            } else {
                target = find_program_line(goto_target);
            }
            if (target == NULL) {
                static char msg[32];
                snprintf(msg, sizeof(msg), "line %d not found", goto_target);
                goto_target = NO_JUMP;
                if (line == immediate) {
                    *error = msg;
                    return -1;
                }
                safe_printf("Error in line %d: %s\n", line->line_number, msg);
                return 1;
            }

            line = target;
            stmt = goto_stmt;
            goto_target = NO_JUMP;
            goto_stmt = 0;
            skip_rest_of_line = false;
            continue;
        }

        if (skip_rest_of_line) {
            skip_rest_of_line = false;
            line = line->next;
            stmt = 0;
            continue;
        }

        stmt++;
    }
    return 0;
}
/*----------------------------------------------------------------------------*/
static int run_program(void) {
    clear_all_for_loops();
    clear_all_gosub_stack();

    double last_value = 0.0;
    const char* error = NULL;
    return execute_from(program_head, 0, NULL, &last_value, &error) == 0 ? 0
                                                                         : -1;
}
/*----------------------------------------------------------------------------*/
static bool is_keyword(const char* input, const char* command) {
    const char* p = skip_ws(input);
    size_t cmd_len = strlen(command);
    size_t i;
    for (i = 0; i < cmd_len; ++i) {
        if (tolower((unsigned char)p[i]) !=
            tolower((unsigned char)command[i])) {
            break;
        }
    }
    return (i == cmd_len &&
            (isspace((unsigned char)p[cmd_len]) || p[cmd_len] == '\0'));
}
/*----------------------------------------------------------------------------*/
/* Run LIST, RUN, or NEW. Returns 0 when the line is not a command, 3 when the
 * command ran, or -2 when RUN stopped on an error or break. */
static int handle_basic_command(const char* input) {
    const char* p = skip_ws(input);

    if (is_keyword(p, "LIST")) {
        list_program();
        return 3;
    }

    if (is_keyword(p, "RUN")) {
        if (run_program() != 0) {
            // Forget loops and subroutine calls of the stopped program, so a
            // later NEXT or RETURN cannot jump back into it.
            clear_all_for_loops();
            clear_all_gosub_stack();
            return -2;
        }
        return 3;
    }

    if (is_keyword(p, "NEW")) {
        clear_program();
        return 3;
    }

    return 0;
}
/*----------------------------------------------------------------------------*/
/* Parse a string literal at p->s, which must point at '"'. Sets *text and *len
 * to its contents and leaves p->s after the closing quote. */
static bool parse_string_literal(Parser* p, const char** text, size_t* len) {
    const char* begin = p->s + 1;
    const char* end = strchr(begin, '"');
    if (end == NULL) {
        p->err = "unterminated string";
        return false;
    }
    *text = begin;
    *len = (size_t)(end - begin);
    p->s = end + 1;
    return true;
}
/*----------------------------------------------------------------------------*/
static double parse_print_statement(Parser* p) {
    bool newline = true;

    p->s = skip_ws(p->s);
    while (*p->s != '\0') {
        const char* item = p->s;
        const char* text = NULL;
        size_t len = 0;
        Str str = {NULL, 0};
        // A literal on its own prints directly, at any length; anything else
        // is a string expression or a number expression.
        if (*p->s == '"' && parse_string_literal(p, &text, &len) &&
            strchr(",;", *skip_ws(p->s)) != NULL) {
            print_span(text, len);
        } else if (p->err != NULL) {
            return NAN;
        } else if (p->s = item, expression_is_string(item, false)) {
            if (!parse_string_expr(p, &str)) {
                return NAN;
            }
            if (string_followed_by_operator(p)) {
                str_free(&str);
                return NAN;
            }
            print_span(str.text, str.len);
            str_free(&str);
        } else {
            double value = parse_expr(p);
            if (p->err) {
                return NAN;
            }
            print_number_value(value);
        }

        p->s = skip_ws(p->s);
        if (*p->s == ',') {
            safe_print(" ");  // Comma separates items with one space
        } else if (*p->s == '\0') {
            break;
        } else if (*p->s != ';') {
            // Report before the newline, so the error follows the printed
            // items on the same line instead of starting a new one
            p->err = "expected ',' or ';' in PRINT";
            return NAN;
        }
        p->s = skip_ws(p->s + 1);
        newline = (*p->s != '\0');  // A trailing separator keeps the line
    }

    if (newline) {
        safe_print("\n");
    }
    return 0.0;  // PRINT statements don't return meaningful values
}
/*----------------------------------------------------------------------------*/
static double parse_goto_statement(Parser* p) {
    if (!isdigit((unsigned char)*p->s)) {
        p->err = "GOTO requires a line number";
        return NAN;
    }

    char* endptr;
    long target_line = strtol(p->s, &endptr, 10);

    if (target_line < 0 || target_line > 65535) {
        p->err = "invalid GOTO line number";
        return NAN;
    }

    p->s = endptr;

    // Set the goto target
    goto_target = (int)target_line;
    goto_stmt = 0;

    return 0.0;  // GOTO statements don't return meaningful values
}
/*----------------------------------------------------------------------------*/
/* Find the ELSE that belongs to an IF, scanning the text after its THEN. A
 * nested IF claims the next ELSE, so ELSE pairs with the nearest IF. Strings
 * and longer identifiers such as ELSEWHERE are skipped. */
static const char* find_else(const char* s) {
    int depth = 0;
    while (*s != '\0') {
        if (*s == '"') {
            const char* end = strchr(s + 1, '"');
            if (end == NULL) {
                return NULL;
            }
            s = end + 1;
        } else if (isdigit((unsigned char)*s) || *s == '.') {
            // A number such as 1E5 or 0x1F, which may end right before a
            // word: X = 1ELSE
            char* end = NULL;
            (void)strtod(s, &end);
            s = end > s ? end : s + 1;
        } else if (is_alnum_or_underscore(*s)) {
            if (match_word(s, "REM")) {
                return NULL;  // The rest is a comment, ELSE included
            }
            if (match_word(s, "IF")) {
                depth++;
            } else if (match_word(s, "ELSE")) {
                if (depth == 0) {
                    return s;
                }
                depth--;
            }
            while (is_alnum_or_underscore(*s)) {
                s++;
            }
        } else {
            s++;
        }
    }
    return NULL;
}
/*----------------------------------------------------------------------------*/
/* Run a THEN or ELSE branch: a line number to jump to, or one statement. */
static double run_branch(Parser* p) {
    p->s = skip_ws(p->s);
    if (isdigit((unsigned char)*p->s)) {
        char* endptr;
        long target_line = strtol(p->s, &endptr, 10);
        if (target_line < 0 || target_line > 65535) {
            p->err = "invalid IF-THEN line number";
            return NAN;
        }
        p->s = endptr;
        goto_target = (int)target_line;
        goto_stmt = 0;
        return 0.0;
    }
    if (!enter_nesting(p)) {
        return NAN;
    }
    double value = parse_statement(p);
    leave_nesting(p);
    return value;
}
/*----------------------------------------------------------------------------*/
static double parse_if_statement(Parser* p) {
    double condition = parse_expr(p);
    if (p->err)
        return NAN;

    p->s = skip_ws(p->s);

    // Expect THEN keyword
    if (!is_keyword(p->s, G2BASIC_KEYWORD_THEN)) {
        p->err = "expected THEN after IF condition";
        return NAN;
    }
    p->s = skip_word(p->s, G2BASIC_KEYWORD_THEN);

    const char* else_word = find_else(p->s);

    if (condition == 0.0) {
        if (else_word == NULL) {
            // No ELSE: skip the THEN part and the rest of the line
            p->s += strlen(p->s);
            skip_rest_of_line = true;
            return 0.0;
        }
        p->s = else_word + strlen(G2BASIC_KEYWORD_ELSE);
        return run_branch(p);  // Then continue with the rest of the line
    }

    if (else_word == NULL) {
        return run_branch(p);
    }

    // Run the THEN part alone by ending the statement at ELSE for a moment.
    // p->buffer is the parser's private, mutable copy of the statement.
    char* cut = p->buffer + (else_word - p->buffer);
    char saved = *cut;
    *cut = '\0';
    bool outer_then = in_then_before_else;
    in_then_before_else = true;
    double value = run_branch(p);
    in_then_before_else = outer_then;
    if (p->err == NULL && *skip_ws(p->s) != '\0') {
        p->err = "Unexpected characters at end";
    }
    *cut = saved;
    if (p->err) {
        return NAN;
    }
    p->s = cut + strlen(cut);  // The ELSE part does not run
    skip_rest_of_line = true;  // and neither does the rest of the line
    return value;
}
/*----------------------------------------------------------------------------*/
static double parse_for_statement(Parser* p) {
    if (!is_alpha_or_underscore(*p->s)) {
        p->err = "expected variable name after FOR";
        return NAN;
    }

    char* var_name = parse_identifier(p);
    if (var_name == NULL) {
        p->err = p->err ? p->err : "out of memory";
        return NAN;
    }

    if (*p->s == '$') {
        p->err = "type mismatch";  // FOR needs a number variable
        free(var_name);
        return NAN;
    }
    p->s = skip_ws(p->s);

    // Expect '='
    if (*p->s != '=') {
        p->err = "expected '=' after FOR variable";
        free(var_name);
        return NAN;
    }
    p->s++;

    // Parse start value
    double start_val = parse_expr(p);
    if (p->err) {
        free(var_name);
        return NAN;
    }

    p->s = skip_ws(p->s);

    // Expect TO
    if (!is_keyword(p->s, "TO")) {
        p->err = "expected TO after FOR start value";
        free(var_name);
        return NAN;
    }
    p->s += 2;

    // Parse end value
    double end_val = parse_expr(p);
    if (p->err) {
        free(var_name);
        return NAN;
    }

    p->s = skip_ws(p->s);

    // Check for optional STEP
    double step_val = 1.0;
    if (is_keyword(p->s, "STEP")) {
        p->s += 4;
        step_val = parse_expr(p);
        if (p->err) {
            free(var_name);
            return NAN;
        }
    }

    // Create new FOR loop node
    ForLoop* loop = (ForLoop*)calloc(1, sizeof(ForLoop));
    if (loop == NULL) {
        p->err = "out of memory";
        free(var_name);
        return NAN;
    }

    // Allocate memory for variable name
    loop->var_name = (char*)calloc(strlen(var_name) + 1, sizeof(char));
    if (loop->var_name == NULL) {
        p->err = "out of memory";
        free(loop);
        free(var_name);
        return NAN;
    }
    strcpy(loop->var_name, var_name);

    // Set loop parameters
    loop->start_value = start_val;
    loop->end_value = end_val;
    loop->step_value = step_val;
    loop->for_line_number =
        current_line_index;  // Use current executing line number
    loop->for_stmt_index =
        in_then_before_else ? NEXT_LINE_STATEMENT : current_stmt_index;

    // Set the loop variable to start value
    if (!set_variable(var_name, start_val)) {
        p->err = "out of memory";
        free(loop->var_name);
        free(loop);
        free(var_name);
        return NAN;
    }

    // Push to head of linked list (stack behavior)
    loop->next = for_stack_head;
    for_stack_head = loop;

    // Free the temporary variable name since we've copied it
    free(var_name);

    return 0.0;
}
/*----------------------------------------------------------------------------*/
static double parse_next_statement(Parser* p) {
    if (!is_alpha_or_underscore(*p->s)) {
        p->err = "expected variable name after NEXT";
        return NAN;
    }

    char* var_name = parse_identifier(p);
    if (var_name == NULL) {
        p->err = p->err ? p->err : "out of memory";
        return NAN;
    }
    if (*p->s == '$') {
        p->err = "type mismatch";  // FOR loops use number variables
        free(var_name);
        return NAN;
    }

    // Check if there's a matching FOR loop
    if (for_stack_head == NULL) {
        p->err = "NEXT without matching FOR";
        free(var_name);
        return NAN;
    }

    ForLoop* loop = for_stack_head;
    if (strcmp(loop->var_name, var_name) != 0) {
        p->err = "NEXT variable doesn't match FOR variable";
        free(var_name);
        return NAN;
    }

    // Get current variable value and increment it
    double current_val = get_variable(var_name);
    if (isnan(current_val)) {
        p->err = "FOR variable not found";
        free(var_name);
        return NAN;
    }

    current_val += loop->step_value;

    // Check if loop should continue
    int continue_loop;
    if (loop->step_value > 0) {
        continue_loop = (current_val <= loop->end_value);
    } else {
        continue_loop = (current_val >= loop->end_value);
    }

    if (continue_loop) {
        // Update variable and jump back to the line AFTER the FOR statement
        (void)set_variable(var_name, current_val);  // Exists: cannot fail

        // Continue with the statement after FOR; the executor moves on to
        // the next line when FOR was the last statement of its line
        goto_target = loop->for_line_number;
        goto_stmt = loop->for_stmt_index + 1;
    } else {
        // Loop finished, pop from stack and free memory
        for_stack_head = loop->next;
        if (loop->var_name != NULL) {
            free(loop->var_name);
        }
        free(loop);
    }

    // Free the temporary variable name
    free(var_name);

    return 0.0;
}
/*----------------------------------------------------------------------------*/
static double parse_gosub_statement(Parser* p) {
    if (!isdigit((unsigned char)*p->s)) {
        p->err = "GOSUB requires a line number";
        return NAN;
    }

    char* endptr;
    long target_line = strtol(p->s, &endptr, 10);

    if (target_line < 0 || target_line > 65535) {
        p->err = "invalid GOSUB line number";
        return NAN;
    }

    p->s = endptr;

    GosubStackEntry* entry =
        (GosubStackEntry*)calloc(1, sizeof(GosubStackEntry));
    if (entry == NULL) {
        p->err = "out of memory";
        return NAN;
    }

    // Return to the statement after GOSUB, in this line or the next one
    entry->return_line_number = current_line_index;
    entry->return_stmt_index =
        in_then_before_else ? NEXT_LINE_STATEMENT : current_stmt_index + 1;

    entry->next = gosub_stack_head;
    gosub_stack_head = entry;
    goto_target = (int)target_line;
    goto_stmt = 0;

    return 0.0;
}
/*----------------------------------------------------------------------------*/
static double parse_return_statement(Parser* p) {
    if (gosub_stack_head == NULL) {
        p->err = "RETURN without matching GOSUB";
        return NAN;
    }

    GosubStackEntry* entry = gosub_stack_head;
    goto_target = entry->return_line_number;
    goto_stmt = entry->return_stmt_index;
    gosub_stack_head = entry->next;
    free(entry);

    return 0.0;
}
/*----------------------------------------------------------------------------*/
static double parse_end_statement(Parser* p) {
    (void)p;
    goto_target = END_OF_PROGRAM;

    return 0.0;
}
/*----------------------------------------------------------------------------*/
static double parse_rem_statement(Parser* p) {
    p->s += strlen(p->s);  // The comment runs to the end of the line
    return 0.0;
}
/*----------------------------------------------------------------------------*/
/** @brief One value typed for INPUT: a number, or a span of the input line */
typedef struct {
    double number;    /**< Value of a number variable */
    const char* text; /**< Start of a string value inside the line */
    size_t len;       /**< Length of the string value */
} InputField;
/*----------------------------------------------------------------------------*/
/* Split a line typed for INPUT into count comma-separated values, numbers or
 * strings as is_string says. A string may be quoted to hold commas or
 * leading spaces. Returns false when the line has too few, too many, or
 * invalid values. */
static bool parse_input_fields(const char* line,
                               const bool is_string[],
                               InputField fields[],
                               int count) {
    const char* s = line;
    for (int i = 0; i < count; i++) {
        s = skip_ws(s);
        if (is_string[i] && *s == '"') {
            const char* end = strchr(s + 1, '"');
            if (end == NULL) {
                return false;
            }
            fields[i].text = s + 1;
            fields[i].len = (size_t)(end - s - 1);
            s = skip_ws(end + 1);
        } else if (is_string[i]) {
            const char* end = s + strcspn(s, ",");
            const char* last = end;
            while (last > s && isspace((unsigned char)last[-1])) {
                last--;
            }
            fields[i].text = s;
            fields[i].len = (size_t)(last - s);
            s = end;
        } else {
            char* endptr = NULL;
            double value = strtod(s, &endptr);
            if (endptr == s || isnan(value)) {
                return false;
            }
            fields[i].number = value;
            s = skip_ws(endptr);
        }
        if (is_string[i] && fields[i].len > G2BASIC_MAX_STRING_LENGTH) {
            return false;
        }
        if (i < count - 1) {
            if (*s != ',') {
                return false;
            }
            s++;
        }
    }
    return *skip_ws(s) == '\0';
}
/*----------------------------------------------------------------------------*/
/* Store the values read by INPUT. All memory is taken first, so a failure
 * assigns none of the variables. */
static bool store_input(char* names[],
                        const bool is_string[],
                        Array* arrays[],
                        const size_t offsets[],
                        const InputField fields[],
                        int count) {
    char* copies[MAX_INPUT_VARS] = {NULL};
    StringVariable* targets[MAX_INPUT_VARS] = {NULL};
    bool ok = true;
    for (int i = 0; i < count && ok; i++) {
        if (arrays[i] != NULL && !is_string[i]) {
            continue;  // Array elements exist already
        }
        if (!is_string[i]) {
            // Create a missing number variable as undefined (NaN)
            ok = !isnan(get_variable(names[i])) || set_variable(names[i], NAN);
            continue;
        }
        copies[i] = (char*)calloc(fields[i].len + 1, sizeof(char));
        if (arrays[i] == NULL) {
            targets[i] = ensure_string_variable(names[i]);
        }
        ok = copies[i] != NULL && (arrays[i] != NULL || targets[i] != NULL);
        if (copies[i] != NULL) {
            memcpy(copies[i], fields[i].text, fields[i].len);
        }
    }
    for (int i = 0; i < count; i++) {
        if (!ok) {
            free(copies[i]);
        } else if (is_string[i] && arrays[i] != NULL) {
            free(arrays[i]->strings[offsets[i]]);
            arrays[i]->strings[offsets[i]] = copies[i];
        } else if (is_string[i]) {
            free(targets[i]->value);
            targets[i]->value = copies[i];
        } else if (arrays[i] != NULL) {
            arrays[i]->numbers[offsets[i]] = fields[i].number;
        } else {
            (void)set_variable(names[i], fields[i].number);  // Exists
        }
    }
    return ok;
}
/*----------------------------------------------------------------------------*/
static double parse_input_statement(Parser* p) {
    char* names[MAX_INPUT_VARS];
    bool is_string[MAX_INPUT_VARS];
    Array* arrays[MAX_INPUT_VARS];
    size_t offsets[MAX_INPUT_VARS];
    InputField fields[MAX_INPUT_VARS];
    char buffer[G2BASIC_INPUT_BUFFER_SIZE];
    const char* prompt = NULL;
    size_t prompt_len = 0;
    bool question_mark = true;
    int count = 0;

    if (input_function == NULL) {
        p->err = "INPUT not supported by host";
        return NAN;
    }

    p->s = skip_ws(p->s);
    if (*p->s == '"') {
        if (!parse_string_literal(p, &prompt, &prompt_len)) {
            return NAN;
        }
        p->s = skip_ws(p->s);
        if (*p->s == ',') {
            question_mark = false;  // INPUT "prompt", X prints no "? "
        } else if (*p->s != ';') {
            p->err = "expected ';' or ',' after INPUT prompt";
            return NAN;
        }
        p->s = skip_ws(p->s + 1);
    }

    while (true) {
        if (!is_alpha_or_underscore(*p->s)) {
            p->err = "expected variable name after INPUT";
            break;
        }
        if (count >= MAX_INPUT_VARS) {
            p->err = "too many INPUT variables";
            break;
        }
        if (!parse_name(p, &names[count], &is_string[count])) {
            p->err = p->err ? p->err : "out of memory";
            break;
        }
        arrays[count] = NULL;
        offsets[count] = 0;
        count++;
        if (is_string[count - 1] && is_builtin_name(names[count - 1])) {
            static char msg[64];
            snprintf(msg, sizeof(msg), "reserved word '%.40s'",
                     names[count - 1]);
            p->err = msg;
            break;
        }
        if (*skip_ws(p->s) == '(') {  // An array element
            p->s = skip_ws(p->s);
            if (!parse_element(p, names[count - 1], &arrays[count - 1],
                               &offsets[count - 1])) {
                break;
            }
        }
        p->s = skip_ws(p->s);
        if (*p->s != ',') {
            break;
        }
        p->s = skip_ws(p->s + 1);
    }

    while (p->err == NULL) {
        if (prompt != NULL) {
            print_span(prompt, prompt_len);
        }
        if (question_mark) {
            safe_print("? ");
        }
        buffer[0] = '\0';
        if (input_function(buffer, sizeof(buffer)) != 0) {
            p->err = "input interrupted";
            break;
        }
        buffer[sizeof(buffer) - 1] = '\0';
        buffer[strcspn(buffer, "\r\n")] = '\0';
        if (parse_input_fields(buffer, is_string, fields, count)) {
            if (!store_input(names, is_string, arrays, offsets, fields,
                             count)) {
                p->err = "out of memory";
            }
            break;
        }
        safe_print("?Redo from start\n");
    }

    for (int i = 0; i < count; i++) {
        free(names[i]);
    }
    return p->err ? NAN : 0.0;
}
/*----------------------------------------------------------------------------*/
static const char* skip_ws(const char* p) {
    while (*p && isspace((unsigned char)*p)) {
        p++;
    }
    return p;
}
/*----------------------------------------------------------------------------*/
static const char* skip_word(const char* p, const char* word) {
    size_t len = strlen(word);
    return p + len;
}
/*----------------------------------------------------------------------------*/
static int accept(Parser* p, char c) {
    p->s = skip_ws(p->s);
    if (*p->s == c) {
        p->s++;
        return 1;
    }
    return 0;
}
/*----------------------------------------------------------------------------*/
static void expect(Parser* p, char c) {
    p->s = skip_ws(p->s);
    if (*p->s != c) {
        static char msg[64];
        snprintf(msg, sizeof(msg), "expected '%c'", c);
        p->err = msg;
        return;
    }
    p->s++;
}
/*----------------------------------------------------------------------------*/
static double parse_number(Parser* p) {
    p->s = skip_ws(p->s);
    // Accept optional digits, dot, digits, exponent, etc., via strtod
    char* endptr = NULL;
    double v = strtod(p->s, &endptr);
    if (endptr == p->s) {
        p->err = "expected number";
        return NAN;
    }
    p->s = endptr;
    return v;
}
/*----------------------------------------------------------------------------*/
static double parse_variable(Parser* p) {
    p->s = skip_ws(p->s);

    if (!is_alpha_or_underscore(*p->s)) {
        p->err = "expected variable name";
        return NAN;
    }

    char* var_name = parse_identifier(p);
    if (var_name == NULL) {
        p->err = p->err ? p->err : "out of memory";
        return NAN;
    }

    double value = get_variable(var_name);
    if (isnan(value)) {
        static char msg[64];
        snprintf(msg, sizeof(msg), "undefined variable '%s'", var_name);
        p->err = msg;
        free(var_name);
        return NAN;
    }

    free(var_name);
    return value;
}
/*----------------------------------------------------------------------------*/
static double parse_function_call(Parser* p, const char* func_name) {
    Function* func = find_function(func_name);
    if (!func) {
        static char msg[64];
        snprintf(msg, sizeof(msg), "unknown function '%s'", func_name);
        p->err = msg;
        return NAN;
    }

    expect(p, '(');
    if (p->err)
        return NAN;

    double args[MAX_FUNC_ARGS];
    int arg_count = 0;
    if (!enter_nesting(p)) {
        return NAN;
    }

    // Parse arguments
    p->s = skip_ws(p->s);
    if (*p->s != ')') {  // Function has arguments
        do {
            if (arg_count >= MAX_FUNC_ARGS) {
                p->err = "too many function arguments";
                return NAN;
            }

            args[arg_count] = parse_expr(p);
            if (p->err)
                return NAN;
            arg_count++;

            p->s = skip_ws(p->s);
            if (*p->s == ',') {
                p->s++;  // consume comma
            } else {
                break;
            }
        } while (1);
    }

    leave_nesting(p);
    expect(p, ')');
    if (p->err)
        return NAN;

    // Validate argument count
    if (func->arg_count >= 0 && arg_count != func->arg_count) {
        static char msg[64];
        snprintf(msg, sizeof(msg), "function '%s' expects %d arguments, got %d",
                 func_name, func->arg_count, arg_count);
        p->err = msg;
        return NAN;
    }

    // Call the function
    return func->func_ptr(args, arg_count);
}
/*----------------------------------------------------------------------------*/
static double parse_unary(Parser* p);
static double parse_binary(Parser* p, int min_prec);
/*----------------------------------------------------------------------------*/
/* Binding strength of the operators handled by parse_binary(); higher binds
 * tighter. NOT sits between AND and the comparisons. */
enum {
    PREC_OR = 1,
    PREC_AND,
    PREC_NOT,
    PREC_RELATION,
    PREC_SUM,
    PREC_TERM,
};
/*----------------------------------------------------------------------------*/
/* primary := 'NOT' binary | '(' expr ')' | function_call | variable | number
 * NOT applies to everything up to the next AND or OR, wherever it appears:
 * 2 * NOT 0 + 1 is 2 * NOT (0 + 1). */
static double parse_primary(Parser* p) {
    p->s = skip_ws(p->s);

    if (match_word(p->s, "NOT")) {
        p->s += 3;
        if (!enter_nesting(p)) {
            return NAN;
        }
        double v = parse_binary(p, PREC_NOT);
        if (p->err) {
            return NAN;
        }
        leave_nesting(p);
        return v == 0.0 ? 1.0 : 0.0;
    }

    if (accept(p, '(')) {
        if (!enter_nesting(p)) {
            return NAN;
        }
        double v = parse_expr(p);
        if (p->err)
            return v;
        leave_nesting(p);
        expect(p, ')');
        return v;
    }

    if (*p->s == '"') {
        p->err = "type mismatch";
        return NAN;
    }

    if (is_alpha_or_underscore(*p->s)) {
        const char* start = p->s;
        char* identifier = parse_identifier(p);
        if (identifier == NULL) {
            p->err = p->err ? p->err : "out of memory";
            return NAN;
        }
        if (*p->s == '$') {
            free(identifier);
            p->err = "type mismatch";
            return NAN;
        }
        p->s = skip_ws(p->s);

        if (*p->s == '(') {
            double result = NAN;
            if (call_string_number_function(p, identifier, &result)) {
                // LEN, ASC, VAL, or INSTR
            } else if (find_function(identifier) == NULL &&
                       find_array(identifier) != NULL) {
                result = read_number_element(p, identifier);
            } else {
                result = parse_function_call(p, identifier);
            }
            free(identifier);
            return result;
        } else {
            free(identifier);
            p->s = start;
            return parse_variable(p);
        }
    }

    return parse_number(p);
}
/*----------------------------------------------------------------------------*/
/* Integer power by repeated squaring; exact where the result is representable.
 * n is at most 2^62, so huge exponents saturate correctly (they are even). */
static double integer_power(double base, unsigned long long n) {
    double result = 1.0;
    while (n != 0) {
        if (n & 1ULL) {
            result *= base;
        }
        base *= base;
        n >>= 1;
    }
    return result;
}
/*----------------------------------------------------------------------------*/
/* Raise base to exponent. Integer exponents need no libm; other exponents
 * call the registered pow() function. */
static double power(Parser* p, double base, double exponent) {
    if (base == 0.0 && exponent < 0.0) {
        p->err = "division by zero";
        return NAN;
    }
    if (isnan(exponent) || isnan(base)) {
        return NAN;
    }
    // Every double of magnitude 2^52 or more is an integer, and so is inf
    // for this purpose: such exponents are even, so saturate them.
    const double huge = 4503599627370496.0;  // 2^52
    bool integral = exponent >= huge || exponent <= -huge ||
                    exponent == (double)(long long)exponent;
    if (integral) {
        double magnitude = exponent < 0.0 ? -exponent : exponent;
        unsigned long long n =
            magnitude >= huge ? (1ULL << 62) : (unsigned long long)magnitude;
        double result = integer_power(base, n);
        if (exponent >= 0.0) {
            return result;
        }
        if (result == 0.0) {  // Underflow: the true result is too large
            bool negative = base < 0.0 && (n & 1ULL);
            return negative ? -INFINITY : INFINITY;
        }
        return 1.0 / result;
    }

    Function* pow_function = find_function("pow");
    if (pow_function == NULL ||
        (pow_function->arg_count != 2 && pow_function->arg_count != -1)) {
        p->err = "fractional powers need pow()";
        return NAN;
    }
    double args[2] = {base, exponent};
    return pow_function->func_ptr(args, 2);
}
/*----------------------------------------------------------------------------*/
/* unary := ('+' | '-') unary | primary ['^' unary]
 * '^' is right-associative and binds tighter than a sign: -2 ^ 2 is -4. */
static double parse_unary(Parser* p) {
    p->s = skip_ws(p->s);
    if (*p->s == '+' || *p->s == '-') {
        int neg = (*p->s == '-');
        p->s++;
        if (!enter_nesting(p)) {
            return NAN;
        }
        double v = parse_unary(p);
        leave_nesting(p);
        return neg ? -v : v;
    }

    double base = parse_primary(p);
    if (p->err) {
        return NAN;
    }
    p->s = skip_ws(p->s);
    if (*p->s != '^') {
        return base;
    }
    p->s++;
    if (!enter_nesting(p)) {
        return NAN;
    }
    double exponent = parse_unary(p);
    if (p->err) {
        return NAN;
    }
    leave_nesting(p);
    return power(p, base, exponent);
}
/*----------------------------------------------------------------------------*/
/* Remainder of a / b with the sign of a, like C's fmod(), without libm. The
 * divisor is scaled by powers of two, which is exact, and each subtraction is
 * exact because the operands are within a factor of two of each other. */
static double modulo(double a, double b) {
    if (isnan(a) || isnan(b) || isinf(a)) {
        return NAN;
    }
    if (isinf(b)) {
        return a;
    }
    double x = a < 0.0 ? -a : a;
    double y = b < 0.0 ? -b : b;
    double d = y;
    while (d <= x / 2.0) {
        d *= 2.0;
    }
    while (d >= y) {
        if (x >= d) {
            x -= d;
        }
        d /= 2.0;
    }
    return a < 0.0 ? -x : x;
}
/*----------------------------------------------------------------------------*/
/* Recognize a binary operator at s. Returns its precedence, or 0 when s does
 * not start one, and sets *op to a one-character code and *len to its length.
 * Codes: + - * / % (MOD) & (AND) | (OR) = # (<>) < > l (<=) g (>=). */
static int binary_operator(const char* s, char* op, size_t* len) {
    *len = 1;
    switch (*s) {
        case '+':
        case '-':
            *op = *s;
            return PREC_SUM;
        case '*':
        case '/':
            *op = *s;
            return PREC_TERM;
        case '=':
            *op = '=';
            return PREC_RELATION;
        case '<':
            *op = '<';
            if (s[1] == '>' || s[1] == '=') {
                *op = s[1] == '>' ? '#' : 'l';
                *len = 2;
            }
            return PREC_RELATION;
        case '>':
            *op = '>';
            if (s[1] == '=') {
                *op = 'g';
                *len = 2;
            }
            return PREC_RELATION;
        default:
            break;
    }
    if (match_word(s, "MOD")) {
        *op = '%';
        *len = 3;
        return PREC_TERM;
    }
    if (match_word(s, "AND")) {
        *op = '&';
        *len = 3;
        return PREC_AND;
    }
    if (match_word(s, "OR")) {
        *op = '|';
        *len = 2;
        return PREC_OR;
    }
    return 0;
}
/*----------------------------------------------------------------------------*/
/* binary := unary (operator binary)*, by precedence climbing. Operators are
 * left-associative. Comparisons give 1 or 0; AND and OR are logical (nonzero
 * is true) and give 1 or 0. A plain operand costs one frame of this function,
 * and an operator chain at most one per precedence level. */
static double parse_string_comparison(Parser* p);
static double parse_binary(Parser* p, int min_prec) {
    double lhs;
    if (operand_is_string(p->s)) {
        // Strings appear in number expressions only as comparisons, which
        // bind tighter than NOT, AND, and OR but not than arithmetic
        if (min_prec > PREC_RELATION) {
            p->err = "type mismatch";
            return NAN;
        }
        lhs = parse_string_comparison(p);
    } else {
        lhs = parse_unary(p);
    }
    while (!p->err) {
        p->s = skip_ws(p->s);
        char op = '\0';
        size_t len = 0;
        int prec = binary_operator(p->s, &op, &len);
        if (prec == 0 || prec < min_prec) {
            break;
        }
        p->s += len;
        double rhs = parse_binary(p, prec + 1);
        if (p->err) {
            return NAN;
        }
        switch (op) {
            case '+':
                lhs += rhs;
                break;
            case '-':
                lhs -= rhs;
                break;
            case '*':
                lhs *= rhs;
                break;
            case '/':
            case '%':
                if (rhs == 0.0) {
                    p->err = "division by zero";
                    return NAN;
                }
                lhs = op == '/' ? lhs / rhs : modulo(lhs, rhs);
                break;
            case '&':
                lhs = (lhs != 0.0 && rhs != 0.0) ? 1.0 : 0.0;
                break;
            case '|':
                lhs = (lhs != 0.0 || rhs != 0.0) ? 1.0 : 0.0;
                break;
            case '=':
                lhs = lhs == rhs ? 1.0 : 0.0;
                break;
            case '#':
                lhs = lhs != rhs ? 1.0 : 0.0;
                break;
            case '<':
                lhs = lhs < rhs ? 1.0 : 0.0;
                break;
            case '>':
                lhs = lhs > rhs ? 1.0 : 0.0;
                break;
            case 'l':
                lhs = lhs <= rhs ? 1.0 : 0.0;
                break;
            default:  // 'g'
                lhs = lhs >= rhs ? 1.0 : 0.0;
                break;
        }
    }
    return lhs;
}
/*----------------------------------------------------------------------------*/
static double parse_expr(Parser* p) {
    return parse_binary(p, PREC_OR);
}
/*----------------------------------------------------------------------------*/
/* STRINGS */
/*----------------------------------------------------------------------------*/
static void str_free(Str* str) {
    free(str->text);
    str->text = NULL;
    str->len = 0;
}
/*----------------------------------------------------------------------------*/
/* Make out a copy of len bytes of text. */
static bool str_make(Parser* p, Str* out, const char* text, size_t len) {
    out->text = NULL;
    out->len = 0;
    if (len > G2BASIC_MAX_STRING_LENGTH) {
        p->err = "string too long";
        return false;
    }
    out->text = (char*)calloc(len + 1, sizeof(char));
    if (out->text == NULL) {
        p->err = "out of memory";
        return false;
    }
    memcpy(out->text, text, len);
    out->len = len;
    return true;
}
/*----------------------------------------------------------------------------*/
/* Read an identifier, with a trailing '$' for string names. On failure
 * returns false: p->err is set for a reserved word, unset for out of
 * memory. */
static bool parse_name(Parser* p, char** name, bool* is_string) {
    *name = parse_identifier(p);
    *is_string = false;
    if (*name == NULL) {
        return false;
    }
    if (*p->s == '$') {
        size_t len = strlen(*name);
        char* longer = (char*)realloc(*name, len + 2);
        if (longer == NULL) {
            free(*name);
            *name = NULL;
            return false;
        }
        longer[len] = '$';
        longer[len + 1] = '\0';
        *name = longer;
        *is_string = true;
        p->s++;
    }
    return true;
}
/*----------------------------------------------------------------------------*/
/* Does a number operator appear at the top level of the text? Scans from s
 * to the ')' that closes the group when group is true, otherwise to a ',' or
 * ';' at the top level or the end. Comparisons and AND, OR, and NOT always
 * give numbers. Strings, nested parentheses, and numbers such as 1E5 are
 * skipped; nothing is evaluated. */
static bool has_number_operator(const char* s, bool group) {
    int depth = 0;
    while (*s != '\0') {
        if (*s == '"') {
            const char* end = strchr(s + 1, '"');
            if (end == NULL) {
                return false;
            }
            s = end + 1;
        } else if (*s == '(') {
            depth++;
            s++;
        } else if (*s == ')') {
            if (depth == 0) {
                return false;  // Only a group can end here
            }
            depth--;
            s++;
        } else if (depth == 0 && !group && (*s == ',' || *s == ';')) {
            return false;
        } else if (depth == 0 && (*s == '=' || *s == '<' || *s == '>')) {
            return true;
        } else if (isdigit((unsigned char)*s) || *s == '.') {
            char* end = NULL;
            (void)strtod(s, &end);
            s = end > s ? end : s + 1;
        } else if (is_alpha_or_underscore(*s)) {
            if (depth == 0 && (match_word(s, "AND") || match_word(s, "OR") ||
                               match_word(s, "NOT"))) {
                return true;
            }
            while (is_alnum_or_underscore(*s)) {
                s++;
            }
        } else {
            s++;
        }
    }
    return false;
}
/*----------------------------------------------------------------------------*/
/* Is the expression at s a string expression? Decided from the text alone:
 * it is one when its first operand is a string (a literal or a name ending
 * in '$') and no comparison, AND, OR, or NOT turns it into a number. A
 * parenthesized first operand is judged the same way, group by group. */
static bool expression_is_string(const char* s, bool group) {
    if (has_number_operator(s, group)) {
        return false;
    }
    s = skip_ws(s);
    while (*s == '(') {
        if (has_number_operator(s + 1, true)) {
            return false;
        }
        s = skip_ws(s + 1);
    }
    if (*s == '"') {
        return true;
    }
    if (!is_alpha_or_underscore(*s)) {
        return false;
    }
    while (is_alnum_or_underscore(*s)) {
        s++;
    }
    return *s == '$';
}
/*----------------------------------------------------------------------------*/
/* Is the operand at s a string? Unlike expression_is_string(), a comparison
 * after the operand does not count: in A$ = B$ the operand A$ is a string. */
static bool operand_is_string(const char* s) {
    s = skip_ws(s);
    if (*s == '(') {
        return expression_is_string(s + 1, true);
    }
    if (*s == '"') {
        return true;
    }
    if (!is_alpha_or_underscore(*s)) {
        return false;
    }
    while (is_alnum_or_underscore(*s)) {
        s++;
    }
    return *s == '$';
}
/*----------------------------------------------------------------------------*/
/* Convert a numeric argument to a count or position: a whole number from 0
 * up. Larger values are clamped, as no string is that long. */
static bool to_count(Parser* p, double value, size_t* out) {
    if (isnan(value) || value < 0.0) {
        p->err = "invalid argument";
        return false;
    }
    *out = value > 1.0e9 ? (size_t)1000000000 : (size_t)value;
    return true;
}
/*----------------------------------------------------------------------------*/
/* Parse ", expr" inside a built-in's argument list. */
static double parse_next_number_arg(Parser* p) {
    expect(p, ',');
    if (p->err) {
        return NAN;
    }
    return parse_expr(p);
}
/*----------------------------------------------------------------------------*/
/* Call a string function NAME$(...) whose name (with '$') is name; p->s is
 * at '('. Returns false if name is not a string function (p->err unset). */
static bool call_string_function(Parser* p, const char* name, Str* out) {
    enum { LEFT, RIGHT, MID, CHR, STR } which;
    if (name_is(name, "LEFT$")) {
        which = LEFT;
    } else if (name_is(name, "RIGHT$")) {
        which = RIGHT;
    } else if (name_is(name, "MID$")) {
        which = MID;
    } else if (name_is(name, "CHR$")) {
        which = CHR;
    } else if (name_is(name, "STR$")) {
        which = STR;
    } else {
        static char msg[64];
        snprintf(msg, sizeof(msg), "unknown function '%.40s'", name);
        p->err = msg;
        return false;
    }

    expect(p, '(');
    if (p->err || !enter_nesting(p)) {
        return false;
    }

    Str arg = {NULL, 0};
    bool ok = false;
    if (which == CHR || which == STR) {
        double value = parse_expr(p);
        if (p->err == NULL && which == CHR) {
            if (!(value >= 1.0 && value < 256.0)) {
                p->err = "invalid argument";
            } else {
                char c = (char)(unsigned char)value;
                ok = str_make(p, out, &c, 1);
            }
        } else if (p->err == NULL) {
            char text[32];
            snprintf(text, sizeof(text), "%.*g", 15, value);
            ok = str_make(p, out, text, strlen(text));
        }
    } else if (parse_string_expr(p, &arg)) {
        size_t first = 0;
        size_t count = 0;
        double n = parse_next_number_arg(p);
        if (p->err == NULL && to_count(p, n, &count)) {
            if (which == LEFT) {
                count = count < arg.len ? count : arg.len;
            } else if (which == RIGHT) {
                count = count < arg.len ? count : arg.len;
                first = arg.len - count;
            } else {  // MID$(s$, start[, count]): start counts from 1
                if (count < 1) {
                    p->err = "invalid argument";
                } else {
                    first = count - 1 < arg.len ? count - 1 : arg.len;
                    count = arg.len - first;
                    p->s = skip_ws(p->s);
                    if (*p->s == ',') {
                        size_t limit = 0;
                        double value = parse_next_number_arg(p);
                        if (p->err == NULL && to_count(p, value, &limit)) {
                            count = limit < count ? limit : count;
                        }
                    }
                }
            }
            if (p->err == NULL) {
                ok = str_make(p, out, arg.text + first, count);
            }
        }
        str_free(&arg);
    }

    if (ok) {
        leave_nesting(p);
        expect(p, ')');
        if (p->err) {
            str_free(out);
            ok = false;
        }
    }
    return ok;
}
/*----------------------------------------------------------------------------*/
/* string_term := STRING | NAME$ | NAME$(args) | '(' string_expr ')' */
static bool parse_string_term(Parser* p, Str* out) {
    out->text = NULL;
    out->len = 0;
    p->s = skip_ws(p->s);

    if (*p->s == '"') {
        const char* text = NULL;
        size_t len = 0;
        return parse_string_literal(p, &text, &len) &&
               str_make(p, out, text, len);
    }

    if (*p->s == '(') {
        if (!expression_is_string(p->s + 1, true)) {
            p->err = "type mismatch";  // A number in parentheses
            return false;
        }
        p->s++;
        if (!enter_nesting(p) || !parse_string_expr(p, out)) {
            return false;
        }
        leave_nesting(p);
        expect(p, ')');
        if (p->err) {
            str_free(out);
            return false;
        }
        return true;
    }

    if (!is_alpha_or_underscore(*p->s)) {
        p->err = "type mismatch";
        return false;
    }
    char* name = NULL;
    bool is_string = false;
    if (!parse_name(p, &name, &is_string)) {
        p->err = p->err ? p->err : "out of memory";
        return false;
    }
    bool ok = false;
    if (!is_string) {
        p->err = "type mismatch";
    } else if (name_is(name, "INKEY$") && *skip_ws(p->s) != '(') {
        // The key pressed since the last check, or "" without one
        int key = key_function != NULL ? key_function() : -1;
        char c = (char)(unsigned char)key;
        ok = str_make(p, out, &c, key >= 1 && key <= 255 ? 1 : 0);
    } else if (*skip_ws(p->s) == '(') {
        p->s = skip_ws(p->s);
        ok = !is_builtin_name(name) && find_array(name) != NULL
                 ? read_string_element(p, name, out)
                 : call_string_function(p, name, out);
    } else {
        StringVariable* v = find_string_variable(name);
        if (v == NULL || v->value == NULL) {
            static char msg[64];
            snprintf(msg, sizeof(msg), "undefined variable '%.40s'", name);
            p->err = msg;
        } else {
            ok = str_make(p, out, v->value, strlen(v->value));
        }
    }
    free(name);
    return ok;
}
/*----------------------------------------------------------------------------*/
/* string_expr := string_term ('+' string_term)* */
static bool parse_string_expr(Parser* p, Str* out) {
    if (!parse_string_term(p, out)) {
        return false;
    }
    while (true) {
        p->s = skip_ws(p->s);
        if (*p->s != '+') {
            return true;
        }
        p->s++;
        Str rhs;
        if (!parse_string_term(p, &rhs)) {
            str_free(out);
            return false;
        }
        Str joined;
        bool ok = false;
        if (out->len + rhs.len > G2BASIC_MAX_STRING_LENGTH) {
            p->err = "string too long";
        } else if (str_make(p, &joined, out->text, out->len)) {
            // str_make allocated len + 1 bytes; grow to the joined length
            char* longer = (char*)realloc(joined.text, out->len + rhs.len + 1);
            if (longer == NULL) {
                p->err = "out of memory";
                str_free(&joined);
            } else {
                memcpy(longer + out->len, rhs.text, rhs.len + 1);
                joined.text = longer;
                joined.len = out->len + rhs.len;
                ok = true;
            }
        }
        str_free(&rhs);
        str_free(out);
        if (!ok) {
            return false;
        }
        *out = joined;
    }
}
/*----------------------------------------------------------------------------*/
/* After a complete string expression, an operator other than '+' can only be
 * a number operator or a comparison where none is allowed: report a type
 * mismatch instead of leaving stray text. */
static bool string_followed_by_operator(Parser* p) {
    const char* after = skip_ws(p->s);
    char op = '\0';
    size_t len = 0;
    if (binary_operator(after, &op, &len) != 0 || *after == '^') {
        p->err = "type mismatch";
        return true;
    }
    return false;
}
/*----------------------------------------------------------------------------*/
/* Compare two string expressions at p->s: a$ op b$. Returns 1 or 0. */
static double parse_string_comparison(Parser* p) {
    Str lhs;
    if (!parse_string_expr(p, &lhs)) {
        return NAN;
    }
    p->s = skip_ws(p->s);
    char op = '\0';
    size_t len = 0;
    double result = NAN;
    if (binary_operator(p->s, &op, &len) != PREC_RELATION) {
        p->err = "type mismatch";
    } else {
        p->s += len;
        Str rhs;
        if (parse_string_expr(p, &rhs)) {
            size_t common = lhs.len < rhs.len ? lhs.len : rhs.len;
            int c = memcmp(lhs.text, rhs.text, common);
            if (c == 0) {
                c = lhs.len < rhs.len ? -1 : lhs.len > rhs.len ? 1 : 0;
            }
            bool r = op == '='   ? c == 0
                     : op == '#' ? c != 0
                     : op == '<' ? c < 0
                     : op == '>' ? c > 0
                     : op == 'l' ? c <= 0
                                 : c >= 0;
            result = r ? 1.0 : 0.0;
            str_free(&rhs);
        }
    }
    str_free(&lhs);
    return result;
}
/*----------------------------------------------------------------------------*/
/* Seed the RND generator, an xorshift64* generator that needs no libm. */
static void seed_random(unsigned long long seed) {
    // Mix the seed with splitmix64, so that seeds differing in a few bits,
    // such as consecutive timer values, start unrelated sequences
    unsigned long long z = seed + 0x9E3779B97F4A7C15ULL;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    random_state = z ^ (z >> 31);
    if (random_state == 0) {
        random_state = 0x9E3779B97F4A7C15ULL;
    }
    random_last = 0.0;
}
/*----------------------------------------------------------------------------*/
/* Next value from the generator, from 0 up to but not including 1. */
static double next_random(void) {
    random_state ^= random_state >> 12;
    random_state ^= random_state << 25;
    random_state ^= random_state >> 27;
    unsigned long long bits = random_state * 2685821657736338717ULL;
    // Keep as many bits as double holds exactly, so the result stays below 1
    // also where double is only 32 bits wide
    const int kept = DBL_MANT_DIG < 64 ? DBL_MANT_DIG : 63;
    random_last = (double)(bits >> (64 - kept)) / (double)(1ULL << kept);
    return random_last;
}
/*----------------------------------------------------------------------------*/
/* RND(x): the next random number for x > 0, the last one again for x = 0,
 * and after reseeding from x for x < 0, as in Microsoft BASIC. */
static double call_rnd(Parser* p) {
    expect(p, '(');
    if (p->err || !enter_nesting(p)) {
        return NAN;
    }
    double x = parse_expr(p);
    if (p->err) {
        return NAN;
    }
    leave_nesting(p);
    expect(p, ')');
    if (p->err || isnan(x)) {
        p->err = p->err ? p->err : "invalid argument";
        return NAN;
    }
    if (x == 0.0) {
        return random_last;
    }
    if (x < 0.0) {
        unsigned long long seed = 0;
        memcpy(&seed, &x, sizeof(seed) < sizeof(x) ? sizeof(seed) : sizeof(x));
        seed_random(seed);
    }
    return next_random();
}
/*----------------------------------------------------------------------------*/
/* Call a built-in number function: LEN, ASC, VAL, INSTR, or RND. name has
 * no '$' and p->s is at '('. Returns false when name is not one of them. */
static bool call_string_number_function(Parser* p,
                                        const char* name,
                                        double* result) {
    if (name_is(name, "RND")) {
        *result = call_rnd(p);
        return true;
    }
    enum { LEN, ASC, VAL, INSTR } which;
    if (name_is(name, "LEN")) {
        which = LEN;
    } else if (name_is(name, "ASC")) {
        which = ASC;
    } else if (name_is(name, "VAL")) {
        which = VAL;
    } else if (name_is(name, "INSTR")) {
        which = INSTR;
    } else {
        return false;
    }

    *result = NAN;
    expect(p, '(');
    if (p->err || !enter_nesting(p)) {
        return true;
    }
    Str arg;
    if (!parse_string_expr(p, &arg)) {
        return true;
    }
    if (which == LEN) {
        *result = (double)arg.len;
    } else if (which == ASC) {
        if (arg.len == 0) {
            p->err = "invalid argument";
        } else {
            *result = (double)(unsigned char)arg.text[0];
        }
    } else if (which == VAL) {
        // Read a number like a numeric literal; words such as "inf" or
        // "nan", which strtod would accept, give 0
        const char* start = skip_ws(arg.text);
        const char* digits = start + (*start == '+' || *start == '-');
        double value = 0.0;
        if (isdigit((unsigned char)*digits) || *digits == '.') {
            value = strtod(start, NULL);
        }
        *result = value;
    } else {
        p->s = skip_ws(p->s);
        Str find;
        expect(p, ',');
        if (p->err == NULL && parse_string_expr(p, &find)) {
            const char* at = strstr(arg.text, find.text);
            *result = at == NULL ? 0.0 : (double)(at - arg.text + 1);
            str_free(&find);
        }
    }
    str_free(&arg);
    if (p->err == NULL) {
        leave_nesting(p);
        expect(p, ')');
    }
    return true;
}
/*----------------------------------------------------------------------------*/
/* ARRAYS */
/*----------------------------------------------------------------------------*/
/* Is name (with '$' for strings) a built-in function? Such names cannot
 * name arrays or custom functions, as the built-in would always be called. */
static bool is_builtin_name(const char* name) {
    static const char* const builtins[] = {"LEN",  "ASC",   "VAL",    "INSTR",
                                           "RND",  "LEFT$", "RIGHT$", "MID$",
                                           "CHR$", "STR$",  "INKEY$", NULL};
    for (const char* const* b = builtins; *b != NULL; b++) {
        if (name_is(name, *b)) {
            return true;
        }
    }
    return false;
}
/*----------------------------------------------------------------------------*/
/* Most elements an array may have: G2BASIC_MAX_ARRAY_ELEMENTS, or less where
 * size_t is too narrow for that many 8-byte elements. Subscripts and counts
 * stay below it, so size_t arithmetic on them cannot wrap. */
static size_t array_limit(void) {
    size_t cap = SIZE_MAX / sizeof(double);
    return (unsigned long long)G2BASIC_MAX_ARRAY_ELEMENTS < cap
               ? (size_t)G2BASIC_MAX_ARRAY_ELEMENTS
               : cap;
}
/*----------------------------------------------------------------------------*/
/* Read "(e1[, e2[, e3]])" at p->s. Each value is truncated to a whole number
 * of 0 or more. Returns the number of subscripts, or 0 with p->err set. */
static int parse_subscripts(Parser* p, size_t subscripts[], bool dim) {
    expect(p, '(');
    if (p->err || !enter_nesting(p)) {
        return 0;
    }
    int n = 0;
    while (true) {
        if (n == MAX_ARRAY_DIMS) {
            p->err = "too many subscripts";
            return 0;
        }
        double value = parse_expr(p);
        if (p->err) {
            return 0;
        }
        if (!(value >= 0.0 && value < (double)array_limit())) {
            p->err = value >= 0.0 && dim ? "array too large"
                                         : "subscript out of range";
            return 0;
        }
        subscripts[n++] = (size_t)value;
        p->s = skip_ws(p->s);
        if (*p->s != ',') {
            break;
        }
        p->s++;
    }
    leave_nesting(p);
    expect(p, ')');
    return p->err ? 0 : n;
}
/*----------------------------------------------------------------------------*/
/* Read the subscripts of an element of array name and find it. */
static bool parse_element(Parser* p,
                          const char* name,
                          Array** array,
                          size_t* offset) {
    size_t subscripts[MAX_ARRAY_DIMS];
    int n = parse_subscripts(p, subscripts, false);
    if (n == 0) {
        return false;
    }
    Array* a = find_array(name);
    if (a == NULL) {
        static char msg[64];
        snprintf(msg, sizeof(msg), "array '%.36s' not dimensioned", name);
        p->err = msg;
        return false;
    }
    if (n != a->dims) {
        p->err = "wrong number of subscripts";
        return false;
    }
    size_t index = 0;
    for (int i = 0; i < n; i++) {
        if (subscripts[i] > a->bounds[i]) {
            p->err = "subscript out of range";
            return false;
        }
        index = index * (a->bounds[i] + 1) + subscripts[i];
    }
    *array = a;
    *offset = index;
    return true;
}
/*----------------------------------------------------------------------------*/
/* Value of a number array element: name(subscripts), p->s at '('. */
static double read_number_element(Parser* p, const char* name) {
    Array* a = NULL;
    size_t offset = 0;
    if (!parse_element(p, name, &a, &offset)) {
        return NAN;
    }
    return a->numbers[offset];
}
/*----------------------------------------------------------------------------*/
/* Copy of a string array element: name$(subscripts), p->s at '('. */
static bool read_string_element(Parser* p, const char* name, Str* out) {
    Array* a = NULL;
    size_t offset = 0;
    if (!parse_element(p, name, &a, &offset)) {
        return false;
    }
    const char* text = a->strings[offset] != NULL ? a->strings[offset] : "";
    return str_make(p, out, text, strlen(text));
}
/*----------------------------------------------------------------------------*/
/* Create array name with the given highest indexes, replacing an array of
 * the same name. Takes ownership of name on success. The old array stays
 * when memory runs out. */
static bool create_array(Parser* p,
                         char* name,
                         bool is_string,
                         const size_t bounds[],
                         int dims) {
    size_t count = 1;
    for (int i = 0; i < dims; i++) {
        // bounds[i] < array_limit(), so bounds[i] + 1 cannot wrap
        if (bounds[i] + 1 > array_limit() / count) {
            p->err = "array too large";
            return false;
        }
        count *= bounds[i] + 1;
    }
    Array* a = (Array*)calloc(1, sizeof(Array));
    if (a == NULL) {
        p->err = "out of memory";
        return false;
    }
    if (is_string) {
        a->strings = (char**)calloc(count, sizeof(char*));
    } else {
        a->numbers = (double*)calloc(count, sizeof(double));
    }
    if (a->strings == NULL && a->numbers == NULL) {
        free(a);
        p->err = "out of memory";
        return false;
    }
    a->name = name;
    a->dims = dims;
    a->count = count;
    for (int i = 0; i < dims; i++) {
        a->bounds[i] = bounds[i];
    }

    Array** link = &arrays_head;
    while (*link != NULL && strcmp((*link)->name, name) != 0) {
        link = &(*link)->next;
    }
    if (*link != NULL) {  // DIM again: replace the old array
        Array* old = *link;
        a->next = old->next;
        free_array(old);
    }
    *link = a;
    return true;
}
/*----------------------------------------------------------------------------*/
/* DIM name(bounds)[, name(bounds) ...] */
static double parse_dim_statement(Parser* p) {
    while (true) {
        p->s = skip_ws(p->s);
        if (!is_alpha_or_underscore(*p->s)) {
            p->err = "expected array name after DIM";
            return NAN;
        }
        char* name = NULL;
        bool is_string = false;
        if (!parse_name(p, &name, &is_string)) {
            p->err = p->err ? p->err : "out of memory";
            return NAN;
        }
        size_t bounds[MAX_ARRAY_DIMS];
        int dims = 0;
        if (find_function(name) != NULL || is_builtin_name(name)) {
            static char msg[64];
            snprintf(msg, sizeof(msg), "'%.40s' is a function", name);
            p->err = msg;
        } else {
            dims = parse_subscripts(p, bounds, true);
        }
        if (dims == 0 || !create_array(p, name, is_string, bounds, dims)) {
            free(name);
            return NAN;
        }
        p->s = skip_ws(p->s);
        if (*p->s != ',') {
            return 0.0;
        }
        p->s++;
    }
}
/*----------------------------------------------------------------------------*/
/* Does an assignment follow the parenthesized subscripts at s? Finds the
 * matching ')' without evaluating anything and looks for '='. */
static bool assignment_follows(const char* s) {
    int depth = 0;
    for (; *s != '\0'; s++) {
        if (*s == '"') {
            s = strchr(s + 1, '"');
            if (s == NULL) {
                return false;
            }
        } else if (*s == '(') {
            depth++;
        } else if (*s == ')' && --depth == 0) {
            return *skip_ws(s + 1) == '=';
        }
    }
    return false;
}
/*----------------------------------------------------------------------------*/
/* name(subscripts) = value, with p->s at '('. Takes ownership of name. */
static double assign_element(Parser* p, char* name, bool is_string) {
    Array* a = NULL;
    size_t offset = 0;
    bool found = parse_element(p, name, &a, &offset);
    free(name);
    if (!found) {
        return NAN;
    }
    p->s = skip_ws(p->s) + 1;  // '=' was seen by assignment_follows()
    if (!is_string) {
        double value = parse_expr(p);
        if (p->err == NULL) {
            a->numbers[offset] = value;
        }
        return value;
    }
    Str value;
    if (!parse_string_expr(p, &value)) {
        return NAN;
    }
    if (string_followed_by_operator(p)) {
        str_free(&value);
        return NAN;
    }
    free(a->strings[offset]);
    a->strings[offset] = value.text;  // Takes the heap copy
    return 0.0;
}
/*----------------------------------------------------------------------------*/
/* NAME$ = string_expr. Takes ownership of name. Keeps the old value when
 * evaluation or allocation fails. */
static double assign_string(Parser* p, char* name) {
    Str value;
    if (!parse_string_expr(p, &value)) {
        free(name);
        return NAN;
    }
    if (string_followed_by_operator(p)) {
        str_free(&value);
        free(name);
        return NAN;
    }
    StringVariable* v = ensure_string_variable(name);
    free(name);
    if (v == NULL) {
        str_free(&value);
        p->err = "out of memory";
        return NAN;
    }
    free(v->value);
    v->value = value.text;  // Takes the heap copy
    return 0.0;
}
/*----------------------------------------------------------------------------*/
static double parse_statement(Parser* p) {
    p->s = skip_ws(p->s);

    for (const Keyword* kw = keywords; kw->word != NULL; kw++) {
        if (is_keyword(p->s, kw->word)) {
            p->s = skip_word(p->s, kw->word);
            p->s = skip_ws(p->s);
            return kw->parser_func(p);
        }
    }

    // Check if this looks like an assignment (variable = ...)
    const char* saved_pos = p->s;
    if (is_alpha_or_underscore(*p->s)) {
        char* var_name = NULL;
        bool is_string = false;
        if (!parse_name(p, &var_name, &is_string)) {
            p->err = p->err ? p->err : "out of memory";
            return NAN;
        }
        if (*skip_ws(p->s) == '(' && find_function(var_name) == NULL &&
            !is_builtin_name(var_name) && assignment_follows(skip_ws(p->s))) {
            p->s = skip_ws(p->s);
            return assign_element(p, var_name, is_string);
        }
        p->s = skip_ws(p->s);

        if (*p->s == '=' && is_string && is_builtin_name(var_name)) {
            static char msg[64];
            snprintf(msg, sizeof(msg), "reserved word '%.40s'", var_name);
            free(var_name);
            p->err = msg;
            return NAN;
        }
        if (*p->s == '=' && is_string) {
            p->s++;
            return assign_string(p, var_name);
        }
        if (*p->s == '=') {
            p->s++;  // consume '='

            double value = parse_expr(p);
            if (p->err) {
                free(var_name);
                return value;
            }

            bool stored = set_variable(var_name, value);
            free(var_name);
            if (!stored) {
                p->err = "out of memory";
                return NAN;
            }
            return value;
        } else {
            free(var_name);
        }
    }

    p->s = saved_pos;
    return parse_expr(p);
}
/*----------------------------------------------------------------------------*/
/* PUBLIC API IMPLEMENTATION */
/*----------------------------------------------------------------------------*/
/**
 * @brief Initialize the G2Basic interpreter system
 *
 * @copydetails g2basic_init()
 */
void g2basic_set_number_output(void (*print_number)(double value)) {
    number_output = print_number;
}

void g2basic_set_input(int (*read_line)(char* buffer, size_t size)) {
    input_function = read_line;
}
/*----------------------------------------------------------------------------*/
void g2basic_set_break_check(int (*should_break)(void)) {
    break_function = should_break;
}
/*----------------------------------------------------------------------------*/
void g2basic_set_key_reader(int (*read_key)(void)) {
    key_function = read_key;
}
/*----------------------------------------------------------------------------*/
void g2basic_set_random_seed(unsigned long seed) {
    seed_random(seed);
}
/*----------------------------------------------------------------------------*/
int g2basic_list(void (*line_func)(void* user, int number, const char* text),
                 void* user) {
    int count = 0;
    for (ProgramLine* line = program_head; line != NULL; line = line->next) {
        if (line_func != NULL) {
            line_func(user, line->line_number, line->text);
        }
        count++;
    }
    return count;
}
/*----------------------------------------------------------------------------*/
void g2basic_init(void (*print_func)(const char* str)) {
    print_function = print_func;
    number_output = NULL;
    input_function = NULL;
    break_function = NULL;
    key_function = NULL;
    seed_random(0);

    clear_all_variables();
    clear_all_functions();
    clear_all_program_lines();
    clear_all_for_loops();
    clear_all_gosub_stack();

    free(statement_buffer);
    statement_buffer = NULL;
    statement_capacity = 0;

    goto_target = NO_JUMP;
    goto_stmt = 0;
    skip_rest_of_line = false;
    current_line_index = -1;
    current_stmt_index = 0;
    g2basic_init_math_functions();
}
/*----------------------------------------------------------------------------*/
static int g2basic_eval(char* expr, double* result, const char** error) {
    Parser p = {
        .start = expr, .buffer = expr, .s = expr, .err = NULL, .depth = 0};
    double v = parse_statement(&p);
    if (p.err) {
        if (error) {
            *error = p.err;
        }
        return -1;  // Error: parsing failed
    }
    p.s = skip_ws(p.s);
    if (*p.s != '\0') {
        *error = "Unexpected characters at end";
        return -1;  // Error: unexpected characters at end
    }
    *result = v;
    return 0;
}
/*----------------------------------------------------------------------------*/
/**
 * @brief Parse and execute a BASIC language line
 *
 * @copydetails g2basic_parse()
 */
int g2basic_parse(const char* input, double* result, const char** error) {
    double unused_result = 0.0;
    const char* unused_error = NULL;
    if (result == NULL) {
        result = &unused_result;
    }
    if (error == NULL) {
        error = &unused_error;
    }
    if (input == NULL) {
        *error = "no input";
        return -1;
    }

    const char* p = skip_ws(input);

    // Check for special BASIC commands first
    int command = handle_basic_command(p);
    if (command != 0) {
        if (command > 0) {
            *result = 0;
        }
        return command;
    }

    // Check if line starts with a number (line number)
    if (isdigit((unsigned char)*p)) {
        // Parse line number
        char* endptr;
        long line_num = strtol(p, &endptr, 10);

        if (line_num < 0 || line_num > 65535) {
            *error = "line number out of range";
            return -1;
        }

        p = skip_ws(endptr);

        if (*p == '\0') {
            // Just a line number - delete the line
            delete_program_line((int)line_num);
            *result = line_num;
            return 1;  // Line deleted
        }

        // Line number followed by statement - store the line
        if (!insert_program_line((int)line_num, p)) {
            *error = "out of memory";
            return -1;
        }
        *result = line_num;
        return 2;  // Line stored
    }

    // No line number - run the line immediately. It may jump into the stored
    // program, which then runs like after RUN.
    ProgramLine immediate = {
        .line_number = IMMEDIATE_LINE_NUMBER, .text = (char*)p, .next = NULL};
    double last_value = 0.0;
    int status = execute_from(&immediate, 0, &immediate, &last_value, error);
    if (status > 0) {
        clear_all_for_loops();  // As after a failed RUN
        clear_all_gosub_stack();
        return -2;
    }
    if (status < 0) {
        return -1;
    }
    *result = last_value;
    return 0;
}
/*----------------------------------------------------------------------------*/
