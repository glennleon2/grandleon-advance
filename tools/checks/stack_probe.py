"""Read the cold-boot application/audio stack watermark; never write game RAM."""

import struct
import toolpath  # noqa: F401

STACK_BASE = 0x03007800
STACK_TOP = 0x03007E00
STACK_CANARY = 0xA55A5AA5


def stack_usage(oracle):
    data = oracle.read(STACK_BASE, STACK_TOP - STACK_BASE)
    words = struct.unpack("<%dI" % (len(data) // 4), data)
    clean = 0
    for word in words:
        if word != STACK_CANARY:
            break
        clean += 4
    return dict(
        reserved_bytes=len(data),
        high_water_bytes=len(data) - clean,
        remaining_bytes=clean,
        base=hex(STACK_BASE),
        top=hex(STACK_TOP),
        canary_present=words[0] == STACK_CANARY,
        scope="Observed application and nested audio IRQ stack since cold boot; four-byte resolution",
    )
