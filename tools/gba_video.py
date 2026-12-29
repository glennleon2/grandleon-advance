"""Convert original field/world graphics into native GBA tile-mode data.

The SNES draws Chrono Trigger fields in Mode1: BG1/BG2 4bpp and BG3 2bpp,
each 8x8 chip with its own priority bit. The GBA has four text BGs with one
priority per layer, so every SNES layer is split into a low and a high
priority sub-layer. Sub-layers that never draw are dropped. When more than
four remain, the two BG1/BG2 sub-layers of one band share a GBA layer: chips
that overlap there become composite tiles, generated here and looked up at
runtime by their (front, back) screen entries.

The GBA palette keeps the original CGRAM layout. Its first 128 colors are the
SNES BG palettes, so an original chip keeps its palette number. BG3's 2bpp
palettes sit inside palettes 0/1 the same way they do in CGRAM. Palettes 8-15
hold the colors of composite tiles whose two chips use different palettes.

Actor frames become 4bpp OBJ tiles in pieces of legal GBA OBJ shapes. A
piece keeps the priority selected by its original assembly units; it does
not split an opaque unit at a horizontal screen row.
"""

from __future__ import annotations

from bisect import bisect_left
from collections import Counter
from math import lcm
import random

import hull_light

TILE_LIMIT = 1024
COMPOSITE_PALETTE_COLORS = 15
BAND_PALETTE_COLORS = 7
EMPTY = bytes(32)
# (width, height, shape, size), largest first.
OBJ_SHAPES = [
    (64, 64, 0, 3),
    (64, 32, 1, 3),
    (32, 64, 2, 3),
    (32, 32, 0, 2),
    (32, 16, 1, 2),
    (16, 32, 2, 2),
    (32, 8, 1, 1),
    (8, 32, 2, 1),
    (16, 16, 0, 1),
    (16, 8, 1, 0),
    (8, 16, 2, 0),
    (8, 8, 0, 0),
]


def pack4(pixels) -> bytes:
    """64 row-major pixel values to one GBA 4bpp tile (low nibble = left)."""
    return bytes(pixels[i] | (pixels[i + 1] << 4) for i in range(0, 64, 2))


def flipped(pixels, hflip, vflip):
    return [
        pixels[(7 - y if vflip else y) * 8 + (7 - x if hflip else x)]
        for y in range(8)
        for x in range(8)
    ]


class TileBank:
    """Deduplicated 4bpp tiles, sharing flipped copies through entry flip bits."""

    def __init__(self):
        self.tiles = [EMPTY]
        self.index = {EMPTY: (0, 0)}
        self.opaque = [False]

    def add(self, pixels) -> int:
        """Return tile | hflip<<10 | vflip<<11 for these exact pixels."""
        if not any(pixels):
            return 0
        for flips in range(4):
            key = pack4(flipped(pixels, flips & 1, flips & 2))
            if key in self.index:
                tile, stored = self.index[key]
                return tile | ((stored ^ flips) << 10)
        tile = len(self.tiles)
        key = pack4(pixels)
        self.tiles.append(key)
        self.opaque.append(all(pixels))
        self.index[key] = (tile, 0)
        return tile

    def reserve(self, frames):
        """A writable slot owns its source identity, even when initially blank.

        Animated VRAM destinations must never alias a static lookalike or a
        different animation. Their screen-entry flips are applied by the PPU.
        """
        tile = len(self.tiles)
        self.tiles.append(pack4(frames[0]))
        self.opaque.append(all(all(frame) for frame in frames))
        return tile


def screen_entry(bank, pixels, hflip, vflip, palette):
    tile = bank.add(flipped(pixels, hflip, vflip))
    return tile | (palette << 12) if tile else 0


def _distance(a, b):
    return sum((((a >> s) & 31) - ((b >> s) & 31)) ** 2 for s in (0, 5, 10))


class CompositePalettes:
    """Pack composite colour sets into GBA palettes 8..15 (index0 unused)."""

    def __init__(self, cgram):
        self.cgram = cgram
        # VIDEO_TINT_FIRST reserves bank 8's upper half for scanline effects.
        self.extra = [[]]
        self.error = 0

    @staticmethod
    def row_limit(index):
        return BAND_PALETTE_COLORS if index == 0 else COMPOSITE_PALETTE_COLORS

    def place(self, words):
        """Return (palette, {color: index}) for these pixel colors.

        A tile may show up to 30 colors from two palettes. Past 15, the
        rarest are drawn with their nearest kept color (error recorded).
        """
        counts = Counter(words)
        need = set(counts)
        if len(need) > 15:
            keep = {c for c, _ in counts.most_common(15)}
            p, lookup = self.place([c for c in words if c in keep])
            for c in need - keep:
                near = min(keep, key=lambda k: (_distance(c, k), k))
                self.error = max(self.error, _distance(c, near))
                lookup[c] = lookup[near]
            return p, lookup
        for p in range(8):
            row = self.cgram[p * 16 + 1 : p * 16 + 16]
            if need <= set(row):
                return p, {c: row.index(c) + 1 for c in need}
        # Best fit: the palette that grows least, so later sets still fit.
        fits = [
            (len(need - set(row)), i)
            for i, row in enumerate(self.extra)
            if len(set(row) | need) <= self.row_limit(i)
        ]
        if fits:
            row = self.extra[min(fits)[1]]
            row.extend(sorted(need - set(row)))
            return 8 + min(fits)[1], {c: row.index(c) + 1 for c in need}
        if len(self.extra) < 8:
            self.extra.append(sorted(need))
            return 8 + len(self.extra) - 1, {c: self.extra[-1].index(c) + 1 for c in need}
        # Out of palettes: nearest color within the best existing palette.
        distance = _distance
        best = None
        for p in range(16):
            row = self.cgram[p * 16 + 1 : p * 16 + 16] if p < 8 else self.extra[p - 8]
            if not row:
                continue
            cost = sum(min(distance(c, r) for r in row) for c in need)
            if best is None or cost < best[0]:
                best = cost, p, row
        cost, p, row = best
        self.error = max(self.error, cost)
        return p, {c: min(range(len(row)), key=lambda i: distance(c, row[i])) + 1 for c in need}

    def pack(self, tiles, trials=400):
        """Choose palettes 8..15 so that as many composite tiles as possible
        are exact. Seeded random orders of a best-fit packing; the best wins."""

        def needed(words):
            counts = Counter(words)
            colors = {c for c, _ in counts.most_common(15)}
            if any(colors <= set(self.cgram[p * 16 + 1 : p * 16 + 16]) for p in range(8)):
                return None
            return frozenset(colors), sum(n for c, n in counts.items() if c in colors)

        sets = [n for n in map(needed, tiles) if n]
        rng = random.Random(0x4354)
        best = None
        for trial in range(trials):
            order = sorted(
                sets, key=lambda item: -len(item[0]) + (rng.random() * 6 if trial else 0)
            )
            rows, lost = [set()], 0
            for colors, weight in order:
                fits = [
                    (len(colors - row), i)
                    for i, row in enumerate(rows)
                    if len(row | colors) <= self.row_limit(i)
                ]
                if fits:
                    rows[min(fits)[1]] |= colors
                elif len(rows) < 8:
                    rows.append(set(colors))
                else:
                    lost += weight
            if best is None or lost < best[0]:
                best = lost, rows
            if not lost:
                break
        self.extra = [sorted(row) for row in best[1]] if best else [[]]

    def palette(self):
        words = list(self.cgram[:128]) + [0] * 128
        for i, row in enumerate(self.extra):
            words[128 + i * 16 + 1 : 128 + i * 16 + 1 + len(row)] = row
        return [w & 32767 for w in words]

    def animation_bindings(self):
        """Retain a composite color's source identity across palette cycles."""
        return [
            (128 + row * 16 + column + 1, (word >> 16) - 1)
            for row, colors in enumerate(self.extra)
            for column, word in enumerate(colors)
            if word >> 16
        ]


