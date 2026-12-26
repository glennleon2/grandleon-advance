# Cartridge size audit

What fills the cartridge, and what can leave it without slowing the game. Sizes
are measured on the linked 33,127,344-byte cartridge (31.59 MiB, with the Lost
Sanctum). Nothing here is implemented. [ROM storage](rom-size.md) records what
is.

- The changes with little or no frame cost add up to **2,380,668 bytes**. The
  cartridge would be about 30.75 MB (29.3 MiB).
- Without the Theater movies, the same changes give about 15.89 MB, which is
  880 KB under 16 MiB.
- Alignment gaps total under 5 KB, so there is no empty space between assets to
  close. The waste is inside them: unread files, repeated blocks and blank
  table entries.

"Exact" below means the new form was expanded again and compared with the
cartridge's bytes. Other sizes come from encoding or counting the same bytes. CPU
costs are estimates from the code and the wait states (4 cycles for a first
halfword, 2 for the next), not cartridge measurements. Code growth is not
included.

## What is in the cartridge

| Contents | Bytes |
| --- | ---: |
| Theater movies: pictures 9.62 MB, sound 4.97 MB, tables 0.26 MB | 14,852,776 |
| Shared tile pools (OBJ 1,713,568; BG 887,936) | 2,601,504 |
| SNES sample data | 1,777,216 |
| Recorded sequences and their tiles | 1,277,292 |
| Extras pictures (Atlas, Dojo), already DEFLATE | 1,174,179 |
| Field maps, collision and world maps | 959,538 |
| Entry tables and the two entry group dictionaries | 862,312 |
| Raw DS source files | 640,813 |
| DS sample data | 580,713 |
| Precomposed screen maps | 580,812 |
| Text | 503,163 |
| Code | 449,136 |

## Little or no frame cost

| Change | Now | After | Saved | Check |
| --- | ---: | ---: | ---: | --- |
| 1. Drop DS files nothing reads | 640,813 | 0 | 640,813 | source search |
| 2. Screen maps as shared metatiles | 580,812 | 197,568 | 383,244 | exact |
| 3. Entry tables in shared blocks | 470,016 | 259,456 | 210,560 | exact |
| 4. Event function tables without repeats | 296,736 | 94,124 | 202,612 | exact |
| 5. BG tile lists as runs | 307,942 | 109,400 | 198,542 | exact |
| 6. World maps as bytes in shared blocks | 196,608 | 56,800 | 139,808 | counted |
| 7. Sprite action and frame tables in shared blocks | 168,192 | 36,560 | 131,632 | counted |
| 8. Naming backgrounds as word LZ4 | 194,688 | 102,199 | 92,489 | encoded |
| 9. Raw field layers in shared blocks | 208,896 | 122,608 | 86,288 | counted |
| 10. Packed field layers split into byte planes | 422,838 | 339,590 | 83,248 | encoded |
| 11. World OBJ sheets through a tile dictionary | 98,304 | 28,832 | 69,472 | counted |
| 12. Overlapping opacity row lists | 463,232 | 444,064 | 19,168 | done |
| 13. Sprite pieces of 6 bytes instead of 8 | 139,760 | 104,820 | 34,940 | counted |
| 14. Scene record fields that are the same in every scene | 34,488 | 0 | 34,488 | counted |
| 15. Checkpoint patches through an entry dictionary | 49,528 | 27,584 | 21,944 | counted |
| Total | | | 2,349,248 | |

