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
static int child_attempt_cross_process_operations(uint64_t token) {
    io_connect_t connection = open_param_connection();
    if (connection == MACH_PORT_NULL) return 20;

    uint64_t bounds[] = {
        token,
        (uint64_t)(int64_t)-30001, (uint64_t)(int64_t)-30000,
        (uint64_t)(int64_t)-30001, (uint64_t)(int64_t)-30000
    };
    kern_return_t bounds_kr = IOConnectCallScalarMethod(
        connection, SEL_SET_VIRTUAL_DISPLAY_BOUNDS,
        bounds, 5, NULL, NULL);
    fprintf(stdout, "Child (pid %d): selector 9 returned 0x%x (%s)\n",
            getpid(), bounds_kr, mach_error_string(bounds_kr));

    uint64_t input[] = { token };
    kern_return_t unregister_kr = IOConnectCallScalarMethod(
        connection, SEL_UNREGISTER_VIRTUAL_DISPLAY,
        input, 1, NULL, NULL);
    fprintf(stdout, "Child (pid %d): selector 8 returned 0x%x (%s)\n",
            getpid(), unregister_kr, mach_error_string(unregister_kr));
    IOServiceClose(connection);

    if (bounds_kr == kIOReturnNotPermitted &&
        unregister_kr == kIOReturnNotPermitted) return 0;
    if (bounds_kr == KERN_SUCCESS || unregister_kr == KERN_SUCCESS) return 1;
    return 21;
}

int main(int argc, char **argv) {
    if (argc == 3 && strcmp(argv[1], "--child") == 0) {
        char *end = NULL;
        unsigned long long parsed = strtoull(argv[2], &end, 10);
        if (end == argv[2] || *end != '\0' || parsed == 0) return 22;
        return child_attempt_cross_process_operations((uint64_t)parsed);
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

    // The owner must retain control after the second process attempts both
    // operations. This proves the synthetic display was not removed or altered.
    kr = IOConnectCallScalarMethod(owner, SEL_SET_VIRTUAL_DISPLAY_BOUNDS,
                                   bounds, 5, NULL, NULL);
    fprintf(stdout, "Owner post-child bounds check: 0x%x (%s)\n",
            kr, mach_error_string(kr));

    // The creator must still be allowed to unregister its own synthetic display.
    uint64_t cleanup[] = { token };
    kern_return_t owner_unregister_kr = IOConnectCallScalarMethod(
        owner, SEL_UNREGISTER_VIRTUAL_DISPLAY, cleanup, 1, NULL, NULL);
    fprintf(stdout, "Owner selector 8 cleanup: 0x%x (%s)\n",
            owner_unregister_kr, mach_error_string(owner_unregister_kr));
    IOServiceClose(owner);

    if (child_exit == 0 && kr == KERN_SUCCESS &&
        owner_unregister_kr == KERN_SUCCESS) {
        fprintf(stdout, "RESULT: CROSS_PROCESS_OPERATIONS_DENIED_OWNER_CONTROLS_PASS\n");
        return 0;
    }
    if (child_exit == 1) {
        fprintf(stderr, "RESULT: CROSS_PROCESS_AUTHORIZATION_BYPASS_REPRODUCED\n");
        return 1;
    }
    if (child_exit == 20 || child_exit == 21) {
        fprintf(stdout, "RESULT: SECOND_PROCESS_PROBE_INCONCLUSIVE\n");
        return 77;
    }
    fprintf(stdout, "RESULT: INCONCLUSIVE_ENVIRONMENT_OR_OWNER_CONTROL_FAILED\n");
    return 77;
}
