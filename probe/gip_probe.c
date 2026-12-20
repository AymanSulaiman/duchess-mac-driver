// Prototype: wake a GIP (Xbox One protocol) controller over libusb and print its input.
// Build: make -C probe   Run: probe/gip_probe [--raw]   Self-check: probe/gip_probe --selftest
// Layout ref: Linux xpad.c / xone (GIP input packet 0x20, guide 0x07).
#include <libusb.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <signal.h>
#include <assert.h>
#include <time.h>

#define VID 0x2E24
#define PID 0x0424

typedef struct {
    uint16_t buttons;          // bit order: see BTN names below
    uint16_t lt, rt;           // 0..1023
    int16_t lx, ly, rx, ry;
} pad_t;

static const char *BTN[16] = {"SYNC","?","MENU","VIEW","A","B","X","Y",
                              "UP","DOWN","LEFT","RIGHT","LB","RB","LS","RS"};

// Returns 1 if buf was a 0x20 input packet and fills p.
static int parse_input(const uint8_t *b, int n, pad_t *p) {
    if (n < 18 || b[0] != 0x20) return 0;
    p->buttons = b[4] | (b[5] << 8);
    p->lt = b[6] | (b[7] << 8);
    p->rt = b[8] | (b[9] << 8);
    p->lx = (int16_t)(b[10] | (b[11] << 8));
    p->ly = (int16_t)(b[12] | (b[13] << 8));
    p->rx = (int16_t)(b[14] | (b[15] << 8));
    p->ry = (int16_t)(b[16] | (b[17] << 8));
    return 1;
}

static void selftest(void) {
    uint8_t b[18] = {0x20,0,1,14, 0x10,0x11, 0xFF,0x03, 0,0, 0x00,0x80, 0xFF,0x7F, 0,0, 0,0};
    pad_t p;
    assert(parse_input(b, 18, &p));
    assert(p.buttons == 0x1110);           // A, UP, LB
    assert(p.lt == 1023 && p.rt == 0);
    assert(p.lx == -32768 && p.ly == 32767);
    b[0] = 0x03; assert(!parse_input(b, 18, &p));
    assert(!parse_input(b, 10, &p));
    puts("selftest ok");
}

static volatile int running = 1;
static void stop(int s) { (void)s; running = 0; }

static void hex(const char *tag, const uint8_t *b, int n) {
    printf("%s", tag);
    for (int i = 0; i < n; i++) printf(" %02x", b[i]);
    putchar('\n');
}

static int raw;
static uint8_t ack[13];
static int ack_len;
static pad_t last;

static void LIBUSB_CALL on_rx(struct libusb_transfer *t) {
    if (t->status == LIBUSB_TRANSFER_CANCELLED) return;
    if (t->status != LIBUSB_TRANSFER_COMPLETED) {
        fprintf(stderr, "read status %d\n", t->status);
    } else {
        const uint8_t *b = t->buffer; int n = t->actual_length; pad_t p;
        if (raw) hex("rx", b, n);
        if (b[0] == 0x07 && n >= 5) {                    // guide button
            printf("GUIDE %s\n", b[4] & 1 ? "down" : "up");
            if (b[1] == 0x30) {                          // controller wants an ack
                uint8_t a[] = {0x01,0x20,b[2],0x09,0x00,0x07,0x20,0x02,0,0,0,0,0};
                memcpy(ack, a, sizeof a); ack_len = sizeof a;
            }
        } else if (parse_input(b, n, &p)) {
            // Analog is already verified; only report digital changes and the extra bytes (18+),
            // where xpad expects the Share button on this controller family.
            static uint8_t last_extra[64];
            int extra = n > 18 ? n - 18 : 0;
            if (p.buttons != last.buttons || memcmp(b + 18, last_extra, extra)) {
                memcpy(last_extra, b + 18, extra);
                printf("buttons:");
                for (int i = 0; i < 16; i++) if (p.buttons & (1 << i)) printf(" %s", BTN[i]);
                for (int i = 0; i < extra; i++) if (b[18 + i]) printf("  byte%d=%02x", 18 + i, b[18 + i]);
                putchar('\n');
            }
            last = p;
        } else if (!raw) hex("other", b, n);
    }
    if (running) libusb_submit_transfer(t);
}

