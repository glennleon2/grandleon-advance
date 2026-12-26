import unittest

import toolpath  # noqa: F401
from checkpoint_save_audit import GLOBAL_OFFSET, SLOT_SIZE, valid_slot
from checkpoints import ROOT, get_checkpoint


class SaveAuditTest(unittest.TestCase):
    def test_checksum_rejects_corruption(self):
        image = bytearray(8192)
        image[GLOBAL_OFFSET] = 12
        image[0x1FF0:0x1FF2] = (12 << 8).to_bytes(2, "little")
        image[0x1FF8:0x1FFA] = (0xE41B).to_bytes(2, "little")
        self.assertTrue(valid_slot(image, 0))
        image[GLOBAL_OFFSET + 1] ^= 1
        self.assertFalse(valid_slot(image, 0))
        self.assertFalse(valid_slot(image, 1))
        self.assertFalse(valid_slot(image[:SLOT_SIZE], 0))

    def test_600ad_world_matches_reference_save(self):
        path = ROOT / "build/reference-saves/oracle/saves/fantasyanime/ctsave01-kidnapping.srm"
        if not path.exists():
            self.skipTest("downloaded reference save is unavailable")
        image = path.read_bytes()
        self.assertTrue(valid_slot(image, 0))
        checkpoint = get_checkpoint("600ad-world")
        actual = bytearray(512)
        actual[0] = checkpoint["story"]
        for offset, value in checkpoint["global"].items():
            actual[offset] = value
        self.assertEqual(actual, image[GLOBAL_OFFSET : GLOBAL_OFFSET + 512])


if __name__ == "__main__":
    unittest.main()
