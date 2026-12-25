/* Shared bounded cross-process IOHID virtual-display probe; exercised on macOS 26 and 27 runners. */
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

static kern_return_t register_synthetic_display(io_connect_t connection,
                                                uint64_t *token) {
    uint32_t output_count = 1;
    *token = 0;
    return IOConnectCallScalarMethod(
        connection, SEL_REGISTER_VIRTUAL_DISPLAY, NULL, 0,
        token, &output_count);
}

static kern_return_t set_bounds(io_connect_t connection, uint64_t token,
                                int16_t minx, int16_t maxx,
                                int16_t miny, int16_t maxy) {
    uint64_t args[] = {
        token,
        (uint64_t)(int64_t)minx, (uint64_t)(int64_t)maxx,
        (uint64_t)(int64_t)miny, (uint64_t)(int64_t)maxy
    };
    return IOConnectCallScalarMethod(
        connection, SEL_SET_VIRTUAL_DISPLAY_BOUNDS,
        args, 5, NULL, NULL);
}

static kern_return_t unregister_display(io_connect_t connection,
                                        uint64_t token) {
    uint64_t args[] = { token };
    return IOConnectCallScalarMethod(
        connection, SEL_UNREGISTER_VIRTUAL_DISPLAY,
        args, 1, NULL, NULL);
}

static int check_invalid_tokens(io_connect_t connection) {
    const uint64_t invalid_tokens[] = {
        0,
        255,
        256 + 4096,
        UINT64_MAX
    };

    for (size_t i = 0; i < sizeof(invalid_tokens) / sizeof(invalid_tokens[0]); i++) {
        uint64_t token = invalid_tokens[i];
        kern_return_t unregister_kr = unregister_display(connection, token);
        kern_return_t bounds_kr = set_bounds(
            connection, token, -1, 1, -1, 1);
        fprintf(stdout,
                "Invalid-token check token %llu: selector 8=0x%x selector 9=0x%x\\n",
                (unsigned long long)token, unregister_kr, bounds_kr);
        if (unregister_kr != kIOReturnBadArgument ||
            bounds_kr != kIOReturnBadArgument) {
            fprintf(stderr, "Unexpected result for invalid token %llu\\n",
                    (unsigned long long)token);
            return 1;
        }
    }
    return 0;
}

// The child receives two tokens created by the parent. The first token is
// used only for the bounds authorization test; the second only for unregister.
// This prevents one operation from hiding the result of the other.
static int child_attempt_cross_process_operations(uint64_t bounds_token,
                                                  uint64_t unregister_token) {
    io_connect_t connection = open_param_connection();
    if (connection == MACH_PORT_NULL) return 20;

    // Deliberately different from the owner's baseline bounds. A successful
    // selector 9 call is therefore a real mutation request, not a no-op.
    kern_return_t bounds_kr = set_bounds(
        connection, bounds_token, -20001, -20000, -21001, -21000);
    fprintf(stdout, "Child (pid %d): selector 9 bounds-token %llu returned 0x%x (%s)\n",
            getpid(), (unsigned long long)bounds_token,
            bounds_kr, mach_error_string(bounds_kr));

    kern_return_t unregister_kr = unregister_display(
        connection, unregister_token);
    fprintf(stdout, "Child (pid %d): selector 8 unregister-token %llu returned 0x%x (%s)\n",
            getpid(), (unsigned long long)unregister_token,
            unregister_kr, mach_error_string(unregister_kr));
    IOServiceClose(connection);

    if (bounds_kr == kIOReturnNotPermitted &&
        unregister_kr == kIOReturnNotPermitted) return 0;
    if (bounds_kr == KERN_SUCCESS || unregister_kr == KERN_SUCCESS) return 1;
    return 21;
}

