"""Finalize the hardware boot header of a locally built GBA cartridge."""

import pathlib
import sys

TITLE = b"CTADVANCE".ljust(12, b"\0")
GAME_CODE = b"ACTE"
LOGO = bytes.fromhex(
    "24ffae51699aa2213d84820a84e409ad11248b98c0817f21a352be199309ce20"
    "10464a4af82731ec58c7e83382e3cebf85f4df94ce4b09c194568ac01372a7fc"
    "9f844d73a3ca9a615897a327fc039876231dc7610304ae56bf38840040a70efd"
    "ff52fe036f9530f197fbc08560d68025a963be03014e38e2f9a234ffbb3e0344"
    "780090cb88113a9465c07c6387f03cafd625e48b380aac7221d4f807"
)


def fix(path, pad_power_of_two=False):
    data = bytearray(path.read_bytes())
    if len(data) < 192 or len(LOGO) != 156:
        raise ValueError("Invalid GBA image/header")
    data[4:160] = LOGO
    data[160:172] = TITLE
    data[172:176] = GAME_CODE
    data[176:178] = b"00"
    data[178] = 0x96
    data[179:189] = bytes(10)
    data[189] = (-sum(data[160:189]) - 0x19) & 255
    data[190:192] = bytes(2)
    # The GBA header has no ROM-size field. Keep linked bytes and word alignment;
    # flash tools requiring a cartridge-capacity image can opt into full padding.
    if len(data) > 32 * 1024 * 1024:
        raise ValueError("Cartridge exceeds GBA ROM limit")
    size = max(
        0x40000, (1 << (len(data) - 1).bit_length()) if pad_power_of_two else (len(data) + 3) & ~3
    )
    data.extend(b"\xff" * (size - len(data)))
    path.write_bytes(data)


if __name__ == "__main__":
    fix(pathlib.Path(sys.argv[1]), "--pad-power-of-two" in sys.argv[2:])
