// Prints what macOS sees from the driver's HID game pad (needs the driver installed).
// Build: make -C probe hid_watch   Run: probe/hid_watch   (Ctrl-C to quit)
#include <IOKit/hid/IOHIDManager.h>
#include <stdio.h>

static void onValue(void *ctx, IOReturn r, void *sender, IOHIDValueRef v) {
    IOHIDElementRef e = IOHIDValueGetElement(v);
    uint32_t page = IOHIDElementGetUsagePage(e), usage = IOHIDElementGetUsage(e);
    long val = IOHIDValueGetIntegerValue(v);
    if (page == 0x09) printf("button %u %s\n", usage, val ? "down" : "up");
    else if (page == 0x01 && usage == 0x39) printf("hat %ld\n", val);
    else if (page == 0x01) {
        static const char *axis[] = {"X", "Y", "Z", "Rx", "Ry", "Rz"};
        // Only print larger moves so stick noise doesn't flood the output.
        static long last[6];
        if (usage >= 0x30 && usage <= 0x35) {
            int i = usage - 0x30;
            long d = val - last[i];
            if (d > 4000 || d < -4000 || (i == 2 || i == 5)) {
                if (i == 2 || i == 5) { if (d > -100 && d < 100) return; }
                last[i] = val;
                printf("axis %s %ld\n", axis[i], val);
            }
        }
    }
    fflush(stdout);
}

int main(void) {
    IOHIDManagerRef m = IOHIDManagerCreate(kCFAllocatorDefault, 0);
    int vid = 0x2E24, pid = 0x0424;
    CFNumberRef v = CFNumberCreate(NULL, kCFNumberIntType, &vid), p = CFNumberCreate(NULL, kCFNumberIntType, &pid);
    const void *keys[] = {CFSTR(kIOHIDVendorIDKey), CFSTR(kIOHIDProductIDKey)};
    const void *vals[] = {v, p};
    CFDictionaryRef match = CFDictionaryCreate(NULL, keys, vals, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    IOHIDManagerSetDeviceMatching(m, match);
    IOHIDManagerRegisterInputValueCallback(m, onValue, NULL);
    IOHIDManagerScheduleWithRunLoop(m, CFRunLoopGetCurrent(), kCFRunLoopDefaultMode);
    IOReturn r = IOHIDManagerOpen(m, 0);
    CFSetRef devs = IOHIDManagerCopyDevices(m);
    printf("open: 0x%x, matching devices: %ld\n", r, devs ? CFSetGetCount(devs) : 0L);
    if (!devs) return 1;
    puts("press buttons, Ctrl-C to quit");
    fflush(stdout);
    CFRunLoopRun();
    return 0;
}
