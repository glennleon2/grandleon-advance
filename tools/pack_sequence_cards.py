"""Pack cold ending cards as a zero fill and word-aligned row spans."""

import json
import re
import struct

from extract_assets import ROOT

ROW_WORDS = 240 // 2  # Two BGR555 pixels per DMA word.
ROWS = 160
RUNS_TAG = 1 << 31  # The upper bit of a BGR555 pixel is zero.
CARD = re.compile(r'^\.incbin "[^"\n]*\b(seq_card_[0-9a-f]{2}\.bin)"$', re.M)


def pack_card(raw):
    words = [word for (word,) in struct.iter_unpack("<I", raw)]
    if len(words) != ROW_WORDS * ROWS or any(word & 0x80008000 for word in words):
        raise ValueError("Expected a complete BGR555 ending card")

    runs = []
    for row_start in range(0, len(words), ROW_WORDS):
        row = words[row_start : row_start + ROW_WORDS]
        visible = [column for column, word in enumerate(row) if word]
        if visible:
            first, last = visible[0], visible[-1]
            runs.append((row_start + first, row[first : last + 1]))
    output = bytearray(struct.pack("<I", RUNS_TAG | len(runs)))
    rebuilt = [0] * len(words)
    for offset, run in runs:
        output.extend(struct.pack("<HH", offset, len(run)))
        output.extend(struct.pack(f"<{len(run)}I", *run))
        rebuilt[offset : offset + len(run)] = run
    if rebuilt != words:
        raise ValueError("Ending card row spans do not reconstruct the source")
    # The fill supplies the zero margins. Keep the raw transfer when the
    # spans occupy half the screen or more.
    return bytes(output) if len(output) * 2 < len(raw) else raw


def pack(directory):
    assembly = (directory / "sequence_streams.s").read_text()
    report = {}

    def replace(match):
        source = directory / match[1]
        raw = source.read_bytes()
        packet = pack_card(raw)
        report[source.name] = dict(raw_bytes=len(raw), stored_bytes=len(packet))
        output = source.with_suffix(".packed.bin")
        output.write_bytes(packet)
        return f'.incbin "{output.as_posix()}"'

    (directory / "sequence_streams.packed.s").write_text(
        CARD.sub(replace, assembly), encoding="ascii"
    )
    return report


if __name__ == "__main__":
    print(json.dumps(pack(ROOT / "build/generated")))
