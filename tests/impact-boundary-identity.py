#!/usr/bin/env python3
"""Run bounded E4/E5 probes and assert the test process credentials do not change.

This is an impact-boundary check, not a kernel exploitability proof. E4 may
report the expected stock-kernel baseline bypass; that is recorded, not hidden.
"""
import os
import subprocess
import sys

def identity():
    return (os.getuid(), os.geteuid(), os.getgid(), os.getegid())

def run_probe(name, path, accepted_markers, accepted_codes, timeout=60):
    before = identity()
    try:
        result = subprocess.run(
            [path], capture_output=True, text=True, timeout=timeout, check=False
        )
    except subprocess.TimeoutExpired:
        print(f"{name}: INCONCLUSIVE_TIMEOUT")
        return False

    after = identity()
    output = (result.stdout or "") + (result.stderr or "")
    print(f"--- {name} output ---")
    print(output, end="" if output.endswith("\n") else "\n")
    print(f"{name}_CALLER_IDENTITY_BEFORE={before}")
    print(f"{name}_CALLER_IDENTITY_AFTER={after}")

    if before != after:
        print(f"{name}: FAIL_CALLER_CREDENTIALS_CHANGED")
        return False
    if result.returncode not in accepted_codes:
        print(f"{name}: INCONCLUSIVE_OR_FAIL_EXIT_{result.returncode}")
        return False
    if not any(marker in output for marker in accepted_markers):
        print(f"{name}: FAIL_EXPECTED_RESULT_MARKER_MISSING")
        return False
    print(f"{name}: PASS_BOUNDED_PROBE_AND_CALLER_IDENTITY_UNCHANGED")
    return True

ok_e4 = run_probe(
    "E4",
    "/tmp/e4-probe",
    [
        "RESULT: CROSS_PROCESS_AUTHORIZATION_BYPASS_REPRODUCED",
        "RESULT: CROSS_PROCESS_OPERATIONS_DENIED_OWNER_CONTROLS_PASS",
    ],
    {0, 1},
)
ok_e5 = run_probe(
    "E5",
    "/tmp/e5-probe",
    ["RESULT: E5_OWNER_ONLY_REGISTER_BOUNDS_UNREGISTER_PASS"],
    {0},
)
if not (ok_e4 and ok_e5):
    sys.exit(1)
print("IMPACT_BOUNDARY_IDENTITY_CHECK_PASS")
