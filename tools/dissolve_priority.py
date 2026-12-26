"""Original cell priorities and temporary OBJ layout for enemy dissolves."""

from extract_opening_assets import sprites, gba_video

W = ((8, 16, 32, 64), (16, 32, 32, 64), (8, 8, 16, 32))
H = ((8, 16, 32, 64), (8, 8, 16, 32), (16, 32, 32, 64))


def priority_layers(rom, sid, frame, order, tables):
    _, gfx, _, assemblies = tables
    header = sprites.read_header(rom, sid)
    tiles = list(sprites.decode_tiles(sprites.read_sprite_graphics(rom, gfx, header["bitmap"]), 4))
    chips, offsets, units = sprites.assembly_frame(rom, assemblies, header, frame)
    cls = header["size"] & 3
    pixels = {}
    for cell in range(units):
        ox, oy = offsets[cell]
        selector = int((oy & 255) >= 0xE8) if cls == 0 else int(cell >= 4) if cls < 3 else 2
        for q in range(4):
            word = chips[cell * 4 + q]
            tid = word & 0x7FF
            if tid >= len(tiles):
                continue
            tile = tiles[tid]
            lx, ly = sprites.CHIP_LOCAL[q]
            for y in range(8):
                for x in range(8):
                    color = tile[
                        (7 - y if word & 0x8000 else y) * 8 + (7 - x if word & 0x4000 else x)
                    ]
                    if color:
                        pixels.setdefault((ox + lx + x, oy + ly + y), []).append(
                            (order[y * 8 + x], color, selector)
                        )
    return pixels


