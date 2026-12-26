#include "arena_cable.h"
#include "platform.h"
#include <string.h>

#define CABLE_CONTROL       REG16(0x04000128)
#define CABLE_SEND          REG16(0x0400012A)
#define CABLE_RECEIVE(side) REG16(0x04000120 + (side) * 2)
#define CABLE_GPIO          REG16(0x04000134)
#define CABLE_ENABLE        REG16(0x04000200)
#define CABLE_PENDING       REG16(0x04000202)
#define CABLE_IME           REG16(0x04000208)

enum {
    CABLE_MODE = 0x2000,
    CABLE_BAUD = 3,
    CABLE_IRQ = 0x80,
    CABLE_IRQ_ENABLE = 0x4000,
    CABLE_BUSY = 0x80,
    CABLE_CHILD = 4,
    CABLE_READY = 8,
    CABLE_ERROR = 0x40,
    CABLE_HELLO = 0xB9A0,
    CABLE_START = 0x8FFF,
    CABLE_WORDS = CT_RFU_PACKET_WORDS * 2,
    CABLE_HELLO_COUNT = 3,
    CABLE_RESEND_FRAMES = 30,
};

typedef struct CtArenaCable {
    uint16_t next[CABLE_WORDS], outgoing[CABLE_WORDS], last[CABLE_WORDS];
    uint16_t incoming[CABLE_WORDS], received[CABLE_WORDS];
    uint16_t checksum;
    uint8_t active, host, connected, phase, hello, valid, available, error, resend;
} CtArenaCable;

static volatile CtArenaCable cable;

static void start_transfer(void)
{
    if (!(CABLE_CONTROL & (CABLE_BUSY | CABLE_CHILD)) && (CABLE_CONTROL & CABLE_READY)) {
        CABLE_CONTROL = CABLE_MODE | CABLE_BAUD | CABLE_IRQ_ENABLE | CABLE_BUSY;
    }
}

static void handshake(unsigned parent, unsigned child)
{
    if ((cable.host && CABLE_SEND == CABLE_START) || (!cable.host && parent == CABLE_START)) {
        cable.connected = 1;
        CABLE_SEND = 0;
    } else if (parent == CABLE_HELLO && child == CABLE_HELLO && cable.host) {
        if (++cable.hello >= CABLE_HELLO_COUNT) {
            CABLE_SEND = CABLE_START;
        }
    }
}

static void receive_checksum(unsigned peer)
{
    if (cable.valid && peer == cable.checksum) {
        for (unsigned i = 0; i < CABLE_WORDS; ++i) {
            cable.received[i] = cable.incoming[i];
        }
        cable.available = 1;
    }
    for (unsigned i = 0; i < CABLE_WORDS; ++i) {
        cable.outgoing[i] = cable.next[i];
        cable.next[i] = 0;
    }
    cable.checksum = 0;
    cable.valid = 1;
    cable.phase = 1;
    CABLE_SEND = cable.outgoing[0];
}

static void cable_interrupt(void)
{
    unsigned control = CABLE_CONTROL;
    unsigned parent = CABLE_RECEIVE(0);
    unsigned child = CABLE_RECEIVE(1);
    if (!cable.active) {
        return;
    }
    if ((control & CABLE_ERROR) || !!(control & CABLE_CHILD) == cable.host) {
        cable.error = 1;
        return;
    }
    if (!cable.connected) {
        handshake(parent, child);
        return;
    }
    unsigned peer = cable.host ? child : parent;
    if (!cable.phase) {
        receive_checksum(peer);
    } else {
        unsigned index = cable.phase - 1;
        cable.incoming[index] = (uint16_t)peer;
        cable.checksum = (uint16_t)(cable.checksum + parent + child);
        if (++cable.phase > CABLE_WORDS) {
            cable.phase = 0;
            CABLE_SEND = cable.checksum;
            return;
        }
        CABLE_SEND = cable.outgoing[index + 1];
    }
    if (cable.host) {
        /* A scanline exceeds the multiplayer port's 36 us recovery interval. */
        unsigned line = REG_VCOUNT;
        while (REG_VCOUNT == line) {}
        line = REG_VCOUNT;
        while (REG_VCOUNT == line) {}
        start_transfer();
    }
}

int arena_cable_begin(int host)
{
    unsigned ime = CABLE_IME;
    CABLE_IME = 0;
    memset((void *)&cable, 0, sizeof(cable));
    cable.active = 1;
    cable.host = !!host;
    CABLE_GPIO = 0;
    CABLE_CONTROL = CABLE_MODE | CABLE_BAUD | CABLE_IRQ_ENABLE;
    CABLE_SEND = CABLE_HELLO;
    CABLE_PENDING = CABLE_IRQ;
    platform_serial_handler(cable_interrupt);
    CABLE_ENABLE |= CABLE_IRQ;
    CABLE_IME = (uint16_t)ime;
    return 1;
}

enum CtRfuStatus arena_cable_connect(void)
{
    if (!cable.active || cable.error) {
        return CT_RFU_ERROR;
    }
    if (cable.host) {
        start_transfer();
    }
    return cable.connected ? CT_RFU_CONNECTED : CT_RFU_WAITING;
}

int arena_cable_send(const uint32_t data[CT_RFU_PACKET_WORDS])
{
    unsigned ime = CABLE_IME;
    CABLE_IME = 0;
    int changed = ++cable.resend >= CABLE_RESEND_FRAMES;
    for (unsigned i = 0; i < CABLE_WORDS; ++i) {
        unsigned value = (uint16_t)(data[i / 2] >> ((i & 1) * 16));
        changed |= value != cable.last[i];
    }
    if (changed) {
        for (unsigned i = 0; i < CABLE_WORDS; ++i) {
            uint16_t value = (uint16_t)(data[i / 2] >> ((i & 1) * 16));
            cable.last[i] = value;
            cable.next[i] = value;
        }
        cable.resend = 0;
    }
    CABLE_IME = (uint16_t)ime;
    if (cable.host) {
        start_transfer();
    }
    return cable.active && !cable.error;
}

int arena_cable_receive(uint32_t data[CT_RFU_PACKET_WORDS])
{
    if (cable.error) {
        return -1;
    }
    unsigned ime = CABLE_IME;
    CABLE_IME = 0;
    int available = cable.available;
    if (available) {
        for (unsigned i = 0; i < CT_RFU_PACKET_WORDS; ++i) {
            data[i] = cable.received[i * 2] | ((uint32_t)cable.received[i * 2 + 1] << 16);
        }
        cable.available = 0;
    }
    CABLE_IME = (uint16_t)ime;
    return available;
}

void arena_cable_close(void)
{
    unsigned ime = CABLE_IME;
    CABLE_IME = 0;
    cable.active = 0;
    CABLE_ENABLE &= ~CABLE_IRQ;
    platform_serial_handler(0);
    CABLE_CONTROL = 0;
    CABLE_PENDING = CABLE_IRQ;
    CABLE_GPIO = 0;
    CABLE_IME = (uint16_t)ime;
}
