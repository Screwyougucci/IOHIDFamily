# Virtual-display ownership research

## Status

Static source review only. No runtime exploit or bounty-eligible impact has been demonstrated.

Working hypothesis: a caller able to open `IOHIDParamUserClient` may be able to unregister or change the bounds of a synthetic virtual display registered by another client, because selectors 8 and 9 convert a caller-supplied token directly into a global screen-slot index and the downstream gated methods do not visibly compare the slot's `creator_pid` with the calling process.

## Source observations (current fork base: `main`)

- `IOHIDSystem/IOHIDUserClient.cpp` maps `IOHIDParamUserClient` selectors 7, 8, and 9 to virtual-display register, unregister, and bounds operations.
- The selector table specifies selector 7 as zero scalar inputs / one scalar output, selector 8 as one scalar input / zero outputs, and selector 9 as five scalar inputs / zero outputs.
- `IOHIDParamUserClient::start()` sets `kIOUserClientEntitlementsKey` to false and the class does not override `initWithTask()` in `IOHIDUserClient.h`. This alone does **not** prove an unprivileged process can open the service; the service's user-client matching/open path and platform policy still need verification.
- The separate `IOHIDUserClient::initWithTask()` checks `com.apple.hid.system.server-access`. Do not confuse that class with `IOHIDParamUserClient`.
- `IOHIDSystem::extRegisterVirtualDisplay()` returns a token formed as `SCREENTOKEN + index`.
- `IOHIDSystem::extUnregisterVirtualDisplay()` and `extSetVirtualDisplayBounds()` derive the slot index from the supplied token.
- `unregisterScreenGated()` clears a populated slot; `setDisplayBoundsGated()` permits bounds changes for a non-physical slot. Neither excerpt visibly performs a creator-PID ownership comparison.
- `creator_pid` is used when selecting/recycling slots. Its exact assignment for this registration path and the complete service-open policy must be checked before drawing a security conclusion.

## Required validation before a PoC

1. Trace the IOService user-client class selection and any entitlement/privilege checks for `kIOHIDParamConnectType` on supported macOS versions.
2. Confirm whether a normal, non-entitled local process can open the parameter client. A denied open is an access-control boundary, not a vulnerability.
3. Confirm token semantics and lifecycle on a disposable macOS test machine. Never target a physical display or another person's live display.
4. If access is allowed, use two cooperating test processes and only a synthetic display created by process A. Process B may attempt only the test token. Verify both the API return and whether A's synthetic slot remains intact.
5. Repeat with an invalid token and after A exits, to distinguish ownership failure from stale-token/recycling behavior.
6. Record macOS build, hardware/VM type, entitlement state, return codes, and observable display state.

## Safety / interpretation

- Do not run the runtime test on a production workstation or a machine with important external displays.
- Do not attempt to affect physical displays, WindowServer state beyond the isolated synthetic test, or unrelated processes.
- A successful cross-process mutation would initially support a local display-integrity/availability issue, not kernel privilege escalation. Severity and bounty eligibility depend on demonstrated reachability and impact.
- GitHub-hosted macOS runners may not expose the relevant HID service or display stack. A CI failure due to missing service/hardware is inconclusive.

## Current conclusion

Promising source-level lead, not yet a confirmed vulnerability. The key unresolved question is whether an ordinary process can open `IOHIDParamUserClient` on a supported macOS configuration.
