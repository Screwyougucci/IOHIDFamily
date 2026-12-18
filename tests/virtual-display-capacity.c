#include <IOKit/IOKitLib.h>
#include <CoreFoundation/CoreFoundation.h>
#include <mach/mach.h>
#include <mach/mach_error.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

#define HID_PARAM_CONNECT_TYPE 1u
#define SEL_REGISTER_VIRTUAL_DISPLAY 7u
#define SEL_UNREGISTER_VIRTUAL_DISPLAY 8u
#define MAX_SCREEN_SLOTS 64u
#define MAX_TRACKED_TOKENS (MAX_SCREEN_SLOTS + 1u)

static io_connect_t open_param_connection(void) {
    io_service_t service = IOServiceGetMatchingService(
        kIOMainPortDefault, IOServiceMatching("IOHIDSystem"));
    if (service == IO_OBJECT_NULL) return MACH_PORT_NULL;
    io_connect_t connection = MACH_PORT_NULL;
    kern_return_t kr = IOServiceOpen(service, mach_task_self(),
                                     HID_PARAM_CONNECT_TYPE, &connection);
    IOObjectRelease(service);
    if (kr != KERN_SUCCESS) {
        fprintf(stderr, "IOServiceOpen failed: 0x%x (%s)\n",
                kr, mach_error_string(kr));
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

static kern_return_t unregister_synthetic(io_connect_t c, uint64_t token) {
    uint64_t input[] = { token };
    return IOConnectCallScalarMethod(c, SEL_UNREGISTER_VIRTUAL_DISPLAY,
                                     input, 1, NULL, NULL);
}

/* A separate process must be unable to allocate while the parent owns all slots. */
static int verify_other_process_blocked(void) {
    pid_t child = fork();
    if (child < 0) return 0;
    if (child == 0) {
        io_connect_t child_connection = open_param_connection();
        if (child_connection == MACH_PORT_NULL) _exit(77);
        uint64_t token = 0;
        kern_return_t kr = register_synthetic(child_connection, &token);
        if (kr == kIOReturnNoResources) {
            IOServiceClose(child_connection);
            _exit(0);
        }
        if (kr == KERN_SUCCESS && token != 0) {
            (void)unregister_synthetic(child_connection, token);
        }
        IOServiceClose(child_connection);
        _exit(1);
    }
    int status = 0;
    if (waitpid(child, &status, 0) != child) return 0;
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

int main(void) {
    io_connect_t c = open_param_connection();
    if (c == MACH_PORT_NULL) {
        puts("RESULT: INCONCLUSIVE_PARAM_CLIENT_UNAVAILABLE");
        return 77;
    }

    uint64_t tokens[MAX_TRACKED_TOKENS] = {0};
    size_t registered = 0;
    kern_return_t stop_reason = KERN_SUCCESS;
    int duplicate = 0;

    for (size_t i = 0; i < MAX_TRACKED_TOKENS; i++) {
        uint64_t token = 0;
        stop_reason = register_synthetic(c, &token);
        if (stop_reason != KERN_SUCCESS) break;
        if (token == 0) {
            fprintf(stderr, "Registration succeeded with zero token\n");
            duplicate = 1;
            break;
        }
        for (size_t j = 0; j < registered; j++) {
            if (tokens[j] == token) duplicate = 1;
        }
        tokens[registered++] = token;
        printf("Registered synthetic token %llu (%zu total)\n",
               (unsigned long long)token, registered);
        if (duplicate) break;
    }

    printf("Registration stopped after %zu synthetic displays: 0x%x (%s)\n",
           registered, stop_reason, mach_error_string(stop_reason));

    int capacity_reached = (stop_reason == kIOReturnNoResources &&
                            registered > 0 && registered <= MAX_SCREEN_SLOTS &&
                            !duplicate);
    if (registered == MAX_TRACKED_TOKENS) capacity_reached = 0;

    int foreign_process_blocked = 0;
    if (capacity_reached) {
        foreign_process_blocked = verify_other_process_blocked();
        printf("Separate process registration while full: %s\n",
               foreign_process_blocked ? "BLOCKED_AS_EXPECTED" : "NOT_CONFIRMED");
    }

    int cleanup_failed = 0;
    for (size_t i = registered; i > 0; i--) {
        kern_return_t kr = unregister_synthetic(c, tokens[i - 1]);
        printf("Cleanup token %llu: 0x%x (%s)\n",
               (unsigned long long)tokens[i - 1], kr, mach_error_string(kr));
        if (kr != KERN_SUCCESS) cleanup_failed = 1;
    }

    uint64_t recovery_token = 0;
    kern_return_t recovery_register = register_synthetic(c, &recovery_token);
    kern_return_t recovery_unregister = KERN_FAILURE;
    if (recovery_register == KERN_SUCCESS && recovery_token != 0) {
        recovery_unregister = unregister_synthetic(c, recovery_token);
    }
    printf("Post-cleanup registration: 0x%x; unregister: 0x%x\n",
           recovery_register, recovery_unregister);

    IOServiceClose(c);
    if (capacity_reached && foreign_process_blocked && !cleanup_failed &&
        recovery_register == KERN_SUCCESS && recovery_token != 0 &&
        recovery_unregister == KERN_SUCCESS) {
        puts("RESULT: CROSS_PROCESS_SYNTHETIC_SCREEN_SLOT_EXHAUSTION_AND_RECOVERY_CONFIRMED");
        return 0;
    }
    if (duplicate || registered > MAX_SCREEN_SLOTS) {
        puts("RESULT: INVARIANT_FAILURE");
        return 1;
    }
    puts("RESULT: INCONCLUSIVE_CAPACITY_OR_CLEANUP");
    return 77;
}