int main(int argc, char **argv) {
    if (argc == 4 && strcmp(argv[1], "--child") == 0) {
        char *end1 = NULL;
        char *end2 = NULL;
        unsigned long long bounds_token = strtoull(argv[2], &end1, 10);
        unsigned long long unregister_token = strtoull(argv[3], &end2, 10);
        if (end1 == argv[2] || *end1 != '\0' ||
            end2 == argv[3] || *end2 != '\0' ||
            bounds_token == 0 || unregister_token == 0) return 22;
        return child_attempt_cross_process_operations(
            (uint64_t)bounds_token, (uint64_t)unregister_token);
    }

    io_connect_t owner = open_param_connection();
    if (owner == MACH_PORT_NULL) {
        fprintf(stderr, "RESULT: PARAM_OPEN_DENIED_OR_SERVICE_NOT_READY\n");
        return 77;
    }

    if (check_invalid_tokens(owner) != 0) {
        IOServiceClose(owner);
        fprintf(stderr, "RESULT: INVALID_TOKEN_VALIDATION_FAILED\\n");
        return 1;
    }

    uint64_t bounds_token = 0;
    uint64_t unregister_token = 0;
    kern_return_t kr = register_synthetic_display(owner, &bounds_token);
    if (kr != KERN_SUCCESS || bounds_token == 0) {
        fprintf(stderr, "First synthetic registration failed: 0x%x (%s)\n",
                kr, mach_error_string(kr));
        IOServiceClose(owner);
        return 77;
    }

    kr = register_synthetic_display(owner, &unregister_token);
    if (kr != KERN_SUCCESS || unregister_token == 0) {
        fprintf(stderr, "Second synthetic registration failed: 0x%x (%s)\n",
                kr, mach_error_string(kr));
        unregister_display(owner, bounds_token);
        IOServiceClose(owner);
        return 77;
    }

    fprintf(stdout, "Owner (pid %d) registered bounds token %llu and unregister token %llu\n",
            getpid(), (unsigned long long)bounds_token,
            (unsigned long long)unregister_token);

    // Both controls use baseline bounds distinct from the child's attempted
    // bounds. This also proves the owner can operate on both displays first.
    kr = set_bounds(owner, bounds_token, -30001, -30000, -30001, -30000);
    fprintf(stdout, "Owner bounds-token pre-child control: 0x%x (%s)\n",
            kr, mach_error_string(kr));
    if (kr != KERN_SUCCESS) {
        unregister_display(owner, unregister_token);
        unregister_display(owner, bounds_token);
        IOServiceClose(owner);
        fprintf(stderr, "RESULT: INCONCLUSIVE_OWNER_BOUNDS_BASELINE_FAILED\n");
        return 77;
    }

    kr = set_bounds(owner, unregister_token, -31001, -31000, -31001, -31000);
    fprintf(stdout, "Owner unregister-token pre-child control: 0x%x (%s)\n",
            kr, mach_error_string(kr));
    if (kr != KERN_SUCCESS) {
        unregister_display(owner, unregister_token);
        unregister_display(owner, bounds_token);
        IOServiceClose(owner);
        fprintf(stderr, "RESULT: INCONCLUSIVE_SECOND_OWNER_BASELINE_FAILED\n");
        return 77;
    }

    pid_t child = fork();
    if (child < 0) {
        perror("fork");
        unregister_display(owner, unregister_token);
        unregister_display(owner, bounds_token);
        IOServiceClose(owner);
        return 2;
    }
    if (child == 0) {
        char bounds_text[32];
        char unregister_text[32];
        snprintf(bounds_text, sizeof(bounds_text), "%llu",
                 (unsigned long long)bounds_token);
        snprintf(unregister_text, sizeof(unregister_text), "%llu",
                 (unsigned long long)unregister_token);
        execl(argv[0], argv[0], "--child", bounds_text, unregister_text,
              (char *)NULL);
        perror("exec child probe");
        _exit(127);
    }

    int status = 0;
    if (waitpid(child, &status, 0) < 0) {
        perror("waitpid");
        unregister_display(owner, unregister_token);
        unregister_display(owner, bounds_token);
        IOServiceClose(owner);
        return 2;
    }
    int child_exit = WIFEXITED(status) ? WEXITSTATUS(status) : 255;

    // E4: after the separate process attempts both operations, the owner
    // submits a distinct bounds change on the first token, proves the second
    // token still accepts an owner bounds request, then unregisters that token.
    // There is no direct bounds read-back API, so success proves request
    // acceptance and token liveness, not independent observation of coordinates.
    kern_return_t owner_bounds_after = set_bounds(
        owner, bounds_token, -32001, -32000, -32001, -32000);
    fprintf(stdout, "E4 owner bounds-token post-child change request: 0x%x (%s)\\n",
            owner_bounds_after, mach_error_string(owner_bounds_after));

    kern_return_t owner_unregister_token_after = set_bounds(
        owner, unregister_token, -31501, -31500, -31501, -31500);
    fprintf(stdout, "E4 owner unregister-token post-child live-token check: 0x%x (%s)\\n",
            owner_unregister_token_after,
            mach_error_string(owner_unregister_token_after));

    kern_return_t owner_unregister_after = unregister_display(
        owner, unregister_token);
    fprintf(stdout, "E4 owner unregister-token post-child: 0x%x (%s)\\n",
            owner_unregister_after, mach_error_string(owner_unregister_after));

    kern_return_t owner_cleanup_bounds = unregister_display(
        owner, bounds_token);
    fprintf(stdout, "Owner cleanup bounds-token: 0x%x (%s)\\n",
            owner_cleanup_bounds, mach_error_string(owner_cleanup_bounds));
    IOServiceClose(owner);

    if (child_exit == 0 &&
        owner_bounds_after == KERN_SUCCESS &&
        owner_unregister_token_after == KERN_SUCCESS &&
        owner_unregister_after == KERN_SUCCESS &&
        owner_cleanup_bounds == KERN_SUCCESS) {
        fprintf(stdout, "RESULT: CROSS_PROCESS_OPERATIONS_DENIED_OWNER_CONTROLS_PASS\n");
        return 0;
    }
    if (child_exit == 1) {
        fprintf(stderr, "RESULT: CROSS_PROCESS_AUTHORIZATION_BYPASS_REPRODUCED\n");
        return 1;
    }
    if (child_exit == 20 || child_exit == 21 || child_exit == 77) {
        fprintf(stdout, "RESULT: SECOND_PROCESS_PROBE_INCONCLUSIVE\n");
        return 77;
    }
    fprintf(stdout, "RESULT: INCONCLUSIVE_ENVIRONMENT_OR_OWNER_CONTROL_FAILED\n");
    return 77;
}
