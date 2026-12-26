"""Exercise conservative admission and verify aliases against both linked ROMs."""

import argparse
import hashlib
import json
from pathlib import Path
import struct
import unittest

import toolpath  # noqa: F401
from cartridge import GAME, GAME_ELF
from share_exact_assets import ROOT, share


class Admission(unittest.TestCase):
    def test_exact_and_shape(self):
        src = (
            "static const uint8_t a[]={1,2};\n"
            "static const uint8_t b[]={0x1u,2};\n"
            "static const uint8_t c[2]={1,2};\n"
            "static const uint8_t d[]={1,3};\n"
        )
        out, rows = share(src)
        self.assertEqual([(r["symbol"], r["target"]) for r in rows], [("b", "a")])
        self.assertIn('b[2] __attribute__((alias("a")))', out)
        self.assertIn("c[2]={1,2}", out)

    def test_reject_unsafe_or_nonliteral(self):
        src = (
            "static uint8_t mutable[]={1};\n"
            "static uint8_t mutable2[]={1};\n"
            "static const uint8_t a[]={1<<2};\n"
            "static const uint8_t b[]={1<<2};\n"
            "static const uint8_t c[]={256};\n"
            "static const uint8_t d[]={256};\n"
        )
        self.assertEqual(share(src), (src, []))

    def test_external_alias_keeps_dma_alignment(self):
        src = (
            "const uint8_t a[] __attribute__((aligned(4))) = {1,2,3,4};\n"
            "const uint8_t b[] __attribute__((aligned(4))) = {1,2,3,4};\n"
            "const uint8_t c[] __attribute__((aligned(8))) = {1,2,3,4};\n"
        )
        self.assertEqual(share(src), (src, []))
        output, rows = share(src, external=True)
        self.assertEqual([(row["symbol"], row["alignment"]) for row in rows], [("b", 4)])
        self.assertIn("extern const uint8_t b[4] __attribute__((aligned(4)))", output)


def symbols(path):
    data = path.read_bytes()
    head = struct.unpack_from("<16sHHIIIIIHHHHHH", data)
    sections = [struct.unpack_from("<10I", data, head[6] + i * head[11]) for i in range(head[12])]
    result = {}
    for section in sections:
        if section[1] != 2:
            continue
        strings = sections[section[6]]
        strings = data[strings[4] : strings[4] + strings[5]]
        for at in range(section[4], section[4] + section[5], section[9]):
            name, address, size, info, _, _ = struct.unpack_from("<IIIBBH", data, at)
            name = strings[name:].split(b"\0", 1)[0].decode()
            if 0x08000000 <= address < 0x0A000000:
                result[name] = (address - 0x08000000, size)
    return result


def verify(before):
    build = ROOT / "build"
    old, new = (
        symbols(before / GAME_ELF.name),
        symbols(build / GAME_ELF.name),
    )
    old_rom = (before / GAME.name).read_bytes()
    new_rom = (build / GAME.name).read_bytes()
    manifest = json.loads((build / "generated/exact-sharing-manifest.json").read_text())
    checked, linked = 0, 0
    for filename, record in manifest["files"].items():
        assert (
            hashlib.sha256((build / "generated" / filename).read_bytes()).hexdigest()
            == record["source_sha256"]
        )
        for row in record["aliases"]:
            if row["symbol"] not in old:
                continue  # GC omitted the resource in the baseline too.
            name, target, size = row["symbol"], row["target"], row["bytes"]
            assert name in new and target in new, (name, "missing alias")
            a, old_size = old[name]
            b, new_size = new[name]
            assert old_size == new_size == size, (name, old_size, new_size, size)
            assert b == new[target][0], (name, "not shared")
            # Bytecode is byte-aligned and palette/order arrays are halfword
            # aligned in the original too. Preserve the actual element/DMA
            # requirement, rather than assuming all arrays are word arrays.
            assert b % row["alignment"] == a % row["alignment"] == 0, (name, "invalid alignment")
            assert old_rom[a : a + size] == new_rom[b : b + size], (name, "content changed")
            assert hashlib.sha256(new_rom[b : b + size]).hexdigest() == row["sha256"]
            checked += 1
            linked += size
    unchanged = 0
    for name, (a, size) in old.items():
        if not size or not (
            name.startswith(("wave_", "nds_wave_"))
            or name in ("ct_bg_tile_pool", "ct_obj_tile_pool")
            or (name.startswith("ct_gba_") and "_screen" in name)
            or "_obj_masks" in name
            or name.endswith("_properties")
        ):
            continue
        assert name in new and new[name][1] == size, (name, "resource missing/resized")
        b = new[name][0]
        assert old_rom[a : a + size] == new_rom[b : b + size], (name, "unrelated asset changed")
        unchanged += 1
    streams = 0
    for name in old:
        if name.startswith("ctSeqStream") and name + "End" in old:
            a, b = old[name][0], new[name][0]
            size = old[name + "End"][0] - a
            assert new[name + "End"][0] - b == size
            assert old_rom[a : a + size] == new_rom[b : b + size], name
            streams += 1
    report = dict(
        passed=True,
        checked_linked_aliases=checked,
        linked_duplicate_bytes=linked,
        unchanged_audio_tiles_maps_masks_and_properties=unchanged,
        unchanged_sequence_streams=streams,
        before_bytes=len(old_rom),
        after_bytes=len(new_rom),
        saved_bytes=len(old_rom) - len(new_rom),
        before_sha256=hashlib.sha256(old_rom).hexdigest(),
        after_sha256=hashlib.sha256(new_rom).hexdigest(),
    )
    (build / "re/exact-sharing-linked-verification.json").write_text(
        json.dumps(report, indent=2) + "\n"
    )
    print(json.dumps(report))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--before", type=Path)
    args = parser.parse_args()
    suite = unittest.defaultTestLoader.loadTestsFromTestCase(Admission)
    assert unittest.TextTestRunner().run(suite).wasSuccessful()
    if args.before:
        verify(args.before)
