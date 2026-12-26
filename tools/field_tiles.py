"""Source field tile DMA programs loaded by FD:DE98, and their DS records."""

import struct


def records(rom, selector):
    offset = 0x3DF310 + struct.unpack_from("<H", rom, 0x3DF290 + 2 * selector)[0]
    for slot in range(12):
        count = rom[offset]
        offset += 1
        if count == 0x80:
            continue
        if count not in (2, 4, 8):
            raise ValueError(f"Tile program {selector}, slot {slot}: invalid count {count}")
        (dest,) = struct.unpack_from("<H", rom, offset)
        rates = tuple(value * 4 for value in rom[offset + 2 : offset + 2 + count])
        sources = struct.unpack_from(f"<{count}H", rom, offset + 2 + count)
        yield slot, dest, rates, sources
        offset += 2 + 3 * count


DS_FIELD_BASE = 0x21216E0
DS_PROGRAM_POINTERS = 0x214018C
DS_RECORD_SIZE = 28
DS_EMPTY_PROGRAM = 63


def ds_selector(header):
    """Tile program of a DS scene header; 0210BA10 reads FFFF as program 63."""
    (selector,) = struct.unpack_from("<H", header, 10)
    return DS_EMPTY_PROGRAM if selector == 0xFFFF else selector


def ds_records(field, selector):
    """The DS copy of a program, in the units of records().

    Overlay 0's loader at 0210BA10 reads 28-byte records from overlay 4: count,
    byte offset of the destination tile, eight rates, eight byte offsets into
    the frame bank. A count of 80 leaves a slot empty and is not skipped, so
    every later slot is empty too.
    """
    (pointer,) = struct.unpack_from("<I", field, DS_PROGRAM_POINTERS - DS_FIELD_BASE + 4 * selector)
    offset = pointer - DS_FIELD_BASE
    for slot in range(12):
        count = field[offset]
        if count == 0x80:
            return
        if count not in (2, 4, 8):
            raise ValueError(f"DS tile program {selector}, slot {slot}: invalid count {count}")
        (dest,) = struct.unpack_from("<H", field, offset + 2)
        rates = tuple(value * 4 for value in field[offset + 4 : offset + 4 + count])
        sources = struct.unpack_from(f"<{count}H", field, offset + 12)
        yield slot, 0x2000 + dest // 2, rates, tuple(0x6000 + source for source in sources)
        offset += DS_RECORD_SIZE


def tile_animations(chips, programs, tile_limit):
    """Frames of every animated tile: (group 0, tile) -> frames, dwells, slot."""
    result = {}
    for slot, dest_word, rates, sources in programs:
        dest = (dest_word - 0x2000) // 16
        sources = [(source - 0x6000) // 32 for source in sources]
        for corner in range(4):
            if dest + corner < tile_limit:
                result[0, dest + corner] = (
                    [chips[source + corner] for source in sources],
                    (1,) * len(rates),
                    (slot + 1,),
                )
    return result


def seeds_c(name, programs):
    """CtTileDmaSeed array of one program's records (src/field/field_animation.h)."""
    rows = []
    for slot, dest, rates, sources in programs:
        words = rates * (8 // len(rates)) + sources * (8 // len(sources))
        rows.append("{{" + ",".join(map(str, words)) + f"}},{dest},{slot}" + "}")
    return f"static const CtTileDmaSeed {name}[]={{" + ",".join(rows) + "};\n"
