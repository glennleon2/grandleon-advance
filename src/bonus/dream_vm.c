#include "dream_vm.h"
#include "byte_access.h"
#include "dream_progress.h"
#include "arena.h"
#include "sanctum.h"
extern const uint8_t ct_dream_opcode_lengths[256];

unsigned dream_field_item_id(unsigned packed_id)
{
    /* ARM9:02040204 maps the packed IDs to DS labels. Each class keeps the
       SNES order, so its native IDs are consecutive. */
    static const struct {
        uint16_t first, count;
        uint8_t native;
    } classes[] = {
        {0x0001, 0x55, 0x01}, {0x1000, 0x21, 0x5A}, {0x2000, 0x19, 0x7B},
        {0x3000, 0x28, 0x94}, {0x4001, 0x13, 0xBD}, {0x5001, 0x18, 0xD0},
    };

    enum { DS_ANGELS_TIARA = 0x201C };

    if (packed_id == DS_ANGELS_TIARA) {
        return CT_ARENA_ANGELS_TIARA;
    }
    for (unsigned index = 0; index < sizeof(classes) / sizeof(classes[0]); ++index) {
        unsigned offset = packed_id - classes[index].first;
        if (offset < classes[index].count) {
            return classes[index].native + offset;
        }
    }
    return sanctum_native_item(packed_id);
}

int dream_vm_address(unsigned page, unsigned offset, uint32_t *address)
{
    static const struct {
        uint8_t page;
        uint16_t base;
    } rows[] = {{3, 0x0105},    {5, 0x0110},    {0x12, 0x01FA}, {0x20, 0x02A1},
                {0x2A, 0x2600}, {0x2B, 0x2700}, {0x2E, 0x2990}, {0x2F, 0x2A21},
                {0x3A, 0x1DF9}, {0x47, 0x1D2A}, {0x48, 0x1D2B}};

    unsigned i;
    if (offset > 255) {
        return 0;
    }
    for (i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
        if (rows[i].page == page) {
            *address = 0x7E0000u + rows[i].base + offset;
            return 1;
        }
    }
    return 0;
}

unsigned dream_vm_length(const uint8_t *b, unsigned p, unsigned size)
{
    unsigned op, n, a;
    if (p >= size) {
        return 0;
    }
    op = b[p];
    n = ct_dream_opcode_lengths[op];
    if (op == 0x4E) {
        if (size - p < 5 || load16(b + p + 3) < 2) {
            return 0;
        }
        n = load16(b + p + 3) + 3;
    } else if (op == 0x2E || op == 0x88 || op == 0xF1 || op == 0xFF) {
        if (size - p < 2) {
            return 0;
        }
        a = b[p + 1];
        if (op == 0x2E) {
            n = (a >> 4 == 4 || a >> 4 == 5) ? 6 : a >> 4 == 8 ? 4 : 2;
        } else if (op == 0x88) {
            unsigned mode = a >> 4;
            n = mode == 0                ? 2
                : mode == 2 || mode == 3 ? 4
                : mode == 4 || mode == 5 ? 5
                : mode == 8              ? 3
                                         : 0;
        } else if (op == 0xF1) {
            n = a ? 3 : 2;
        } else {
            n = a == 0x90 ? 5 : a < 0x90 || a == 0x91 || (a >= 0x98 && a <= 0x9C) ? 2 : 0;
        }
    }
    return n && n <= size - p ? n : 0;
}

unsigned dream_service_read(const uint8_t *s, unsigned index)
{
    return index < CT_DREAM_SERVICE_BYTES ? s[CT_DREAM_SERVICE_OFFSET + index] : 0;
}

int dream_service_write(uint8_t *s, unsigned script, unsigned pc, unsigned op, unsigned a,
                        unsigned index, int won, unsigned portal_flags)
{
    uint8_t *p;
    int progress;
    if (index >= CT_DREAM_SERVICE_BYTES || (op != 0x3A && op != 0x45 && op != 0x46)) {
        return -1;
    }
    p = s + CT_DREAM_SERVICE_OFFSET + index;
    /* The source final writer is consumed by overlay06:02124B38. CD&3F
       is13;02122AC4 registers the one-based ending. No HP-zero hook. */
    if (op == 0x3A && index == 0x42) {
        if (script != 594 || pc != 0x7A || a != 0xCD || !won ||
            (portal_flags & CT_DREAM_PORTAL_ALL) != CT_DREAM_PORTAL_ALL ||
            !dream_bucket_available(s, 1) || dream_gate_stage(s) != 4) {
            return -1;
        }
        *p = 0xCD;
        return 13;
    }
    progress = dream_progress_source_write(s, script, pc, (unsigned)won, portal_flags);
    if (index == 0x22 && (script == 645 || script == 646 || script == 647) && op == 0x45 &&
        !progress) {
        return -1;
    }
    if (op == 0x3A) {
        *p = (uint8_t)a;
    } else if (op == 0x45) {
        *p |= (uint8_t)(1u << (a & 7));
    } else {
        *p &= (uint8_t)~(1u << (a & 7));
    }
    return 1;
}