def _layer_plan(present, displayed, max_layers=4):
    """GBA layers, front first: (priority, [sub-layer ids]). id = bg*2+band.

    max_layers below four leaves GBA BGs for the runtime (the overworld's
    cloud layer, src/world/world_ambient.c)."""
    bands = [(0, [5]), (1, [1, 3]), (2, [0, 2]), (3, [4])]
    layers = []
    for priority, ids in bands:
        ids = [s for s in ids if present[s] and displayed[s >> 1]]
        layers.append([priority, ids])
    # Each sub-layer is its own GBA layer while four suffice. Otherwise merge
    # the high BG1/BG2 band first: it is sparse and rarely overlaps BG3 math.
    plan = [(p, [s]) for p, ids in layers for s in ids]
    for priority, ids in sorted(layers, key=lambda item: item[0] != 1):
        if len(plan) <= max_layers:
            break
        if len(ids) == 2:
            plan = [item for item in plan if item[1][0] not in ids]
            plan.append((priority, ids))
            plan.sort(key=lambda item: (item[0], item[1][0] & 1, item[1][0]))
    if len(plan) > max_layers:
        raise ValueError(f"Scene needs more than {max_layers} GBA background layers")
    # Equal priorities: the lower GBA BG number is in front, so keep BG1 first.
    plan.sort(key=lambda item: (item[0], (item[1][0] >> 1)))
    return plan


def _light_apart(plan, main, sub, effect):
    """Keep a light over the main screen out of the layer that holds the walls.

    A front layer that merges a lit BG with an unlit one is added to the actors as
    a whole, so a wall that should cover an actor shines through him instead. The
    End of Time's pillars of light (BG1) and its walls and fences (BG2) get a layer
    each, and the two bands behind the actors share one. BG1's low band is only floor
    there, with nothing of BG2 under it but a few fence tiles. A lit BG2 keeps the
    merged front: its low band can hold light as well, which the shared layer behind
    the actors would lose (the courtroom, scenes 27 and 438).
    """
    lit = effect & main & ~sub & 7
    if effect & 128 or sub & ~main & 7 or not lit or not sub & main & 7:
        return plan
    bands = [ids for _, ids in plan]
    if lit & 3 != 1 or any(band not in bands for band in ([1, 3], [0], [2])):
        return plan
    apart = [layer for layer in plan if layer[1] not in ([1, 3], [0], [2])]
    apart += [(1, [1]), (1, [3]), (2, [0, 2])]
    return sorted(apart, key=lambda layer: (layer[0], layer[1][0] >> 1))


def _blend_over_main(plan, main, sub, effect):
    """A lit main layer added to subscreen layers that are also on the main screen.

    CT's light rays and fog: BG3 lit on main, BG1/2 on both screens. Where the lit
    layer is the top pixel, the SNES adds it to what the subscreen has there, and
    those same layers lie directly under it on the GBA. The backdrop stands in for
    an empty subscreen, and OBJs stay targets so an actor under the light still
    shows. A target in front of the lit layer hides it on both machines, so the
    room blends whenever some target lies behind the light: the glass tubes of
    scenes 97, 98 and 451 and the dome of scene 404 stand between two targets.
    An averaged light keeps to the case where no target is in front: the GBA
    would also halve it over an empty subscreen, which the original does not.

    A merged layer blends when either of its BGs is lit, as in _blend, except where
    it holds the ground under a light with a layer of its own (_light_apart).
    """
    lit = effect & main & ~sub & 7
    if not lit or not sub & main & 7:
        return 0, 0
    target1 = target2 = 0
    light_alone = any(len(ids) == 1 and lit & (1 << (ids[0] >> 1)) for _, ids in plan)
    for gba, (_, ids) in enumerate(plan):
        bgs = {s >> 1 for s in ids}
        if light_alone and ids == [0, 2]:
            target2 |= 1 << gba
        elif any(lit & (1 << bg) for bg in bgs):
            target1 |= 1 << gba
        elif all(sub & (1 << bg) for bg in bgs):
            target2 |= 1 << gba
    if not target1 or not target2:
        return 0, 0
    if effect & 64:
        hidden = (target2 & -target2) < (target1 & -target1)
    else:
        hidden = target2 < (target1 & -target1)
    if hidden:
        return 0, 0
    weight = 8 if effect & 64 else 16
    return target1 | 0x40 | (target2 | 0x30) << 8, weight | (weight << 8)


