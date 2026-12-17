#include <IOKit/IOKitLib.h>
#include <CoreFoundation/CoreFoundation.h>
#include <mach/mach.h>
#include <mach/mach_error.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

#define HID_PARAM_CONNECT_TYPE 1u // IOHIDParamConnectType
#define SEL_REGISTER_VIRTUAL_DISPLAY 7u
#define SEL_UNREGISTER_VIRTUAL_DISPLAY 8u
#define SEL_SET_VIRTUAL_DISPLAY_BOUNDS 9u

static io_connect_t open_param_connection(void) {
    io_service_t service = IOServiceGetMatchingService(
        kIOMainPortDefault, IOServiceMatching("IOHIDSystem"));
    if (service == IO_OBJECT_NULL) {
        fprintf(stderr, "No IOHIDSystem service found\n");
        return MACH_PORT_NULL;
    }

    io_connect_t connection = MACH_PORT_NULL;
    kern_return_t kr = IOServiceOpen(service, mach_task_self(),
                                     HID_PARAM_CONNECT_TYPE, &connection);
    IOObjectRelease(service);
    if (kr != KERN_SUCCESS) {
        fprintf(stderr, "IOServiceOpen(param) failed: 0x%x (%s)\n",
                kr, mach_error_string(kr));
        return MACH_PORT_NULL;
    }
    return connection;
}

// The child receives the parent's synthetic token explicitly. This isolates
// the authorization question (cross-process ownership) from token discovery
// or predictability. It must only ever target the synthetic slot created by
// this test.
static int child_attempt_unregister(uint64_t token) {
    io_connect_t connection = open_param_connection();
    if (connection == MACH_PORT_NULL) return 20;

    uint64_t input[] = { token };
    kern_return_t kr = IOConnectCallScalarMethod(
        connection, SEL_UNREGISTER_VIRTUAL_DISPLAY,
        input, 1, NULL, NULL);
    fprintf(stdout, "Child (pid %d): selector 8 returned 0x%x (%s)\n",
            getpid(), kr, mach_error_string(kr));
    IOServiceClose(connection);
    return kr == KERN_SUCCESS ? 0 : 21;
}

int main(int argc, char **argv) {
    if (argc == 3 && strcmp(argv[1], "--child") == 0) {
        char *end = NULL;
        unsigned long long parsed = strtoull(argv[2], &end, 10);
        if (end == argv[2] || *end != '\\0' || parsed == 0) return 22;
        return child_attempt_unregister((uint64_t)parsed);
    }

    io_connect_t owner = open_param_connection();
    if (owner == MACH_PORT_NULL) {
        fprintf(stderr, "RESULT: PARAM_OPEN_DENIED_OR_SERVICE_NOT_READY\n");
        return 77;
    }

    uint64_t token = 0;
    uint32_t output_count = 1;
    kern_return_t kr = IOConnectCallScalarMethod(
        owner, SEL_REGISTER_VIRTUAL_DISPLAY, NULL, 0,
        &token, &output_count);
    if (kr != KERN_SUCCESS || output_count != 1 || token == 0) {
        fprintf(stderr, "Synthetic registration failed: 0x%x (%s), token=%llu\n",
                kr, mach_error_string(kr), (unsigned long long)token);
        IOServiceClose(owner);
        return 77;
    }

    fprintf(stdout, "Owner (pid %d) registered synthetic token %llu\n",
            getpid(), (unsigned long long)token);

    // Avoid touching any slot other than the synthetic slot we just created.
    // If the clean runner did not allocate the first slot, this run cannot
    // safely establish a no-handoff result and is therefore inconclusive.
    if (token != FIRST_SCREEN_TOKEN) {
        fprintf(stdout, "RESULT: INCONCLUSIVE_SYNTHETIC_SLOT_NOT_FIRST\n");
        uint64_t cleanup[] = { token };
        IOConnectCallScalarMethod(owner, SEL_UNREGISTER_VIRTUAL_DISPLAY,
                                  cleanup, 1, NULL, NULL);
        IOServiceClose(owner);
        return 77;
    }

    // Control: prove the owner can operate on this exact token before the
    // second process is given a chance to unregister it.
    uint64_t bounds[] = {
        token,
        (uint64_t)(int64_t)-30001, (uint64_t)(int64_t)-30000,
        (uint64_t)(int64_t)-30001, (uint64_t)(int64_t)-30000
    };
    kr = IOConnectCallScalarMethod(owner, SEL_SET_VIRTUAL_DISPLAY_BOUNDS,
                                   bounds, 5, NULL, NULL);
    fprintf(stdout, "Owner pre-child bounds control: 0x%x (%s)\n",
            kr, mach_error_string(kr));
    if (kr != KERN_SUCCESS) {
        fprintf(stderr, "RESULT: INCONCLUSIVE_OWNER_BASELINE_FAILED\n");
        uint64_t cleanup[] = { token };
        IOConnectCallScalarMethod(owner, SEL_UNREGISTER_VIRTUAL_DISPLAY,
                                  cleanup, 1, NULL, NULL);
        IOServiceClose(owner);
        return 77;
    }

    pid_t child = fork();
    if (child < 0) {
        perror("fork");
        uint64_t cleanup[] = { token };
        IOConnectCallScalarMethod(owner, SEL_UNREGISTER_VIRTUAL_DISPLAY,
                                  cleanup, 1, NULL, NULL);
        IOServiceClose(owner);
        return 2;
    }
    if (child == 0) {
        char token_text[32];
        snprintf(token_text, sizeof(token_text), "%llu",
                 (unsigned long long)token);
        execl(argv[0], argv[0], "--child", token_text, (char *)NULL);
        perror("exec child probe");
        _exit(127);
    }

    int status = 0;
    waitpid(child, &status, 0);
    int child_exit = WIFEXITED(status) ? WEXITSTATUS(status) : 255;

    // Repeat the exact operation that succeeded in the pre-child control.
    // A transition from success to kIOReturnBadArgument is evidence that
    // the child removed the registered slot between the two checks.
    kr = IOConnectCallScalarMethod(owner, SEL_SET_VIRTUAL_DISPLAY_BOUNDS,
                                   bounds, 5, NULL, NULL);

    // Best-effort cleanup, restricted to the synthetic token created above.
    uint64_t cleanup[] = { token };
    IOConnectCallScalarMethod(owner, SEL_UNREGISTER_VIRTUAL_DISPLAY,
                              cleanup, 1, NULL, NULL);
    IOServiceClose(owner);

    fprintf(stdout, "Owner post-child bounds check: 0x%x (%s)\n",
            kr, mach_error_string(kr));

    if (child_exit == 0 && kr == kIOReturnBadArgument) {
        fprintf(stderr, "RESULT: CROSS_PROCESS_UNREGISTER_CONFIRMED\n");
        return 1;
    }
    if (child_exit == 0 && kr == KERN_SUCCESS) {
        fprintf(stdout, "RESULT: CHILD_CALL_SUCCEEDED_BUT_SLOT_REMAINS; investigate semantics\n");
        return 2;
    }
    if (child_exit == 20 || child_exit == 21) {
        fprintf(stdout, "RESULT: SECOND_PROCESS_COULD_NOT_COMPLETE_UNREGISTER\n");
        return 77;
    }
    if (kr == KERN_SUCCESS) {
        fprintf(stdout, "RESULT: NO_CROSS_PROCESS_REMOVAL_OBSERVED\n");
        return 0;
    }

    fprintf(stdout, "RESULT: INCONCLUSIVE_ENVIRONMENT_OR_KERNEL_STATE\n");
    return 77;
}
