/* E5 owner-only virtual-display regression check.
 * This uses only one process and one synthetic display created by this test.
 */
#include <IOKit/IOKitLib.h>
#include <mach/mach.h>
#include <mach/mach_error.h>
#include <stdint.h>
#include <stdio.h>

#define HID_PARAM_CONNECT_TYPE 1u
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

static kern_return_t set_bounds(io_connect_t connection, uint64_t token) {
    const uint64_t args[] = {
        token,
        (uint64_t)(int64_t)-32001, (uint64_t)(int64_t)-32000,
        (uint64_t)(int64_t)-32001, (uint64_t)(int64_t)-32000
    };
    return IOConnectCallScalarMethod(
        connection, SEL_SET_VIRTUAL_DISPLAY_BOUNDS,
        args, 5, NULL, NULL);
}

static kern_return_t unregister_display(io_connect_t connection,
                                        uint64_t token) {
    const uint64_t args[] = { token };
    return IOConnectCallScalarMethod(
        connection, SEL_UNREGISTER_VIRTUAL_DISPLAY,
        args, 1, NULL, NULL);
}

int main(void) {
    io_connect_t owner = open_param_connection();
    if (owner == MACH_PORT_NULL) {
        fprintf(stderr, "RESULT: OWNER_ONLY_ENVIRONMENT_INCONCLUSIVE\n");
        return 77;
    }

    uint64_t token = 0;
    kern_return_t kr = register_synthetic_display(owner, &token);
    if (kr != KERN_SUCCESS || token == 0) {
        fprintf(stderr,
                "Synthetic registration unavailable: 0x%x (%s)\n",
                kr, mach_error_string(kr));
        IOServiceClose(owner);
        fprintf(stderr, "RESULT: OWNER_ONLY_ENVIRONMENT_INCONCLUSIVE\n");
        return 77;
    }
    fprintf(stdout, "E5 owner registered synthetic token %llu\n",
            (unsigned long long)token);

    kr = set_bounds(owner, token);
    fprintf(stdout, "E5 owner bounds control: 0x%x (%s)\n",
            kr, mach_error_string(kr));
    if (kr != KERN_SUCCESS) {
        (void)unregister_display(owner, token);
        IOServiceClose(owner);
        fprintf(stderr, "RESULT: OWNER_ONLY_BOUNDS_CONTROL_FAILED\n");
        return 1;
    }

    kr = unregister_display(owner, token);
    fprintf(stdout, "E5 owner unregister: 0x%x (%s)\n",
            kr, mach_error_string(kr));
    if (kr != KERN_SUCCESS) {
        (void)unregister_display(owner, token);
        IOServiceClose(owner);
        fprintf(stderr, "RESULT: OWNER_ONLY_UNREGISTER_FAILED\n");
        return 1;
    }

    kern_return_t stale_bounds = set_bounds(owner, token);
    kern_return_t repeated_unregister = unregister_display(owner, token);
    fprintf(stdout, "E5 post-unregister bounds: 0x%x (%s)\n",
            stale_bounds, mach_error_string(stale_bounds));
    fprintf(stdout, "E5 repeated unregister: 0x%x (%s)\n",
            repeated_unregister, mach_error_string(repeated_unregister));
    IOServiceClose(owner);

    // Repeated unregister may be idempotent; either success or
    // invalid-argument is safe after the owner removed its own token.
    if (stale_bounds != kIOReturnBadArgument ||
        (repeated_unregister != KERN_SUCCESS &&
         repeated_unregister != kIOReturnBadArgument)) {
        fprintf(stderr, "RESULT: OWNER_ONLY_STALE_TOKEN_CHECK_FAILED\n");
        return 1;
    }

    fprintf(stdout, "RESULT: E5_OWNER_ONLY_REGISTER_BOUNDS_UNREGISTER_PASS\n");
    return 0;
}
