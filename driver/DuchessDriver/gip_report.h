// GIP (Xbox One protocol) input packet -> the HID report described by kDuchessReportDescriptor.
// Plain C with no DriverKit types, so driver/test_gip_report.c can check it on the host.
// GIP layout verified on the DuchesS with probe/gip_probe (see Linux xpad.c for the reference).
#pragma once
#include <stdint.h>

#define DUCHESS_REPORT_LEN 15

// Generic Desktop / Game Pad. Axis usages are in X,Y,Z,Rx,Ry,Rz order so SDL's
// "Xbox One Wired Controller" style mapping (leftx a0, lefty a1, lefttrigger a2,
// rightx a3, righty a4, righttrigger a5) lines up.
// Inputs carry "No Preferred State" (0x22/0x62, not 0x02/0x42). Without it macOS's HID event
// driver tags the pad as a GameController-framework device, but never delivers it there for a
// third-party dext, and SDL then skips it expecting the framework to. With it, SDL and other
// IOKit HID readers see a plain game pad. SDL mapping: driver/gamecontrollerdb.txt.
// The top-level usage is Multi-axis Controller, not Game Pad: as a Game Pad, macOS's HID event
// driver moved the mouse pointer with the left stick. It still attaches, but leaves the
// pointer alone. SDL still opens Multi-axis Controllers as joysticks.
static const uint8_t kDuchessReportDescriptor[] = {
    0x05, 0x01,        // Usage Page (Generic Desktop)
    0x09, 0x08,        // Usage (Multi-axis Controller): see note above
    0xA1, 0x01,        // Collection (Application)
    0x15, 0x00, 0x26, 0xFF, 0x03, 0x75, 0x10,   //   logical 0..1023, 16 bit (triggers)
    0x16, 0x00, 0x80, 0x26, 0xFF, 0x7F,         //   logical -32768..32767 (sticks)
    0x09, 0x30, 0x09, 0x31, 0x95, 0x02, 0x81, 0x22, //   X, Y      : left stick
    0x15, 0x00, 0x26, 0xFF, 0x03,
    0x09, 0x32, 0x95, 0x01, 0x81, 0x22,         //   Z         : left trigger
    0x16, 0x00, 0x80, 0x26, 0xFF, 0x7F,
    0x09, 0x33, 0x09, 0x34, 0x95, 0x02, 0x81, 0x22, //   Rx, Ry    : right stick
    0x15, 0x00, 0x26, 0xFF, 0x03,
    0x09, 0x35, 0x95, 0x01, 0x81, 0x22,         //   Rz        : right trigger
    0x09, 0x39, 0x15, 0x01, 0x25, 0x08,         //   Hat switch 1..8, 0 = centred (null)
    0x35, 0x00, 0x46, 0x3B, 0x01, 0x65, 0x14,   //   0..315 degrees
    0x75, 0x04, 0x95, 0x01, 0x81, 0x62,
    0x65, 0x00, 0x45, 0x00,                     //   clear units
    0x75, 0x04, 0x95, 0x01, 0x81, 0x03,         //   4 bit pad
    0x05, 0x09, 0x19, 0x01, 0x29, 0x0C,         //   Buttons 1..12
    0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x0C, 0x81, 0x22,
    0x75, 0x04, 0x95, 0x01, 0x81, 0x03,         //   4 bit pad
    0xC0,
};

static inline int16_t gip_le16(const uint8_t *p) { return (int16_t)(p[0] | (p[1] << 8)); }
static inline void put_le16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
// GIP sticks are up-positive, HID is down-positive. -32768 has no positive twin: clamp.
static inline int16_t flip_y(int16_t v) { return v == -32768 ? 32767 : (int16_t)-v; }

// in: GIP 0x20 input packet. guide: Xbox button state (it arrives separately, as GIP 0x07).
// Returns 1 and fills out on a valid packet, 0 otherwise.
static inline int gip_to_hid(const uint8_t *in, uint32_t n, int guide, uint8_t out[DUCHESS_REPORT_LEN]) {
    if (n < 18 || in[0] != 0x20) return 0;
    // D-pad bits (up=1, down=2, left=4, right=8) -> hat 1=N clockwise to 8=NW, 0 = none/impossible combo.
    static const uint8_t hat[16] = {0, 1, 5, 0, 7, 8, 6, 0, 3, 2, 4, 0, 0, 0, 0, 0};
    uint8_t b4 = in[4], b5 = in[5];
    put_le16(out + 0, (uint16_t)gip_le16(in + 10));          // X  = LX
    put_le16(out + 2, (uint16_t)flip_y(gip_le16(in + 12)));  // Y  = LY
    put_le16(out + 4, (uint16_t)gip_le16(in + 6));           // Z  = LT
    put_le16(out + 6, (uint16_t)gip_le16(in + 14));          // Rx = RX
    put_le16(out + 8, (uint16_t)flip_y(gip_le16(in + 16)));  // Ry = RY
    put_le16(out + 10, (uint16_t)gip_le16(in + 8));          // Rz = RT
    out[12] = hat[b5 & 0x0F];
    // Buttons 1..12: A B X Y LB RB LS RS Menu View Guide Share (Xbox order SDL expects).
    uint16_t btn = (uint16_t)(((b4 >> 4) & 0x0F)          // A B X Y      -> 1..4
                 | (((b5 >> 4) & 0x0F) << 4)              // LB RB LS RS  -> 5..8
                 | (((b4 >> 2) & 1) << 8)                 // Menu         -> 9
                 | (((b4 >> 3) & 1) << 9)                 // View         -> 10
                 | ((guide ? 1 : 0) << 10)                // Guide        -> 11
                 | ((n > 18 ? in[18] & 1 : 0) << 11));    // Share        -> 12
    put_le16(out + 13, btn);
    return 1;
}