def _blend(plan, main, sub, effect):
    """BLDCNT/BLDALPHA for SNES color math between main BGs and the subscreen.

    The subscreen is every layer TS enables, including one that is also on the
    main screen: Denadoro's waterfall (BG1 math, BG2 on both screens, BG3 on
    sub) adds BG2 wherever BG2 is the subscreen's top pixel. A layer that is
    itself a math target stays a first target only."""
    if not effect & 7 or effect & 128:
        return 0, 0
    if not sub & ~main & 7:
        return _blend_over_main(plan, main, sub, effect)
    target1 = target2 = 0
    for gba, (_, ids) in enumerate(plan):
        bgs = {s >> 1 for s in ids}
        # A merged layer blends when either of its BGs does (measured exact
        # for the opening maps; see the manifest's background_mismatch).
        if any(effect & main & (1 << bg) for bg in bgs):
            target1 |= 1 << gba
        elif all(sub & (1 << bg) for bg in bgs):
            target2 |= 1 << gba
    if not target1 or not target2:
        return 0, 0
    behind = target1 & -(target2 & -target2)
    unmerged = all(len(ids) == 1 for _, ids in plan)
    if behind and target2 & (behind - 1) and unmerged and not (main & ~effect & 7 or effect & 64):
        # Every main BG is lit and a subscreen layer lies in front of one. A sum
        # of two whole layers is the same in either order, so that layer is also
        # a first target over the lit one: the haze of the Mountain of Woe
        # (392-394). A merged layer already holds two BGs and keeps the older rule.
        front = target2 & ((1 << behind.bit_length() - 1) - 1)
        target1 |= front
        target2 |= behind | 0x30
    # OBJs only on the subscreen (TS bit 4) are part of what the math adds
    # to: the Arris Dome's smoke on main averages with the party on sub.
    if sub & ~main & 0x10:
        target2 |= 0x10
    weight = 8 if effect & 64 else 16
    return target1 | 0x40 | (target2 << 8), weight | (weight << 8)


def _covers(entries, layer, bank):
    """Whether one band of a BG is opaque over its whole map."""
    return bool(layer) and all(
        entries[v * 4 + corner] and bank.opaque[entries[v * 4 + corner] & 1023]
        for v in set(layer)
        for corner in range(4)
    )


def _actor_light(plan, main, sub, effect, entries, maps, bank, cgram):
    """Palette index of the light a room adds to its actors, or 0.

    Actors that only the subscreen shows are added to the lit main layer in
    front of them. Where that layer is opaque over its whole map and has to lie
    behind the ground on the GBA (the Mountain of Woe's haze), the blend cannot
    reach the actors. They take the layer's mean colour through their palettes
    instead: the index names the background colour nearest to it.
    """
    if not sub & ~main & 0x10 or effect & 0xC0:
        return 0
    ground = [
        gba for gba, (_, ids) in enumerate(plan) if all(sub & ~main & (1 << (s >> 1)) for s in ids)
    ]
    for gba, (_, ids) in enumerate(plan):
        band = ids[0]
        layer = maps[band >> 1]
        if not ground or gba < ground[0] or len(ids) != 1 or not effect & main & (1 << (band >> 1)):
            continue
        if not _covers(entries[band], layer, bank):
            continue
        shades = Counter()
        for metatile, count in Counter(layer).items():
            for entry in entries[band][metatile * 4 : metatile * 4 + 4]:
                for pair in bank.tiles[entry & 1023]:
                    for ink in (pair & 15, pair >> 4):
                        shades[(entry >> 12) * 16 + ink] += count
        total = shades.total()
        mean = [
            sum((cgram[index] >> shift & 31) * count for index, count in shades.items()) / total
            for shift in (0, 5, 10)
        ]
        return min(
            shades,
            key=lambda index: sum(
                ((cgram[index] >> shift & 31) - level) ** 2
                for shift, level in zip((0, 5, 10), mean)
            ),
        )
    return 0


def _whole_sum_plan(plan, main, sub, effect):
    """Layer order for a room that adds its whole main screen to its subscreen.

    The two screens share no BG and every main BG is lit, so each pixel is the
    sum of the front pixel of either screen. Returns None for any other room and
    where the standing order already keeps each sum in two adjacent layers.

    One lit main BG goes in front of the subscreen's stack: the drifting light of DS
    rooms 601, 648, 663 and 664, which is added, and the mist of rooms 595, 597, 624,
    661, 662, 665 and 666, which is averaged. Its two bands never cover each other.
    """
    lit, added = main & 7, sub & 7
    if effect & 0x80 or not lit or lit & added or lit & ~effect:
        return None
    screens = [{bool(added & (1 << (s >> 1))) for s in ids} for _, ids in plan]
    if lit & (lit - 1) == 0 and all(len(kinds) == 1 for kinds in screens):
        front = [ids for (_, ids), kinds in zip(plan, screens) if kinds == {False}]
        behind = [layer for layer, kinds in zip(plan, screens) if kinds == {True}]
        if len(front) < 2 or [ids for _, ids in plan[: len(front)]] == front:
            return None
        return [(plan[0][0], ids) for ids in front] + behind
    return None


def _blend_order(plan, main, sub, effect, windowed_light=False):
    """GBA alpha's second target must sit behind its main-screen image.

    SNES main/sub screens have separate priority stacks. A high-priority
    sub-only light mask therefore never occludes a low-priority main tile.
    Native alpha blending needs those secondary layers below the main stack,
    preserving priority within each stack and stable ties on GBA BG numbers.
    """
    if not effect & 7 or effect & 128 or not sub & ~main & 7:
        return plan
    if not windowed_light:
        whole = _whole_sum_plan(plan, main, sub, effect)
        if whole:
            return whole
    if windowed_light:
        # A window keeps the subscreen layers off the unlit main layers, so
        # they go directly under the lit ones (tools/hull_light.py).
        def rank(ids):
            if any(effect & main & (1 << (s >> 1)) for s in ids):
                return 0
            return 1 if all(sub & ~main & (1 << (s >> 1)) for s in ids) else 2

        ordered = sorted(plan, key=lambda layer: rank(layer[1]))
        front = max(p for p, ids in ordered if rank(ids) == 0)
        return [(front if rank(ids) == 1 else p, ids) for p, ids in ordered]
    # An interleaved plan already beginning with a main layer can blend that
    # layer with a secondary target immediately below it. Moving that target
    # past another opaque main layer would block GBA two-layer alpha instead.
    # Repair only a secondary stack that otherwise becomes the front image.
    if not plan or not all(sub & ~main & (1 << (s >> 1)) for s in plan[0][1]):
        return plan
    primary = []
    secondary = []
    for priority, ids in plan:
        (secondary if all(sub & ~main & (1 << (s >> 1)) for s in ids) else primary).append(
            (priority, ids)
        )
    if sub & ~main & 0x10:
        # Actors that only the subscreen shows are lit as well, so the main
        # stack goes in front of them (Mountain of Woe scene 395).
        return [(0, ids) for _, ids in primary] + secondary
    floor = max((p for p, _ in primary), default=0)
    return primary + [(max(floor, p), ids) for p, ids in secondary]


