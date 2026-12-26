# DS assets in the native cartridge

The cartridge holds the native item-discovery map, `ct_nds_item_discovery_map`.
The DS stat records, AI, animation banks and sprite resources of the 40 added
enemies are not in it: the port's own battle data, scripts and sprites replace
them, and nothing read them except a still picture that the Bestiary no longer
uses. `tools/nds_runtime_assets.py` still checks each source file's identity and
records it in `build/generated/nds/runtime-assets.json`.

The binding is recovered from the DS Bestiary loader at `0x02199C94`:
character resource = enemy ID + 263. Palette selection uses the halfword at
`0x02058D48 + enemy ID * 12 + 2`, masked with `0x7FFF`. Native loaders format
the Chara and ObjPlt paths. Proof is retained in
`build/re/nds/runtime-assets-rea-evidence.json` and
`runtime-palette-rea-evidence.json`.

An explicit original-inventory-to-DS-index map feeds discovery; blank
original slots never unlock unrelated DS additions. This presentation map
does not narrow DS packed item IDs into the original byte inventory or
change original equipment effects.

Generate with `python tools/nds_runtime_assets.py` and
`python tools/extras_viewer_assets.py`. The generated C and JSON provenance stay
under ignored `build/`.

## Verification

`tools/checks/test_nds_assets.py` checks the source identities and the discovery map.
[extras-viewers.md](extras-viewers.md) lists the checks of the viewers.
