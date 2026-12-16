"""Run with python3 tests/check_terminal.py [interpreter] after a standalone build.

Checks the terminal-oriented language features through the interactive example:
string literals and separators in PRINT, ':' statement separators with jumps
that land mid-line, REM, INPUT (prompts, retries, interruption), runtime errors
inside PRINT, and stopping a running program with Ctrl-C (SIGINT).
"""
import signal
import subprocess
import sys
import time

INTERPRETER = sys.argv[1] if len(sys.argv) > 1 else "build/examples/interactive/g2basic-interactive"


def run(*lines):
    result = subprocess.run([INTERPRETER], input="\n".join(lines) + "\n",
                            capture_output=True, text=True, timeout=10, check=True)
    # Drop the banner and the "> " prompts so only BASIC output remains.
    body = result.stdout.split("\n\n", 1)[1]  # The banner ends with a blank line
    return body.replace("> ", "")


def check(name, lines, expected):
    output = run(*lines)
    assert output == expected, f"{name}:\n--- got ---\n{output!r}\n--- expected ---\n{expected!r}"


check("strings and separators",
      ['PRINT "Hello, world"', 'PRINT "A=";6*7', 'PRINT 1, 2;3', 'PRINT "no newline";',
       'PRINT "x"', 'PRINT 5,', 'PRINT', 'PRINT "a:b"'],
      'Hello, world\nA=42\n1 23\nno newlinex\n5 \na:b\n')

check("colon separators in a program",
      ['10 A = 1: B = 2: PRINT A + B', '20 FOR I = 1 TO 3: PRINT I;: NEXT I: PRINT',
       '30 PRINT "end"', 'RUN'],
      '3\n123\nend\n')

check("IF false skips the rest of the line",
      ['10 X = 1: IF X = 2 THEN PRINT "no": PRINT "also no"', '20 IF X = 1 THEN PRINT "yes": PRINT "too"',
       'RUN'],
      'yes\ntoo\n')

check("GOSUB returns mid-line",
      ['10 GOSUB 100: PRINT "back": END', '100 PRINT "sub": RETURN', 'RUN'],
      'sub\nback\n')

check("FOR and NEXT on different lines, NEXT mid-line",
      ['10 FOR I = 1 TO 2', '20 FOR J = 1 TO 2: PRINT I * 10 + J: NEXT J: NEXT I', 'RUN'],
      '11\n12\n21\n22\n')

check("immediate line with loop and GOSUB",
      ['FOR I = 1 TO 3: PRINT I;: NEXT I: PRINT', '100 PRINT "sub": RETURN',
       'GOSUB 100: PRINT "done"'],
      '123\nsub\ndone\n')

check("immediate GOTO runs the program from that line",
      ['10 PRINT "ten"', '20 PRINT "twenty"', 'GOTO 20'],
      'twenty\n')

check("REM",
      ['10 REM comment: PRINT "hidden"', '20 PRINT "shown": REM trailing', 'RUN'],
      'shown\n')

check("INPUT with prompts and retry",
      ['10 INPUT "Age"; A', '20 INPUT "X,Y: ", X, Y', '30 INPUT Z', '40 PRINT A + X + Y + Z', 'RUN',
       '30', 'oops', '1, 2', '3'],
      'Age? X,Y: ?Redo from start\nX,Y: ? 36\n')

check("INPUT at end of input stops the program",
      ['10 INPUT A', '20 PRINT "unreachable"', 'RUN'],
      '? Error in line 10: input interrupted\n')

check("runtime errors in PRINT go through the output callback",
      ['10 PRINT 1, nope', 'RUN', 'PRINT 2, nope'],
      '1 Error in line 10: undefined variable \'nope\'\n2 Error: undefined variable \'nope\'\n')

check("missing jump target",
      ['10 GOTO 99', 'RUN', 'GOTO 99'],
      'Error in line 10: line 99 not found\nError: line 99 not found\n')

check("unterminated string",
      ['PRINT "abc'],
      'Error: unterminated string\n')

# Ctrl-C stops an endless loop and the interpreter keeps working.
process = subprocess.Popen([INTERPRETER], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
process.stdin.write("10 X = X + 1: GOTO 10\nX = 0\nRUN\n")
process.stdin.flush()
time.sleep(0.5)
process.send_signal(signal.SIGINT)
time.sleep(0.2)
output, _ = process.communicate("PRINT 6 * 7\n", timeout=10)
assert "Break in line 10" in output and "42" in output, output

print("PASS: strings, separators, ':', REM, INPUT, errors, and break")
