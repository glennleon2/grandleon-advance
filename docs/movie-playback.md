# Native movie playback

A native format for the ten DS cutscene movies, with an encoder, a player and a
standalone test cartridge for one movie. The game plays them from the
[Theater page of title Extras](extras-runtime.md#theater) and nowhere else. [DS movie decoding](nds-movie-decoding.md) describes
the source files.

## Build and check

```powershell
python tools/build.py --movie m1_ds
python tools/checks/movie_player_test.py --movie m1_ds
```

`tools/theater_movies.py` keeps the encoded movies in `build/movie/` up to date;
every build runs it. It encodes a movie again only
when the DS file, the encoder, the colour scale, the dictionary or a setting has
changed. `SETTINGS` there holds the steps for easy and busy pictures (lower is
better and larger), the rate weight, which saves bytes, and the work weight,
which saves decoder time. `MOVIE_SETTINGS` replaces them for single movies and
for ranges of their pictures ([scenes](#scenes-with-settings-of-their-own)). When `build/movie/patterns.bin` is missing, all ten
movies are decoded and the pattern dictionary is trained first. Encoding all ten
from nothing takes about ten minutes. Six are encoded at once; two runs at the same
time write the same files, so start none during a build.

The first command writes `build/movie/m1_ds-player.gba`, which plays the movie
once and again on START, with the game's own player and compiler settings.

`python tools/checks/movie_colours.py build/movie/src/*_ds` refits the colour scale in
`data/movie-colours.json`. Every movie must be encoded again after that, as
after training a new dictionary.

The second command plays the cartridge in headless mGBA and fails when any of
these is not met:

- every decoded picture equals the encoder's reconstruction byte for byte;
- every converted screen equals the colour conversion computed in Python;
- every video refresh shows one picture, never parts of two;
- no picture is late or dropped;
- every second of the emulator's sound output matches the source at one
  common lag, so sound does not drift.

`python tools/checks/theater_test.py --row N` makes the same checks on the game
cartridge. It opens the Theater by controller input, plays row N, and checks
that the game returns to the same row, silent as before, without a white flash
and without a change to the save. It then cuts a second movie short with B and
leaves for the file menu.

The standalone test also reports cycle counts and
writes `build/movie/<movie>-playback.json`. `--capture N` saves picture N;
`MOVIE_TEARS=1` lists torn refreshes.

## Renamed caption

The second ending movie, `enosp2_ds`, writes "...and the disappearance of the
legendary sword, the Masamune." The game calls the sword the Grandleon
([DIV-003](source-divergences.md)), so `tools/movie_caption.py` changes the word
in the decoded pictures before they are encoded. The DS file stays as it is.

Only an area of 96x24 DS pixels changes, in pictures 326 to 381:

- The picture behind the old word is restored from the movie's own pictures:
  the still hilt from before the word is typed, the same hilt moved and turned
  while the hand takes it, the blade's stripes carried across the word's rows,
  and the bare shot after the sword is gone.
- "Grandleon." is set in the caption's face, Palatino Bold, with the size,
  softness and dark edge measured on the old word, and is typed at its pace.
- During the fade each picture receives the difference between the two words,
  scaled by how much of the caption is left.

`data/movie-caption-words.png` holds the coverage of both words, so a build
needs no font; `--draw-words` draws it again. A change to the tool or the masks
encodes this movie again and no other. `tools/checks/test_movie_caption.py` checks
that nothing outside the word's area and pictures changes.

## Results

The movies use steps 18 and 27, rate weight 0.15 and work weight 0.3, except
`op_ds`, whose settings are described below. All play 14.93 pictures a second
throughout. The video includes a movie's code tables:

| Movie | Pictures | Video bytes | Sound bytes | Screen PSNR, dB | Load | Decode cycles, 95% | Longest |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `op_ds` | 2,345 | 2,903,864 | 990,528 | 31.4 | 80% | 1,017,820 | 1,526,801 |
| `m1_ds` | 335 | 301,160 | 141,504 | 32.7 | 64% | 1,087,682 | 1,597,696 |
| `m2_ds` | 545 | 778,324 | 230,208 | 32.1 | 76% | 1,093,578 | 1,314,748 |
| `m3_ds` | 965 | 1,136,472 | 407,616 | 31.7 | 87% | 1,031,642 | 1,363,088 |
| `m4_ds` | 695 | 437,956 | 293,568 | 34.1 | 62% | 816,572 | 1,193,310 |
| `m5_ds` | 530 | 544,588 | 223,872 | 32.4 | 77% | 967,670 | 1,287,106 |
| `m6_ds` | 350 | 388,364 | 147,840 | 32.9 | 72% | 1,009,829 | 1,323,899 |
| `m7_ds` | 786 | 869,280 | 332,008 | 32.3 | 74% | 1,278,878 | 1,618,126 |
| `enosp1_ds` | 2,390 | 2,474,032 | 1,009,536 | 31.7 | 65% | 1,012,525 | 1,951,136 |
| `enosp2_ds` | 470 | 267,040 | 198,528 | 33.7 | 47% | 986,111 | 1,477,832 |

Every one of the 9,411 decoded pictures and converted screens is exact. No
refresh is torn, and no picture is late, dropped or repeated in place of another.
*Screen PSNR* compares the final RGB555 screen with the source's 24-bit colours.

| Cartridge budget | Bytes |
| --- | ---: |
| Ten movies | 14,781,532 |
| The rest of the game cartridge, player and tables included | 17,928,632 |
| Total | 32,710,164 |
| Left of 32 MiB | 844,268 |

*Load* is decoding, conversion and sound as a share of the CPU. A picture
lasts 1,123,584 cycles; longer decodes are absorbed by the picture ring.

### Busy scenes

In fast action almost every pixel changes from picture to picture. Converting
such a picture takes 300,000 to 430,000 cycles, by how many of its blocks need
clamping, which leaves about 700,000 to 820,000 of its period
for decoding, too few to transform-code its detail. The encoder has two answers:

- **Coarse pictures.** A picture that does not fit the time in hand is coded
  with the coarse step, and with a rising charge for decoder work until it
  fits.
- **Pattern blocks.** A 16x16 block may be copied from a dictionary of
  brightness patterns. An 8x8 part takes about 290 cycles as one pattern and
  325 as four, against 700 or more for a transform block. The dictionary is
  trained on the busy pictures of these ten movies, so it is small and fits them.

Without pattern blocks, 236 pictures had to repeat the one before them to give
the decoder time.

### Scenes with settings of their own

Two scenes of `op_ds` lost more detail than the rest: Magus on the cliff
(pictures 1556 to 1640) and the rain over the prison bridge (1864 to 2011). Both
are dark and in motion. A scene can have a rate weight of its own, and can name
an area whose errors weigh more. The area matters where the decoder's time runs
out: while the camera climbs to Magus's face, his face comes before the moon,
the hair and the cape.

`op_ds` therefore uses step 14 for easy and busy pictures alike, rate weight
0.05 in the two scenes and 0.32 elsewhere, and a gain of 6 on the face in
pictures 1608 to 1632. Luma PSNR of the decoded pictures against the scaled
source, over all pictures of each part:

| Part of `op_ds` | Usual settings, dB | Its own settings, dB |
| --- | ---: | ---: |
| Magus on the cliff | 37.46 | 39.78 |
| His face in the close-up | 34.84 | 39.45 |
| Rain over the bridge | 33.66 | 37.06 |
| Everything else | 33.25 | 33.68 |
| Movie bytes | 3,890,900 | 4,602,392 |

The rate weights were chosen for size. With 0.22 outside the two scenes the
movie takes 5,144,220 bytes and the rest reaches 34.52 dB.

### Fitting the format to the set

The encoder and player were changed together in four places. Both columns are
measured on what the cartridge shows, against the same sources, with every
sixth picture counted:

| Movie | Screen, before | after | Smoothed screen, before | after | Hardest pictures, before | after | Movie bytes |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `op_ds` | 31.0 | 31.4 | 34.55 | 35.28 | 32.03 | 32.44 | -3% |
| `m1_ds` | 31.9 | 32.7 | 34.94 | 36.63 | 32.04 | 34.00 | 0% |
| `m2_ds` | 31.9 | 32.1 | 35.77 | 36.37 | 33.68 | 34.36 | -3% |
| `m3_ds` | 30.9 | 31.7 | 34.92 | 36.35 | 33.17 | 34.62 | 0% |
| `m4_ds` | 34.1 | 34.1 | 38.26 | 38.66 | 36.67 | 37.26 | -14% |
| `m5_ds` | 31.9 | 32.4 | 34.94 | 36.15 | 33.23 | 34.40 | 0% |
| `m6_ds` | 32.3 | 32.9 | 36.04 | 37.19 | 34.19 | 36.25 | 0% |
| `m7_ds` | 31.7 | 32.3 | 35.50 | 36.86 | 33.18 | 34.34 | +1% |
| `enosp1_ds` | 31.1 | 31.7 | 34.36 | 35.32 | 31.52 | 32.59 | -6% |
| `enosp2_ds` | 33.9 | 33.7 | 37.30 | 37.50 | 35.16 | 35.29 | -12% |

*Screen* is the mean over the pictures. The *smoothed* columns blur both
pictures over three pixels, as the eye does with the player's dither, and pool
the error of the whole movie. *Hardest pictures* is the level that a tenth of
the pictures stay below. The load is within two points of the former player's or below it.

- **Inherited weight.** A first pass records what each block is copied from.
  Errors in blocks that many later pictures inherit then count for more, as in
  x264's macroblock tree.
- **Three references.** A block may be moved from any of the last three pictures,
  which the ring holds anyway. What a figure uncovers was often in view just before.
- **More candidates.** The closest match is not always the cheapest to code, so
  the encoder also codes the other starting vectors in full and compares.
- **Added colours.** The converter adds packed colours instead of looking each
  pixel up, which frees a third of its time for decoding.

The first three gave 0.5 to 0.9 dB at equal bytes on the four movies tried, and
the rest comes from the faster conversion and the smaller sound.

Other measurements on the format:

- **Colour scale.** The table has 32 steps each for Co and Cg. Spacing them by
  the cube root of how often a colour occurs, and giving each step the mean of
  its colours, raises an uncompressed picture from 38.3 to about 43 dB smoothed.
  It costs the player nothing. A 256 KiB table adds 0.4 dB, a 512 KiB one 0.7.
- **Chroma weight.** Charging chroma errors like luma errors is worth 1.5 to 2 dB
  smoothed over a quarter of that charge, for 6% more bytes.
- **Steps.** At equal bytes, steps 18 and 27 with a lower rate weight are 0.1
  to 0.2 dB better than 14 and 22.
- **Size.** Rate weight 0.16 at steps 14 and 22 gives 0.4 to 0.9 dB more on
  the screen, but its movies take 16,386,240 bytes and overrun the cartridge.

These gained nothing: smaller steps in the search for a picture that fits
(0.01 dB), dithered chroma (worse), sharing footage between movies (none
of it repeats), quarter-pixel motion and averaged references (0.1 dB at most),
a deblocking filter, a second step chosen per block, and arithmetic coding (the
Huffman codes are within 1.5% of their ideal).

The measurements come from mGBA with the cartridge waitstates the game uses.
The player has not been run on hardware.

## Format

A file starts with `MovieHeader` (`src/movie/movie_decode.h`), then four canonical
Huffman code lists, the pictures and the sound. Pictures are 16-bit words read
from the top bit. Each begins with a word: its length in words, plus 0x8000
when it uses the coarse step.

- **Picture.** 240x144 luma, 134 rows of it shown, with half-resolution Co and
  Cg. Values stop at 247 to leave room for the player's dither. Chroma follows
  the curves of `data/movie-colours.json`.
- **Blocks.** 16x16 blocks are skipped, moved, moved in four 8x8 parts,
  predicted from their own picture, or copied from the pattern dictionary. Motion
  is in half pixels. Skipped blocks and 8x8 parts are moved from the previous
  picture; a whole moved block says in one or two bits which of the last three it
  comes from.
- **Clamping.** The lowest bit of a block's mode says whether any of its pixels
  would leave the 32 levels when its colour is added. A block that repeats the
  previous picture keeps that picture's bit.
- **Patterns.** Luma and chroma have 2,048 patterns of 4x4 pixels and 512 of
  8x8 each, 131,072 bytes together. A 16-bit code is a pattern number and a
  base value to add. The codes lie at the end of a picture and are read
  backwards, so they need no bit reading.
- **Residual.** An 8x8 integer transform with two step sizes for the movie.
  The decoder does the rows first and then two columns at once in packed
  lanes; the encoder checks that no sum leaves its lane.
  Run, level and last-coefficient tokens use codes of at most 11 bits, so one
  table lookup reads a token.
- **Sound.** Mono at 15,768 Hz: 264 samples a VBlank and 1,056 a picture. Sound
  and pictures count the same VBlanks. Four earlier samples predict the next one,
  with weights that follow the signs of what was left over, as in the QOA format.
  Twenty samples share one of 16 scales and take three bits each, 3.2 bits a
  sample with the scale. The encoder keeps the best eight codings of the sound so
  far while it chooses the scales.

The movies' sound is the one place where the project stores audio more coarsely
than it could. It is recorded film sound, stored once and only for the Theater; the
game's samples and sequences stay as they are. On `op_ds` it measures 23.9 dB
against 23.6 dB for the 4-bit ADPCM it replaces, 993,800 bytes smaller over the ten
movies, and it decodes in about 10,250 cycles a VBlank as before.

The encoder simulates the player's clock: its cycle table is fitted to the
cartridge's own counters, and it repeats a picture with a higher work weight
until the picture ring stays ahead. The first picture is the only one coded
without a reference, so a movie plays from its start only.

## Player

- Four decoded pictures wait in EWRAM. Each block counts how many pictures it
  has been unchanged, so neither the decoder nor the converter repeats a block
  its target already holds.
- The converter adds a colour's red, green and blue offsets to two pixels'
  levels at a time, from a 4 KiB table in IWRAM. Blocks marked for clamping go
  through a 128 KiB table of the same sums, clamped, which costs 3,473 cycles a
  block instead of 2,247. A full picture without them takes 298,922 cycles. The
  converter either starts at VBlank and stays ahead of the LCD, or follows the
  LCD down the screen. The longest conversion took 432,706 cycles, waits included.
- A dither of four levels in luma and a checkerboard in the offsets show shades
  between the 32 levels of a channel.
- VBlank only advances the clock and restarts the sound DMA. Sound is decoded
  after the conversion, three blocks ahead. The ring is ten blocks, a whole number
  of slices and of the FIFO's 16-byte transfers; any other length would slip at
  each lap. The DMA reads 16 bytes past the
  last block once, as the empty FIFO fills, so silence follows it there.

| Memory | Bytes |
| --- | ---: |
| EWRAM | 225,852 (208,000 of it the four pictures, 9,600 a test trace) |
| IWRAM | 29,260 of the 30,720 that `gba.ld` allows, stack excluded |
| VRAM | the mode 3 bitmap |
| ROM, once for all movies | 262,144 of tables (131,072 each the clamped colours and the patterns) and the IWRAM copy |

## Memory in the game

A movie needs nearly all working RAM, so nothing of the game is kept while one
plays. Title Extras is the place for that: no game is in progress there.

- `gba.ld` lays `.movie_fast` over all of the game's IWRAM and `.movie_ram`
  over its EWRAM. Both are overlays, so the game loses no RAM to them. Data of
  the player must be marked `MOVIE_FAST_DATA` or `MOVIE_RAM`
  (`src/movie/movie_memory.h`); anything else would share an address with a picture.
- `movie_play` (`src/movie/movie_player.c`) stops the game's interrupts, DMA and
  sound, copies its code to IWRAM and takes the hardware over. It calls nothing
  in the game, whose IWRAM routines, `memcpy` among them, are gone.
- `theater_play` (`src/movie/theater.c`) first writes a small checked record to
  `.restart_record`, which neither a movie nor startup touches: the file, the
  row and the music heard at the title. After the movie it restarts
  the cartridge through `platform_restart`, and `main` opens the Theater page
  from the record instead of the health page and title.
