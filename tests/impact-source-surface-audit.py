#!/usr/bin/env python3
"""Conservative source-surface inventory for virtual-display selector review."""
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
FILES = [ROOT / p for p in (
    "IOHIDSystem/IOHIDSystem.cpp",
    "IOHIDSystem/IOHIDUserClient.cpp",
    "IOHIDSystem/IOHIPointing.cpp",
    "IOHIDSystem/IOHIDVirtualDisplayOwnership.h",
)]
PATTERNS = {
    "process_or_credential": re.compile(r"\b(proc_ucred|kauth_cred|kauth_cred_get|proc_pid|setuid|seteuid|task_for_pid|host_get_special_port|task_set_exception_ports)\b"),
    "file_or_secret_access": re.compile(r"\b(vnode_open|VNOP_OPEN|open\s*\(|fopen\s*\(|read\s*\(|IOUserClientCopyClientEntitlement|copyClientEntitlement)\b"),
    "process_launch": re.compile(r"\b(execve|posix_spawn|kauth_authorize_process|proc_spawn)\b"),
    "network_surface": re.compile(r"\b(socket\s*\(|connect\s*\(|bind\s*\(|nw_connection|Network.framework|CFNetwork)\b"),
    "selector_and_userclient": re.compile(r"(externalMethod|IOServiceOpen|IOConnectCallScalarMethod|registerVirtualDisplay|unregisterScreen|setVirtualDisplayBounds|IOHIDParamUserClient|kIOHIDParamConnectType)"),
}
missing = [str(p.relative_to(ROOT)) for p in FILES if not p.exists()]
if missing:
    print("MISSING_SOURCE_FILES=" + ",".join(missing))
    sys.exit(2)

print("IMPACT_SOURCE_SURFACE_AUDIT")
print("Classification: MANUAL_REVIEW_REQUIRED (matches are leads, not proof)")
for path in FILES:
    print("\n## " + str(path.relative_to(ROOT)))
    hits = 0
    for number, line in enumerate(path.read_text(errors="replace").splitlines(), 1):
        labels = [name for name, pattern in PATTERNS.items() if pattern.search(line)]
        if labels:
            print(f"{number}: [{','.join(labels)}] {line.strip()[:240]}")
            hits += 1
    print(f"matches={hits}")
print("\nInterpretation: review selector 7/8/9 call paths and matched helper callers.")
print("A match is not evidence of exploitability; no match is not proof of absence.")
print("This inventory cannot prove kernel execution, credential disclosure,")
print("device takeover, or remote reachability.")
