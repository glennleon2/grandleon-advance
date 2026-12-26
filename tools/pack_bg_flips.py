"""Share background tiles that are mirror images of each other through the
screen entries' flip bits.

A scene slot whose 8x8 tile mirrors (horizontally, vertically or both) a tile
the shared background dictionary already holds loads that tile instead. Every
screen entry that names the slot toggles the same flip bits: the entry tables,
the composite pair keys and results, and the precomposed screen maps. The GBA
applies the flip when it draws, and the CPU readers of field tiles
(fx_entry_row and field_rgb_row in src/) honour an entry's flips, so every
displayed pixel is unchanged.

A slot keeps its exact tile when something reaches it other than through a
screen entry: slot 0, because entry 0 is the blank cell, and every animation
destination, whose frames are copied into the slot as they are. Tiles that the
DS scenes share exactly from the same dictionary (pack_scene_maps.py) are also
kept exact, since the DS entry tables are not rewritten.
"""

from __future__ import annotations

FLIP_H = 0x0400
FLIP_V = 0x0800
ENTRY_SLOT = 0x03FF
TILE_WORDS = 8
FLIPS = (FLIP_H, FLIP_V, FLIP_H | FLIP_V)
MAX_TILE_IDS = 1 << 16


def mirror_row(word):
    """One 4bpp row with its eight pixels in reverse order."""
    return sum(((word >> (4 * x)) & 15) << (4 * (7 - x)) for x in range(8))


def flipped(tile, flip):
    rows = [mirror_row(word) for word in tile] if flip & FLIP_H else list(tile)
    return tuple(rows[::-1] if flip & FLIP_V else rows)


class MirrorTiles:
    """The shared background dictionary, interned with mirror sharing."""

    def __init__(self, pool, lookup, keep_exact=frozenset()):
        self.pool = pool
        self.lookup = lookup  # exact tile -> dictionary index
        self.keep_exact = keep_exact  # tiles other banks need as they are
        self.mirrors = {}  # flipped form -> (index, flip)
        self.mirrored = set()  # source tiles stored only as a mirror
        self.slots = 0

    def add(self, tile):
        index = len(self.pool) // TILE_WORDS
        if index >= MAX_TILE_IDS:
            raise ValueError("Native tile dictionary exceeds 16-bit IDs")
        self.lookup[tile] = index
        self.pool.extend(tile)
        for flip in FLIPS:
            form = flipped(tile, flip)
            if form != tile:
                self.mirrors.setdefault(form, (index, flip))
        return index

    def scene_ids(self, words, fixed):
        """Dictionary index per slot, and {slot: flip} for slots that load a
        mirror image. Slots in `fixed` always get their exact tile."""
        if len(words) % TILE_WORDS:
            raise ValueError("Partial native tile")
        ids, flips = [], {}
        for slot in range(len(words) // TILE_WORDS):
            tile = tuple(words[slot * TILE_WORDS : (slot + 1) * TILE_WORDS])
            if tile in self.lookup:
                ids.append(self.lookup[tile])
            elif slot not in fixed and tile not in self.keep_exact and tile in self.mirrors:
                index, flip = self.mirrors[tile]
                ids.append(index)
                flips[slot] = flip
                self.mirrored.add(tile)
            else:
                ids.append(self.add(tile))
        for slot, index in enumerate(ids):
            stored = tuple(self.pool[index * TILE_WORDS : (index + 1) * TILE_WORDS])
            if flipped(stored, flips.get(slot, 0)) != tuple(
                words[slot * TILE_WORDS : (slot + 1) * TILE_WORDS]
            ):
                raise ValueError("A mirrored background slot changes its pixels")
        self.slots += len(flips)
        return ids, flips

    def report(self):
        saved = len(self.mirrored - self.lookup.keys())
        return dict(
            mirrored_slots=self.slots, tiles_saved=saved, bytes_saved=saved * TILE_WORDS * 4
        )


def toggle(entries, flips):
    """Screen entries with each mirrored slot's flip bits toggled."""
    return [entry ^ flips.get(entry & ENTRY_SLOT, 0) for entry in entries]


def toggle_pairs(keys, results, flips):
    """Composite pair keys (front << 16 | back) and their results, toggled
    and sorted again by key for the renderer's binary search."""
    pairs = sorted(
        (
            (
                toggle([key >> 16], flips)[0] << 16 | toggle([key & 0xFFFF], flips)[0],
                toggle([result], flips)[0],
            )
            for key, result in zip(keys, results)
        )
    )
    return [key for key, _ in pairs], [result for _, result in pairs]
