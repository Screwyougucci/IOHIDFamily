#!/usr/bin/env python3
"""Static regression checks for IOHIDSystem virtual-display ownership guards.

These checks validate the patched source structure. They do not execute a rebuilt
kernel; runtime validation must be performed on a kernel containing this patch.
"""
from pathlib import Path
import re
import sys

source = Path("IOHIDSystem/IOHIDSystem.cpp").read_text()
header = Path("IOHIDSystem/IOKit/hidsystem/IOHIDSystem.h").read_text()

def require(pattern: str, text: str, message: str) -> None:
    if not re.search(pattern, text, re.S):
        print(f"FAIL: {message}")
        sys.exit(1)
    print(f"PASS: {message}")

# Public selector paths capture the calling process and pass it through the
# command gate, so the check runs while screen state is serialized.
require(
    r"extUnregisterVirtualDisplay[\s\S]{0,900}?runAction\(\(IOCommandGate::Action\)doUnregisterScreen,\s*\(void \*\)index,\s*\(void \*\)\(uintptr_t\)proc_selfpid\(\)\)",
    source,
    "selector 8 forwards caller PID into the gated unregister operation",
)
require(
    r"extSetVirtualDisplayBounds[\s\S]{0,900}?runAction\(\(IOCommandGate::Action\)doSetDisplayBounds,\s*\(void\*\) index,\s*\(void\*\) &tempBounds,\s*\(void \*\)\(uintptr_t\)proc_selfpid\(\)\)",
    source,
    "selector 9 forwards caller PID into the gated bounds operation",
)
require(
    r"unregisterScreenGated\(int index, int caller_pid\)[\s\S]{0,700}?screen_ptr->creator_pid != caller_pid[\s\S]{0,120}?kIOReturnNotPermitted",
    source,
    "unregister rejects a non-owner inside the command gate",
)
require(
    r"setDisplayBoundsGated \(UInt32 index, IOGBounds \*tempBounds, int caller_pid\)[\s\S]{0,1000}?screen_ptr->creator_pid != caller_pid[\s\S]{0,120}?kIOReturnNotPermitted",
    source,
    "bounds updates reject a non-owner inside the command gate",
)
require(
    r"doUnregisterScreen \(IOHIDSystem \*self, void \* arg0, void \* arg1\)[\s\S]{0,250}?unregisterScreenGated\(\(int\)index, caller_pid\)",
    source,
    "unregister callback carries the caller PID into the gated implementation",
)
require(
    r"doSetDisplayBounds \(IOHIDSystem \*self, void \* arg0, void \* arg1, void \* arg2\)[\s\S]{0,300}?setDisplayBoundsGated\(\(UInt32\)index, tempBounds, caller_pid\)",
    source,
    "bounds callback carries the caller PID into the gated implementation",
)
require(
    r"doUnregisterScreen \(IOHIDSystem \*self, void \* arg0, void \* arg1\);[\s\S]{0,180}?unregisterScreenGated \(int index, int caller_pid\);[\s\S]{0,180}?doSetDisplayBounds \(IOHIDSystem \*self, void \* arg0, void \* arg1, void \* arg2\);[\s\S]{0,180}?setDisplayBoundsGated \(UInt32 index, IOGBounds \*bounds, int caller_pid\);",
    header,
    "header declarations match the updated gated callback signatures",
)

print("SOURCE_OWNERSHIP_REGRESSION_PASS")