def priority_layout(layers, sp, obj, dense):
    """Map every reachable (foot coordinate, selector) to an OBJ nibble.

    Original packed pieces already have transparent padding, so use that
    padding for underlays whenever possible. Add transparent pieces only for
    positions outside every existing piece of that selector.
    """
    start, end = obj["piece_start"][dense : dense + 2]
    base = obj["tile_start"][dense]
    tilecount = obj["tile_start"][dense + 1] - base
    mapped = {}
    original = {}
    data = obj["tiles"]
    ax = sp["anchor_x"]
    ay = sp["anchor_y"]

    def selector(attr):
        return 2 if attr & 0x40 else 1 if attr & 0x80 else 0

    for px, py, attr, tile, _, _ in obj["pieces"][start:end]:
        shape = (attr >> 2) & 3
        size = attr & 3
        w = W[shape][size]
        h = H[shape][size]
        sel = selector(attr)
        for y in range(h):
            for x in range(w):
                t = tile + (y // 8) * (w // 8) + x // 8
                nib = (y % 8) * 8 + x % 8
                coord = (px + x - ax, py + y - ay)
                key = (coord, sel)
                pos = t * 64 + nib
                if key in mapped:
                    raise ValueError("same-priority OBJ pieces overlap")
                mapped[key] = pos
                v = (data[(base + t) * 32 + nib // 2] >> ((nib & 1) * 4)) & 15
                if v:
                    if coord in original:
                        raise ValueError("packed opaque pixels overlap")
                    original[coord] = (pos, v, sel)
    if set(original) != set(layers):
        raise ValueError("source and packed pixels differ")
    needed = {0: set(), 1: set(), 2: set()}
    for coord, stack in layers.items():
        if original[coord][1:] != stack[0][1:]:
            raise ValueError("front color/priority differs")
        prev = -1
        for threshold, color, sel in stack:
            if threshold > prev:
                if (coord, sel) not in mapped:
                    needed[sel].add(coord)
                prev = threshold
    additions = []
    for sel, coords in needed.items():
        raster = bytearray(sp["width"] * sp["height"])
        for x, y in coords:
            ix = x + ax
            iy = y + ay
            if not (0 <= ix < sp["width"] and 0 <= iy < sp["height"]):
                raise ValueError("underlay outside bounds")
            raster[iy * sp["width"] + ix] = 1
        for px, py, w, h, shape, size in gba_video._obj_pieces(raster, sp["width"], sp["height"]):
            attr = size | (shape << 2) | (0x80 if sel == 1 else 0x40 if sel == 2 else 0)
            additions.append((px, py, attr, tilecount))
            base_tile = tilecount
            tilecount += (w // 8) * (h // 8)
            for y in range(h):
                for x in range(w):
                    coord = (px + x - ax, py + y - ay)
                    if coord in coords:
                        t = base_tile + (y // 8) * (w // 8) + x // 8
                        nib = (y % 8) * 8 + x % 8
                        mapped[(coord, sel)] = t * 64 + nib
    for sel, coords in needed.items():
        assert all((coord, sel) in mapped for coord in coords)
    return mapped, original, additions, tilecount


def priority_frame_events(layers, sp, obj, dense):
    """Palette/priority transitions as 32 lists of (nibble position, colour)."""
    mapped, original, pieces, tilecount = priority_layout(layers, sp, obj, dense)
    groups = [[] for _ in range(32)]
    for coord, stack in layers.items():
        previous, color, sel = stack[0]
        pos = original[coord][0]
        for level, nextcolor, nextsel in stack[1:]:
            if level <= previous:
                continue
            nextpos = mapped[(coord, nextsel)]
            if nextpos != pos:
                groups[previous].append((pos, 0))
                groups[previous].append((nextpos, nextcolor))
            elif nextcolor != color:
                groups[previous].append((pos, nextcolor))
            previous, color, sel, pos = level, nextcolor, nextsel, nextpos
        groups[previous].append((pos, 0))
    return groups, tuple(pieces), tilecount


def encode_groups(groups):
    """Gap-coded event bytes, sorted per level, and each level's count."""
    raw = bytearray()
    counts = []
    for group in groups:
        last = 0
        for pos, color in sorted(group):
            value = ((pos - last) << 1) | (color != 0)
            while value >= 128:
                raw.append((value & 127) | 128)
                value >>= 7
            raw.append(value)
            if color:
                raw.append(color)
            last = pos
        counts.append(len(group))
    return bytes(raw), tuple(counts)


def priority_frame_changes(layers, sp, obj, dense):
    """Encode palette/priority transitions in packed OBJ nibble positions."""
    groups, pieces, tilecount = priority_frame_events(layers, sp, obj, dense)
    raw, counts = encode_groups(groups)
    return raw, counts, pieces, tilecount


NO_PHASE = 255


def tile_phase(events, order):
    """The phase dy*8+dx under which a tile fades as one 8x8 source chip.

    The tile qualifies when its only events clear pixels, and each pixel at
    tile row y, column x clears at level order[((y+dy)&7)*8+((x+dx)&7)]: one
    chip's CD:010A order seen through an offset. Clearing a pixel that is
    already transparent changes nothing, so the runtime may clear both
    positions of a level whether or not they hold a pixel.
    """
    if not events or any(color for _, _, color in events):
        return NO_PHASE
    for dy in range(8):
        for dx in range(8):
            if all(
                level == order[((((pos % 64) // 8) + dy) & 7) * 8 + (((pos % 8) + dx) & 7)]
                for level, pos, _ in events
            ):
                return dy * 8 + dx
    return NO_PHASE


def split_phase_tiles(groups, tilecount, order):
    """Per-tile phases and the events left for tiles that have none."""
    by_tile = [[] for _ in range(tilecount)]
    for level, group in enumerate(groups):
        for pos, color in group:
            by_tile[pos // 64].append((level, pos, color))
    phases = bytes(tile_phase(events, order) for events in by_tile)
    rest = [
        [(pos, color) for pos, color in group if phases[pos // 64] == NO_PHASE] for group in groups
    ]
    return phases, rest


def replay(tiles, groups, phases, order, step):
    """Tile words after `step` levels: explicit events plus phase clears."""
    words = list(tiles)
    positions = [[q for q in range(64) if order[q] == level] for level in range(32)]
    for level in range(step):
        for pos, color in groups[level]:
            i = pos // 8
            sh = (pos % 8) * 4
            words[i] = (words[i] & ~(15 << sh)) | (color << sh)
        for tile, phase in enumerate(phases):
            if phase == NO_PHASE:
                continue
            dy, dx = phase >> 3, phase & 7
            for q in positions[level]:
                pos = tile * 64 + (((q >> 3) - dy) & 7) * 8 + (((q & 7) - dx) & 7)
                i = pos // 8
                sh = (pos % 8) * 4
                words[i] &= ~(15 << sh)
    return words
