# Virtual-display cross-client ownership investigation

Status: **the cross-process authorization bypass was reproduced on the hosted macOS runner and the ownership patch is implemented. The actual patched IOHIDFamily executable has not yet been built or run in a patched macOS environment.**

## Scope and safety

This investigation is limited to synthetic virtual displays created by the test harness. The test uses two independently executed processes and only the token created by process A. It must never target physical displays or displays owned by unrelated processes.

## Source review

The parameter user client selector table maps:

- selector 7: register a synthetic virtual display;
- selector 8: unregister a synthetic virtual display;
- selector 9: change synthetic virtual-display bounds.

The fork's original implementation did not bind those synthetic-display mutations to the process that registered the display. The current upstream `apple-oss-distributions/IOHIDFamily` main-branch versions of `IOHIDSystem.cpp` and `ev_private.h` were checked during this review and did not contain the creator-identity fields/helper added by this patch (source blob SHAs: `be0aad82ba82d184559ada435f85cd97f00b7f0e` and `212ed4d8b652cd44a926487214ad35d59e9431ed`).

The separate `IOHIDUserClient` used for `kIOHIDServerConnectType` has an explicit `com.apple.hid.system.server-access` entitlement check. That check must not be incorrectly attributed to `IOHIDParamUserClient`.

## Reproduction evidence

