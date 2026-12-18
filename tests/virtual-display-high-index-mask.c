#include <IOKit/IOKitLib.h>
#include <mach/mach.h>
#include <mach/mach_error.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define HID_PARAM_CONNECT_TYPE 1u
#define SEL_REGISTER_VIRTUAL_DISPLAY 7u
#define SEL_UNREGISTER_VIRTUAL_DISPLAY 8u
#define SEL_SET_VIRTUAL_DISPLAY_BOUNDS 9u
#define MAX_SCREEN_SLOTS 64u

static io_connect_t open_param_connection(void) {
    io_service_t service = IOServiceGetMatchingService(
        kIOMainPortDefault, IOServiceMatching("IOHIDSystem"));
    if (service == IO_OBJECT_NULL) return MACH_PORT_NULL;
    io_connect_t connection = MACH_PORT_NULL;
    kern_return_t kr = IOServiceOpen(service, mach_task_self(),
                                     HID_PARAM_CONNECT_TYPE, &connection);
    IOObjectRelease(service);
    if (kr != KERN_SUCCESS) {
        fprintf(stderr, "IOServiceOpen: 0x%x (%s)\n", kr, mach_error_string(kr));
        return MACH_PORT_NULL;
    }
    return connection;
}

static kern_return_t register_synthetic(io_connect_t c, uint64_t *token) {
    uint32_t count = 1;
    *token = 0;
    return IOConnectCallScalarMethod(c, SEL_REGISTER_VIRTUAL_DISPLAY,
                                     NULL, 0, token, &count);
}

static kern_return_t set_bounds(io_connect_t c, uint64_t token) {
    /* Only our own synthetic token. Wide valid bounds include the current cursor. */
    uint64_t input[] = { token, (uint64_t)(int64_t)-32768,
                         (uint64_t)(int64_t)32767,
                         (uint64_t)(int64_t)-32768,
                         (uint64_t)(int64_t)32767 };
    return IOConnectCallScalarMethod(c, SEL_SET_VIRTUAL_DISPLAY_BOUNDS,
                                     input, 5, NULL, NULL);
}

static kern_return_t unregister_synthetic(io_connect_t c, uint64_t token) {
    uint64_t input[] = { token };
    return IOConnectCallScalarMethod(c, SEL_UNREGISTER_VIRTUAL_DISPLAY,
                                     input, 1, NULL, NULL);
}

int main(void) {
    io_connect_t c = open_param_connection();
    if (c == MACH_PORT_NULL) {
        puts("RESULT: INCONCLUSIVE_PARAM_CLIENT_UNAVAILABLE");
        return 77;
    }

    uint64_t tokens[MAX_SCREEN_SLOTS] = {0};
    size_t count = 0;
    kern_return_t kr = KERN_SUCCESS;
    int failed = 0;

    for (; count < MAX_SCREEN_SLOTS; count++) {
        kr = register_synthetic(c, &tokens[count]);
        if (kr != KERN_SUCCESS || tokens[count] == 0) break;
        printf("Created synthetic token %llu at slot %zu\n",
               (unsigned long long)tokens[count], count);
    }

    if (count != MAX_SCREEN_SLOTS) {
        fprintf(stderr, "Could not create all 64 synthetic screens: count=%zu status=0x%x\n",
                count, kr);
        failed = 1;
    } else {
        const size_t targets[] = {32u, 63u};
        for (size_t i = 0; i < sizeof(targets)/sizeof(targets[0]); i++) {
            size_t slot = targets[i];
            printf("Setting broad bounds on our synthetic slot %zu token %llu\n",
                   slot, (unsigned long long)tokens[slot]);
            kr = set_bounds(c, tokens[slot]);
            printf("High-index bounds result slot %zu: 0x%x (%s)\n",
                   slot, kr, mach_error_string(kr));
            if (kr != KERN_SUCCESS) failed = 1;
        }
    }

    int cleanup_failed = 0;
    while (count > 0) {
        count--;
        kr = unregister_synthetic(c, tokens[count]);
        printf("Cleanup token %llu: 0x%x (%s)\n",
               (unsigned long long)tokens[count], kr, mach_error_string(kr));
        if (kr != KERN_SUCCESS) cleanup_failed = 1;
    }

    IOServiceClose(c);
    if (!failed && !cleanup_failed) {
        puts("RESULT: HIGH_INDEX_SYNTHETIC_BOUNDS_REQUESTS_COMPLETED_AND_CLEANED");
        return 0;
    }
    puts("RESULT: HIGH_INDEX_PROBE_INCONCLUSIVE_OR_CLEANUP_FAILED");
    return 77;
}
