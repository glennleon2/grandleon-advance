"""Start one native sequence on the game cartridge: the checkpoint, the song it waits on and the
event handler's request. The sequence checks share these steps."""

import ctypes
import json
import struct

import toolpath  # noqa: F401
from arm_program import constants
from emulator_test import ROOT, symbol

DATA = ROOT / "data/sequence-pacing.json"
BOOT_PLAY, BOOT_SEQUENCE, BOOT_STREAM = 5, 11, 12
HOST_PHASES = (BOOT_SEQUENCE, BOOT_STREAM)
SONG_REQUEST = 0xEF << 24 | 0x10 << 16 | 0xFF << 8  # | song: g_audio_debug[22]
SETTLE_FRAMES = 240


def load_data():
    return json.loads(DATA.read_text(encoding="utf-8"))


def open_checkpoint(o, ui, index):
    o.tick(8 | 4)
    o.tick(0)
    for _ in range(256):
        if ui()[2] == index:
            break
        o.tick(128)
        o.tick(0)
    o.tick(1)
    o.tick(0)
    if ui()[4] == 1:
        o.tick(2)
        o.tick(0)
    for _ in range(SETTLE_FRAMES):
        o.tick(0)


def write(o, address, data):
    mapping, offset = o._resolve(address)
    ctypes.memmove(mapping.pointer + offset, data, len(data))


def special_active_offset():
    return constants(
        "offsetof(WorldState,events)+offsetof(EventVm,special_active)",
        "offsetof(WorldState,events)+offsetof(EventVm,transition_scene)",
        "offsetof(WorldState,events)+offsetof(EventVm,scene)",
    )


def stage_song(o, sym, staging):
    """Play the field song the event has running, up to its marker, then settle."""
    if "song" not in staging:
        return
    write(
        o, symbol(sym, "g_audio_debug") + 22 * 4, struct.pack("<I", SONG_REQUEST | staging["song"])
    )
    port = symbol(sym, "sound_port2")
    for _ in range(3000):
        o.tick(0)
        if (o.read(port, 1)[0] & 15) >= staging.get("marker", 0):
            break
    else:
        raise AssertionError(
            f"song {staging['song']:#x} never reached marker {staging.get('marker', 0)}"
        )
    for _ in range(staging.get("settle", 0)):
        o.tick(0)


def stage_memory(o, sym, staging):
    """Words an earlier sequence leaves for this one, by low-memory address."""
    if "memory" in staging:
        (system,) = constants("offsetof(WorldState,events)+offsetof(EventVm,system)")
        for address, value in staging["memory"].items():
            at = symbol(sym, "g_world") + system + int(address, 16)
            write(o, at, struct.pack("<H", int(value, 16)))


def stage(o, sym, staging):
    """Everything data/sequence-pacing.json says a sequence finds when it starts."""
    stage_song(o, sym, staging)
    stage_memory(o, sym, staging)


def staging_of(selector):
    """How data/sequence-pacing.json stages a sequence."""
    return load_data()["sequences"].get(f"{selector:#04x}", {}).get("staging", {})
