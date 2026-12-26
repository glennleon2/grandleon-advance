"""Source field palette programs, compiled into bounded native timelines.

FD/E292 loads six map records; FD/E39C services their counters in order.
Overlapping ranges are compiled together, preserving both palette pages and
the original record order. Independent ranges retain independent periods.
"""

from __future__ import annotations
from dataclasses import dataclass

PAL_POINTERS = 0x3DF9C7
PAL_PROGRAMS = 0x3DFA77
PALETTE_COUNT = 91


@dataclass(frozen=True)
class Record:
    mode: int
    first: int
    count: int
    delay: int
    frames: tuple[int, ...] = ()
    colors: tuple[int, ...] = ()
    source: int = 0
    slot: int = 0

    @property
    def span(self):
        return self.count + 1 if self.mode in (0x20, 0x30) else self.count


def records(rom, index):
    if not 0 <= index < PALETTE_COUNT:
        raise ValueError("Invalid source palette selector")
    at = PAL_PROGRAMS + int.from_bytes(
        rom[PAL_POINTERS + index * 2 : PAL_POINTERS + index * 2 + 2], "little"
    )
    return program_records(rom, at, rom, 0x360000)


def program_records(rom, at, color_table, bank):
    """The six records of the program at `rom[at]`. Its color pointers name bank
    F6 addresses, whose byte 0 is `color_table[bank]`."""
    result = []
    for slot in range(6):
        source = at
        mode = rom[at]
        at += 1
        if not mode & 0xF0:
            continue
        kind = mode & 0xF0
        if kind not in (0x10, 0x20, 0x30, 0x80):
            raise ValueError(f"Unsupported map palette mode {mode:02X}")
        first, count, delay = rom[at : at + 3]
        at += 3
        if not count or first + (count + 1 if kind in (0x20, 0x30) else count) > 128:
            raise ValueError("Map palette range exceeds original BG CGRAM")
        frames = colors = ()
        if kind in (0x10, 0x80):
            pointer = int.from_bytes(rom[at : at + 3], "little") & 0x3FFFFF
            at += 3
            if pointer >> 16 != 0x36:
                raise ValueError("FD/E437 reads source color tables in bank F6")
            frames = (
                tuple(rom[at : at + (mode & 15) + 1])
                if kind == 0x80
                else tuple(range((mode & 15) + 1))
            )
            if kind == 0x80:
                at += len(frames)
            size = (max(frames) + 1) * count
            start = bank + (pointer & 0xFFFF)
            if start < 0 or start + size * 2 > len(color_table):
                raise ValueError("Map palette colors lie outside their table")
            colors = tuple(
                int.from_bytes(color_table[i : i + 2], "little") & 32767
                for i in range(start, start + size * 2, 2)
            )
        result.append(Record(kind, first, count, delay or 256, frames, colors, source, slot))
    return result


def seed_row(rom, program):
    """The program's $0520 records as FD/E292 leaves them: 12 bytes each."""
    seed = bytearray(72)
    for r in program:
        at = r.slot * 12
        seed[at : at + 6] = bytes((rom[r.source], r.first, r.count, 0, 0, r.delay & 255))
        if r.frames:
            seed[at + 6 : at + 9] = rom[r.source + 4 : r.source + 7]
        if r.mode == 0x80:
            seed[at + 9 : at + 12] = (0xC00000 + r.source + 7).to_bytes(3, "little")
    return seed


def sequences_c(program, name, array):
    """Initialiser of a program's EventMapPaletteSequence row. `array` declares
    a C array from (name, type, values) and returns the name to use."""
    row = ["{0,0,0,0}"] * 6
    for r in program:
        if not r.frames:
            continue
        colors = array(f"{name}_{r.slot}", "uint16_t", r.colors)
        order = array(f"{name}_{r.slot}_order", "uint8_t", r.frames) if r.mode == 0x80 else "0"
        row[r.slot] = "{%s,%s,%d,%d}" % (colors, order, r.count, len(r.frames))
    return "{" + ",".join(row) + "}"


def step(base, live, program, clocks, phases):
    """One original FD/E39C visit, including sequence pre-increment."""
    for i, r in enumerate(program):
        clocks[i] = (clocks[i] + 1) % r.delay
        if clocks[i]:
            continue
        lo, hi = r.first, r.first + r.span
        if r.mode in (0x10, 0x80):
            phases[i] = (phases[i] + 1) % len(r.frames)
            off = r.frames[phases[i]] * r.count
            live[lo:hi] = r.colors[off : off + r.count]
        else:
            for page in (base, live):
                v = page[lo:hi]
                page[lo:hi] = v[1:] + v[:1] if r.mode == 0x20 else v[-1:] + v[:-1]


def groups(program):
    remaining = set(range(len(program)))
    while remaining:
        group = {min(remaining)}
        remaining -= group
        while True:
            used = {
                c
                for i in group
                for c in range(program[i].first, program[i].first + program[i].span)
            }
            joined = {
                i
                for i in remaining
                if used.intersection(range(program[i].first, program[i].first + program[i].span))
            }
            if not joined:
                break
            group |= joined
            remaining -= joined
        yield [program[i] for i in sorted(group)]


def compile_tracks(initial, program):
    tracks = []
    for group in groups(program):
        lo = min(r.first for r in group)
        hi = max(r.first + r.span for r in group)
        base = list(initial)
        live = list(initial)
        clocks = [0] * len(group)
        phases = [0] * len(group)
        seen = {}
        samples = []
        while True:
            key = (tuple(clocks), tuple(phases), tuple(base[lo:hi]), tuple(live[lo:hi]))
            if key in seen:
                intro = seen[key]
                period = len(samples) - intro
                break
            if len(samples) >= 65536:
                raise ValueError("Map palette timeline exceeds bounded native clock")
            seen[key] = len(samples)
            samples.append(tuple(live[lo:hi]))
            step(base, live, group, clocks, phases)
        # Keep the loop boundary even when neighboring frames are identical.
        colors = []
        durations = []
        for tick, sample in enumerate(samples):
            if durations and tick != intro and sample == colors[-1]:
                durations[-1] += 1
            else:
                colors.append(sample)
                durations.append(1)
        if all(c == colors[0] for c in colors):
            continue
        tracks.append(
            dict(
                first=lo,
                count=hi - lo,
                colors=colors,
                durations=durations,
                intro=intro,
                period=period,
                source_records=[r.source for r in group],
                source_slots=[r.slot for r in group],
            )
        )
    return tracks


def source_palette(rom, index):
    # The source loader inserts a transparent word at each BG row's start.
    at = 0x3624C0 + index * 210
    result = [0] * 16
    for row in range(7):
        result.append(0)
        result.extend(
            int.from_bytes(rom[at + i * 2 : at + i * 2 + 2], "little") & 32767 for i in range(15)
        )
        at += 30
    return result


def dynamic_indices(rom, index):
    return sorted(
        {color for r in records(rom, index) for color in range(r.first, r.first + r.span)}
    )


def frame_at(track, tick):
    if tick >= track["intro"]:
        tick = track["intro"] + (tick - track["intro"]) % track["period"]
    for f, d in enumerate(track["durations"]):
        if tick < d:
            return f
        tick -= d
    raise ValueError("Invalid native palette timeline")
