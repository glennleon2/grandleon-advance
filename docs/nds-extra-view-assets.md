# Native Extras presentation assets

`tools/nds_extra_views.py` validates the DS ROM and Extras overlay identities
before producing native GBA presentation assets. The extracted 30 gallery images follow
the pointer pairs at `0x0214EF30`; the 116 Dojo screenshots follow the pairs at
`0x021522BC`. The screenshot order differs from sorted filenames, particularly
among combination techs. Entry zero is the first named tech, rather than the
empty attack slot in the source text table.

The source Dojo tilemap places an 18-by-16 tile picture, so its pixels are
decoded at 144 by 128. Gallery pictures use the source 256-by-192 tile layout.
The GBA Dojo pictures are cut to 104 by 88 about the middle, unscaled, with up
to 79 colours at one byte per pixel. The Atlas maps are reduced with a Lanczos
filter to fit 208 by 84 and quantized to 16 colours, and are shown at that size.
All are stored as [storage packets](rom-size.md). This is a
presentation adaptation; exact source images, palettes and hashes remain in
the extracted filesystem. Palette data and matching image streams share
storage. The generator writes the final C file atomically.

`ex_illust.msg` has forty titles: thirty name gallery illustrations, and the
last ten name Theater movies. The additional illustration file `030_ncg.bin`
is the game's logo and is not a thirty-first selectable gallery picture.

Atlas geometry follows the variable records read by `0x02138EDC` from
`0x02141BB4`, together with the 523 file-binding records at `0x02148854`.
The raw treasure-point records preserve their original kind, index and pixel
coordinates. Their index is not treated as an item identity without its
consumer. Source map images can have padded widths, cropped heights, and
split filenames that share a base palette; the generator keeps those bindings
explicit.

The DS guide reaches 482 field maps. The shipped browser lists the 214 of them
that hold a treasure, grouped by the native eight region identities. It replaces world-overview navigation with direct
era lists. Area names come from the pointer/count records starting at
`0x02148454`, together with the separate six-entry bonus list at
`0x021482B8`; their linked field rooms inherit the area's source text label.
Room ordinals in source-record order distinguish the flattened GBA rows.
The scene graphics byte is not a map-name identity. Treasure markers and
labels come from the native point consumer
at`0x0213C6E8`; these include gold (stored in tens), original treasure labels and packed bonus
item identities. Labels follow the port where it changes a Lost Sanctum chest
or event (`better_chests` and `food_replacements` in `data/lost-sanctum.json`). The native image-height clamp at`0x0213C2A0` resolves geometry
records taller than their source image without inventing missing pixels.
The Art Gallery is omitted by design, and the Theater plays movies
([movie playback](movie-playback.md)); the gallery's images are
not referenced by the cartridge.