GitHub Actions run [50178521650](https://github.com/Screwyougucci/IOHIDFamily/actions/runs/50178521650) ran the two-process probe against the hosted runner's already-running macOS kernel (macOS 26.7.3, build 25G342, x86_64; source revision `fc2eabbb4b587f14263b20f5ae5e15ac2b04d8bc`).

Observed output:

```text
Owner registered synthetic token 262
Owner pre-child bounds control: 0x0
Child selector 9 returned 0x0
Child selector 8 returned 0x0
Owner post-child bounds check: 0xe00002c2
RESULT: CROSS_PROCESS_AUTHORIZATION_BYPASS_REPRODUCED
```

This demonstrates that the second process's bounds and unregister requests were accepted and that the owner could no longer use the display afterward. The final owner check is consistent with the child having removed the synthetic display. The improved probe now uses two separate synthetic tokens: selector 9 attempts a bounds change to coordinates different from the owner's baseline on the first token, while selector 8 attempts to unregister the second token. The owner then independently checks that both tokens remain usable. This isolates the two authorization paths; the test still does not expose a direct read-back API for the synthetic bounds values.

The improved two-token probe was run on the same stock macOS host kernel in [run 50192549472](https://github.com/Screwyougucci/IOHIDFamily/actions/runs/50192549472), source revision `920460c52c9edaa0b624414e4f1a437b4677f5ce`. It produced:

```text
Child selector 9 bounds-token 262 returned 0x0
Child selector 8 unregister-token 263 returned 0x0
Owner bounds-token post-child check: 0x0
Owner unregister-token post-child check: 0xe00002c2
RESULT: CROSS_PROCESS_AUTHORIZATION_BYPASS_REPRODUCED
```

The child used bounds different from the owner's baseline on token 262; the owner could still use token 262 afterward. On the separate token 263, the child's unregister was accepted and the owner's subsequent bounds operation failed. This separates the accepted bounds mutation request from the successful unregister effect. The run is still a **stock-host baseline**, not a patched-kernel test.

## Patch implemented

The current branch records both the creator PID (for diagnostics/stale-slot handling) and a stable process unique ID. The public selector 8 and 9 entry points obtain the caller's unique ID and fail closed if it is unavailable. The command-gated mutation functions compare that ID with the recorded creator ID. Registration also fails closed if it cannot obtain a creator identity. Stale-slot detection compares the process unique ID as well as the PID to avoid treating a reused PID as the original creator.

The legacy kernel-internal `unregisterScreen(int token)` path still invokes the gated helper without a user caller ID for graphics-device cleanup. The gate now explicitly rejects zero-identity attempts against synthetic displays (`instance == NULL`) while retaining the kernel-internal path for graphics-device screens. The registration selector also returns token 0 whenever registration fails, even if the slot scan found an index. The user-client selectors continue to require a nonzero caller identity.

## Verification status

- **Reproduction on the stock runner kernel:** confirmed by run 50178521650.
- **Static ownership regression checks:** passed on current source commit `5eb55ccaf16529505580d4f2cc9f3bc202419fc5` in run [50190262751](https://github.com/Screwyougucci/IOHIDFamily/actions/runs/50190262751).
- **Earlier build check [50193901689](https://github.com/Screwyougucci/IOHIDFamily/actions/runs/50193901689):** this result must **not** be counted as a patched executable build. Inspection of its job log shows it built the `IOHIDSystem` Xcode target, whose project entry has only a Resources phase; the log creates an empty `IOHIDSystem.kext` bundle and contains no `CompileC` or link step. The C++ implementation is part of the `IOHIDFamily` target instead.
- **Correct-target build workflow:** added at `.github/workflows/patched-iohidfamily-executable.yml` in commit `511fec78873360d2e66ff92da274bcfcafb75226`. It builds the `IOHIDFamily` target, asserts a non-empty executable exists, and uploads the `.kext` bundle plus build log. Its run result is pending at the time of this update.
- **Patched-kernel runtime regression:** **not yet run**. Even a successful correct-target build would only produce an artifact; a controlled macOS test environment must actually boot/load that patched implementation. The hosted runner's normal kernel is not patched.
- **Runtime workflow behavior:** an unavailable/timeout result must be reported as inconclusive and must not be converted into a successful CI result.

## Required patched-runtime test matrix

A suitable test environment must actually load/boot the patched implementation. Then run at least:

1. Process A registers a synthetic display; A can change its bounds.
2. Process B, using a separate process and client connection, cannot change A's bounds; selector 9 returns `kIOReturnNotPermitted`.
3. Process B cannot unregister A's display; selector 8 returns `kIOReturnNotPermitted`.
4. A can still change its bounds after B's attempts and can unregister its own display.
5. A second test confirms an owner can unregister its own display without another process participating.
6. An owner exit followed by slot reuse does not grant the new process the old owner's identity.
7. Invalid tokens, empty slots, internal physical displays, and repeated unregister/bounds calls fail safely without corrupting screen state.
8. Repeat with concurrent requests and verify no race allows an unauthorized mutation.

A hosted GitHub runner that does not boot the patched kernel cannot satisfy this matrix. A test against the stock host kernel is useful as a baseline reproduction only.

## Additional impact review: graphics-backed screen tokens

The vulnerable upstream `unregisterScreenGated(int)` implementation removed any populated `EvScreen` slot: it released `screen_ptr->instance` and cleared the screen state without checking whether the slot represented a synthetic display or a graphics-device-backed display. The graphics-backed registration path stores its returned token as `SCREENTOKEN + index` in `IOHIDUserClient::_screenTokens`. The parameter user client exposes selector 8 and the public reproduction already demonstrates that an unprivileged local process can open that parameter client when `eventsOpen` is active.

Taken together, source inspection indicates a **potential broader impact**: a process able to guess a live graphics-backed screen token may be able to unregister that screen as well, not merely another process's synthetic display. This was deliberately **not attempted on a live runner**, because doing so could disrupt its active display and would not be necessary to prove the synthetic-display bug. The exact user-visible effect, recoverability, and whether every deployment exposes a guessable active token remain unverified.

The patch's shared unregister predicate explicitly denies a user caller from removing a graphics-device screen (its creator identity is zero), while preserving the zero-identity kernel-internal cleanup path. The host-side authorization matrix includes both assertions.

## Additional regression tests

The production authorization predicates now live in `IOHIDSystem/IOHIDVirtualDisplayOwnership.h`, which is included by the kernel source and compiled directly by a host-side test. GitHub Actions run [50193925467](https://github.com/Screwyougucci/IOHIDFamily/actions/runs/50193925467) passed the source integration checks and all 19 authorization-matrix cases, including owner vs. foreign process, zero identity, ownerless synthetic slots, graphics-backed screens, empty slots, distinct 64-bit identities, creator exit, and PID reuse.

The expanded stock-host probe [50193742965](https://github.com/Screwyougucci/IOHIDFamily/actions/runs/50193742965) compiled and ran. It confirmed that malformed tokens (0, 255, 4352, and UINT64_MAX) return `kIOReturnBadArgument` for both selectors 8 and 9, while the cross-process synthetic-display bypass remains reproducible on the unpatched host kernel. This is a baseline reproduction, not a patched-kernel runtime result.

The patched source, including the shared authorization and stale-creator predicates, passes the host-side 19-case matrix. The earlier run [50193901689](https://github.com/Screwyougucci/IOHIDFamily/actions/runs/50193901689) was initially described as a successful KEXT build, but later log inspection showed it targeted the resource-only `IOHIDSystem` bundle target, not the `IOHIDFamily` target that compiles `IOHIDSystem.cpp`. A corrected build workflow is now present; its result must be checked before claiming an executable build.

## Classification and impact boundary

The demonstrated issue is a **local cross-process authorization failure** affecting synthetic virtual-display integrity/availability. CWE-862 (Missing Authorization) is a reasonable provisional mapping. The current evidence does **not** demonstrate privilege escalation, arbitrary kernel code execution, physical-display control, or data disclosure. Severity, affected release range, upstream acceptance, and bounty eligibility remain unconfirmed.

## Repository state at review

The work is on `research/virtual-display-cross-client-regression`, ahead of this fork's `main`. No pull request is open and branch protection is disabled. Do not merge or describe the issue as fixed until the patched-runtime matrix has passed in an environment that actually runs the patched code.

## Runtime availability-impact result (macOS 26.7.3)

The bounded synthetic-only capacity probe completed successfully in [GitHub Actions run 50195935815](https://github.com/Screwyougucci/IOHIDFamily/actions/runs/50195935815) on an ARM64 macOS 26.7.3 hosted runner. One process registered all 64 synthetic screen slots (tokens 256 through 319). The next registration returned `kIOReturnNoResources` (`0xe00002be`). The probe then successfully unregistered every token it had created, and a fresh register/unregister succeeded. This confirms exhaustion of the 64-slot screen table and recovery after cleanup on that host. It does not by itself prove the same count is available on machines where graphics-backed screens already occupy slots.

An expanded follow-up test now forks a second process while the first holds the slots, to verify that another client is denied registration. That run is pending. The test source is `tests/virtual-display-capacity.c`.

## High-index cursor-mask follow-up

The source loops over 64 screens but uses 32-bit `UInt32` masks and expressions such as `1 << i` in cursor tracking and event dispatch. A host UBSan micro-test confirmed the C undefined shift for index 32; it did not execute the kernel code. A bounded macOS follow-up now creates synthetic displays only and applies broad bounds only to its own high-index tokens (slots 32 and 63), then cleans up its tokens. This checks whether the host kernel remains stable and whether the requests complete; it is not a proof of memory corruption or privilege escalation. Workflow run [50199866427](https://github.com/Screwyougucci/IOHIDFamily/actions/runs/50199866427) is pending.

## Correct-target build blocker

The corrected `IOHIDFamily` target build in [run 50194356937](https://github.com/Screwyougucci/IOHIDFamily/actions/runs/50194356937) reached compilation but failed on public-runner toolchain/project incompatibilities before producing a KEXT executable. Logged blockers include the unknown warning option `-Werror=xnu-typed-allocators` and a deprecated `IOHIDWorkLoop` declaration treated as an error. This is not evidence that the ownership patch itself compiled successfully or failed to compile; the log shows unrelated translation units failing first. No patched KEXT has been loaded.


## E4 and E5 owner-control cases

- **E4** is covered by `tests/virtual-display-two-process.c`. After process B attempts a distinct bounds change on A's first synthetic token and tries to unregister A's second token, process A submits another distinct bounds change and unregisters its own second token. The API has no direct bounds read-back, so a successful bounds call proves acceptance of the request, not independent observation of stored coordinates.
- The stock-host baseline in [run 50327865337](https://github.com/Screwyougucci/IOHIDFamily/actions/runs/50327865337) reproduced the existing bypass: B's selector 9 and selector 8 calls succeeded, and A's later unregister of the second token returned invalid argument. This is evidence from the unpatched runner kernel, not patched-kernel verification.
- **E5** is covered separately by `tests/virtual-display-owner-only.c`. A single process registers a synthetic display, changes its bounds, unregisters it, and confirms that the stale token is rejected. It never starts a child process or targets a physical display.
- The first E5 workflow attempt, [run 51840761537](https://github.com/Screwyougucci/IOHIDFamily/actions/runs/51840761537), was cancelled while queued; it had no job steps, so no build or test result was produced. The workflow now targets the previously used `macos-26-intel` runner for a retry. Any run on that runner still exercises the stock loaded kernel and cannot establish patched-kernel behavior.
- Neither case loads the patched kext. Runtime qualification of the patch still requires an environment that boots the patched implementation.
