"""Pack sprite shadow updates for the cartridge without rewriting captures."""

from collections import defaultdict
import json

from extract_assets import ROOT
from extract_sequence_streams import admitted, emit_catalog, shared_prefix
from stream_storage import encode_stream
from pack_sequence_cards import pack as pack_cards
from sequence_storage import PoolSharing, compact_empty_packets, unpack
from stream_oam import oam_fields, xor_oam_fields
from stream_oam_motion import oam_motion
from stream_raster_patch import check as check_patches, patch_rasters
from stream_relative_raster import playback_limits
from stream_spatial_raster import spatial_rasters

EPOCH_CRASH = "26"
OAM_XOR_STREAMS = {EPOCH_CRASH, "2A", "2D"}


def patched(stream):
    """The stream with its rasters coded against the kept record; last pass."""
    result = patch_rasters(stream)
    check_patches(stream, result)
    return result


def pack(directory):
    manifest = json.loads((directory / "sequence-streams-manifest.json").read_text())
    specs = manifest["source_config"]
    selected = admitted(specs)
    parents = {spec["selector"]: spec.get("share_prefix") for spec in selected}
    rows = manifest["streams"]
    parts = {
        row["selector"]: (directory / f"seq_stream_{row['selector'].lower()}.bin").read_bytes()
        for row in rows
    }
    protected = defaultdict(set)
    for selector, parent in parents.items():
        catch_up, tight = playback_limits(selector)
        # Both branches must make identical choices before the fork.
        protected[parent or selector].update(catch_up | tight.keys())

    captured, rewritten = {}, {}
    for row in rows:
        selector = row["selector"]
        prefix = row["shared_prefix_bytes"]
        parent = parents[selector]
        commands = unpack((parts[parent][:prefix] if prefix else b"") + parts[selector])
        if selector == EPOCH_CRASH:
            # Independent spatial prediction also leaves room for masked OAM
            # writes during the flight's catch-up frames.
            revised = spatial_rasters(oam_fields(commands))
        else:
            revised = oam_fields(commands, protected[parent or selector])
        if selector in OAM_XOR_STREAMS:
            revised = xor_oam_fields(revised)
        revised = oam_motion(revised, protected[parent or selector])
        captured[selector], rewritten[selector] = commands, revised

    # The captured pool stores a tile again in every upload run that needs
    # it; the cartridge's pool shares long repeated stretches (sequence_storage).
    captured_pool = (directory / "seq_stream_pool.bin").read_bytes()
    sharing = PoolSharing(
        captured_pool,
        captured,
        {selector: protected[parents[selector] or selector] for selector in captured},
    )
    originals, encoded = {}, {}
    for row in rows:
        selector = row["selector"]
        commands = patched(sharing.apply(captured[selector], captured_pool))
        original = encode_stream(commands, set(), max_frame=8188)
        originals[selector] = original
        revised = patched(sharing.apply(rewritten[selector], captured_pool))
        stored = encode_stream(revised, set(), max_frame=8188) if revised != commands else original
        if len(stored) < len(original):
            assert unpack(stored) == revised
        else:
            stored = original
        compact = compact_empty_packets(stored)
        assert unpack(compact) == unpack(stored)
        encoded[selector] = compact

    for root in protected:
        branches = [selector for selector, parent in parents.items() if parent == root]
        if not branches:
            continue
        family = [root, *branches]

        def family_size(streams):
            return sum(len(streams[selector]) for selector in family) - sum(
                shared_prefix(streams[root], streams[child]) for child in branches
            )

        if family_size(encoded) >= family_size(originals):
            encoded.update((selector, originals[selector]) for selector in family)

    for row in rows:
        row["stream_bytes"] = len(unpack(encoded[row["selector"]]))

    cards = {}
    for row in rows:
        selector = row["selector"]
        card = directory / f"seq_card_{selector.lower()}.bin"
        if card.exists():
            cards[selector] = card.read_bytes()
    output = directory / "playback"
    pool_report = dict(
        manifest["pool_pruning"],
        shared_bytes=len(captured_pool) - len(sharing.pool),
        extra_upload_runs=sharing.extra_runs(captured.values()),
    )
    emit_catalog(
        output,
        specs,
        selected,
        rows,
        encoded,
        sharing.pool,
        manifest["rom_sha256"],
        cards=cards,
        pool_report=pool_report,
    )
    return pack_cards(output)


if __name__ == "__main__":
    print(json.dumps(pack(ROOT / "build/generated")))
