# Impact-boundary test plan for the virtual-display ownership issue

## Scope

Target: `IOHIDFamily`, branch `research/virtual-display-e4-e5-checks`.

The known issue is a local cross-process authorization failure in IOHIDSystem's synthetic virtual-display selectors 7, 8, and 9. The E4 probe already exercises two independent local processes against synthetic displays only. This plan adds impact-boundary checks without attempting privilege escalation, kernel payload execution, credential theft, or access to real user data.

## Safety rules

- Run only on an isolated, disposable macOS test host or hosted macOS runner.
- Use synthetic virtual displays created by the test itself.
- Never target physical displays, real user sessions, production devices, or another person's process.
- Never read real credentials or personal files. Use temporary test-owned canaries only.
- Do not load an unverified patched kernel or KEXT on a daily-use machine.
- Treat timeout, unavailable service, unsupported OS, and missing patched runtime as INCONCLUSIVE, never PASS.

## Test matrix

| Claim to investigate | Safe test | What a PASS means | What it does not prove |
|---|---|---|---|
| Kernel arbitrary-code execution | Review the selector call path and patch diff for a demonstrated memory-corruption or code-execution primitive; run compiler/static analyzers and sanitizers on host-side code where applicable. | No code-execution primitive was found in the reviewed path or exercised by the bounded probe. | It cannot prove that no unknown kernel exploit exists. Do not execute a kernel payload as a test. |
| Root / privilege escalation | Record the probe process UID, EUID, GID, and EGID before and after the E4 calls; assert they are unchanged. | The tested calls did not change the caller's credentials. | It does not prove that a separate, unobserved vulnerability cannot escalate privileges. |
| Password / personal-file disclosure | Use a disposable, synthetic canary file containing random non-secret data in a test-only directory; verify the test never reads or transmits it. Inspect the relevant selector path for file/credential access. | The tested path did not access the synthetic canary and no disclosure path was identified in the reviewed code. | It is not a general filesystem-permission test and says nothing about other OS components. |
| Full computer takeover | Verify the demonstrated effect remains limited to synthetic virtual-display bounds/unregister operations; check that no process execution, persistence, or system configuration changes occur in the harness. | The bounded reproduction did not demonstrate takeover behavior. | It does not establish that every possible chained vulnerability is absent. |
| Remote compromise through a website | Trace the entry point: confirm the tested selectors are reached through a local IOKit user-client connection and identify whether any network/browser-facing component invokes them. Do not serve exploit content or target browsers. | No remote trigger path was identified in this IOHIDFamily issue's tested entry path. | It does not rule out unrelated browser vulnerabilities or a separate broker/IPC chain. |

## Required execution sequence

1. Run the existing E4 two-process synthetic-display probe on the stock runner to reproduce the baseline.
2. Run the E5 owner-only synthetic-display regression probe.
3. Record UID/EUID/GID/EGID before and after each probe and require no change.
4. Review the exact selector 7/8/9 call graph and changed kernel source for memory-safety defects, credential APIs, file access, process launch, and network entry points.
5. Run static analysis and host-side sanitizers on testable user-space/helper code.
6. Repeat E4/E5 only in an environment that actually boots the patched implementation. A normal hosted runner using its preinstalled kernel is baseline-only.
7. Publish raw logs, OS build, architecture, commit SHA, and whether the tested kernel was stock or patched.

## Result vocabulary

- **CONFIRMED**: direct, repeatable evidence demonstrates the impact.
- **NOT DEMONSTRATED**: the bounded test did not demonstrate the impact; this is not proof of impossibility.
- **INCONCLUSIVE**: the environment could not exercise the path or the required patched runtime was unavailable.
- **REGRESSION**: a previously denied operation becomes accepted or an owner operation stops working.

## Current known limitations

The existing repository notes report E4 reproduction on a stock macOS runner and E5 owner-only checks passing. They also state that the patched kernel has not been booted for runtime qualification. Therefore, no result from the existing stock-runner workflows can be presented as proof that the patch prevents the issue at runtime.
