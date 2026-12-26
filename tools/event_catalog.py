"""Exhaust the verified ROM's 513 source event-packet slots.

Scene headers alone do not prove that every usable packet was imported. This
independent census validates each compressed packet, function table and body;
unusable slots remain explicit rather than becoming invented event scripts.
"""

import hashlib
import script


def census(rom):
    rows = []
    for index in range(513):
        at = script.SCRIPT_PTRS + index * 3
        row = dict(index=index, pointer_file_offset=at, pointer=rom[at : at + 3].hex())
        try:
            functions, body = script.load_script(rom, index)
            if not 0 < len(functions) <= 64:
                raise ValueError("No usable actor table")
            if any(p < 0 or p > len(body) for f in functions for p in f):
                raise ValueError("Function pointer outside decompressed body")
            boundaries = set()
            p = 0
            while p < len(body):
                boundaries.add(p)
                n = script.op_len(body, p)
                if n < 1 or p + n > len(body):
                    raise ValueError("Instruction overruns decompressed body")
                p += n
            # The source permits empty-tail functions. Interior operand/payload
            # pointers are not callable entry points in the native interpreter.
            if any(p not in boundaries and p != len(body) for f in functions for p in f):
                raise ValueError("Function pointer is not an instruction boundary")
            row.update(
                status="usable",
                actor_count=len(functions),
                body_size=len(body),
                body_sha256=hashlib.sha256(body).hexdigest(),
            )
        except (ValueError, IndexError) as error:
            row.update(status="unusable", reason=str(error))
        rows.append(row)
    return rows
