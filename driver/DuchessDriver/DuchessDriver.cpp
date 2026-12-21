#include <os/log.h>
#include <DriverKit/DriverKit.h>
#include <DriverKit/IOBufferMemoryDescriptor.h>
#include <DriverKit/OSCollections.h>
#include <HIDDriverKit/HIDDriverKit.h>
#include <USBDriverKit/USBDriverKit.h>
#include <USBDriverKit/AppleUSBDescriptorParsing.h>

#include "DuchessDriver.h"
#include "gip_report.h"

// ponytail: IOLog, not os_log: dext os_log text shows up as <private> in the unified log.
#define LOG(fmt, ...) IOLog("Duchess: " fmt "\n", ##__VA_ARGS__)

// ponytail: endpoint addresses hardcoded from the probe's descriptor dump (if 0: 0x81 in, 0x01 out).
static const uint8_t kEpIn = 0x81, kEpOut = 0x01;
static const uint32_t kPacketMax = 64;

struct DuchessDriver_IVars {
    IOUSBHostDevice *device;
    IOUSBHostInterface *intf;
    IOUSBHostPipe *inPipe, *outPipe;
    IOBufferMemoryDescriptor *inBuf, *outBuf, *report;
    OSAction *readAction;
    uint8_t seq;
    bool guide;
    uint8_t last[kPacketMax];   // last 0x20 packet, replayed when only the guide state changes
    uint32_t lastLen;
    const char *failStep;       // first start-up step that failed, published as DuchessStatus
    kern_return_t failCode;
};

bool DuchessDriver::init() {
    if (!super::init()) return false;
    ivars = IONewZero(DuchessDriver_IVars, 1);
    return ivars != nullptr;
}

void DuchessDriver::free() {
    if (ivars) {
        OSSafeReleaseNULL(ivars->readAction);
        OSSafeReleaseNULL(ivars->report);
        OSSafeReleaseNULL(ivars->outBuf);
        OSSafeReleaseNULL(ivars->inBuf);
        OSSafeReleaseNULL(ivars->outPipe);
        OSSafeReleaseNULL(ivars->inPipe);
        OSSafeReleaseNULL(ivars->intf);
        OSSafeReleaseNULL(ivars->device);
    }
    IOSafeDeleteNULL(ivars, DuchessDriver_IVars, 1);
    super::free();
}

static kern_return_t sendPacket(DuchessDriver_IVars *iv, const uint8_t *pkt, uint32_t len) {
    IOAddressSegment seg;
    iv->outBuf->GetAddressRange(&seg);
    memcpy(reinterpret_cast<void *>(seg.address), pkt, len);
    iv->outBuf->SetLength(len);
    uint32_t done = 0;
    return iv->outPipe->IO(iv->outBuf, len, &done, 0);   // timeout must be 0 on interrupt pipes
}

static uint8_t interfaceNumber(IOUSBHostInterface *i) {
    const IOUSBConfigurationDescriptor *cfg = i->CopyConfigurationDescriptor();
    if (!cfg) return 0xFF;
    const IOUSBInterfaceDescriptor *d = i->GetInterfaceDescriptor(cfg);
    uint8_t n = d ? d->bInterfaceNumber : 0xFF;
    IOUSBHostFreeDescriptor(cfg);
    return n;
}

// ponytail: a failed step keeps the service attached (as an inert game pad) and is shown as
// DuchessStatus in ioreg, because dext log text is redacted as <private> in the unified log.
static bool fail(DuchessDriver_IVars *iv, const char *step, kern_return_t r) {
    LOG("%s failed 0x%x", step, r);
    iv->failStep = step;
    iv->failCode = r;
    return true;
}

