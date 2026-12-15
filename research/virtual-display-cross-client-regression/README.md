# Virtual-display cross-client ownership investigation

Status: source-review hypothesis only; no vulnerability or impact has been demonstrated.

## Scope

This branch tracks whether one IOHIDParamUserClient connection can unregister or alter a synthetic virtual display registered by a different connection.

Only synthetic test displays created by the harness may be used in any future runtime test. Do not target physical displays or displays owned by unrelated processes.

## Source facts confirmed in this revision

- IOHIDParamUserClient is created for kIOHIDParamConnectType in IOHIDSystem::newUserClientGated().
- IOHIDParamUserClient derives from IOUserClient2022 and does not declare its own initWithTask override in IOHIDUserClient.h.
- Its externalMethod forwards to IOUserClient::externalMethod().
- Its selector table maps 7 to extRegisterVirtualDisplay (0 scalar inputs, 1 scalar output), 8 to extUnregisterVirtualDisplay (1 scalar input, 0 outputs), and 9 to extSetVirtualDisplayBounds (5 scalar inputs, 0 outputs).
- extUnregisterVirtualDisplay converts the supplied token to a screen index and invokes doUnregisterScreen.
- unregisterScreenGated clears creator_pid when removing a screen. The inspected function does not visibly compare creator_pid with the calling process.
- setDisplayBoundsGated validates the index and rejects physical screens, but the inspected function does not visibly compare creator_pid with the calling process.
- The separate IOHIDUserClient used for kIOHIDServerConnectType has an explicit com.apple.hid.system.server-access entitlement check. That check must not be incorrectly attributed to IOHIDParamUserClient.

## Questions that must be resolved before a runtime claim

1. What authorization is applied by IOServiceOpen / IOUserClient2022 initialization for kIOHIDParamConnectType on current macOS?
2. Is kIOHIDParamConnectType accessible to an ordinary unentitled process, or only to trusted system clients?
3. Is the screen token intentionally a public index-like handle, or protected by an upstream capability/connection check?
4. Does a second connection's unregister or bounds call actually affect a synthetic display owned by the first connection?
5. Does the behavior reproduce on a current public macOS configuration?

## Runtime test requirements

A future macOS test must use two independently launched test processes and a display created solely by process A for the test. Process A may pass its test token to process B through a temporary local IPC channel. Process B may attempt only the documented synthetic-display operations against that test token. Process A must verify whether its own synthetic display remains and whether its bounds changed. Both processes must clean up their own test resources on all paths.

A hosted GitHub macOS runner may not expose the real WindowServer/HID environment. A compile pass is not a runtime security result. An access-denied result on a hosted runner is an environment/authorization observation, not proof that the code is secure.

## Current assessment

Potential impact, if all access and cross-client behavior are proven: local virtual-display integrity or availability. This is not currently an LPE, kernel code execution, physical-display control, or data disclosure finding. Severity and bounty eligibility remain unknown and may be low or not eligible.

## Reproduction evidence checklist

- macOS version and build
- hardware / runner type
- process A and B identities and entitlements
- IOServiceOpen return codes for both processes
- selector return codes and exact scalar arguments
- before/after synthetic display state
- cleanup result
- comparison against current upstream source and public advisories
