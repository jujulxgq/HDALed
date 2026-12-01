// HDALedFix: enciende el LED de mute (HP, ALC236, COEF 0x07 bit 0 del nodo 0x20)
// siguiendo el estado de mute de la salida de macOS. Usa la Immediate Command
// Interface del controlador HDA (8086:51C8) sin tocar CORB/RIRB.
#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <libkern/libkern.h>

#define ICOI 0x60
#define IRII 0x64
#define ICIS 0x68

class HDALedFix : public IOService {
    OSDeclareDefaultStructors(HDALedFix)
    IOWorkLoop *wl {nullptr};
    IOTimerEventSource *timer {nullptr};
    IOMemoryMap *map {nullptr};
    volatile uint8_t *mmio {nullptr};
    uint32_t idx {0x07}, bit {0}, inv {0}, test {0}, step {0}, tick {0};
    int last {-1};

    uint16_t r16(uint32_t o) {return *reinterpret_cast<volatile uint16_t *>(mmio + o);}
    uint32_t r32(uint32_t o) {return *reinterpret_cast<volatile uint32_t *>(mmio + o);}
    void w16(uint32_t o, uint16_t v) {*reinterpret_cast<volatile uint16_t *>(mmio + o) = v;}
    void w32(uint32_t o, uint32_t v) {*reinterpret_cast<volatile uint32_t *>(mmio + o) = v;}

