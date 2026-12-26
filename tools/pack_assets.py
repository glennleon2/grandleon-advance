"""Pack the extracted scene data: shared tile pools, screen rows, maps, effect tables.

Each packer is lossless, works on the files in build/generated and leaves data
it has already packed alone. The order matters: later packers read the pools
the earlier ones write.
"""

import effect_pair_tables
import pack_rom_assets
import pack_scene_maps
import pack_screen_maps
from extract_assets import ROOT


def main():
    generated = ROOT / "build/generated"
    pack_rom_assets.pack(generated)
    pack_screen_maps.pack(generated)
    pack_scene_maps.pack(generated)
    effect_pair_tables.main()


if __name__ == "__main__":
    main()
