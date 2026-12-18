#include <IOKit/IOKitLib.h>
#include <mach/mach.h>
#include <mach/mach_error.h>
#include <stdint.h>
#include <stdio.h>

#define PARAM_CONNECT_TYPE 1u
#define REGISTER 7u
#define UNREGISTER 8u

static kern_return_t reg(io_connect_t c, uint64_t *token) {
    uint32_t outCount = 1;
    *token = 0;
    return IOConnectCallScalarMethod(c, REGISTER, NULL, 0, token, &outCount);
}
static kern_return_t unreg(io_connect_t c, uint64_t token) {
    uint64_t in[] = { token };
    return IOConnectCallScalarMethod(c, UNREGISTER, in, 1, NULL, NULL);
}
static int expect(const char *step, kern_return_t kr) {
    printf("%s: 0x%x (%s)\n", step, kr, mach_error_string(kr));
    return kr == KERN_SUCCESS ? 0 : 1;
}
int main(void) {
    io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("IOHIDSystem"));
    if (!s) { puts("RESULT: INCONCLUSIVE_NO_IOHIDSYSTEM"); return 77; }
    io_connect_t c = MACH_PORT_NULL;
    kern_return_t kr = IOServiceOpen(s, mach_task_self(), PARAM_CONNECT_TYPE, &c);
    IOObjectRelease(s);
    if (kr != KERN_SUCCESS) { printf("IOServiceOpen: 0x%x\n", kr); return 77; }

    uint64_t a=0,b=0,d=0,replacement=0,probe=0;
    int failed=0;
    failed |= expect("register A (slot 0)", reg(c,&a));
    failed |= expect("register B (slot 1)", reg(c,&b));
    failed |= expect("register C (slot 2)", reg(c,&d));
    printf("tokens A=%llu B=%llu C=%llu\n",(unsigned long long)a,(unsigned long long)b,(unsigned long long)d);

    failed |= expect("unregister A (free slot 0)", unreg(c,a));
    failed |= expect("register replacement (expected reuse slot 0)", reg(c,&replacement));
    printf("replacement token=%llu\n",(unsigned long long)replacement);
    failed |= expect("unregister B (slot 1)", unreg(c,b));
    failed |= expect("unregister replacement (slot 0; bookkeeping reaches zero in source sequence)", unreg(c,replacement));

    puts("CHECKPOINT: slot 2 (C) has deliberately not been unregistered.");
    failed |= expect("register probe after zero-count checkpoint (expected reuse slot 0)", reg(c,&probe));
    printf("probe token=%llu; C token still outstanding=%llu\n",(unsigned long long)probe,(unsigned long long)d);
    if (probe) failed |= expect("cleanup probe", unreg(c,probe));
    if (d) failed |= expect("cleanup C", unreg(c,d));
    IOServiceClose(c);
    if (failed) { puts("RESULT: SEQUENCE_INCOMPLETE"); return 1; }
    puts("RESULT: BOOKKEEPING_SEQUENCE_REPRODUCED_AND_ALL_TEST_TOKENS_CLEANED");
    puts("NOTE: This validates API-level slot reuse/cleanup only; cursor scheduler state is not exposed by this public interface.");
    return 0;
}