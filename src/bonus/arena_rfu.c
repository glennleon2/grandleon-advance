#include "arena_rfu.h"
#include "platform.h"

#define RFU_CONTROL REG16(0x04000128)
#define RFU_GPIO    REG16(0x04000134)
#define RFU_DATA    (*(volatile uint32_t *)0x04000120)

enum {
    RFU_32BIT = 0x1000,
    RFU_INTERNAL = 1,
    RFU_FAST = 2,
    RFU_SI = 4,
    RFU_SO = 8,
    RFU_BUSY = 0x80,
    RFU_GPIO_OUTPUT = 0x80A0,
    RFU_RESET_PIN = 2,
    RFU_HELLO = 0x10,
    RFU_SETUP = 0x17,
    RFU_ADVERTISE = 0x16,
    RFU_HOST_START = 0x19,
    RFU_HOST_POLL = 0x1A,
    RFU_SEARCH_START = 0x1C,
    RFU_SEARCH_POLL = 0x1D,
    RFU_SEARCH_END = 0x1E,
    RFU_JOIN = 0x1F,
    RFU_JOIN_POLL = 0x20,
    RFU_JOIN_END = 0x21,
    RFU_TRANSMIT = 0x24,
    RFU_READ = 0x26,
    RFU_DISCONNECT = 0x30,
    RFU_BYE = 0x3D,
    RFU_CONNECT_PENDING = 1 << 24,
    RFU_CONNECT_FAILED = 1 << 25,
    RFU_HEADER = 0x9966,
    RFU_RESPONSE_BIT = 0x80,
    RFU_RESPONSE_WORDS = 30,
    RFU_SERIAL_LINE_LIMIT = 15,
    RFU_RESET_LINES = 50,
    RFU_LOGIN_IDLE_LINES = 15,
    RFU_ADVERT_WORDS = 6,
    RFU_ADVERT_RECORD = 7,
    RFU_SCANLINES = 228,
    RFU_DEVICE_MASK = 0xFFFF,
    RFU_SLOT_MASK = 3,
    RFU_APPLICATION = 0x72414354,
    RFU_APPLICATION_NAME = 0x20616E65,
    RFU_PACKET_BYTES = CT_RFU_PACKET_WORDS * 4,
};

typedef struct CtRfuLink {
    uint32_t response[RFU_RESPONSE_WORDS];
    uint16_t speed;
    uint8_t active, host, joining, connected, slot, words;
} CtRfuLink;

static CtRfuLink link;

static unsigned elapsed_lines(unsigned start)
{
    return (REG_VCOUNT + RFU_SCANLINES - start) % RFU_SCANLINES;
}

static void wait_lines(unsigned lines)
{
    unsigned start = REG_VCOUNT;
    while (elapsed_lines(start) < lines) {}
}

static int wait_signal(unsigned bit, int high)
{
    unsigned start = REG_VCOUNT;
    while (!!(RFU_CONTROL & bit) != high) {
        if (elapsed_lines(start) >= RFU_SERIAL_LINE_LIMIT) {
            return 0;
        }
    }
    return 1;
}

static int transfer(uint32_t outgoing, uint32_t *incoming, int acknowledge)
{
    unsigned control = RFU_32BIT | RFU_INTERNAL | link.speed;
    RFU_CONTROL = (uint16_t)control;
    RFU_DATA = outgoing;
    RFU_CONTROL = (uint16_t)(control | RFU_BUSY);
    if (!wait_signal(RFU_BUSY, 0)) {
        return 0;
    }
    *incoming = RFU_DATA;
    if (acknowledge) {
        if (!wait_signal(RFU_SI, 1)) {
            return 0;
        }
        RFU_CONTROL = (uint16_t)(control | RFU_SO);
        if (!wait_signal(RFU_SI, 0)) {
            return 0;
        }
        RFU_CONTROL = (uint16_t)control;
    }
    return 1;
}

static int command(unsigned type, const uint32_t *request, unsigned words)
{
    static const uint32_t data_request = UINT32_C(0x80000000);
    uint32_t reply;
    link.words = 0;
    if (!transfer((uint32_t)RFU_HEADER << 16 | (words << 8) | type, &reply, 1) ||
        reply != data_request) {
        return 0;
    }
    for (unsigned i = 0; i < words; ++i) {
        if (!transfer(request[i], &reply, 1) || reply != data_request) {
            return 0;
        }
    }
    if (!transfer(data_request, &reply, 1) || reply >> 16 != RFU_HEADER ||
        (reply & 255) != (type | RFU_RESPONSE_BIT)) {
        return 0;
    }
    unsigned count = (reply >> 8) & 255;
    if (count > RFU_RESPONSE_WORDS) {
        return 0;
    }
    for (unsigned i = 0; i < count; ++i) {
        if (!transfer(data_request, &link.response[i], 1)) {
            return 0;
        }
    }
    link.words = (uint8_t)count;
    return 1;
}