bool DuchessDriver::handleStart(IOService *provider) {
    if (!super::handleStart(provider)) return fail(ivars, "IOUserHIDDevice handleStart", 0);

    ivars->device = OSDynamicCast(IOUSBHostDevice, provider);
    if (!ivars->device) return fail(ivars, "provider is not a USB device", 0);
    ivars->device->retain();

    kern_return_t r = ivars->device->Open(this, 0, 0);
    if (r != kIOReturnSuccess) return fail(ivars, "open device", r);

    // Nothing in macOS claims the pad, so it sits unconfigured. Configure it ourselves and
    // keep other drivers off its interfaces. This is also a fresh power-on for the pad.
    r = ivars->device->SetConfiguration(1, false);
    if (r != kIOReturnSuccess) return fail(ivars, "set configuration", r);

    uintptr_t it = 0;
    r = ivars->device->CreateInterfaceIterator(&it);
    if (r != kIOReturnSuccess) return fail(ivars, "interface iterator", r);
    IOUSBHostInterface *i = nullptr;
    while (ivars->device->CopyInterface(it, &i) == kIOReturnSuccess && i) {
        uint8_t num = interfaceNumber(i);
        if (num == 0 && !ivars->intf) {
            ivars->intf = i;               // keep the reference
            continue;
        }
        if (num == 1 && i->Open(this, 0, nullptr) == kIOReturnSuccess) {
            // Like Linux xpad: select the audio interface's zero-bandwidth setting.
            i->SelectAlternateSetting(0);
            i->Close(this, 0);
        }
        i->release();
    }
    ivars->device->DestroyInterfaceIterator(it);
    if (!ivars->intf) return fail(ivars, "find interface 0", 0);

    r = ivars->intf->Open(this, 0, nullptr);
    if (r != kIOReturnSuccess) return fail(ivars, "open interface 0", r);
    if ((r = ivars->intf->CopyPipe(kEpIn, &ivars->inPipe))) return fail(ivars, "copy IN pipe", r);
    if ((r = ivars->intf->CopyPipe(kEpOut, &ivars->outPipe))) return fail(ivars, "copy OUT pipe", r);
    if ((r = ivars->intf->CreateIOBuffer(kIOMemoryDirectionIn, kPacketMax, &ivars->inBuf)))
        return fail(ivars, "IN buffer", r);
    // InOut, not Out: an Out buffer is mapped read-only in the dext and memcpy into it faults.
    if ((r = ivars->intf->CreateIOBuffer(kIOMemoryDirectionInOut, kPacketMax, &ivars->outBuf)))
        return fail(ivars, "OUT buffer", r);
    if ((r = IOBufferMemoryDescriptor::Create(kIOMemoryDirectionInOut, DUCHESS_REPORT_LEN, 0, &ivars->report)))
        return fail(ivars, "report buffer", r);
    ivars->report->SetLength(DUCHESS_REPORT_LEN);

    // GIP init from Linux xpad (xboxone_init_packets, generic entries): power on, LED on, auth done.
    uint8_t init[3][7] = {
        {0x05, 0x20, 0, 0x01, 0x00},
        {0x0a, 0x20, 0, 0x03, 0x00, 0x01, 0x14},
        {0x06, 0x20, 0, 0x02, 0x01, 0x00},
    };
    const uint32_t initLen[3] = {5, 7, 6};
    for (int k = 0; k < 3; k++) {
        init[k][2] = ivars->seq++;
        r = sendPacket(ivars, init[k], initLen[k]);
        if (r != kIOReturnSuccess) return fail(ivars, k == 0 ? "init power-on" : k == 1 ? "init LED" : "init auth", r);
    }

    // One read stays queued at all times; it is resubmitted from ReadComplete, never cancelled.
    r = CreateActionReadComplete(0, &ivars->readAction);
    if (r != kIOReturnSuccess) return fail(ivars, "create read action", r);
    r = ivars->inPipe->AsyncIO(ivars->inBuf, kPacketMax, ivars->readAction, 0);
    if (r != kIOReturnSuccess) return fail(ivars, "first read", r);

    LOG("started");
    return true;
}

