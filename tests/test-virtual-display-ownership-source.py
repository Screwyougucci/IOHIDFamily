#!/usr/bin/env python3
"""Static regression checks for virtual-display process ownership.

These validate source structure only. They do not execute a rebuilt kernel.
"""
from pathlib import Path
import re
import sys

source = Path("IOHIDSystem/IOHIDSystem.cpp").read_text()
header = Path("IOHIDSystem/IOKit/hidsystem/IOHIDSystem.h").read_text()
ev_header = Path("IOHIDSystem/IOKit/hidsystem/ev_private.h").read_text()
ownership_header = Path("IOHIDSystem/IOHIDVirtualDisplayOwnership.h").read_text()

def require(pattern: str, text: str, message: str) -> None:
    if not re.search(pattern, text, re.S):
        print(f"FAIL: {message}")
        sys.exit(1)
    print(f"PASS: {message}")

require(
    r"currentProcessUniqueID\(void\)[\s\S]{0,350}?proc_self\(\)[\s\S]{0,180}?proc_uniqueid\(process\)[\s\S]{0,120}?proc_rele\(process\)",
    source,
    "caller identity uses a referenced process unique ID and releases its process reference",
)
require(
    r"else if \(!io_gd && !boundsPtr && !virtualBoundsPtr\)[\s\S]{0,350}?uint64_t creator_uniqueid = currentProcessUniqueID\(\);[\s\S]{0,120}?if \(!creator_uniqueid\)[\s\S]{0,100}?kIOReturnNotPermitted[\s\S]{0,250}?screen_ptr->creator_uniqueid = creator_uniqueid",
    source,
    "synthetic registration fails closed when stable creator identity is unavailable",
)
require(
    r"extUnregisterVirtualDisplay[\s\S]{0,900}?uint64_t caller_uniqueid = currentProcessUniqueID\(\);[\s\S]{0,120}?if \(!caller_uniqueid\)[\s\S]{0,100}?kIOReturnNotPermitted[\s\S]{0,180}?runAction\(\(IOCommandGate::Action\)doUnregisterScreen,\s*\(void \*\)index,\s*\(void \*\)\(uintptr_t\)caller_uniqueid\)",
    source,
    "selector 8 fails closed if caller identity is unavailable and forwards the unique ID",
)
require(
    r"extSetVirtualDisplayBounds[\s\S]{0,900}?uint64_t caller_uniqueid = currentProcessUniqueID\(\);[\s\S]{0,120}?if \(!caller_uniqueid\)[\s\S]{0,100}?kIOReturnNotPermitted[\s\S]{0,180}?runAction\(\(IOCommandGate::Action\)doSetDisplayBounds,\s*\(void\*\) index,\s*\(void\*\) &tempBounds,\s*\(void \*\)\(uintptr_t\)caller_uniqueid\)",
    source,
    "selector 9 fails closed if caller identity is unavailable and forwards the unique ID",
)
require(
    r"unregisterScreenGated\(int index, uint64_t caller_uniqueid\)[\s\S]{0,900}?IOHIDVirtualDisplayCanUnregister\([\s\S]{0,250}?caller_uniqueid",
    source,
    "unregister gate calls the shared tested authorization predicate",
)
require(
    r"setDisplayBoundsGated \(UInt32 index, IOGBounds \*tempBounds, uint64_t caller_uniqueid\)[\s\S]{0,1000}?IOHIDVirtualDisplayCanSetBounds\([\s\S]{0,250}?caller_uniqueid",
    source,
    "bounds gate calls the shared tested authorization predicate",
)
require(
    r"proc_find\(screen_ptr->creator_pid\)[\s\S]{0,350}?IOHIDVirtualDisplayCreatorStillAlive\([\s\S]{0,180}?screen_ptr->creator_uniqueid",
    source,
    "stale-slot detection uses the shared stable process identity predicate",
)
require(
    r"creator_pid;[\s\S]{0,180}?creator_uniqueid;",
    ev_header,
    "screen state stores diagnostic PID and stable creator identity",
)
require(
    r"doUnregisterScreen \(IOHIDSystem \*self, void \* arg0, void \* arg1\)[\s\S]{0,250}?unregisterScreenGated\(\(int\)index, caller_uniqueid\)",
    source,
    "unregister callback carries the unique ID into the gated implementation",
)
require(
    r"doSetDisplayBounds \(IOHIDSystem \*self, void \* arg0, void \* arg1, void \* arg2\)[\s\S]{0,300}?setDisplayBoundsGated\(\(UInt32\)index, tempBounds, caller_uniqueid\)",
    source,
    "bounds callback carries the unique ID into the gated implementation",
)
require(
    r"doUnregisterScreen \(IOHIDSystem \*self, void \* arg0, void \* arg1\);[\s\S]{0,180}?unregisterScreenGated \(int index, uint64_t caller_uniqueid\);[\s\S]{0,180}?doSetDisplayBounds \(IOHIDSystem \*self, void \* arg0, void \* arg1, void \* arg2\);[\s\S]{0,180}?setDisplayBoundsGated \(UInt32 index, IOGBounds \*bounds, uint64_t caller_uniqueid\);",
    header,
    "header declarations match stable-identity callback signatures",
)
require(
    r"if \(result == kIOReturnSuccess && \(index >= 0\) && \(index < EV_MAX_SCREENS\)\)[\s\S]{0,180}?\*token = SCREENTOKEN \+ index;[\s\S]{0,120}?\*token = 0;",
    source,
    "registration returns no token when registration itself fails",
)
require(
    r"IOHIDVirtualDisplayCanUnregister\(bool hasDisplayBounds,[\s\S]{0,650}?callerUniqueID == 0[\s\S]{0,180}?return hasGraphicsInstance[\s\S]{0,220}?creatorUniqueID != 0 && creatorUniqueID == callerUniqueID",
    ownership_header,
    "shared unregister predicate reserves zero identity for graphics-device cleanup",
)
require(
    r"IOHIDVirtualDisplayCanSetBounds\(bool hasDisplayBounds,[\s\S]{0,500}?callerUniqueID != 0[\s\S]{0,180}?creatorUniqueID == callerUniqueID",
    ownership_header,
    "shared bounds predicate requires a nonzero matching creator identity",
)
require(
    r"IOHIDVirtualDisplayCreatorStillAlive\(bool creatorProcessFound,[\s\S]{0,260}?creatorProcessFound[\s\S]{0,150}?liveProcessUniqueID == creatorUniqueID",
    ownership_header,
    "shared stale-process predicate requires a live matching unique ID",
)
print("SOURCE_OWNERSHIP_REGRESSION_PASS")