1. **Unread DS files.** Done with the [Extras guides](rom-size.md#extras-guides). Each of the 40 `CtNdsEnemyPreview` records points to a
   `CtNdsEnemyAsset`, which names the enemy's original tile, cell, animation
   and palette files and 20 support files. The preview page reads only
   `pixels`, `palette` and the size. No C source or test reads `asset`, but the
   pointer stops the linker from dropping 250 arrays (638,253 bytes) and their
   tables (2,560). The files stay in `build/` for the extraction tools. The
   change is in `tools/nds_runtime_assets.py`.
2. **Screen maps.** Each map holds finished 8x8 screen entries with run-length
   rows. Taken 2x2, the 84 maps use 4,706 different groups, and all but 204 are
   already in `ct_bg_entry_groups`. A map becomes one block number per eight
   metatiles, and a block holds eight group numbers. Cartridge halfwords read
   per strip, over random positions in every map:

   | Strip | Row packets, mean (max) | Shared metatiles, mean (max) |
   | --- | ---: | ---: |
   | Column of 21 cells | 101 (385) | 63 (63) |
   | Row of 31 cells | 14 (45) | 50 (50) |

   Columns get cheaper and lose their long worst case, because a row packet is
   walked from its first cell. Rows cost about 35 more reads, once per 8 pixels
   of vertical scrolling. Drawing a full view costs about 740 more reads a
   layer, on scene entry.
3. **Entry tables.** 78% of the entries are blank. A table becomes block
   numbers, with 12,544 different blocks of eight. Each metatile lookup reads
   one more halfword.
4. **Event functions.** A row holds 16 offsets, and most repeat the one before.
   Storing the first offset, a 16-bit change mask and the differences needs a
   bit count per lookup. Lookups happen when a function is called, not on every
   opcode, and four places in the source do them.
5. **BG tile lists.** 153,971 tile numbers form 27,303 runs of consecutive
   tiles. `platform_copy_tiles` already rebuilds these runs by comparing every
   number, so stored runs also shorten scene entry.
6. **World maps.** Every value fits a byte. They are copied to RAM on entry,
   and the renderer compares edited cells with the original.
7. **Sprite tables.** `*_assembly`, `*_animations`, `sprite_*_assemblies`,
   `sprite_*_actions` and `event_animation_row_*` are mostly blank or repeated
   in 32-byte pieces. One more read when an animation step changes.
8. **Naming backgrounds.** One of eight is loaded when the naming screen
   opens. Word LZ4 can expand straight into VRAM, so it needs no buffer.
   DEFLATE would reach 52,226 bytes but needs work RAM, and this screen already
   borrows `menu_cache` to keep the field's tiles.
9. **Raw layers.** These stay raw because the renderer compares them with
   edited cells. Shared blocks keep them directly readable.
10. **Packed layers.** Map values are nine bits. Low bytes and high bits in
    separate planes give the expander about half as many words, followed by a
    widening pass in the same buffer. The net entry cost needs measuring.
11. **World OBJ sheets.** 709 different tiles fill 3,072 slots. They load on
    world map entry.
12. **Opacity rows.** Done in `tools/pack_rom_assets.py` (`overlap_lists`): a
    list that lies inside another, or begins where the array ends, shares its
    rows. The cartridge went from 31,862,988 to 31,843,820 bytes (-19,168).
    `ct_obj_piece_opacity_start` already gave each list any start, so the
    renderer and its cost do not change: the 128 captured frames of the
    checkpoint replay are identical, and the four measured fights keep 0 late
    pictures in 4,000 updates each.
13. **Sprite pieces.** `pixels` is read only by offline checks.
14. **Scene records.** 15 words of `CtOpeningScene` and three of `CtGbaScene`
    hold one value in all 479 records. Test scenes still use some of them, so
    those need the packed form first.
15. **Checkpoint patches.** 12,382 entries have 705 different values. All
    checkpoint data is 70,892 bytes and serves only the developer menu.

## Theater movies

The movies are 45% of the cartridge. No game frame depends on them.

- **Huffman-coded sound, no loss: about 404,000 bytes.** The 4-bit codes are
  uneven, and one table a movie takes 4,969,008 bytes to 4,564,593. Tables
  chosen by the previous code save only 16,000 more. At 264 samples a refresh,
  the decoder adds an estimated 3,000 to 5,000 cycles, under 2%. Movies load the
  CPU up to 86%, so the encoder's clock model must include it.
- **Stronger picture compression, with loss.** `m6_ds` encoded at several rate
  weights:

  | Rate weight | Video bytes | Change | Luma PSNR, dB |
  | ---: | ---: | ---: | ---: |
  | 0.15 (now) | 352,690 | | 33.27 |
  | 0.20 | 326,474 | -7.4% | 32.83 |
  | 0.25 | 306,448 | -13.1% | 32.41 |
  | 0.35 | 270,064 | -23.4% | 31.65 |

  If the other nine behave alike, 0.20 saves about 0.7 MB and 0.25 about
  1.3 MB. One movie is a small sample.
- **A build without the Theater** saves 14.85 MB.

## Savings that cost something

| Change | Saved | Cost |
| --- | ---: | --- |
| Byte-pair dictionary for strings over 24 characters | 187,355 | Every reader of long text needs a small expander and a line buffer |
| One byte per SNES sample instead of a pair | 676,566 | About 5 more cycles per interpolated sample, near 9,000 a frame with eight voices |
| Huffman over the recorded sequence words | 248,000 | Decoding in frames that are already close to the limit |
| Replacing FF2A's recording with native code | up to 390,364 | A large port, as FF23 and FF26 were |
| Mirrored OBJ tiles stored once | 130,720 | Tiles flipped by the CPU instead of copied by DMA |
| LZMA for the Extras pictures | 57,935 | A slow new decoder for 5% |

The sample change is lossless, but the busiest boss frame measured has 12,575
cycles to spare ([ROM storage](rom-size.md#golem-boss-recipe-and-idle-discovery)),
and this would use most of them. FF2A's figure is its command stream; native
code and art would take some of it back.

## Classic techniques and where they stand

| Technique | State here |
| --- | --- |
| Metatiles and shared tilesets | In use; changes 2, 3, 6 and 9 extend them |
| Overlapping tables | Whole duplicates are shared; change 12 adds partial overlap |
| Run lists | In use for screen rows; change 5 adds tile lists |
| LZ for data loaded once | In use for maps; changes 8 and 10 extend it |
| Text dictionaries (DTE, MTE) | Not in use; see above |
| Flipped tiles | In use for BG; too costly for OBJ |
| Fewer colour bits a tile | 70% of OBJ and 80% of BG tiles use at most eight colours, but 3bpp tiles need CPU expansion on every upload |
| Closing gaps between assets | Done; under 5 KB remains |

## Order of work

1. Change 1 alone: the largest saving, in one generator, with no renderer or
   format change.
2. Changes 5, 12 and 13, which leave the frame path the same or shorter.
3. Changes 2, 3 and 9 together, since they share one block reader.
4. Changes 4, 6, 7, 8, 10, 11, 14 and 15, each on its own.
5. The movie sound.

Each needs the usual proof: the unit cartridge, the checkpoint replay with
identical captures, and `g_scene_load_profile` before and after. Changes 2, 3
and 9 also need frame costs while scrolling in both directions.
