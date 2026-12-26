# How cartridge consoles fit large games in small ROM and RAM

A survey of the storage techniques used on the NES, SNES, Mega Drive and GBA,
and how each one maps onto this port. It complements
[ROM storage](rom-size.md), which records what the port actually does.

## The shared principle

Every one of these machines kept data in the smallest form that could still
be turned into a picture in time, and prepared the display form only for what
was on screen. Three ideas recur.

1. **Store references, not pictures.** A screen is a grid of small indices
   into a shared set of blocks, and each block is a few indices into a shared
   set of tiles.
2. **Compress what is loaded once, keep raw what is read every frame.** Level
   art and maps are unpacked during a transition. Data touched inside a frame
   (sprite frames in motion, sample data being mixed) stays directly readable.
3. **Run hot code and keep hot data where the bus is fast.** Slow storage is
   for bulk; the inner loops and their tables live in fast memory.

## NES

- **Mappers and bank switching.** The 6502 sees 64 KB, so the cartridge
  remaps windows of it onto a larger ROM. One bank is usually fixed and holds
  the interrupt handlers and anything that must always be reachable.
  [NESdev: mapper](https://www.nesdev.org/wiki/Mapper)
- **CHR ROM versus CHR RAM.** With CHR ROM the tiles are raw and are switched
  by bank. With CHR RAM the game copies tiles into pattern memory, which lets
  it store them compressed and load exactly the set a scene needs.
  [NESdev: CHR ROM vs. CHR RAM](https://www.nesdev.org/wiki/CHR_ROM_vs._CHR_RAM)
- **Metatiles and level compression.** Levels are stored as 16x16 or 32x32
  blocks, columns, or object lists, often with run-length coding on top.
  [NESdev: level compression](https://www.nesdev.org/wiki/Level_compression)

## SNES

- **Larger address space, same habits.** LoROM and HiROM map up to 4 MB (6 MB
  with ExHiROM) without a mapper, but 128 KB of work RAM and 64 KB of video
  RAM still force scene-at-a-time loading.
- **Compressed packets unpacked to work RAM.** Chrono Trigger stores tile
  graphics, tile assembly (its metatile tables) and location maps as LZ
  packets and expands them into work RAM when a location loads. Dialogue uses
  dictionary substitution. This port's extractor reads those same packets.
- **BRR audio.** Samples are 4-bit ADPCM, about 3.5:1 against 16-bit PCM, and
  are decoded by the sound hardware itself, so they cost no CPU time.
- **A documented example of the LZ and RLE pairing** used by another
  publisher: [Konami SNES compression](https://github.com/gocha/sfc-goemon-3-disassembly/blob/main/docs/konami-snes-compression.md).

## Mega Drive

The Sonic games are the best documented case, with complete disassemblies.

- **Three tiers of references.** 8x8 tiles, 16x16 blocks made of tile
  references, and 128x128 or 256x256 chunks made of blocks. A level layout is
  then one byte per chunk.
  [Sonic Retro: level editing](https://info.sonicretro.org/SCHG:Sonic_the_Hedgehog_(16-bit)/Level_Editing)
- **A codec per kind of data.** Nemesis (entropy coding) for art that goes to
  video RAM, Kosinski (LZSS) for anything expanded to work RAM, Enigma for
  plane mappings, whose values are mostly sequential.
  [Kosinski](https://info.sonicretro.org/Kosinski_compression),
  [Nemesis](https://info.sonicretro.org/Nemesis_compression),
  [Enigma](https://info.sonicretro.org/Enigma_compression)
- **Speed against size.** Sonic 3 and Knuckles stores layouts raw and splits
  art into modules so that decompression can be spread over several frames.
- Disassemblies: [sonicretro/s1disasm](https://github.com/sonicretro/s1disasm),
  [sonicretro/s2disasm](https://github.com/sonicretro/s2disasm),
  [sonicretro/skdisasm](https://github.com/sonicretro/skdisasm).

## GBA

- **No mapper is needed, and none would help.** The cartridge window is a
  flat 32 MB. The three ROM mirrors differ only in wait states.
  [GBATEK: memory map](https://problemkaputt.de/gbatek.htm#gbamemorymap)
- **Decompression in the BIOS.** LZ77, Huffman and run-length routines are
  built in, each with a work-RAM form and a video-RAM form that writes
  halfwords. [GBATEK: BIOS decompression](https://problemkaputt.de/gbatek.htm#biosdecompressionfunctions)
- **Three speeds of memory.** IWRAM (32 KB, 32-bit bus, no wait) runs ARM code
  at full speed. EWRAM (256 KB, 16-bit bus, two waits) and the cartridge are
  several times slower. Commercial games put the mixer, the sprite sorter and
  the decompressors' inner loops in IWRAM.
- **Pokemon Emerald** ([pret/pokeemerald](https://github.com/pret/pokeemerald))
  shows the whole pattern in readable C:
  - a primary tileset shared by many maps plus a secondary one per area, and
    maps stored as metatile numbers (`src/data/tilesets/headers.h`,
    `src/fieldmap.c`);
  - compressed graphics unpacked to a scratch buffer or straight to video RAM
    (`src/decompress.c`), with loads spread across frames by a task;
  - the map in view copied into a RAM buffer so scripts can change it
    (`gBackupMapData`), the same arrangement this port uses for its writable
    tile and property buffers;
  - `IWRAM_DATA` and `EWRAM_DATA` annotations that place each variable by how
    often it is touched.
- Other open examples: [pret/pokefirered](https://github.com/pret/pokefirered),
  [zeldaret/tmc](https://github.com/zeldaret/tmc) (The Minish Cap),
  and the [Tonc](https://www.coranac.com/tonc/text/) text for the hardware.

## What this port takes from them

| Technique | Where it comes from | In this port |
| --- | --- | --- |
| One shared dictionary of exact 8x8 tiles | Emerald's primary and secondary tilesets | `ct_bg_tile_pool`, `ct_obj_tile_pool`, and the DS scenes' pool (`tools/pack_scene_maps.py`) |
| Maps as metatile numbers | Sonic blocks, Emerald metatiles, the original game | Scene layers are metatile grids; a metatile names a group of four screen entries in a shared dictionary |
| Maps compressed in ROM, expanded to the writable copy | Kosinski to RAM, `gBackupMapData` | Word-aligned LZ4 packets expanded into `WorldState.tiles` and `.properties` on scene entry by an IWRAM word loop |
| Raw storage for data read during a frame | Sonic 3's raw layouts | Tile pools, sample data, recorded streams and shared immutable opacity rows stay directly readable |
| Hot loops in fast RAM, switched by mode | Fixed bank plus switched banks | Resident `.iwram`, five renderer banks selected before drawing, and an independent storage/battle work overlay in `gba.ld` |
| Entropy coding only for cold pictures | Nemesis | Select previews choose LZ4, Huffman plus LZ4 or DEFLATE per picture |

The battle work bank keeps projection lookups, window walks and rotation code
resident for both battle renderers. Storage expansion replaces that bank only
when needed outside battle work. Immutable opacity rows use a shared cartridge
dictionary; composed palette curves retain their reusable EWRAM cache. Half-plane
spans and reciprocal tables also remain directly readable in ROM. The current
allocations are recorded in [ROM storage](rom-size.md), with the stack reserve
unchanged. See the exact arithmetic,
commit gates and further work in [performance](performance.md#shared-layer-tech-effects-and-prepared-stage-windows).

## What remains, in order of expected saving

Measured against the linked cartridge; only the second is implemented.

1. **Recorded sequence and attract streams, about 6.2 MB.** These replay
   captured hardware writes. Native logic replaces them a sequence at a time,
   as the Lavos fall and the perspective tables already did. Their rasters
   are coded against the previous frame where playback keeps pace; see
   [ROM storage](rom-size.md#relative-rasters-in-display-streams).
2. **Sprite opacity sharing: measured.** Immutable pieces share 15,750 row
   patterns and compact scanline IDs. Runtime art still derives opacity from
   its live pixels. The 632,904-byte dictionary avoids constructing masks while
   drawing. See [the source-opacity layout](battle-renderer-performance.md#immutable-source-opacity).
3. **Entry group dictionary and tables, about 1.0 MB.** Storing them sparsely
   would need RAM to expand into, and EWRAM has none that is idle while a
   field is shown; see [ROM storage](rom-size.md).
4. **Scene maps that pair with precomposed screen maps, 0.2 MB,** which stay
   raw because the renderer compares them with their ROM copy.
5. **Shop and naming backgrounds, 0.6 MB,** which are copied to RAM whole but
   also restored a region at a time from ROM.
