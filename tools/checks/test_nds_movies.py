"""Source container and retained offline movie-export checks."""

import hashlib
import json
import unittest
import wave
import toolpath  # noqa: F401
from nds_movies import ROOT, header

BASE = ROOT / "build/generated/nds"
EXPORT = BASE / "movies-decoded"


class NdsMovieTests(unittest.TestCase):
    def test_all_source_frame_and_packet_envelopes(self):
        expected = {
            "enosp1_ds": 2390,
            "enosp2_ds": 470,
            "m1_ds": 335,
            "m2_ds": 545,
            "m3_ds": 965,
            "m4_ds": 695,
            "m5_ds": 530,
            "m6_ds": 350,
            "m7_ds": 786,
            "op_ds": 2345,
        }
        sources = sorted((BASE / "nitrofs/movie").glob("*.mods"))
        self.assertEqual({p.stem for p in sources}, set(expected))
        for path in sources:
            info = header(path)
            self.assertEqual(info["frames"], expected[path.stem])
            self.assertEqual(
                (info["width"], info["height"], info["channels"], info["sample_rate"]),
                (256, 192, 2, 32000),
            )
        self.assertEqual(sum(expected.values()), 9411)

    @unittest.skipUnless(
        (EXPORT / "manifest.json").exists(), "Offline movie decode not requested in this workspace"
    )
    def test_full_export_identities_and_durations(self):
        manifest = json.loads((EXPORT / "manifest.json").read_text())
        self.assertEqual(len(manifest["movies"]), 10)
        for row in manifest["movies"]:
            record = row["record"]
            decoded = record["decoded"]
            source = record["spec"]["header"]
            directory = ROOT / row["directory"]
            self.assertEqual(decoded["frames"], source["frames"])
            self.assertEqual(decoded["audio_packets"], 2 * source["source_audio_packets"])
            self.assertEqual(
                decoded["source_channel_samples"], [decoded["samples_per_channel"]] * 2
            )
            self.assertLess(
                abs(
                    decoded["samples_per_channel"] / 32000
                    - decoded["frames"] / (decoded["fps_q24"] / 2**24)
                ),
                0.1,
            )
            self.assertEqual(
                (directory / "frames.rgb").stat().st_size, decoded["frames"] * 256 * 192 * 3
            )
            for name, digest in record["outputs"].items():
                self.assertEqual(
                    hashlib.sha256((directory / name).read_bytes()).hexdigest(), digest
                )

    @unittest.skipUnless(
        (EXPORT / "manifest.json").exists(), "Offline movie decode not requested in this workspace"
    )
    def test_wav_preserves_both_full_decoder_channels(self):
        manifest = json.loads((EXPORT / "manifest.json").read_text())
        for row in manifest["movies"]:
            directory = ROOT / row["directory"]
            with wave.open(str(directory / "audio.wav")) as wav:
                self.assertEqual(
                    (wav.getnchannels(), wav.getsampwidth(), wav.getframerate()), (2, 2, 32000)
                )
                with (
                    (directory / "audio-channel-0.s16le").open("rb") as left,
                    (directory / "audio-channel-1.s16le").open("rb") as right,
                ):
                    while True:
                        packed = wav.readframes(4096)
                        if not packed:
                            break
                        # Preserve the two bytes of each signed sample.
                        self.assertEqual(
                            bytes(v for i in range(0, len(packed), 4) for v in packed[i : i + 2]),
                            left.read(len(packed) // 2),
                        )
                        self.assertEqual(
                            bytes(
                                v for i in range(0, len(packed), 4) for v in packed[i + 2 : i + 4]
                            ),
                            right.read(len(packed) // 2),
                        )
                    self.assertEqual(left.read(), b"")
                    self.assertEqual(right.read(), b"")


if __name__ == "__main__":
    unittest.main()