    bool sendVerb(uint32_t verb, uint32_t *resp) {
        unsigned i = 0;
        for (; i < 1000 && (r16(ICIS) & 1); ++i) IODelay(10);
        if (i == 1000) return false;
        w16(ICIS, 2);              // clear IRV
        w32(ICOI, verb);
        w16(ICIS, 1);              // ICB = go
        uint16_t s = 0;
        for (i = 0; i < 1000; ++i) {
            s = r16(ICIS);
            if ((s & 3) == 2) break;
            IODelay(10);
        }
        if ((s & 3) != 2) return false;
        if (resp) *resp = r32(IRII);
        w16(ICIS, 2);
        return true;
    }
    bool coefRead(uint32_t index, uint32_t *val) {
        uint32_t r = 0;
        if (!sendVerb((0x20U << 20) | (0x5U << 16) | (index & 0xFFFF), nullptr)) return false;
        if (!sendVerb((0x20U << 20) | (0xCU << 16), &r)) return false;
        *val = r & 0xFFFF;
        return true;
    }
    bool coefWrite(uint32_t index, uint32_t val) {
        if (!sendVerb((0x20U << 20) | (0x5U << 16) | (index & 0xFFFF), nullptr)) return false;
        return sendVerb((0x20U << 20) | (0x4U << 16) | (val & 0xFFFF), nullptr);
    }
    void setLed(bool on) {
        uint32_t before = 0, after = 0;
        if (!coefRead(idx, &before)) {setProperty("HDALedFixError", "coef-read-failed");return;}
        const uint32_t m = 1U << bit;
        const uint32_t nv = ((on ? 1U : 0U) ^ (inv ? 1U : 0U)) ? (before | m) : (before & ~m);
        if (!coefWrite(idx, nv)) {setProperty("HDALedFixError", "coef-write-failed");return;}
        coefRead(idx, &after);
        setProperty("HDALedFixBefore", static_cast<uint64_t>(before), 32);
        setProperty("HDALedFixAfter", static_cast<uint64_t>(after), 32);
        setProperty("HDALedFixLedOn", static_cast<uint64_t>(on ? 1 : 0), 32);
        IOLog("HDALedFix: led=%d coef[0x%x] 0x%x -> 0x%x\n", on, idx, before, after);
    }
    bool outputMuted(bool &found) {
        found = false;
        bool muted = false;
        unsigned toggles = 0;
        OSDictionary *d = IOService::serviceMatching("IOAudioToggleControl");
        OSIterator *it = d ? IOService::getMatchingServices(d) : nullptr;
        if (d) d->release();
        if (!it) return false;
        while (OSObject *o = it->getNextObject()) {
            IOService *s = OSDynamicCast(IOService, o);
            if (!s) continue;
            ++toggles;
            auto sub = OSDynamicCast(OSNumber, s->getProperty("IOAudioControlSubType"));
            auto use = OSDynamicCast(OSNumber, s->getProperty("IOAudioControlUsage"));
            auto val = OSDynamicCast(OSNumber, s->getProperty("IOAudioControlValue"));
            if (!sub || !use || !val) continue;
            if (sub->unsigned32BitValue() != 0x6D757465U) continue;   // 'mute'
            if (use->unsigned32BitValue() != 0x6F757470U) continue;   // 'outp'
            found = true;
            if (val->unsigned32BitValue()) muted = true;
        }
        it->release();
        setProperty("HDALedFixToggles", static_cast<uint64_t>(toggles), 32);
        setProperty("HDALedFixMuteFound", static_cast<uint64_t>(found ? 1 : 0), 32);
        return muted;
    }
    void poll() {
        ++tick;
        if (test) {
            // Modo prueba: 3 ciclos encendido/apagado de 3 s, luego modo normal.
            if (step < 6) {setLed((step & 1) == 0);++step;timer->setTimeoutMS(3000);return;}
            test = 0;
        }
        bool found = false;
        const bool muted = outputMuted(found);
        if (found && (static_cast<int>(muted) != last || tick % 40 == 0)) {
            setLed(muted);
            last = muted;
        }
        timer->setTimeoutMS(250);
    }
public:
    bool start(IOService *provider) override {
        if (!IOService::start(provider)) return false;
        int v = 0;
        if (PE_parse_boot_argn("hdaledoff", &v, sizeof v)) return false;
        if (PE_parse_boot_argn("hdaledidx", &v, sizeof v)) idx = static_cast<uint32_t>(v);
        if (PE_parse_boot_argn("hdaledbit", &v, sizeof v)) bit = static_cast<uint32_t>(v) & 15U;
        if (PE_parse_boot_argn("hdaledinv", &v, sizeof v)) inv = static_cast<uint32_t>(v);
        if (PE_parse_boot_argn("hdaledtest", &v, sizeof v)) test = static_cast<uint32_t>(v);

        IOPCIDevice *pci = nullptr;
        OSDictionary *d = IOService::serviceMatching("IOPCIDevice");
        OSIterator *it = d ? IOService::getMatchingServices(d) : nullptr;
        if (d) d->release();
        while (it && !pci) {
            OSObject *o = it->getNextObject();
            if (!o) break;
            auto p = OSDynamicCast(IOPCIDevice, o);
            if (!p) continue;
            auto ven = OSDynamicCast(OSData, p->getProperty("vendor-id"));
            auto dev = OSDynamicCast(OSData, p->getProperty("device-id"));
            if (ven && dev && ven->getLength() >= 2 && dev->getLength() >= 2 &&
                *static_cast<const uint16_t *>(ven->getBytesNoCopy()) == 0x8086 &&
                *static_cast<const uint16_t *>(dev->getBytesNoCopy()) == 0x51C8) {
                pci = p;
                pci->retain();
            }
        }
        if (it) it->release();
        if (!pci) {IOLog("HDALedFix: HDA controller 8086:51C8 not found\n");return false;}
        IODeviceMemory *mem = pci->getDeviceMemoryWithIndex(0);
        map = mem ? mem->map() : nullptr;
        pci->release();
        if (!map) {IOLog("HDALedFix: BAR0 map failed\n");return false;}
        mmio = reinterpret_cast<volatile uint8_t *>(map->getVirtualAddress());
        wl = IOWorkLoop::workLoop();
        timer = IOTimerEventSource::timerEventSource(this, [](OSObject *o, IOTimerEventSource *) {
            static_cast<HDALedFix *>(o)->poll();
        });
        if (!wl || !timer || wl->addEventSource(timer) != kIOReturnSuccess) return false;
        setProperty("HDALedFixIdx", static_cast<uint64_t>(idx), 32);
        setProperty("HDALedFixBit", static_cast<uint64_t>(bit), 32);
        setProperty("HDALedFixInv", static_cast<uint64_t>(inv), 32);
        setProperty("HDALedFixTest", static_cast<uint64_t>(test), 32);
        timer->setTimeoutMS(15000);   // dejar que HDAUniversal termine de arrancar
        registerService();
        IOLog("HDALedFix: started idx=0x%x bit=%u inv=%u test=%u\n", idx, bit, inv, test);
        return true;
    }
    void stop(IOService *provider) override {
        if (timer) {timer->cancelTimeout();if (wl) wl->removeEventSource(timer);timer->release();timer = nullptr;}
        if (wl) {wl->release();wl = nullptr;}
        if (map) {map->release();map = nullptr;}
        IOService::stop(provider);
    }
};

OSDefineMetaClassAndStructors(HDALedFix, IOService)