void DuchessDriver::publish(uint64_t timestamp) {
    IOAddressSegment seg;
    ivars->report->GetAddressRange(&seg);
    if (gip_to_hid(ivars->last, ivars->lastLen, ivars->guide, reinterpret_cast<uint8_t *>(seg.address)))
        handleReport(timestamp, ivars->report, DUCHESS_REPORT_LEN, kIOHIDReportTypeInput, 0);
}

void IMPL(DuchessDriver, ReadComplete) {
    if (status == kIOReturnAborted || status == kIOReturnNotOpen || status == kIOReturnOffline)
        return;   // stopping or unplugged: do not resubmit

    if (status == kIOReturnSuccess && actualByteCount > 0) {
        IOAddressSegment seg;
        ivars->inBuf->GetAddressRange(&seg);
        const uint8_t *b = reinterpret_cast<const uint8_t *>(seg.address);
        uint32_t n = actualByteCount < kPacketMax ? actualByteCount : kPacketMax;

        if (b[0] == 0x20) {
            memcpy(ivars->last, b, n);
            ivars->lastLen = n;
            publish(completionTimestamp);
        } else if (b[0] == 0x07 && n >= 5) {           // Xbox button
            ivars->guide = b[4] & 1;
            if (b[1] == 0x30) {                         // pad asked for an ack
                const uint8_t ack[13] = {0x01, 0x20, b[2], 0x09, 0x00, 0x07, 0x20, 0x02, 0, 0, 0, 0, 0};
                sendPacket(ivars, ack, sizeof ack);
            }
            publish(completionTimestamp);
        }
    } else if (status != kIOReturnSuccess) {
        LOG("read error 0x%x", status);
        if (status == kUSBHostReturnPipeStalled) ivars->inPipe->ClearStall(true);
    }

    kern_return_t r = ivars->inPipe->AsyncIO(ivars->inBuf, kPacketMax, ivars->readAction, 0);
    if (r != kIOReturnSuccess) LOG("resubmit failed 0x%x", r);
}

kern_return_t IMPL(DuchessDriver, Start) {
    kern_return_t r = Start(provider, SUPERDISPATCH);   // runs handleStart
    if (r != kIOReturnSuccess) return r;
    // Without this the HID device stays !registered and no app can see the game pad.
    return RegisterService();
}

kern_return_t IMPL(DuchessDriver, Stop) {
    if (ivars->inPipe) ivars->inPipe->Abort(0, kIOReturnAborted, this);
    if (ivars->intf) ivars->intf->Close(this, 0);
    if (ivars->device) ivars->device->Close(this, 0);
    return Stop(provider, SUPERDISPATCH);
}

OSDictionary *DuchessDriver::newDeviceDescription() {
    OSDictionary *d = OSDictionary::withCapacity(10);
    if (!d) return nullptr;
    OSDictionarySetStringValue(d, kIOHIDTransportKey, "USB");
    OSDictionarySetStringValue(d, kIOHIDManufacturerKey, "Hyperkin");
    OSDictionarySetStringValue(d, kIOHIDProductKey, "Hyperkin DuchesS");
    OSDictionarySetUInt64Value(d, kIOHIDVendorIDKey, 0x2E24);
    OSDictionarySetUInt64Value(d, kIOHIDProductIDKey, 0x0424);
    OSDictionarySetUInt64Value(d, kIOHIDVersionNumberKey, 0x0109);
    OSDictionarySetUInt64Value(d, kIOHIDPrimaryUsagePageKey, 0x01);   // Generic Desktop
    OSDictionarySetUInt64Value(d, kIOHIDPrimaryUsageKey, 0x08);       // Multi-axis Controller, see gip_report.h
    OSDictionarySetStringValue(d, "DuchessStatus", ivars->failStep ? ivars->failStep : "running");
    OSDictionarySetUInt64Value(d, "DuchessError", (uint32_t)ivars->failCode);
    return d;
}

OSData *DuchessDriver::newReportDescriptor() {
    return OSData::withBytes(kDuchessReportDescriptor, sizeof kDuchessReportDescriptor);
}
