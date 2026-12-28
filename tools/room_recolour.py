"""Colours of the DS bonus rooms that depart from their DS palettes.

data/room-recolours.json names surfaces by palette entry. Both owners of a
room's colours, the field graphics (dream_field_assets.py) and the event
program's palette page (dream_routes.py), take them from here, and so do the
room's palette programs: animated water has to cycle the new colours. A
shimmer is one more record of such a program. See docs/room-recolours.md.
"""

from __future__ import annotations

from dataclasses import replace
import functools
import json

from extract_nds_assets import ROOT
from field_palette import Record, seed_row

DATA_PATH = ROOT / "data/room-recolours.json"
ROW_COLOURS = 16
TILE_SIDE = 8
CHANNEL_MAX = 31
SEQUENCE_ORDERED = 0x80  # a program record whose frames follow an order list
SEQUENCE_KINDS = (0x10, SEQUENCE_ORDERED)
TONE_UNIT = 16  # a tone gives each channel in sixteenths
SHIMMER_STEPS = 8  # blends from one end of a shimmer to the other
SEED_RECORD_BYTES = 12

# sRGB to OKLab (Bjorn Ottosson, "A perceptual color space for image processing").
LMS_FROM_RGB = (
    (0.4122214708, 0.5363325363, 0.0514459929),
    (0.2119034982, 0.6806995451, 0.1073969566),
    (0.0883024619, 0.2817188376, 0.6299787005),
)
LAB_FROM_LMS = (
    (0.2104542553, 0.7936177850, -0.0040720468),
    (1.9779984951, -2.4285922050, 0.4505937099),
    (0.0259040371, 0.7827717662, -0.8086757660),
)
LMS_FROM_LAB = (
    (1, 0.3963377774, 0.2158037573),
    (1, -0.1055613458, -0.0638541728),
    (1, -0.0894841775, -1.2914855480),
)
RGB_FROM_LMS = (
    (4.0767416621, -3.3077115913, 0.2309699292),
    (-1.2684380046, 2.6097574011, -0.3413193965),
    (-0.0041960863, -0.7034186147, 1.7076147010),
)


def _multiply(matrix, vector):
    return [sum(m * v for m, v in zip(row, vector)) for row in matrix]


def _linear(value):
    return value / 12.92 if value <= 0.04045 else ((value + 0.055) / 1.055) ** 2.4


def _encoded(value):
    value = min(max(value, 0), 1)
    return value * 12.92 if value <= 0.0031308 else 1.055 * value ** (1 / 2.4) - 0.055


def _lab(rgb):
    lms = _multiply(LMS_FROM_RGB, [_linear(c) for c in rgb])
    return _multiply(LAB_FROM_LMS, [c ** (1 / 3) for c in lms])


def _word(lab):
    """The nearest 15-bit colour of an OKLab colour."""
    rgb = _multiply(RGB_FROM_LMS, [c**3 for c in _multiply(LMS_FROM_LAB, lab)])
    r, g, b = (round(_encoded(c) * CHANNEL_MAX) for c in rgb)
    return r | g << 5 | b << 10


def _word_lab(word):
    return _lab([(word >> shift & CHANNEL_MAX) / CHANNEL_MAX for shift in (0, 5, 10)])


def _hex_lab(text):
    return _lab([int(text[i : i + 2], 16) / 255 for i in (0, 2, 4)])


def _mix(a, b, part):
    return [x + (y - x) * part for x, y in zip(a, b)]


def _along(ramp, place):
    """The colour at `place` (0 dark, 1 light) of a ramp of OKLab colours."""
    at = min(max(place, 0), 1) * (len(ramp) - 1)
    first = min(int(at), len(ramp) - 2)
    return _mix(ramp[first], ramp[first + 1], at - first)


def entries(text):
    """'6.1-5' -> palette entries 97 to 101."""
    row, columns = text.split(".")
    first, _, last = columns.partition("-")
    base = int(row) * ROW_COLOURS
    return list(range(base + int(first), base + int(last or first) + 1))


