#!/usr/bin/env python3
"""Runs every .ql file under a directory and checks its output.

Expectations are written as comments in the test file itself:

    print 1 + 2;  // expect: 3
    // expect runtime error: Operands must be numbers.
    let = 1;      // error: [line 3] Error at '=': Expect variable name.

A test passes if stdout matches its `expect:` lines in order, stderr contains
each `error:` line (and the exit code is 65), or stderr starts with the
runtime error (and the exit code is 70).
"""
import pathlib
import re
import subprocess
import sys

EXPECT = re.compile(r"// expect: ?(.*)")
COMPILE_ERROR = re.compile(r"// error: (.*)")
RUNTIME_ERROR = re.compile(r"// expect runtime error: (.*)")


def check(binary: str, path: pathlib.Path) -> list[str]:
    source = path.read_text()
    expected_out = [m.group(1) for m in EXPECT.finditer(source)]
    compile_errors = [m.group(1) for m in COMPILE_ERROR.finditer(source)]
    runtime = RUNTIME_ERROR.search(source)

    proc = subprocess.run([binary, str(path)], capture_output=True, text=True, timeout=60)
    out = proc.stdout.splitlines()
    err = proc.stderr.splitlines()
    failures = []

    if compile_errors:
        if proc.returncode != 65:
            failures.append(f"expected exit code 65, got {proc.returncode}")
        for e in compile_errors:
            if e not in err:
                failures.append(f"missing compile error: {e}")
    elif runtime:
        if proc.returncode != 70:
            failures.append(f"expected exit code 70, got {proc.returncode}")
        want = f"Runtime error: {runtime.group(1)}"
        if not err or err[0] != want:
            failures.append(f"expected '{want}', got '{err[0] if err else ''}'")
    elif proc.returncode != 0:
        failures.append(f"exit code {proc.returncode}, stderr: {proc.stderr.strip()}")

    if out != expected_out:
        failures.append(f"stdout mismatch\n    expected: {expected_out}\n    actual:   {out}")
    return failures


def main() -> int:
    binary, root = sys.argv[1], pathlib.Path(sys.argv[2])
    tests = sorted(root.rglob("*.ql"))
    failed = 0
    for path in tests:
        failures = check(binary, path)
        if failures:
            failed += 1
            print(f"FAIL {path.relative_to(root)}")
            for f in failures:
                print(f"  {f}")
    print(f"{len(tests) - failed} of {len(tests)} tests passed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
