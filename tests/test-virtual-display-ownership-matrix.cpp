#include "../IOHIDSystem/IOHIDVirtualDisplayOwnership.h"

#include <stdio.h>
#include <stdlib.h>

static void check(bool condition, const char *name) {
    if (!condition) {
        fprintf(stderr, "FAIL: %s\n", name);
        exit(1);
    }
    printf("PASS: %s\n", name);
}

int main(void) {
    const uint64_t owner = 0x100000001ULL;
    const uint64_t other = 0x100000002ULL;

    // Unregister authorization matrix.
    check(IOHIDVirtualDisplayCanUnregister(false, false, 0, owner),
          "empty slot unregister is harmless");
    check(IOHIDVirtualDisplayCanUnregister(true, false, owner, owner),
          "creator can unregister own synthetic display");
    check(!IOHIDVirtualDisplayCanUnregister(true, false, owner, other),
          "different process cannot unregister synthetic display");
    check(!IOHIDVirtualDisplayCanUnregister(true, false, owner, 0),
          "zero identity cannot unregister synthetic display");
    check(!IOHIDVirtualDisplayCanUnregister(true, false, 0, owner),
          "ownerless synthetic display cannot be unregistered by user caller");
    check(IOHIDVirtualDisplayCanUnregister(true, true, 0, 0),
          "kernel-internal cleanup can unregister graphics-device screen");
    check(!IOHIDVirtualDisplayCanUnregister(true, true, 0, owner),
          "user process cannot unregister graphics-device screen");

    // Bounds authorization matrix.
    check(IOHIDVirtualDisplayCanSetBounds(true, true, false, owner, owner),
          "creator can change own synthetic display bounds");
    check(!IOHIDVirtualDisplayCanSetBounds(true, true, false, owner, other),
          "different process cannot change synthetic display bounds");
    check(!IOHIDVirtualDisplayCanSetBounds(true, true, false, owner, 0),
          "zero identity cannot change synthetic display bounds");
    check(!IOHIDVirtualDisplayCanSetBounds(true, true, false, 0, owner),
          "ownerless synthetic display cannot have bounds changed");
    check(!IOHIDVirtualDisplayCanSetBounds(true, true, true, 0, 0),
          "graphics-device screen cannot be changed through synthetic bounds API");
    check(!IOHIDVirtualDisplayCanSetBounds(false, false, false, owner, owner),
          "empty slot cannot be changed");
    check(!IOHIDVirtualDisplayCanSetBounds(true, false, false, owner, owner),
          "missing desktop bounds cannot be changed");

    // Stable IDs are compared as full 64-bit values, not truncated PIDs.
    check(!IOHIDVirtualDisplayCanSetBounds(true, true, false,
                                           0x100000001ULL, 0x200000001ULL),
          "distinct 64-bit process identities remain distinct");

    // Stale creator-slot reclamation must distinguish PID reuse from
    // the original process and must not treat a missing process as alive.
    check(IOHIDVirtualDisplayCreatorStillAlive(true, owner, owner),
          "matching live process unique ID keeps creator slot occupied");
    check(!IOHIDVirtualDisplayCreatorStillAlive(false, 0, owner),
          "exited creator process makes slot eligible for reclamation");
    check(!IOHIDVirtualDisplayCreatorStillAlive(true, other, owner),
          "reused PID with a different unique ID does not retain old ownership");
    check(!IOHIDVirtualDisplayCreatorStillAlive(true, owner, 0),
          "zero creator identity is never considered a live owner");

    puts("VIRTUAL_DISPLAY_AUTHORIZATION_MATRIX_PASS");
    return 0;
}
