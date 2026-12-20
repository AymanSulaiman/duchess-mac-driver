// Host-side check of the GIP -> HID translation. Run: make -C driver test
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "DuchessDriver/gip_report.h"

static uint16_t u16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

int main(void) {
    uint8_t out[DUCHESS_REPORT_LEN];
    // 36-byte packet like the DuchesS sends: A + Menu, LB + RS, D-pad down+right,
    // LT 1023, RT 0, LX -32768, LY -32768 (full down), RX 100, RY 32767 (full up), Share.
    uint8_t in[36] = {0x20, 0x00, 0x01, 0x20,
                      0x14, 0x9A,             // b4: A(4) Menu(2)  b5: RS(7) LB(4) right(3) down(1)
                      0xFF, 0x03, 0x00, 0x00, // LT, RT
                      0x00, 0x80, 0x00, 0x80, // LX, LY
                      0x64, 0x00, 0xFF, 0x7F, // RX, RY
                      0x01};                  // byte 18: Share
    assert(gip_to_hid(in, sizeof in, 1, out));
    assert((int16_t)u16(out + 0) == -32768);   // X unchanged
    assert((int16_t)u16(out + 2) == 32767);    // Y flipped, -32768 clamped
    assert(u16(out + 4) == 1023);              // Z = LT
    assert((int16_t)u16(out + 6) == 100);      // Rx
    assert((int16_t)u16(out + 8) == -32767);   // Ry flipped
    assert(u16(out + 10) == 0);                // Rz = RT
    assert(out[12] == 4);                      // hat SE
    // A=bit0, LB=bit4, RS=bit7, Menu=bit8, Guide=bit10, Share=bit11
    assert(u16(out + 13) == ((1 << 0) | (1 << 4) | (1 << 7) | (1 << 8) | (1 << 10) | (1 << 11)));

    // 18-byte packet: no Share byte, nothing pressed, centred hat.
    memset(in + 4, 0, 32);
    assert(gip_to_hid(in, 18, 0, out));
    assert(out[12] == 0 && u16(out + 13) == 0);

    in[0] = 0x03; assert(!gip_to_hid(in, 18, 0, out));   // not an input packet
    in[0] = 0x20; assert(!gip_to_hid(in, 17, 0, out));   // too short

    // Descriptor's Input items must add up to exactly the report we send.
    int size = 0, count = 0, bits = 0;
    for (size_t i = 0; i < sizeof kDuchessReportDescriptor;) {
        uint8_t prefix = kDuchessReportDescriptor[i];
        int len = (prefix & 3) == 3 ? 4 : (prefix & 3);
        int val = len ? kDuchessReportDescriptor[i + 1] : 0;   // only 1-byte size/count used
        if ((prefix & 0xFC) == 0x74) size = val;               // Report Size
        if ((prefix & 0xFC) == 0x94) count = val;              // Report Count
        if ((prefix & 0xFC) == 0x80) bits += size * count;     // Input
        i += 1 + len;
    }
    assert(bits == DUCHESS_REPORT_LEN * 8);

    puts("gip_report ok");
    return 0;
}