static int authenticate(void)
{
    static const uint16_t signature[] = {0x494E, 0x494E, 0x494E, 0x544E, 0x544E,
                                         0x4E45, 0x4E45, 0x4F44, 0x4F44, 0x8001};
    unsigned last_adapter = 0, last_game = 0;
    link.speed = 0;
    RFU_GPIO = RFU_GPIO_OUTPUT | RFU_RESET_PIN;
    wait_lines(RFU_RESET_LINES);
    RFU_GPIO = RFU_GPIO_OUTPUT;
    RFU_GPIO = 0;
    for (unsigned i = 0; i < sizeof(signature) / sizeof(signature[0]); ++i) {
        uint32_t reply;
        wait_lines(RFU_LOGIN_IDLE_LINES);
        if (!transfer(((~last_adapter & 0xFFFF) << 16) | signature[i], &reply, 0)) {
            return 0;
        }
        last_adapter = reply >> 16;
        if (i >= 2 && (last_adapter != signature[i] || (reply & 0xFFFF) != (~last_game & 0xFFFF))) {
            return 0;
        }
        last_game = signature[i];
    }
    wait_lines(RFU_LOGIN_IDLE_LINES);
    if (!command(RFU_HELLO, 0, 0)) {
        return 0;
    }
    link.speed = RFU_FAST;
    return 1;
}

int arena_rfu_begin(int host)
{
    static const uint32_t setup = 0x003C0420;
    static const uint32_t advert[RFU_ADVERT_WORDS] = {
        RFU_APPLICATION, RFU_APPLICATION_NAME, 0, 0, 0, 0};
    link.host = (uint8_t)!!host;
    link.joining = link.connected = 0;
    link.active = (uint8_t)authenticate();
    if (!link.active || !command(RFU_SETUP, &setup, 1)) {
        return 0;
    }
    if (host) {
        return command(RFU_ADVERTISE, advert, RFU_ADVERT_WORDS) && command(RFU_HOST_START, 0, 0);
    }
    return command(RFU_SEARCH_START, 0, 0);
}

static enum CtRfuStatus poll_guest(void)
{
    if (!link.joining) {
        if (!command(RFU_SEARCH_POLL, 0, 0)) {
            return CT_RFU_ERROR;
        }
        for (unsigned i = 0; i + RFU_ADVERT_RECORD <= link.words; i += RFU_ADVERT_RECORD) {
            if (link.response[i + 1] == RFU_APPLICATION &&
                link.response[i + 2] == RFU_APPLICATION_NAME) {
                uint32_t device = link.response[i] & RFU_DEVICE_MASK;
                if (!command(RFU_SEARCH_END, 0, 0) || !command(RFU_JOIN, &device, 1)) {
                    return CT_RFU_ERROR;
                }
                link.joining = 1;
                break;
            }
        }
        return CT_RFU_WAITING;
    }
    if (!command(RFU_JOIN_POLL, 0, 0) || !link.words || (link.response[0] & RFU_CONNECT_FAILED)) {
        return CT_RFU_ERROR;
    }
    if (link.response[0] & RFU_CONNECT_PENDING) {
        return CT_RFU_WAITING;
    }
    if (!command(RFU_JOIN_END, 0, 0) || !link.words || !(link.response[0] & RFU_DEVICE_MASK)) {
        return CT_RFU_ERROR;
    }
    link.slot = (uint8_t)((link.response[0] >> 16) & RFU_SLOT_MASK);
    return CT_RFU_CONNECTED;
}

enum CtRfuStatus arena_rfu_connect(void)
{
    if (!link.host) {
        enum CtRfuStatus result = poll_guest();
        link.connected = (uint8_t)(result == CT_RFU_CONNECTED);
        return result;
    }
    if (!command(RFU_HOST_POLL, 0, 0)) {
        return CT_RFU_ERROR;
    }
    if (link.words) {
        link.slot = (uint8_t)((link.response[0] >> 16) & RFU_SLOT_MASK);
        link.connected = 1;
        return CT_RFU_CONNECTED;
    }
    return CT_RFU_WAITING;
}

int arena_rfu_send(const uint32_t data[CT_RFU_PACKET_WORDS])
{
    unsigned shift = link.host ? 0 : 8 + link.slot * 5;
    uint32_t packet[CT_RFU_PACKET_WORDS + 1] = {RFU_PACKET_BYTES << shift};
    for (unsigned i = 0; i < CT_RFU_PACKET_WORDS; ++i) {
        packet[i + 1] = data[i];
    }
    return command(RFU_TRANSMIT, packet, CT_RFU_PACKET_WORDS + 1);
}

int arena_rfu_receive(uint32_t data[CT_RFU_PACKET_WORDS])
{
    if (!command(RFU_READ, 0, 0) || !link.words) {
        return -1;
    }
    unsigned shift = link.host ? 8 + link.slot * 5 : 0;
    unsigned mask = link.host ? 31 : 127;
    if (((link.response[0] >> shift) & mask) != RFU_PACKET_BYTES ||
        link.words != CT_RFU_PACKET_WORDS + 1) {
        return 0;
    }
    for (unsigned i = 0; i < CT_RFU_PACKET_WORDS; ++i) {
        data[i] = link.response[i + 1];
    }
    return 1;
}

void arena_rfu_close(void)
{
    if (link.active) {
        if (link.connected) {
            uint32_t slots = 1u << link.slot;
            (void)command(RFU_DISCONNECT, &slots, 1);
        }
        (void)command(RFU_BYE, 0, 0);
    }
    RFU_CONTROL = 0;
    RFU_GPIO = 0;
    link.active = 0;
}
