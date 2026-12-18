#ifndef IOHID_VIRTUAL_DISPLAY_OWNERSHIP_H
#define IOHID_VIRTUAL_DISPLAY_OWNERSHIP_H

#include <stdint.h>
#include <stdbool.h>

/*
 * Shared authorization predicates for synthetic virtual-display operations.
 * This header is intentionally independent of IOKit so the exact predicates
 * used by IOHIDSystem can also be exercised by a host-side regression test.
 */

static inline bool
IOHIDVirtualDisplayCanUnregister(bool hasDisplayBounds,
                                 bool hasGraphicsInstance,
                                 uint64_t creatorUniqueID,
                                 uint64_t callerUniqueID)
{
    if (!hasDisplayBounds) {
        return true; // Empty slot: unregister is a harmless no-op.
    }

    if (callerUniqueID == 0) {
        // Zero is reserved for kernel-internal graphics-device cleanup.
        return hasGraphicsInstance;
    }

    // User callers may remove only a synthetic display they created.
    return creatorUniqueID != 0 && creatorUniqueID == callerUniqueID;
}

static inline bool
IOHIDVirtualDisplayCanSetBounds(bool hasDisplayBounds,
                                bool hasDesktopBounds,
                                bool hasGraphicsInstance,
                                uint64_t creatorUniqueID,
                                uint64_t callerUniqueID)
{
    return hasDisplayBounds &&
           hasDesktopBounds &&
           !hasGraphicsInstance &&
           callerUniqueID != 0 &&
           creatorUniqueID != 0 &&
           creatorUniqueID == callerUniqueID;
}

static inline bool
IOHIDVirtualDisplayCreatorStillAlive(bool creatorProcessFound,
                                     uint64_t liveProcessUniqueID,
                                     uint64_t creatorUniqueID)
{
    return creatorProcessFound &&
           creatorUniqueID != 0 &&
           liveProcessUniqueID == creatorUniqueID;
}

#endif /* IOHID_VIRTUAL_DISPLAY_OWNERSHIP_H */