def build_scene(
    groups,
    group_of,
    cgram,
    maps,
    sizes,
    main,
    sub,
    effect,
    crop,
    extra_maps=(),
    animations=None,
    max_layers=4,
    composite_crop=None,
    dynamic_palette=(),
    light_window=None,
):
    """GBA data for one scene.

    groups[g] = (chips, metatiles, two_bpp): decoded chips and metatile
    corners (chip, CGRAM base, hflip, vflip, priority). group_of[bg] picks the
    group of each SNES BG; maps[bg] is its metatile map or [], sizes[bg] its
    (width, height). crop = (x, y, width, height) is the camera's pixel range.
    extra_maps are further complete map states the original scripts reach;
    they contribute composites. composite_crop (default crop) bounds the
    cells searched for merged-layer composites. light_window holds the half
    widths of the lines where the subscreen's light shows (tools/hull_light.py).
    """
    # Two colors can start identical and diverge in an animation. Tagged
    # source identities prevent the composite packer from aliasing them.
    cgram = list(cgram)
    for index in dynamic_palette:
        cgram[index] = (cgram[index] & 32767) | ((index + 1) << 16)
    bank = TileBank()
    animations = animations or {}
    slots, sequences = {}, {}
    displayed = [bool((main | sub) & (1 << bg)) and bool(maps[bg]) for bg in range(3)]
    # Metatiles reachable in any map state, plus the door-opening increment.
    used = [set() for _ in groups]
    for state in (maps, *extra_maps):
        for bg, layer in enumerate(state):
            if layer and displayed[bg]:
                g = group_of[bg]
                used[g].update(layer)
                used[g].update(v + 1 for v in layer if v + 1 < len(groups[g][1]))
    entries = [
        [0] * (len(groups[group_of[s >> 1]][1]) * 4 if displayed[s >> 1] else 0) for s in range(6)
    ]
    for s in range(6):
        bg, band = s >> 1, s & 1
        if not displayed[bg]:
            continue
        g = group_of[bg]
        chips, metas, two_bpp = groups[g]
        for m in sorted(used[g]):
            for corner, (ci, base, hflip, vflip, priority) in enumerate(metas[m]):
                if (
                    ci == 0xFFFF
                    or int(priority) != band
                    or ci >= len(chips)
                    or (chips[ci] is None and (g, ci) not in animations)
                ):
                    continue
                animation = animations.get((g, ci))
                if animation:
                    frames, durations = animation[:2]
                    drivers = animation[2] if len(animation) > 2 else ()
                    key = (g, ci, base & 15 if two_bpp else 0)
                    if key not in slots:
                        frames = (
                            [[(base & 15) + v if v else 0 for v in f] for f in frames]
                            if two_bpp
                            else frames
                        )
                        tile = slots[key] = bank.reserve(frames)
                        sequences[tile] = (
                            [pack4(f) for f in frames],
                            tuple(durations),
                            drivers,
                            len(frames),
                        )
                    entries[s][m * 4 + corner] = (
                        slots[key] | (int(hflip) << 10) | (int(vflip) << 11) | (base >> 4 << 12)
                    )
                    continue
                pixels = chips[ci]
                if two_bpp:
                    pixels = [(base & 15) + v if v else 0 for v in pixels]
                entries[s][m * 4 + corner] = screen_entry(bank, pixels, hflip, vflip, base >> 4)
    present = [False] * 6
    for s in range(6):
        layer = maps[s >> 1]
        if displayed[s >> 1] and layer:
            present[s] = any(entries[s][v * 4 + c] for v in set(layer) for c in range(4))
    if (
        sum(present) > max_layers
        and present[2]
        and not (main & 4 and not main & 2 or sub & 4 and not sub & 2)
    ):
        # BG3's low band never shows behind a BG2 that is opaque all over
        # (DS room 626). Without it the other bands keep a layer each.
        present[4] = present[4] and not _covers(entries[2], maps[1], bank)
    plan = _light_apart(_layer_plan(present, displayed, max_layers), main, sub, effect)
    plan = _blend_order(plan, main, sub, effect, light_window is not None)
    palettes = CompositePalettes(cgram)
    pending, pairs = {}, {}

    def animated_pixels(entry, tick, phases):
        data, durs, drivers, _ = sequences.get(
            entry & 1023, ([bank.tiles[entry & 1023]], (1,), (), 1)
        )
        if drivers:
            tick = phases[drivers[0]]
        phase = tick % sum(durs)
        for index, duration in enumerate(durs):
            if phase < duration:
                tile = data[index]
                break
            phase -= duration
        values = [tile[i // 2] >> (4 * (i & 1)) & 15 for i in range(64)]
        return flipped(values, entry & 1024, entry & 2048)

    area = composite_crop or crop
    x0, y0 = area[0] >> 3, area[1] >> 3
    x1, y1 = (area[0] + area[2] + 7) >> 3, (area[1] + area[3] + 7) >> 3
    for _, ids in plan:
        if len(ids) != 2:
            continue
        front, back = ids
        fw, fh = sizes[front >> 1]
        bw, bh = sizes[back >> 1]
        for state in (maps, *extra_maps):
            fm, bm = state[front >> 1], state[back >> 1]
            for cy in range(y0, y1):
                for cx in range(x0, x1):
                    corner = (cy & 1) * 2 + (cx & 1)
                    a = entries[front][fm[((cy >> 1) % fh) * fw + (cx >> 1) % fw] * 4 + corner]
                    b = entries[back][bm[((cy >> 1) % bh) * bw + (cx >> 1) % bw] * 4 + corner]
                    if not a or not b or bank.opaque[a & 1023] or (a << 16 | b) in pending:
                        continue
                    sizes_by_driver = {}
                    period = 1
                    for entry in (a, b):
                        seq = sequences.get(entry & 1023)
                        if seq and seq[2]:
                            sizes_by_driver[seq[2][0]] = len(seq[0])
                        elif seq:
                            period = lcm(period, sum(seq[1]))
                    drivers = tuple(sorted(sizes_by_driver))
                    first_count = sizes_by_driver[drivers[0]] if drivers else 0
                    combinations = (
                        first_count * sizes_by_driver.get(drivers[-1], 1)
                        if len(drivers) == 2
                        else first_count
                    )
                    frames = []
                    for tick in range(combinations or period):
                        phases = (
                            dict(zip(drivers, (tick % first_count, tick // first_count)))
                            if drivers
                            else {}
                        )
                        pa, pb = animated_pixels(a, tick, phases), animated_pixels(b, tick, phases)
                        frames.append(
                            [
                                cgram[(a >> 12) * 16 + x]
                                if x
                                else (cgram[(b >> 12) * 16 + y] if y else None)
                                for x, y in zip(pa, pb)
                            ]
                        )
                    pending[a << 16 | b] = frames, drivers, first_count
    palettes.pack(
        [
            [w for frame in frames for w in frame if w is not None]
            for frames, _, _ in pending.values()
        ]
    )
    for key in sorted(pending):
        frames, drivers, first_count = pending[key]
        palette, lookup = palettes.place([w for frame in frames for w in frame if w is not None])
        pixels = [[lookup[w] if w is not None else 0 for w in frame] for frame in frames]
        if any(frame != pixels[0] for frame in pixels):
            tile = bank.reserve(pixels)
            sequences[tile] = (
                [pack4(frame) for frame in pixels],
                (1,) * len(pixels),
                drivers,
                first_count,
            )
            pairs[key] = tile | palette << 12
        else:
            pairs[key] = screen_entry(bank, pixels[0], False, False, palette)
    if len(bank.tiles) > TILE_LIMIT:
        raise ValueError(
            f"Scene needs {len(bank.tiles)} GBA tiles; at most {TILE_LIMIT} fit one char base"
        )
    bldcnt, bldalpha = _blend(plan, main, sub, effect)
    keys = sorted(pairs)
    tracks = {}
    for tile, (frames, durations, drivers, first_count) in sorted(sequences.items()):
        if all(frame == frames[0] for frame in frames):
            continue
        packed, ticks = [], []
        for frame, duration in zip(frames, durations):
            if not drivers and packed and frame == packed[-1]:
                ticks[-1] += duration
            else:
                packed.append(frame)
                ticks.append(duration)
        if len(packed) < 2:
            continue
        track = tracks.setdefault(
            (tuple(ticks), drivers, first_count if drivers else 0),
            dict(destinations=[], frames=[], durations=ticks),
        )
        track["destinations"].append(tile)
        track["frames"].append(packed)
    result_tracks = []
    for (_, drivers, first_count), track in tracks.items():
        result_tracks.append(
            dict(
                destinations=track["destinations"],
                durations=track["durations"],
                drivers=drivers,
                first_count=first_count,
                tiles=b"".join(
                    frames[f] for f in range(len(track["durations"])) for frames in track["frames"]
                ),
            )
        )
    return dict(
        tiles=b"".join(bank.tiles),
        tile_count=len(bank.tiles),
        palette=palettes.palette(),
        animations=result_tracks,
        palette_bindings=palettes.animation_bindings(),
        entries=entries,
        plan=plan,
        pair_keys=keys,
        pair_entries=[pairs[k] for k in keys],
        bldcnt=bldcnt,
        bldalpha=bldalpha,
        composite_palettes=len(palettes.extra),
        actor_light=_actor_light(plan, main, sub, effect, entries, maps, bank, cgram),
        composite_error=palettes.error,
        light_window=light_window,
        light_layers=[
            gba
            for gba, (_, ids) in enumerate(plan)
            if all(sub & ~main & (1 << (s >> 1)) for s in ids)
        ]
        if light_window
        else [],
    )


def compose_preview(video, maps, sizes, x0, y0, width, height, sample=None):
    """Render the GBA background layers exactly as the PPU would (no OBJ).

    Used to measure the hardware layout against the original SNES composite.
    """
    tiles = video["tiles"]
    palette = video["palette"]
    keys = video["pair_keys"]
    plan = video["plan"]
    bldcnt = video["bldcnt"]
    target1, target2 = bldcnt & 15, (bldcnt >> 8) & 15
    light_window, light_layers = video.get("light_window"), video.get("light_layers", ())
    eva, evb = video["bldalpha"] & 31, (video["bldalpha"] >> 8) & 31

    def entry(s, cx, cy):
        w, h = sizes[s >> 1]
        layer = maps[s >> 1]
        return video["entries"][s][
            layer[((cy >> 1) % h) * w + (cx >> 1) % w] * 4 + (cy & 1) * 2 + (cx & 1)
        ]

    def layer_entry(ids, cx, cy):
        a = entry(ids[0], cx, cy)
        if len(ids) == 1:
            return a
        b = entry(ids[1], cx, cy)
        if not a:
            return b
        if not b:
            return a
        key = a << 16 | b
        i = bisect_left(keys, key)
        return video["pair_entries"][i] if i < len(keys) and keys[i] == key else a

    out = []
    out_width, out_height = sample or (width, height)
    for dy in range(out_height):
        y = y0 + dy * height // out_height
        for dx in range(out_width):
            x = x0 + dx * width // out_width
            stack = []
            unlit = light_layers if light_window and not hull_light.lit(light_window, x, y) else ()
            for gba, (_, ids) in enumerate(plan):
                if gba in unlit:
                    continue
                e = layer_entry(ids, x >> 3, y >> 3)
                if not e:
                    continue
                px, py = x & 7, y & 7
                if e & 1024:
                    px = 7 - px
                if e & 2048:
                    py = 7 - py
                byte = tiles[(e & 1023) * 32 + py * 4 + px // 2]
                v = (byte >> (4 * (px & 1))) & 15
                if v:
                    stack.append((gba, palette[(e >> 12) * 16 + v]))
                    if len(stack) == 2:
                        break
            if not stack:
                out.append(palette[0])
                continue
            gba, color = stack[0]
            if (target1 >> gba) & 1 and len(stack) > 1 and (target2 >> stack[1][0]) & 1:
                under = stack[1][1]
                color = sum(
                    min(31, (((color >> s) & 31) * eva + ((under >> s) & 31) * evb) >> 4) << s
                    for s in (0, 5, 10)
                )
            out.append(color)
    return out


def _obj_pieces(part, width, height):
    """Cover a part raster with legal OBJ pieces; returns [(x, y, w, h, shape, size)]."""
    xs = [i % width for i, v in enumerate(part) if v]
    ys = [i // width for i, v in enumerate(part) if v]
    if not xs:
        return []
    bx, by = min(xs), min(ys)
    cols, rows = (max(xs) - bx) // 8 + 1, (max(ys) - by) // 8 + 1

    def opaque(cx, cy):
        for y in range(by + cy * 8, min(height, by + cy * 8 + 8)):
            row = part[y * width : (y + 1) * width]
            if any(row[bx + cx * 8 : min(width, bx + cx * 8 + 8)]):
                return True
        return False

    cells = {(cx, cy) for cy in range(rows) for cx in range(cols) if opaque(cx, cy)}
    covered, pieces = set(), []
    for cy in range(rows):
        for cx in range(cols):
            if (cx, cy) not in cells or (cx, cy) in covered:
                continue
            for w, h, shape, size in OBJ_SHAPES:
                rect = {(cx + i, cy + j) for j in range(h // 8) for i in range(w // 8)}
                if rect & covered:
                    continue
                fresh = len(rect & cells)
                if fresh * 2 >= len(rect):
                    break
            covered |= rect
            pieces.append((bx + cx * 8, by + cy * 8, w, h, shape, size))
    return pieces


def build_sprite(frames, width, height, anchor_y, priority_frames=None, shared_cuts=()):
    """OBJ tiles and pieces for every dense frame of one sprite set.

    Each piece also gets a 1-bit opacity mask (two words per row, bit = column
    in the piece) and its pixel count, so the runtime can tell how much of a
    piece another actor's pixels really cover.

    shared_cuts lists groups of frames to cut into the same pieces. A scaled
    OBJ drops rows and columns by its piece's edges, so pixels that two poses
    have in common stay the same on screen only when both have the same edges.
    """
    split = max(0, min(height, anchor_y - 16))
    group_of = {member: group for group in shared_cuts for member in group}

    def selected_part(frame_index, selector):
        frame = frames[frame_index]
        ownership = priority_frames[frame_index] if priority_frames is not None else None
        part = bytearray(width * height)
        for i, value in enumerate(frame):
            owner = ownership[i] if ownership is not None else int(i // width >= split)
            if owner == selector:
                part[i] = value
        return part

    tiles, tile_start, pieces, piece_start, masks = [], [0], [], [0], []
    if priority_frames is not None and len(priority_frames) != len(frames):
        raise ValueError("Sprite pixels and priority ownership frames differ")
    for frame_index, frame in enumerate(frames):
        ownership = priority_frames[frame_index] if priority_frames is not None else None
        if ownership is not None and len(ownership) != len(frame):
            raise ValueError("Sprite priority ownership has the wrong dimensions")
        for selector in (0, 1, 2) if ownership is not None else (0, 1):
            part = cut = selected_part(frame_index, selector)
            if frame_index in group_of:
                members = [selected_part(member, selector) for member in group_of[frame_index]]
                cut = bytes(any(values) for values in zip(*members))
            for x, y, w, h, shape, size in _obj_pieces(cut, width, height):
                if len(tiles) - tile_start[-1] > 255 or x > 255 or y > 255:
                    raise ValueError("OBJ frame exceeds piece encoding")
                offset, count = len(masks), 0
                if offset > 0xFFFF:
                    raise ValueError("OBJ masks exceed the piece encoding")
                for j in range(y, y + h):
                    row = 0
                    for i in range(x, x + w):
                        if i < width and j < height and part[j * width + i]:
                            row |= 1 << (i - x)
                    count += bin(row).count("1")
                    masks += [row & 0xFFFFFFFF, row >> 32]
                # Bit7 selects the original0C01 pair member. Class3 pieces
                # keep fixed OBJ2 (bit6), independent of either pair member.
                pieces.append(
                    (
                        x,
                        y,
                        size
                        | (shape << 2)
                        | (0x80 if selector == 1 else 0x40 if selector == 2 else 0),
                        len(tiles) - tile_start[-1],
                        offset,
                        count,
                    )
                )
                for ty in range(h // 8):
                    for tx in range(w // 8):
                        pixels = [
                            part[(y + ty * 8 + j) * width + x + tx * 8 + i]
                            if x + tx * 8 + i < width and y + ty * 8 + j < height
                            else 0
                            for j in range(8)
                            for i in range(8)
                        ]
                        tiles.append(pack4(pixels))
        tile_start.append(len(tiles))
        piece_start.append(len(pieces))
    return dict(
        tiles=b"".join(tiles),
        tile_start=tile_start,
        pieces=pieces,
        piece_start=piece_start,
        masks=masks,
    )


# Dialogue window, as the SNES field draws it: the selected window colour's
# 9-slice tiles (menu_art) under colour math that starts at +8 RGB5 on the
# window's first line and falls one step every 5 lines (measured on the
# original bedroom/Mother captures: the 80-line window reaches -8). The GBA
# window is 40 lines, so the ramp is compressed rather than cut short: +8 to
# WINDOW_RAMP_END, a visible fade that stops short of the original's black.
# A GBA OBJ palette cannot change per line, so the ramp is baked into the
# pixels and each half of the canvas (rows 0-31, 32-63) gets 12 colours.
# WINDOW_CROPS trims colours whose decorative line sits inside the outer
# edge (top, left, bottom, right), so every border lies on the edge; colour
# 1, the SNES default, keeps its original bevel.
# Sized for four lines of the proportional 4x6 window font: the text area
# holds every original line that fitted the earlier 240x46 window.
WINDOW_W, WINDOW_H = 192, 40
# With dialogue portraits the window takes the screen's whole width.
WIDE_WINDOW_W = 240
WINDOW_COLOURS = 8
WINDOW_RAMP_START = 8
WINDOW_RAMP_END = -3
WINDOW_RAMP_STEPS = WINDOW_RAMP_START - WINDOW_RAMP_END + 1
WINDOW_CROPS = (
    (0, 0, 0, 0),
    (3, 3, 3, 3),
    (0, 1, 2, 2),
    (0, 0, 0, 0),
    (0, 1, 1, 1),
    (1, 1, 2, 2),
    (0, 0, 0, 0),
    (3, 2, 3, 2),
)
# Lines dropped from inside a frame as (near, far): offsets from the top and
# left edges, and from the bottom and right edges. Colour 7's frame is drawn six
# pixels deep, ending in a faint second rectangle. Keeping its light line and
# the shade beside it leaves a border as deep as most of the others, with the
# corner notches and side studs in place.
WINDOW_CUTS = {6: ((1, 3, 4, 5), (0, 2, 4, 5, 6))}
# OBJ palette indices shared by both halves; the rest are window colors.
WINDOW_TEXT = {"body": (1, (28, 28, 28)), "shadow": (2, (3, 3, 3)), "corner": (3, (6, 6, 6))}


def _rgb5(r, g, b):
    return max(0, r) | (max(0, g) << 5) | (max(0, b) << 10)


def _split5(word):
    return word & 31, (word >> 5) & 31, (word >> 10) & 31


def _median_cut(counts, limit):
    """Deterministic weighted median cut of RGB5 colours to `limit` colours."""
    boxes = [sorted(counts.items())]
    while len(boxes) < limit:
        best = None
        for i, box in enumerate(boxes):
            if len(box) < 2:
                continue
            for shift in (0, 5, 10):
                values = [(c >> shift) & 31 for c, _ in box]
                score = (max(values) - min(values), sum(w for _, w in box))
                if best is None or score > best[0]:
                    best = (score, i, shift)
        if best is None or best[0][0] == 0:
            break
        _, i, shift = best
        box = sorted(boxes.pop(i), key=lambda e: ((e[0] >> shift) & 31, e[0]))
        total, acc, cut = sum(w for _, w in box), 0, 1
        for j, (_, w) in enumerate(box):
            acc += w
            if acc * 2 >= total:
                cut = max(1, min(len(box) - 1, j + 1))
                break
        boxes += [box[:cut], box[cut:]]
    reps = []
    for box in boxes:
        weight = sum(w for _, w in box)
        reps.append(
            _rgb5(*(round(sum(((c >> sh) & 31) * w for c, w in box) / weight) for sh in (0, 5, 10)))
        )
    return reps


def _kept_lines(size, near, far):
    """Line numbers of a composed window that stay after WINDOW_CUTS."""
    dropped = {*near, *(size - 1 - offset for offset in far)}
    return [line for line in range(size) if line not in dropped]


def window_image(art, colour, width, height, crop=(0, 0, 0, 0), *, palette=None):
    """RGB5 pixels (None = transparent) of a width x height window in window
    colour `colour`, laid out like C2/ED31 op 04 (art_window). With a crop
    (top, left, bottom, right) the window is composed that much larger, the
    last frame column and row flush with its far edges, and the margin cut.
    WINDOW_CUTS then takes its lines out of the frame."""
    tiles, colours, fill = art["window"][colour], art["window_colors"][colour], art["fill"]
    if palette is not None:
        colours = palette
    top, left, bottom, right = crop
    near, far = WINDOW_CUTS.get(colour, ((), ()))
    cut = len(near) + len(far)
    full_w, full_h = width + left + right + cut, height + top + bottom + cut
    w, h = (full_w + 7) // 8, (full_h + 7) // 8
    full = [[None] * full_w for _ in range(full_h)]
    for r in range(h):
        for c in range(w):
            if r in (0, h - 1):
                t = (8 if r else 0) + (0 if c == 0 else 3 if c == w - 1 else (1 if c & 1 else 2))
            elif c in (0, w - 1):
                t = 4 + (((r - 1) & 1) << 1) + (1 if c else 0)
            else:
                t = fill[((r - 1) & 3) * 4 + ((c - 1) & 3)]
            ox = full_w - 8 if c == w - 1 else c * 8
            oy = full_h - 8 if r == h - 1 else r * 8
            for py in range(8):
                for px in range(8):
                    v = tiles[t][py * 8 + px]
                    full[oy + py][ox + px] = colours[v - 8] if v else None
    columns = _kept_lines(full_w, near, far)[left : left + width]
    lines = _kept_lines(full_h, near, far)[top : top + height]
    return [[full[y][x] for x in columns] for y in lines]


def _shade_window_colour(colour, delta):
    return _rgb5(*(min(31, max(0, channel + delta)) for channel in _split5(colour)))


def window_ramp(colours):
    """Dialogue RGB5 shades, brightest row first."""
    return [
        [_shade_window_colour(colour, WINDOW_RAMP_START - step) for colour in colours]
        for step in range(WINDOW_RAMP_STEPS)
    ]


def window_shade(line, height):
    """Ramp step (0 = brightest) of a window's line: every dialogue-style
    window runs the whole ramp from its first line to its last."""
    return line * WINDOW_RAMP_STEPS // height


def shaded_window(art, colour, width, height):
    """Cropped and shaded dialogue-style window at the given dimensions."""
    image = window_image(art, colour, width, height, WINDOW_CROPS[colour])
    for y, row in enumerate(image):
        delta = WINDOW_RAMP_START - window_shade(y, height)
        for x, pixel in enumerate(row):
            if pixel is not None:
                row[x] = _shade_window_colour(pixel, delta)
    return image


def fit_window_palette(counts, ramp, limit):
    """Fit the pixel colours to a bitmap palette and remap each ramp entry."""
    colours = sorted(counts) if len(counts) <= limit else _median_cut(counts, limit)
    lookup = [
        [
            min(range(len(colours)), key=lambda slot: (_distance(pixel, colours[slot]), slot))
            for pixel in row
        ]
        for row in ramp
    ]
    return colours, lookup


def window_template(art, colour, width=WINDOW_W):
    """4bpp tiles for the 256x64 window canvas (four 64x64 OBJ columns) and
    the OBJ palettes of its top and bottom 32 rows, for one window colour.
    Every width uses the palettes fitted to the narrow window."""
    W, H = WINDOW_W, WINDOW_H
    image = shaded_window(art, colour, W, H)
    halves = []
    for top in (0, 32):
        counts = Counter(c for row in image[top : top + 32] for c in row if c is not None)
        palette = [0] * 16
        for index, rgb in WINDOW_TEXT.values():
            palette[index] = _rgb5(*rgb)
        chosen = sorted(counts) if len(counts) <= 12 else _median_cut(counts, 12)
        for slot, c in enumerate(chosen[:12]):
            palette[4 + slot] = c
        lookup = {
            c: min(range(4, 4 + len(chosen)), key=lambda s: (_distance(c, palette[s]), s))
            for c in counts
        }
        halves.append((palette, lookup))
    if width != W:
        image = shaded_window(art, colour, width, H)
    tiles = bytearray(256 * 32)
    for y in range(H):
        palette, lookup = halves[y >> 5]
        for x in range(width):
            if image[y][x] is None:
                continue
            value = lookup[image[y][x]]
            tile = (x >> 6) * 64 + (y >> 3) * 8 + ((x >> 3) & 7)
            offset = tile * 32 + (y & 7) * 4 + (x & 7) // 2
            tiles[offset] |= value << (4 * (x & 1))
    return bytes(tiles), halves[0][0] + halves[1][0]


# Battle HUD (DS-style status panels and command windows). The runtime draws
# every frame and text itself; this is, per window colour, the fill texture
# it copies (the colour's original fill tiles in their C2:EEF5 pattern, a
# 64x32 repeat) and the one OBJ palette all HUD windows share. Entries 4-11
# are that colour's eight window colours, darkest first and brightened by
# HUD_BRIGHTEN (the menu ramp's upper part), so outline, rim and shade are
# the same indices in every colour; the rest are fixed.
HUD_BRIGHTEN = 2
HUD_FIXED = {
    1: (28, 28, 28),  # text body (as the dialogue window)
    2: (3, 3, 3),  # text shadow
    3: (19, 24, 31),  # HP/MP labels, gauge highlight
    12: (31, 27, 8),  # active rim, ready gauge, low-HP warning
    13: (2, 3, 7),  # gauge trough
    14: (21, 21, 21),  # unavailable commands, techs and fallen HP
    15: (7, 15, 28),  # gauge fill
}


def hud_template(art, colour):
    """64x32 fill texture as 4bpp tiles (eight across, four down, eight words
    each) and the HUD palette, for one window colour."""
    tiles, colours, fill = art["window"][colour], art["window_colors"][colour], art["fill"]

    def luminance(c):
        r, g, b = _split5(c)
        return 3 * r + 6 * g + b

    order = sorted(range(8), key=lambda i: (luminance(colours[i]), i))
    slot = {8 + i: 4 + order.index(i) for i in range(8)}
    words = []
    for ty in range(4):
        for tx in range(8):
            t = fill[(ty & 3) * 4 + (tx & 3)]
            for row in range(8):
                words.append(sum(slot.get(tiles[t][row * 8 + x], 4) << (4 * x) for x in range(8)))
    palette = [0] * 16
    for index, rgb in HUD_FIXED.items():
        palette[index] = _rgb5(*rgb)
    for i in range(8):
        palette[4 + order.index(i)] = _rgb5(
            *(min(31, ch + HUD_BRIGHTEN) for ch in _split5(colours[i]))
        )
    return words, palette


# Original menu art, read from the ROM tables the menu code uses (addresses as
# documented by the pinned Belthasar src/menu.c, file offsets here):
#   window colours 0-7 (Config "Window Color" 1-8, $2991 bits 0-2): 20 tiles
#   each at FF/9E10 + 0x280 * n (3bpp; C2/962E sets plane 3 = OR of planes
#   0-2, so ink is colours 8-15), their colours at FF/B210 + 0x10 * n, the fill
#   pattern C2:EEF5; portraits FF/0000 + 32 * (FF:CE70[id] - 1), 6x6 tiles,
#   palette at FF + FF:CE78[id]; the Battle Mode logo FF/F008 (12x3 tiles,
#   palette FF/CE9A); the hand and name triangle OBJs FF/9CF0 and FF/9D70
#   (palette FF/9DF0); the name-entry keyboard FF:C9AC (8 rows x 10);
#   the save screen's 16x16 faces FF/E55C + 0x80 * id (2x2 tiles; the menu
#   upload list at C2:FCA0 copies all seven, 0x380 bytes) with palettes
#   FF/CC84 + 0x20 * id (C2:D49D).
MENU_FF = 0x3F0000


def _tiles4(rom, offset, cols, rows, order=None):
    """Raw SNES 4bpp tiles to a row-major index image."""

    def tile(n):
        b = rom[offset + 32 * n : offset + 32 * n + 32]
        return [
            ((b[2 * r] >> (7 - x)) & 1)
            | (((b[2 * r + 1] >> (7 - x)) & 1) << 1)
            | (((b[16 + 2 * r] >> (7 - x)) & 1) << 2)
            | (((b[17 + 2 * r] >> (7 - x)) & 1) << 3)
            for r in range(8)
            for x in range(8)
        ]

    tiles = [tile(order[i] if order else i) for i in range(cols * rows)]
    return [
        tiles[(y // 8) * cols + x // 8][(y % 8) * 8 + x % 8]
        for y in range(rows * 8)
        for x in range(cols * 8)
    ]


def _words(rom, offset, count):
    return [
        int.from_bytes(rom[offset + 2 * i : offset + 2 * i + 2], "little") & 0x7FFF
        for i in range(count)
    ]


def menu_art(rom):
    windows = []
    for colour in range(8):
        window = []
        for k in range(20):
            at = MENU_FF + 0x9E10 + 0x280 * colour + 32 * k
            b = rom[at : at + 32]
            pixels = []
            for r in range(8):
                p0, p1, p2 = b[2 * r], b[2 * r + 1], b[16 + 2 * r]
                for x in range(8):
                    bit = 7 - x
                    v = ((p0 >> bit) & 1) | (((p1 >> bit) & 1) << 1) | (((p2 >> bit) & 1) << 2)
                    pixels.append(8 + v if (p0 | p1 | p2) >> bit & 1 else 0)
            window.append(pixels)
        windows.append(window)
    # C2/EE7F: fill tile = C2:EEF5[4 (r & 3) + (c & 3)] + the base tile's low byte (0xDC).
    fill = [((rom[0x2EEF5 + i] + 0xDC) & 0xFF) - 0xDC for i in range(16)]
    portraits, portrait_palettes = [], []
    for cid in range(7):
        first = rom[MENU_FF + 0xCE70 + cid]
        portraits.append(_tiles4(rom, MENU_FF + 32 * (first - 1), 6, 6))
        pointer = int.from_bytes(
            rom[MENU_FF + 0xCE78 + 2 * cid : MENU_FF + 0xCE7A + 2 * cid], "little"
        )
        portrait_palettes.append(_words(rom, MENU_FF + pointer, 16))
    faces = [_tiles4(rom, MENU_FF + 0xE55C + 0x80 * cid, 2, 2) for cid in range(7)]
    face_palettes = [_words(rom, MENU_FF + 0xCC84 + 0x20 * cid, 16) for cid in range(7)]
    logo = _tiles4(rom, MENU_FF + 0xF008, 12, 3)

    def obj16(offset):
        # 16x16 OBJ: top tiles at +0/+32, bottom row 0x40 later (16-tile VRAM rows).
        top, bottom = _tiles4(rom, offset, 2, 1), _tiles4(rom, offset + 0x40, 2, 1)
        return top + bottom

    hand, arrow = obj16(MENU_FF + 0x9CF0), obj16(MENU_FF + 0x9D70)
    import text

    def ascii_char(code):
        # The typeable space is $EF; curly quotes become their ASCII forms.
        c = " " if code == 0xEF else text.parse_character(code)
        c = {"“": '"', "”": '"', "‘": "'", "’": "'"}.get(c, c)
        if len(c) != 1 or not 32 <= ord(c) < 127:
            raise ValueError(f"Unexpected name-entry key {code:#x}")
        return c

    grid = "".join(ascii_char(b) for b in rom[MENU_FF + 0xC9AC : MENU_FF + 0xC9AC + 80])
    return dict(
        window=windows,
        window_colors=[_words(rom, MENU_FF + 0xB210 + 0x10 * n, 8) for n in range(8)],
        fill=fill,
        portraits=portraits,
        portrait_palettes=portrait_palettes,
        faces=faces,
        face_palettes=face_palettes,
        logo=logo,
        logo_palette=_words(rom, MENU_FF + 0xCE9A, 16),
        hand=hand,
        arrow=arrow,
        obj_palette=_words(rom, MENU_FF + 0x9DF0, 16),
        grid=grid,
    )