def _toned(word, tone):
    """A colour with each channel scaled, as the 1999 A.D. rooms' tones scale it."""
    channels = zip((0, 5, 10), tone)
    return sum(
        min((word >> shift & CHANNEL_MAX) * part // TONE_UNIT, CHANNEL_MAX) << shift
        for shift, part in channels
    )


class Surface:
    """Palette entries that move onto a ramp or, for a surface with a tone, are scaled."""

    def __init__(self, data, scene):
        self.name = data["name"]
        self.owned = [i for text in data["colours"] for i in entries(text)]
        self.followers = [i for text in data.get("follow", []) for i in entries(text)]
        kept = data.get("keep", {}).get(str(scene), [])
        self.kept = {i for text in kept for i in entries(text)}
        self.tone = data.get("tone")
        self.ramp = [_hex_lab(text) for text in data.get("ramp", [])]

    def places(self, colours):
        """Where each entry's source colour stands on the ramp."""
        light = {
            i: _word_lab(colours[i])[0] for i in self.owned + self.followers if i < len(colours)
        }
        owned = [light[i] for i in self.owned if i in light]
        low, high = min(owned), max(owned)
        places = {
            i: (value - low) / (high - low) for i, value in light.items() if i not in self.kept
        }
        return low, high, places

    def colour(self, word, place):
        """The new colour of a source colour that stands at `place`."""
        return _toned(word, self.tone) if self.tone else _word(_along(self.ramp, place))


@functools.cache
def _data():
    return json.loads(DATA_PATH.read_text(encoding="utf-8"))


@functools.cache
def surfaces(scene):
    """The surfaces of a room; no palette entry belongs to two."""
    found = [
        Surface(s, scene)
        for room in _data()["rooms"]
        if scene in room["scenes"]
        for s in room["surfaces"]
    ]
    claimed = [i for s in found for i in s.owned + s.followers]
    if len(claimed) != len(set(claimed)):
        raise ValueError(f"Scene {scene} gives one colour to two surfaces")
    return found


def scenes():
    return sorted({s for room in _data()["rooms"] for s in room["scenes"]})


def accents(scene):
    return [accent for accent in _data()["accents"] if scene in accent["scenes"]]


def _leaf(tile, start, inks):
    """The pixels of `inks` connected to `start`, corners included."""
    found, waiting = set(), [start]
    while waiting:
        x, y = waiting.pop()
        inside = 0 <= x < TILE_SIDE and 0 <= y < TILE_SIDE
        if (x, y) in found or not inside or tile[y * TILE_SIDE + x] not in inks:
            continue
        found.add((x, y))
        waiting += [(x + dx, y + dy) for dx in (-1, 0, 1) for dy in (-1, 0, 1)]
    return found


def repaint(scene, tiles):
    """Paint the room's accents into its tiles, which hold one ink per pixel."""
    for accent in accents(scene):
        ink = entries(accent["colour"])[0] % ROW_COLOURS
        for number, start in accent["tiles"].items():
            tile = list(tiles[int(number)])
            leaf = _leaf(tile, tuple(start), accent["leaf"])
            if not leaf or ink in tile:
                raise ValueError(f"Scene {scene} has no leaf to repaint in tile {number}")
            for x, y in leaf:
                tile[y * TILE_SIDE + x] = ink
            tiles[int(number)] = tile


def palette(scene, colours):
    """The room palette with its surfaces recoloured and its accents added."""
    result = list(colours)
    for surface in surfaces(scene):
        for i, place in surface.places(colours)[2].items():
            result[i] = surface.colour(colours[i], place)
    for accent in accents(scene):
        result[entries(accent["colour"])[0]] = _word(_hex_lab(accent["value"]))
    return result


def _recoloured_record(scene, colours, record):
    """A colour sequence's frames, each colour on its entry's surface."""
    if record.mode not in SEQUENCE_KINDS:
        return record  # a rotation moves the palette's own colours
    frames = list(record.colors)
    for surface in surfaces(scene):
        low, high, places = surface.places(colours)
        for at, word in enumerate(frames):
            if record.first + at % record.count in places:
                place = (_word_lab(record.colors[at])[0] - low) / (high - low)
                frames[at] = surface.colour(word, place)
    return replace(record, colors=tuple(frames))


def _shimmer_record(scene, colours, data):
    """There and back through the ramps, SHIMMER_STEPS blends each way."""
    surface = next(s for s in surfaces(scene) if s.name == data["surface"])
    places = surface.places(colours)[2]
    ramps = [[_hex_lab(text) for text in ramp] for ramp in data["ramps"]]
    span = entries(data["colours"])
    frames = []
    for step in range(SHIMMER_STEPS + 1):
        at = step * (len(ramps) - 1) / SHIMMER_STEPS
        first = min(int(at), len(ramps) - 2)
        ramp = [_mix(a, b, at - first) for a, b in zip(ramps[first], ramps[first + 1])]
        frames += [_word(_along(ramp, places[i])) for i in span]
    order = (*range(SHIMMER_STEPS + 1), *range(SHIMMER_STEPS - 1, 0, -1))
    return Record(
        SEQUENCE_ORDERED, span[0], len(span), data["delay"], order, tuple(frames), slot=data["slot"]
    )


def program(scene, colours, records):
    """The room's palette program with its new colours and shimmers."""
    result = [_recoloured_record(scene, colours, r) for r in records]
    for data in _data()["shimmers"]:
        if scene not in data["scenes"]:
            continue
        if data["slot"] in {r.slot for r in result}:
            raise ValueError(f"Scene {scene} already uses palette record {data['slot']}")
        result.append(_shimmer_record(scene, colours, data))
    return result


def seed(rom, source_records, records):
    """Entry state of `records`: the source program's, plus the shimmers'."""
    row = seed_row(rom, source_records)
    source_slots = {r.slot for r in source_records}
    for r in records:
        if r.slot not in source_slots:
            at = r.slot * SEED_RECORD_BYTES
            row[at : at + 6] = bytes((r.mode | len(r.frames) - 1, r.first, r.count, 0, 0, r.delay))
    return row
