# SPDX-License-Identifier: MIT
#
# The unit test compiles src/g2basic.c itself (it includes the file to replace
# calloc and realloc), so it links only the selected math backend, not the
# g2basic library.
if(NOT G2BASIC_ENABLE_MATH_FUNCTIONS)
    set(G2BASIC_TEST_MATH_SOURCE ${PROJECT_SOURCE_DIR}/src/g2basic_math_none.c)
elseif(G2BASIC_ENABLE_MATH)
    set(G2BASIC_TEST_MATH_SOURCE ${PROJECT_SOURCE_DIR}/src/g2basic_math.c)
else()
    set(G2BASIC_TEST_MATH_SOURCE ${PROJECT_SOURCE_DIR}/src/g2basic_math_crude.c)
endif()

add_executable(test_g2basic test_g2basic.c ${G2BASIC_TEST_MATH_SOURCE})
target_include_directories(test_g2basic PRIVATE ${PROJECT_SOURCE_DIR}/src)
target_compile_definitions(test_g2basic PRIVATE G2BASIC_MAX_NESTING=${G2BASIC_MAX_NESTING})
if(G2BASIC_ENABLE_MATH_FUNCTIONS AND G2BASIC_ENABLE_MATH)
    target_link_libraries(test_g2basic PRIVATE m)
endif()
add_test(NAME unit COMMAND test_g2basic)

# The script tests drive the interactive example.
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_FOUND AND G2BASIC_BUILD_EXAMPLES)
    add_test(NAME terminal
        COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_terminal.py
                $<TARGET_FILE:g2basic-interactive>)
    if(G2BASIC_MAX_NESTING EQUAL 32)
        add_test(NAME nesting
            COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/check_nesting.py
                    $<TARGET_FILE:g2basic-interactive>)
    endif()
endif()
