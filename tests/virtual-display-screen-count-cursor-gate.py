#!/usr/bin/env python3
"""Deterministic source-backed model of IOHIDSystem screen-count/cursor gating.

This does not load or modify a kernel. It checks the relevant production source
branches, then executes the same bookkeeping sequence in a small model.
"""
from pathlib import Path
import re

source = Path("IOHIDSystem/IOHIDSystem.cpp").read_text()

def body_after(signature: str, next_marker: str) -> str:
    start = source.find(signature)
    if start < 0:
        raise SystemExit(f"FAIL: missing production function {signature}")
    end = source.find(next_marker, start + len(signature))
    if end < 0:
        raise SystemExit(f"FAIL: could not bound production function {signature}")
    return source[start:end]

register = body_after(
    "IOHIDSystem::registerScreenGated(",
    "IOHIDSystem::unregisterScreenGated("
)
unregister = body_after(
    "IOHIDSystem::unregisterScreenGated(",
    "IOHIDSystem::extSetVirtualDisplayBounds("
)
scheduler = body_after(
    "IOHIDSystem::scheduleNextPeriodicEvent()",
    "IOHIDSystem::startCursor()"
)
start_cursor = body_after(
    "IOHIDSystem::startCursor()",
    "IOHIDSystem::showWaitCursor()"
)

checks = [
    ("registration raises screens to highest occupied index + 1",
     re.search(r"if\s*\(\s*\*index\s*>=\s*screens\s*\)\s*\{\s*screens\s*=\s*1\s*\+\s*\*index\s*;", register, re.S)),
    ("unregister decrements screens unconditionally after clearing a slot",
     re.search(r"screen_ptr->displayBounds\s*=\s*NULL;[\s\S]*?screens\s*--;",
               unregister)),
    ("periodic scheduler is gated by screens",
     re.search(r"if\s*\(\s*screens\s*\)", scheduler)),
    ("cursor startup is gated by screens == 0",
     re.search(r"if\s*\(\s*0\s*==\s*screens\s*\)", start_cursor)),
]
for label, ok in checks:
    if not ok:
        raise SystemExit(f"FAIL: production source no longer matches expected logic: {label}")
    print(f"PASS: source anchor: {label}")

# Reproduce the slot order observed by the macOS API-level test:
# register 0,1,2; unregister 0; reuse 0; unregister 1; unregister 0.
slots = [False] * 64
screens = 0

def register_slot():
    global screens
    index = slots.index(False)
    slots[index] = True
    if index >= screens:
        screens = 1 + index
    return index

def unregister_slot(index):
    global screens
    assert slots[index], f"slot {index} must be occupied"
    slots[index] = False
    screens -= 1

a = register_slot()
b = register_slot()
c = register_slot()
assert (a, b, c) == (0, 1, 2)
unregister_slot(a)
replacement = register_slot()
assert replacement == 0
unregister_slot(b)
unregister_slot(replacement)

occupied = [i for i, used in enumerate(slots) if used]
print(f"CHECKPOINT: screens={screens}; occupied_slots={occupied}")
assert occupied == [2], "expected slot 2 to remain occupied"
assert screens == 0, "expected current decrement logic to produce zero"

periodic_work_scheduled = bool(screens)
cursor_start_enters_active_branch = screens != 0
print(f"MODEL: periodic_scheduler_gate={periodic_work_scheduled}")
print(f"MODEL: startCursor_active_branch={cursor_start_enters_active_branch}")

assert not periodic_work_scheduled
assert not cursor_start_enters_active_branch
print("RESULT: STALE_OCCUPIED_SLOT_CAN_BE_HIDDEN_FROM_CURSOR_GATES")
print("LIMIT: deterministic source-backed model only; not a live kernel cursor-event observation.")


# Exhaustively search short synthetic-only operation sequences for the first
# state where the count says "no screens" while at least one slot is occupied.
from collections import deque

initial = ((False, False, False), 0, ())
queue = deque([initial])
seen = {(initial[0], initial[1])}
counterexample = None
while queue:
    state, count, history = queue.popleft()
    if count == 0 and any(state):
        counterexample = (state, count, history)
        break
    if len(history) >= 8:
        continue

    # Registration uses the first free slot, matching registerScreenGated.
    if False in state:
        idx = state.index(False)
        next_state = list(state)
        next_state[idx] = True
        next_count = max(count, idx + 1)
        key = (tuple(next_state), next_count)
        if key not in seen:
            seen.add(key)
            queue.append((key[0], key[1], history + (f"register->{idx}",)))

    # Unregister may target any occupied synthetic slot.
    for idx, occupied_now in enumerate(state):
        if occupied_now:
            next_state = list(state)
            next_state[idx] = False
            next_count = count - 1
            key = (tuple(next_state), next_count)
            if key not in seen:
                seen.add(key)
                queue.append((key[0], key[1], history + (f"unregister({idx})",)))

assert counterexample is not None, "expected BFS to find a false-zero state"
bad_state, bad_count, bad_history = counterexample
print(f"EXHAUSTIVE: shortest false-zero sequence ({len(bad_history)} operations): {' -> '.join(bad_history)}")
print(f"EXHAUSTIVE: count={bad_count}; occupied_slots={[i for i, v in enumerate(bad_state) if v]}")
assert bad_count == 0 and any(bad_state)
print("RESULT: SHORTEST_FALSE_ZERO_COUNTEREXAMPLE_FOUND")