int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "--selftest")) { selftest(); return 0; }
    raw = argc > 1 && !strcmp(argv[1], "--raw");

    setvbuf(stdout, NULL, _IONBF, 0);
    libusb_context *ctx;
    int r = libusb_init(&ctx);
    if (r) { fprintf(stderr, "libusb_init: %s\n", libusb_error_name(r)); return 1; }
    libusb_device_handle *h = libusb_open_device_with_vid_pid(ctx, VID, PID);
    if (!h) { fprintf(stderr, "Duchess %04x:%04x not found / can't open\n", VID, PID); return 1; }

    // Reset = virtual replug: the pad only starts streaming input after a fresh power-on.
    r = libusb_reset_device(h);
    printf("reset: %s\n", r ? libusb_error_name(r) : "ok");
    if (r == LIBUSB_ERROR_NOT_FOUND) {          // re-enumerated: handle is stale, reopen
        libusb_close(h);
        h = libusb_open_device_with_vid_pid(ctx, VID, PID);
        if (!h) { fprintf(stderr, "reopen after reset failed\n"); return 1; }
    }

    // Find interrupt IN/OUT endpoints on interface 0 instead of hardcoding them.
    libusb_device *dev = libusb_get_device(h);
    struct libusb_config_descriptor *cfg;
    // No macOS driver claims the device, so it is left unconfigured: pick config 1 ourselves.
    int cur = -1;
    libusb_get_configuration(h, &cur);
    printf("current configuration: %d\n", cur);
    if (cur != 1 && (r = libusb_set_configuration(h, 1)))
        fprintf(stderr, "set_configuration: %s\n", libusb_error_name(r));
    r = libusb_get_config_descriptor(dev, 0, &cfg);
    if (r) { fprintf(stderr, "config descriptor: %s\n", libusb_error_name(r)); return 1; }
    const struct libusb_interface_descriptor *alt = &cfg->interface[0].altsetting[0];
    uint8_t ep_in = 0, ep_out = 0;
    printf("interface 0: class %02x/%02x/%02x, %d endpoints\n", alt->bInterfaceClass,
           alt->bInterfaceSubClass, alt->bInterfaceProtocol, alt->bNumEndpoints);
    for (int i = 0; i < alt->bNumEndpoints; i++) {
        const struct libusb_endpoint_descriptor *e = &alt->endpoint[i];
        printf("  ep %02x attr %02x maxpkt %d\n", e->bEndpointAddress, e->bmAttributes, e->wMaxPacketSize);
        if ((e->bmAttributes & 3) != LIBUSB_TRANSFER_TYPE_INTERRUPT) continue;
        if (e->bEndpointAddress & 0x80) { if (!ep_in) ep_in = e->bEndpointAddress; }
        else if (!ep_out) ep_out = e->bEndpointAddress;
    }
    libusb_free_config_descriptor(cfg);
    if (!ep_in || !ep_out) { fprintf(stderr, "no interrupt endpoints\n"); return 1; }

    r = libusb_claim_interface(h, 0);
    if (r) { fprintf(stderr, "claim failed: %s\n", libusb_error_name(r)); return 1; }

    // Like xpad_start_xbox_one: explicitly select the audio interface's zero-bandwidth alt
    // setting. Some wired pads hold back input until they see this SET_INTERFACE.
    if (!libusb_claim_interface(h, 1)) {
        r = libusb_set_interface_alt_setting(h, 1, 0);
        printf("audio interface off: %s\n", r ? libusb_error_name(r) : "ok");
    }

    // Init sequence from Linux xpad.c (xboxone_init_packets, generic entries).
    // ponytail: seq starts from time() so a re-run isn't dropped as a duplicate of the last session.
    uint8_t seq = (uint8_t)time(NULL), buf[64];
    int n;
    uint8_t init[][7] = {
        {0x05, 0x20, 0, 0x01, 0x00},             // power on
        {0x0a, 0x20, 0, 0x03, 0x00, 0x01, 0x14}, // LED on
        {0x06, 0x20, 0, 0x02, 0x01, 0x00},       // auth done
    };
    int init_len[] = {5, 7, 6};
    for (int i = 0; i < 3; i++) {
        init[i][2] = seq++;
        r = libusb_interrupt_transfer(h, ep_out, init[i], init_len[i], &n, 1000);
        printf("init %02x sent: %s\n", init[i][0], r ? libusb_error_name(r) : "ok");
    }

    signal(SIGINT, stop);
    puts("press buttons, Ctrl-C to quit");
    // Async read that stays queued: a timed-out sync read cancels the transfer, and on macOS
    // that aborts the pipe and can drop input packets.
    struct libusb_transfer *t = libusb_alloc_transfer(0);
    libusb_fill_interrupt_transfer(t, h, ep_in, buf, sizeof buf, on_rx, NULL, 0);
    if ((r = libusb_submit_transfer(t))) { fprintf(stderr, "submit: %s\n", libusb_error_name(r)); return 1; }
    struct timeval tv = {0, 200000};
    while (running) {
        libusb_handle_events_timeout_completed(ctx, &tv, NULL);
        if (ack_len) {                                   // sync I/O is not allowed inside the callback
            libusb_interrupt_transfer(h, ep_out, ack, ack_len, &n, 1000);
            ack_len = 0;
        }
    }
    libusb_cancel_transfer(t);
    libusb_handle_events_timeout_completed(ctx, &tv, NULL);
    libusb_release_interface(h, 0);
    libusb_release_interface(h, 1);
    libusb_close(h);
    libusb_exit(ctx);
    return 0;
}
