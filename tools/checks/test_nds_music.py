import unittest
import toolpath  # noqa: F401
from nds_music import ROOT, SOURCE, Sdat, u16, u32, decode_wave, extract


class MusicTests(unittest.TestCase):
    def test_source_sequences_only_use_implemented_commands(self):
        manifest = extract()
        supported = {
            0x80,
            0x81,
            0x93,
            0x94,
            0x95,
            0xC0,
            0xC1,
            0xC4,
            0xC6,
            0xC7,
            0xCA,
            0xCB,
            0xCC,
            0xD5,
            0xE1,
            0xFD,
            0xFE,
            0xFF,
        }
        self.assertEqual([r["bgm_id"] for r in manifest["songs"]], [92, 93, 94, 95])
        for row in manifest["songs"]:
            ops = {int(op, 16) for op in row["sequence"]["structure"]["command_counts"]}
            self.assertFalse({op for op in ops if op >= 128} - supported)
            self.assertGreater(row["sequence"]["structure"]["command_count"], 1000)

    def test_adpcm_payload_and_loop_units(self):
        source = SOURCE.read_bytes()
        sdat = Sdat(source)
        for song in extract()["songs"]:
            for source_wave in song["waves"]:
                data = (ROOT / "build/generated/nds/music" / source_wave["path"]).read_bytes()
                for i in range(u32(data, 0x38)):
                    offset = u32(data, 0x3C + i * 4)
                    pcm, loop, rate = decode_wave(data, offset)
                    self.assertEqual(
                        len(pcm), (u16(data, offset + 6) + u32(data, offset + 8) - 1) * 8
                    )
                    self.assertGreater(rate, 0)
                    self.assertTrue(0 <= loop <= len(pcm))
                    self.assertTrue(all(-32768 <= sample <= 32767 for sample in pcm))


if __name__ == "__main__":
    unittest.main()
