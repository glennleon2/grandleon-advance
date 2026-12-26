"""Share unchanged attributes between sprites in consecutive recorded frames."""

import struct

from stream_relative_raster import (
    OAM_FIELDS,
    OAM_XOR_FIELDS,
    OP_END,
    OP_OAM,
    OP_OAM_FIELDS,
    OP_OAM_MOTION,
    OP_OAM_XOR,
    OP_RASTER,
    OP_RASTER_RELATIVE,
    _skip,
    raster_end,
)

ALL_ATTRIBUTES = 7
SLOT_MASK = 127
HIDDEN = (0x0200, 0, 0)
ENTRY = struct.Struct("<BHHH")


def oam_fields(stream, keep_frames=()):
    """Replace full OAM writes by slot and attribute-mask groups when shorter.

    OAM is uploaded at the end of the display step. Updating different slots
    in mask order preserves that upload. Leave repeated slots in source order.
    """
    old = [HIDDEN] * (SLOT_MASK + 1)
    new = old.copy()
    keep_frames = set(keep_frames)

    def replace(command, frame):
        if command[0] == OP_OAM:
            return pack_command(command, old, new, frame in keep_frames)
        return command

    return rewrite(stream, replace)


def rewrite(stream, transform, ops=None):
    """Rebuild a stream, passing each command whose opcode is in `ops`
    (sprite commands by default) through transform(command, frame)."""
    output = bytearray()
    at = frame = 0
    while at < len(stream):
        op = stream[at]
        if op in (OP_RASTER, OP_RASTER_RELATIVE):
            end = raster_end(stream, at)
            output.append(op)
            output.extend(bytes(-len(output) & 3))
            output.extend(stream[(at + 4) & ~3 : end])
        else:
            end = _skip(stream, at)
            command = stream[at:end]
            if op in ops if ops is not None else op == OP_OAM or op in OAM_FIELDS:
                command = transform(command, frame)
            output.extend(command)
            frame += op == OP_END
        at = end
    return bytes(output)


def apply_command(command, shadow):
    """Apply one full, masked, low-byte XOR or motion command to a 128-slot shadow."""
    if command[0] == OP_OAM_MOTION:
        from stream_oam_motion import apply_motion

        apply_motion(command, shadow)
        return
    op, count = command[:2]
    residual = op in OAM_XOR_FIELDS
    mask = ALL_ATTRIBUTES if op == OP_OAM else op - (OP_OAM_XOR if residual else OP_OAM_FIELDS)
    at = 2
    for _ in range(count):
        slot = command[at] & SLOT_MASK
        at += 1
        values = list(shadow[slot])
        for field in range(len(values)):
            if mask & (1 << field):
                if residual:
                    values[field] ^= command[at]
                    at += 1
                else:
                    (values[field],) = struct.unpack_from("<H", command, at)
                    at += 2
        shadow[slot] = tuple(values)
    if at != len(command):
        raise ValueError("Incorrect OAM command length")


def apply_commands(commands, shadow):
    at = 0
    while at < len(commands):
        end = _skip(commands, at)
        apply_command(commands[at:end], shadow)
        at = end


def pack_command(command, old, new, keep):
    groups = {}
    visited = set()
    for slot, *attrs in ENTRY.iter_unpack(command[2:]):
        slot &= SLOT_MASK
        keep |= slot in visited
        visited.add(slot)
        mask = sum(1 << field for field, value in enumerate(attrs) if value != old[slot][field])
        old[slot] = tuple(attrs)
        if mask:
            fields = tuple(value for field, value in enumerate(attrs) if mask & (1 << field))
            groups.setdefault(mask, []).append((slot, fields))

    candidate = bytearray()
    for mask, entries in sorted(groups.items()):
        candidate.extend((OP_OAM if mask == ALL_ATTRIBUTES else OP_OAM_FIELDS + mask, len(entries)))
        for slot, fields in entries:
            candidate.extend(struct.pack(f"<B{len(fields)}H", slot, *fields))
    if not candidate:
        candidate.extend((OP_OAM, 0))  # Keep an upload even with no changed fields.
    if keep or len(candidate) >= len(command):
        candidate = command
    apply_commands(candidate, new)
    if old != new:
        raise ValueError("OAM group changes the original sprite shadow")
    return candidate


def xor_oam_fields(stream):
    """Store a byte where the changed halfword keeps its upper eight bits."""
    original = [HIDDEN] * (SLOT_MASK + 1)
    shadow = original.copy()

    def replace(command, _frame):
        op, count = command[:2]
        mask = ALL_ATTRIBUTES if op == OP_OAM else op - OP_OAM_FIELDS
        fields = [field for field in range(3) if mask & (1 << field)]
        wide, narrow = bytearray(), bytearray()
        seen = set()
        at = 2
        for _ in range(count):
            slot = command[at] & SLOT_MASK
            if slot in seen:
                apply_command(command, original)
                apply_command(command, shadow)
                return command
            seen.add(slot)
            words = struct.unpack_from(f"<{len(fields)}H", command, at + 1)
            changes = [word ^ original[slot][field] for word, field in zip(words, fields)]
            end = at + 1 + 2 * len(fields)
            if any(change > 255 for change in changes):
                wide.extend(command[at:end])
            else:
                narrow.extend((slot, *changes))
            at = end
        apply_command(command, original)
        if not narrow:
            apply_command(command, shadow)
            return command
        candidate = bytearray((OP_OAM_XOR + mask, len(narrow) // (1 + len(fields)))) + narrow
        if wide:
            candidate.extend((op, len(wide) // (1 + 2 * len(fields))))
            candidate.extend(wide)
        if len(candidate) >= len(command):
            candidate = command
        apply_commands(candidate, shadow)
        if original != shadow:
            raise ValueError("XOR packet changes the original sprite shadow")
        return candidate

    return rewrite(stream, replace)
