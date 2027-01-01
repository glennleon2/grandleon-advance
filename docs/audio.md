# Music

The cartridge plays Chrono Trigger's original song sequences on native GBA code, voiced by the original Chrono Trigger instrument samples, converted to 8-bit. No SPC700, S-DSP emulator or streamed recording is involved.

## Pipeline

| Stage | Where | What it does |
| --- | --- | --- |
| Extraction | `tools/extract_music.py` | Reads the 83 original song sequences, percussion tables, instrument tuning and envelopes, driver note-length/semitone tables, and the 512 scene→song records from the verified USA ROM. Every instrument keeps its CT sample; `data/music-instrument-map.json` names each and marks unpitched percussion. Loops are stored as the S-DSP plays them (see BRR loops). Each wave also gets low-passed copies at 1/2, 1/4 and 1/8 rate (see Mixer), and fast noise clocks get band-limited tables (see Noise). It then writes `build/generated/music.c/.h` and `music-manifest.json` (ignored by Git). |
| Sequencer | `src/audio/audio.c` | Interprets the original bytecode at the original 190.5 Hz tick: tempo accumulator, note lengths, look-ahead ties and slurs, loops and conditional jumps, volume/pan/pitch slides, vibrato, tremolo, pan sweep, percussion mode, noise and fades. Semantics follow BelthasarProject's reverse-engineered driver (`src/sound/driver.c`, `disasm/notes/audio_*.md` at commit `9dcdf62`, MIT). Those sources were read as reference, not vendored. |
| Voices | `src/audio/audio.c` | The original pitch word, including vibrato and slides, is converted to a playback step with one multiply. Every note follows the original S-DSP ADSR: the instrument's default plus the song's `DD`–`E1` changes. |
| Mixer | `src/audio/audio_mix.s`, `src/core/irq.s` | VBlank interrupt, on the system stack: start DMA on the frame mixed last time, apply queued commands, mix the next 224 samples. Output is 8-bit stereo DirectSound A (left) / B (right) at 13,379 Hz, timer 0, exactly 224 samples per frame. Melodic voices and tuned drums (kicks, toms, cowbell, wood block) are linearly interpolated; snares, hats, cymbals and claps are not (see Clicks and drum interpolation). A voice read faster than 1.4 source samples per output sample would fold everything above the GBA's 6.7 kHz Nyquist back into the output (the S-DSP runs at 32 kHz), so each key-on picks the wave copy at 1/2, 1/4 or 1/8 rate (47-tap Blackman low-pass, loops filtered as periodic signals) that keeps the step within 1.4. Noise and the swept pulse stay single-rate. Waves are stored paired (next × 256 + sample), so one aligned ROM read gives both neighbours. Output gain is fixed at 2× for every song, so the level never ramps or jumps; the 8-bit conversion rounds to nearest (flooring offset every sound by half a step, a thump that followed the envelope of quiet effects). Samples beyond ±96 go through a soft curve to at most ±127; in Battle 1 that touches 14 samples in 25 s. Echo arithmetic rounds toward zero, so tails decay to true digital silence when a song ends. |
| Echo | `src/audio/audio.c`, `src/audio/audio_mix.s` | The S-DSP echo as the songs program it: per-track send (`D4`/`D5`), delay from the song record (EDL × 16 ms), feedback (`F7`), wet level (`F2`/`F3`) with slides, and output at EVOL/$40 against the dry mix at MVOL $40. FIR set 0 (75 of 82 uses) is exact: its one tap, C0 = 127, sits on the oldest of the S-DSP's eight samples, so the echo returns 7 SNES samples (0.22 ms) after the EDL delay, here 3 output samples. Sets 1–3 are one-pole approximations: low-pass for set 1, DC-free for sets 2 and 3. When a song stops, another starts or the music pauses, the echo already in the line plays back once under a 100 ms fade without feedback instead of ringing on ([DIV-004](source-divergences.md#div-004-the-echo-fades-out-when-a-song-stops-changes-or-pauses)). |

Song selection follows the original game:

- **Field scene load** (original `C0/1B53`): fade to full volume, then play the scene record's song unless its high bit says keep the current one. The song becomes the one in `$29AE`, as `EA`'s does (`C0/3C36`).
- **Overworld load:** no song. The era's object script plays its own a few frames later (op `3D` or `C2:2F0F`), and the script branches of Arris Dome's recordings (`7F:01F0` bits 4 and 5) play none, so effect `$A1` sounds on under them.
- **Arris Dome's songs.** The information center (scene 218) keeps the robot room's hum, song `$2D`, until its search stops it with song 0. The scene after the Day of Lavos plays `$18` and sets `7F:01ED`, so that song carries on in the dome's other rooms until Doan's scene stops it (scene 214, song 0). The hall's exits to the overworld clear the flag.
- **Held song.** While `7F:01ED` is set, a load, field or overworld (`C2/2F10`), repeats the song in `$29AE` at the present volume and leaves the scene record's alone. The attract demo keeps song `$18` through all its rooms this way (`enter_music()`). Continuing a file first sets the music to full volume, because the title's exit (`$81 $40 $00`) is still fading it.
- **Return from a cutscene sequence:** `restore_field()` drops the requests of the New Game bedroom, which `world_init()` enters first.
- **Event opcodes:** `EA` plays a song, `EB` fades, `EC` passes a raw sound command. `ED` waits for the native music fade count to reach zero; `EE` waits for its active music voices to finish. Effects alone do not block `EE`.
- **Repeated requests:** a request for the song already playing is refused, so it continues uninterrupted, as the original driver does.

The overworld uses the scene record. For Truce 1000 AD that matches the measured region song, `$01`.

## Song commands, battle music and pause

Each command below is ported from the original code and was checked against the driver running on SNES9x (see Verification).

| Command | Original | Effect |
| --- | --- | --- |
| `$10` / `$11` | SPC `$0BDB` / `$0BE3` | Start a song from its first track table (`$2004`) or its second (`$2014`). Only `$2F` and `$43` have a different second table. |
| `$14` / `$15` | SPC `$0BD8` / `$0BE0`, `$13A9` | The same, after saving the playing song's whole sequencer state. |
| any start of the saved song | SPC `$13E5`, `$0C1B` | Resumes where it was saved: each track's note gains a tick, held notes key on again, and the music fades in from `$10` by `$0EF0` a fade step, 16 steps. |
| `$F5 nn` | SPC `$0FBE` | `nn` ≠ 0 pauses: every voice's volume is 0, sequence/fade counters hold, new effects are refused and the echo rings out; the port fades the echo instead, as at a stop ([DIV-004](source-divergences.md#div-004-the-echo-fades-out-when-a-song-stops-changes-or-pauses)). `$F5 00` resumes, with held notes sounding again. |

**Battle music**, wired in `src/world/world.c`:

- **Start (`C0:1BAB`).** Plays the battle song `$01FA` with `$14`. `$01FA` is only ever `$45`, written once at `C0:0C58`. The load switches to the battle effect set. With `$2A1F` bit 6, the field song continues and only the set changes.
- **Pause (`CD:3E44`).** `$F5` while the battle is paused. The notes fade over the pause's first sequencer tick (5 ms) and return the same way. Nothing goes to the echo line meanwhile: what the last notes sent used to come back once at full level about 70 ms after the silence.
- **A new song (`$0BE6`).** Every voice is silenced at once. `join_begin` measures the jump this leaves in the output, and `join_slice` adds it to the first 64 samples as a line down to zero. The song itself starts on the same sample as before.
- **Fanfare (`CD:03EE`).** With `$2A21` bit 0, or bit 4 after a loss, the music fades (`$81 $10 $00`, `CD:039E`) and song `$3A` follows (`CD:0D62`). After a win with bit 0 it comes `$80` frames later (`CD:0DB1`).
- **Defeat (`C0:1C90`).** A loss without `$2A1F` bit 5 plays the game-over song `$26` with `$14`.
- **Exit (`C0:1BE6`).** Back to the field set; unless bit 6, silence, the room's song (`$29AE`) resumed with `$11` where `$14` saved it, faded in over `$40` steps, and both effect groups to full.

The fanfare's wait for the fade uses a fixed 35 frames (16 fade steps) instead of polling the driver's port.

## Sound effects

Both original effect sets are extracted unchanged: set A (field, 188 effects) and set B (battle, 203 effects), each the driver's 6 KB `$2F00` image. An effect runs the same sequence bytecode as music on one or two effect tracks, with the original driver's rules:

- **Menu sounds.** Every menu plays the original's cursor, confirm, refusal, trade and save sounds ([field-menus.md](field-menus.md#sounds)).
- **Voices.** Command `$18` plays an effect on voices 7–6 and `$19` on voices 5–4, the command carrying the effect id and its pan. An effect borrows its voices from the music, which stays silent there until its next note after the effect ends. A new song stops effects in progress, as `$0BE6` keys off all voices.
- **Defaults and events.** Effect tracks start at volume `$46`, octave `$48` and instrument 2. They ignore pan events, use the vibrato byte as a depth-scale index, keep no loop counters, have their own noise clock, and can continue in another effect's track (`E9`/`EA`).
- **Timing and level.** Effects step on their own accumulator, `$81` a tick, independent of the song tempo. Their volume uses the effect fades (`$82` voices 7–6, `$83` voices 5–4) instead of the song's volume and expression. Command `$89` bends voices 7–6.
- **Selection.** Event opcode `E8 nn` plays effect `nn` centred, and `audio_sfx()` does the same for game code. Command `$70` with a nonzero byte selects the battle set, `$F2` stops a group, and `$F0` stops everything.

Effects use the driver's built-in samples (0–8), the pulse wave and, in some field effects, the current song's instruments, as on the SNES.

The pulse wave (sample `$10`) is three BRR blocks of nibble 7, a constant level, and the driver changes it every tick (`$0B5C`). One nibble of its first two loop blocks flips between 7 and 0, the position walking `$D8` = 2..`$23` and wrapping to 3, so the pulse's width rises and falls over 62 ticks. The port keeps that wave in RAM (`ct_music_pulse_pcm`) and flips the same samples each tick. Without it, the 28 effects that use the pulse played only a DC level; with it, their pitches match the SNES (field `$01` 122 Hz, battle `$AA` 540 Hz). As on the SNES, the width an effect starts with depends on the time since boot.

## Noise

The S-DSP has one noise generator for all voices: a 15-bit LFSR stepped every `period[clock]` samples at 32 kHz (the ADSR rate table; `CF` sets the clock) and output shifted left as int16. The newest bit is the sign and older bits follow at halving weights, so the noise is high-pass: no DC, most energy near half the clock.

- **Slow clocks** (below 4 kHz) step that LFSR table at the exact rate, 32000 / period.
- **Fast clocks** (4 kHz to 32 kHz) play band-limited tables instead. Stepping the table at 13.4 kHz folds everything above 6.7 kHz back down, and at these clocks that is most of the energy: under 250 Hz, +6 dB at 8 kHz, +14 dB at 16 kHz and +29 dB at 32 kHz over the original. That turned the canyon bush rustle before the first Blue Imps (field effect `$84`, 16 kHz noise) into static. The extractor resamples the 32 kHz noise once per fast clock as a periodic signal (FFT, raised-cosine edge 6.2–6.6 kHz): a whole LFSR period at 16 and 32 kHz, 32,768 samples (2.4 s) at the others. In the model every band from 0 to 6.5 kHz lands within 0.5 dB of the original. The seven tables take 410 KB of ROM.
- **Phase.** A noise voice joins at the time since boot (`seq.ticks`), so noise voices keyed at different moments stay in step, as they do on the shared S-DSP generator. A `CF` change on a held note switches its table.

## BRR loops

A BRR block's filter (1–3) predicts from the two previous samples, and the S-DSP keeps those across a loop jump. A loop that uses filters therefore decodes differently on each pass until the filter state at the loop start repeats. Decoding the loop once and repeating it, as the extractor used to, plays the wrong waveform. `brr_unroll` keeps decoding passes until the state recurs and stores the lead-in plus one whole cycle, with the loop at the cycle start:

- **Driver samples** 2, 3, 4, 6, 7 and 8 take 5–74 lead-in passes and cycle every 3–91 passes. Sample 6 (the second track of the canyon rustle) played at 5× its true fundamental, 1,231 Hz against the original's 246.6 Hz, with the wrong DC. Sample 4 (under the ambient songs) now loops over 2,528 samples instead of 32.
- **Instruments** `$12`–`$3A`, 28 of the 62, change after their first pass. Most then repeat exactly, so they gain one extra pass; `$16 $1C $24 $34 $37 $38` cycle over 2–8 passes.

The S-DSP reads a sample's high notes without a filter, which folds what lies above half its
rate back down. For driver sample 7, a hiss, that is most of the sound of song `$43`: with the
filtered copies it was a few loud tones. `folded_copy()` in `tools/extract_music.py` renders its
two lowest copies as the S-DSP plays them. The 20 strongest lines from 300 Hz to 6 kHz then hold
13 % of the energy instead of 25 % (9 % on the SNES). The copies of the other driver samples stay
filtered; the canyon's rustle uses sample 6.

Six effects also play sample 7: `$78` of the field set, and `$5F`, `$60`, `$84`, `$AC` and `$BB` of
the battle set. With the filtered copies they lost 5 to 11 dB from 2.5 kHz up. `$84`, `$AC` and
`$BB` were 6 dB too quiet as a whole. The folded copies halve that loss or better in most of them;
below 1.6 kHz the three are now 2 to 6 dB louder than on the SNES.

The swept pulse (`$10`) is unchanged. The waves take 1.4 MB of ROM in all, including the rate copies that are played (see [Sample voicing](#sample-voicing)).

## Pitch modulation

`D2` turns on S-DSP pitch modulation for a track's voice and `D3` turns it off (driver `$1A98`/`$1AB5`). Per sample, the voice's step becomes step × (1 + out/32768), where out is the previous voice's output after its envelope and before its volume, as on the S-DSP (`PMON`, `OUTX`).

- **Rules.** Voice 0 is never modulated. Effects ignore `D2` on voices 6 and 4, so an effect's second track (voice 7 or 5) is the one bent by its first. While an effect owns a voice, the effect's flag applies there instead of the song's. A modulating voice still counts when its volume is zero.
- **Use in the original data.** 188 effect tracks use it (113 in the field set, 75 in the battle set), and so do 18 songs: `$05 $11 $19 $1A $22 $28 $32 $34 $35 $37 $3A $41 $43 $47 $4A $4B $4C $52`.
- **Limits.** The S-DSP decodes at most four source samples per output sample, so a bent step never passes 4.0 of the original rate (`step_max`), and a voice playing noise ignores pitch and modulation. Without the cap, song `$3A` swept a voice at 3.7 up to 7.4 and stood 12 dB above the original over 5 kHz; with it, 3 dB. The cap costs 1,500 to 3,100 cycles a frame in songs that use modulation and 32 bytes of IWRAM.
- **Mixing.** Modulated voices and their modulators use assembly loops with a per-sample step (`audio_mix_mod_run`, interpolated or nearest-sample). All other voices keep the plain loops. A modulator is mixed in full even at zero volume, since the next voice needs its output.
- **Checked.** The assembly loops give bit-identical output to a reference C loop on effects `$41`/`$64` and songs `$05`/`$1A`/`$52`, and the effect batches compare every modulated effect against the SNES (Verification). The ambient songs that combine modulation with noise still differ (Not implemented yet).
- **Cost** (median per VBlank, modulation off → on): `$05` 96.8k → 100.2k, `$52` 116.2k → 120.2k, `$1A` 91.7k → 107.5k. `$1A` chains five percussion voices that were cheaper as plain nearest-sample or silent voices.

## Instrument map

All 62 instruments play their original CT samples. `data/music-instrument-map.json` records each one's role (inferred from timbre, register and the songs that use it, with a confidence) and marks the 9 hiss-like percussion instruments, which play without interpolation. The FE8 soundfont experiment was removed.

## Auditioning

```powershell
python tools/checks/audio_capture.py --song 0x1E --seconds 30
```

This boots the real cartridge in mGBA, requests the song through the audio debug mailbox, and copies the DMA buffer at every VBlank, by breaking on the audio interrupt rather than the game loop, into `build/audio/song-1E.wav`. The WAV is exactly what the GBA outputs. Song ids are the original ones; `--song` omitted records whatever the game itself plays.

A sound-test request owns the music until reset: the game's own requests, such as the title intro's, are ignored meanwhile. `--sfx 0x41@0.5` adds an effect, `--battle` uses the battle set.

**The original, for comparison.** `python tools/checks/snes_sound_oracle.py --song 0x1E` plays the same song through the game's own sound code on SNES9x (`--command 18,41,80@0.5` sends any raw command). The verified ROM is patched in memory only: the reset stub jumps to a 70-byte loop in unused ROM (`CD:FA00`) that runs the driver upload `C7:0000` and hands mailbox commands to `C7:0004`. Output goes to `build/audio/snes/`.

**Both at once.** `python tools/checks/song_compare.py --songs all` records every song on both machines and scores timing, notes, spectrum and level; `--effects all --set A|B` does each effect set in one batch (an effect every 3 s, stopped with `$F2` after 2.6 s). Results go to `build/audio/compare/`; `--reuse` keeps existing recordings.

## Verification

- **Song selection.** The mGBA integration replay asserts that the original songs play in the original places: `$1E` downstairs, `$01` on the Truce map, `$06` entering Leene Square. The opening plays `$12` (Leene's Bell), then the bedroom plays `$0F`; Mother's script waits (`EE`) for `$0F` to end before it starts `$1E`, so the house theme begins in the bedroom if Crono is still there, matching the SNES9x oracle's sound mailbox (see [opening coverage](opening-coverage.md#bedroom-wake-up-music-and-cronos-pump)).
- **Real time.** Audio is driven by VBlank rather than the rendering loop. Earlier slow-render tests mixed 4,718 audio frames while presenting 1,941 game frames; those are historical measurements. Current replay reports both counters after each checkpoint, including the optimized bedroom and Fair renderer.
- **Sequencer timing against the SNES.** House theme `$1E` was compared using original samples. Onset envelopes stay aligned with the SNES9x recording across the whole 20 s excerpt (windowed correlation 0.44–0.81, versus a 0.38 null). The only difference is a smooth 0.4% tempo drift. Part of that is snes9x running the APU at the measured hardware rate (32,040 Hz) rather than the nominal 32,000 Hz used here.
- **Every song against the original driver.** All 82 songs, 30 s each on SNES9x (`snes_sound_oracle.py`) and on the cartridge, compared in 5 s windows, each aligned on its own: median envelope correlation 0.87, median chroma correlation 0.995, and a steady +5.8 dB level from the 2× output gain. Three bugs were found this way and fixed: the missing FIR tap delay (Leene's Bell `$12`, chroma −0.21 → 0.86), aliasing of samples played above their native rate (mip levels: `$21` 0.56 → 0.93, `$32` 0.29 → 0.97), and the pulse sweep (below). Two more came later, the noise aliasing and the BRR loops (see Noise and BRR loops). Measured again with the same windows (October 27), the median chroma stays 0.996, and the songs built on noise and driver samples moved most: `$19` 0.63 → 0.88, `$1A` 0.49 → 0.79, `$22` 0.66 → 0.96, `$47` 0.47 → 0.83, `$4C` 0.62 → 0.83, `$35` 0.90 → 1.00. `$43` is a hiss drone with more than half its original energy above 6.5 kHz, out of the GBA's reach. Its pitch-class profile is nearly flat, so chroma means little there (0.95 → 0.20); its spectrum correlation below 4 kHz rose from −0.07 to 0.31, with the original's peaks (571, 865 Hz) instead of 5–6 kHz ones. The median mixing cost stayed at 81k cycles a VBlank.
- **Every effect against the original driver.** Both sets, all 384 effects, one batch per set on each machine, compared per 3 s slot: in the field set 175 of 179 audible effects keep an envelope correlation of at least 0.7 and 172 keep their spectral centroid within 0.7–1.4× of the SNES's (median ratio 1.00); in the battle set 199 of 200 and 200 of 200 (median 0.99). Five effects are silent on both (field `$45 $7E $E2 $F4`, battle `$FE`). The field outliers `$4A $57 $71 $7C $A7 $B9 $E3` sound brighter on the GBA; field effects can borrow the current song's instruments, and these batches play over no song. Pitch modulation and the pulse sweep are covered by these batches. After the noise tables and BRR loops, the long-term spectrum correlation's median rose from 0.78 to 0.86 in the field set and from 0.81 to 0.84 in the battle set, and effects below 0.7 fell from 76 to 59 and from 70 to 61. Effects that only use noise moved most (median +0.10 and +0.08; 50 better by more than 0.05, 1 worse). The few that dropped (field `$66 $6C $AD`, battle `$45 $54`) bend a pitch by noise, so their spectrum depends on the noise phase, which differs between the machines; that group as a whole rose (29 better, 4 worse). The canyon rustle `$84` keeps its envelope (0.99) and now has the original's band balance (under 250 Hz 3.2% against 3.8%, 1–2 kHz 15.8% against 15.0%; centroid 3,194 Hz against 3,354 Hz, previously 3,642 Hz).
- **Save, resume and pause against the original.** Song `$1E`, then `$14 $45` after 8 s, then the original battle exit after 16 s: the SNES resumes the house theme 9.8 s into the song, the cartridge 10.5 s; the 0.6 s gap is the SNES's song upload, which the GBA does not need. Pause (`$F5`) silences the voices, lets the echo ring out at the same rate (feedback `$41`, 208 ms) and brings held notes back at once on resume, on both machines. That comparison predates DIV-004: the port now fades the echo at a pause, and resume is unchanged.
- **Echo fade at song changes (DIV-004).** The same sound-test script (song `$06`; `$10 $00` with effect `$8E`, the Marle collision; `$12`; `$06`; `$14 $45`; `$10 $06`; `$F0`) was recorded from mGBA's own audio output on the cartridge before and after the change. Up to the first command the two are sample-identical. Fair theme to song `$00` (both delay 5): the old echo rang for 0.85 s, and now the output is silent 0.35 s after the bump. `$F0` on the Fair theme: the old tail decayed over 0.85 s, now over 80 ms (one delay). Battle start and end (`$45` uses delay 4) are unchanged in 50 ms envelopes apart from the 20 ms fade at the delay switch. The peak VBlank cost on the Fair route stayed at 101k cycles; the fade's per-frame control runs from the cartridge, and IWRAM use fell by 32 bytes.
- **Battle music in the game.** `python tools/checks/battle_music_test.py` loads the `gato` checkpoint through the developer menu: the battle plays `$45` with the field song saved, Start pauses and resumes, and after the win the saved song resumes (`saved` back to none).
- **Levels (CT samples, fixed 2× gain).**
  - **Peaks:** 86 / 75 / 108 of 127 for the house, Fair and battle themes (RMS 16.3 / 11.7 / 15.5 steps); 14 soft-curved samples in Battle 1.
  - **Steady start:** the first 2 s of each song hold a steady level on both channels.
  - **Clean ending:** after Morning Sunlight ends, the output is exact digital silence.
  - **Two bugs fixed:** an earlier echo-line clear used DMA from the interrupt and could pick up a junk value, which gave a left-ear flutter at song start; floor rounding left a −1 echo limit cycle humming after songs ended.

## Clicks and drum interpolation

The S-DSP steps an envelope within a tick: a release falls by 8 of 2,047 per
32 kHz sample, 8 ms from full level. One gain per 5.25 ms tick turned a
release into two jumps, a click at the end of notes. When an envelope moves by
more than 192 of 2,047 in a tick, `mix_voice_ramp` (`src/audio/audio.c`, ROM) mixes
the voice in 8-sample chunks along the line between the two levels, and a
released voice stays active until that line reaches zero. An attack at rate 31
still starts at full level, as on the S-DSP.

Tuned drums play at 0.6 to 1.2 source samples per output sample. Read without
interpolation they gained images of their harmonics above 5 kHz, so these ten
instruments are stored paired and interpolated: `$02 $05 $0A`-`$10 $3B`,
except the melodic `$09`. Hats, cymbals and most snares stay nearest-sample;
interpolating them all costs another 103 KB and dulls Battle 1 by 2 to 3 dB
above 4 kHz.

The snare `$06` is interpolated as well. `$0E` Robo's Theme plays it at 0.75 samples and, once
a bar, at 1.34 of the half-rate copy, and both hits popped. The loud hits of 30 s, against
the SNES driver ("step" is the largest jump between two samples, GBA / SNES):

| Song | 3.2-4.2 kHz before | After | 4.2-5.2 kHz before | After | 5.2-6.6 kHz before | After | Step before | After |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `$0E` hit at 0.75 | +1.7 dB | +0.1 dB | +1.6 dB | -1.1 dB | +5.7 dB | +0.2 dB | 40 / 31 | 35 / 31 |
| `$0E` hit at 1.34 | +0.2 dB | 0.0 dB | +0.3 dB | -1.0 dB | +2.6 dB | -0.8 dB | 58 / 38 | 30 / 38 |
| `$45` Battle 1 | -0.5 dB | -0.4 dB | -4.2 dB | -3.8 dB | -2.5 dB | -2.4 dB | 42 / 56 | 45 / 56 |

Bursts above 5 kHz that the SNES does not have, in 20 s of each song (more than
2.5 times both the local median and the SNES driver's level):

| Song | Before | After | Peak mixing cycles before | After |
| --- | ---: | ---: | ---: | ---: |
| `$1E` house theme | 3 | 0 | 91,917 | 93,336 |
| `$02` | 34 | 1 | 87,423 | 90,822 |
| `$06` Leene Square | 5 | 2 | 106,702 | 115,083 |
| `$13` | 14 | 10 | 103,945 | 118,990 |
| `$0A` | 19 | 16 | 94,037 | 100,201 |
| `$45` Battle 1 | 0 | 0 | 88,900 | 100,764 |

The median rises by about 1,000 to 2,500 cycles. IWRAM falls by 136 bytes and
the cartridge grows by 83,168 bytes.

A drum read much slower than one sample per output sample gains an image of its whole band,
a hiss above half the sample's rate. Two hi-hats, `$07` and `$27`, also have an interpolated
copy, which `note_zone()` picks at 0.65 samples and below (`smooth_when_low` in
`data/music-instrument-map.json`). Above 4.2 kHz, against the SNES driver:

| Song | 4.2-5.2 kHz before | After | 5.2-6.5 kHz before | After |
| --- | ---: | ---: | ---: | ---: |
| `$0E` Robo's Theme | +0.7 dB | 0.0 dB | +1.7 dB | +1.2 dB |
| `$3B` | -0.5 dB | -0.8 dB | +3.2 dB | +1.3 dB |

The snare `$25` stays nearest-sample. Interpolated, it adds 1,100 to 3,000 cycles to the median
peak of a tech under the boss songs `$39` and `$4E`, and 32 late pictures to the 362 of 232 techs
in the lab with those songs forced.

The tambourine `$04` stays as it was: song `$19` plays it at 0.16, where the S-DSP's own
images are part of the sound. In `$0C` Guardia Castle no band is more than 1 dB above the SNES;
what is left there is the rounding of the 8-bit output.

## Changes to single songs

`data/music-song-changes.json` lists deliberate changes, applied by `tools/extract_music.py`.
The one entry is the wind and water under `$2F`, Creeping through the Sewers
([DIV-045](source-divergences.md#div-045-the-sewer-songs-water-is-softer-and-without-its-ticks)):

- **The ticks.** The loop of instrument `$39` holds short bursts, up to twice the level of the
  noise around them, that come back every half second as a crackle. `steady_loop()` limits each
  frequency band to 1.25 times its middle level; the noise between the bursts keeps its level.
- **The entry.** The two tracks rise from volume 5, where the 8-bit output has one step or none.
  They now enter at two thirds of their final volume.
- **The level.** The final volumes are 65 % of the original's.

The song has its own copy of the instrument; `$21`, which uses it too, is unchanged. Together
with the hi-hats this costs 37,496 bytes of the cartridge. Moving the choice of a note's zone to
the cartridge frees 72 bytes of IWRAM and raises the peak of tick and mixing by at most 1,570
cycles (songs `$0C $0E $2F $3B $45`, 45 s each); the median moves by less than 90.

## Quiet passages

One step of the 8-bit output is large beside a faint note. The title is the clearest case:
the melody that enters over the pendulum's third stroke is one to three steps high, so it
switched on and off, and the last echoes of a stroke turned into crackle and then silence.
On the SNES both fade smoothly.

A song that starts out of silence begins at half the hardware volume (`SOUNDCNT_H`) with
samples of twice the level, which halves the step. `audio_finish_run` shifts the
accumulator by 6 bits instead of 7. The first slice with a sample past the linear range
(48 of the full steps) is finished again at full volume, what its page held before is
halved, and the song stays at full volume from there on (`opening_ends()`). A volume
belongs to a page, and `audio_vblank()` sets the register as the page starts.

Spectral error against the SNES at the title, relative to the signal:

| Part | Full volume | Half volume |
| --- | ---: | ---: |
| First stroke | -15.8 dB | -16.4 dB |
| Its echoes, 0.45 to 0.8 s | -4.6 dB | -6.9 dB |
| Third stroke's echoes, melody enters | -2.5 dB | -4.5 dB |

Later in a song the same mode returns after three pages in a row within 16 steps, or 60
within 32, and ends only at the limit. Each change of the register is heard in a steady
sound: song `$41` changed 21 times in 20 seconds while a page above 16 steps ended the mode,
and changes twice now. As the register
changes, the FIFO holds 21 samples of the page before and one more is playing.
`rescale_page_end()` scales those for the page that follows, and the change waits for a page
where the sample that is playing is within two units of zero. Energy between 2.5 and
6.3 kHz, relative to the level, in 50 ms windows of the first 25 seconds of `$3E`, At the End of Time
(one step is 192 of 32,768):

| Level of the window | Opening only | Every quiet passage |
| --- | ---: | ---: |
| 20 to 60 | -6.9 dB | -10.4 dB |
| 60 to 120 | -9.7 dB | -12.1 dB |
| 120 to 250 | -12.5 dB | -17.0 dB |
| 250 to 500 | -18.3 dB | -22.8 dB |

With the page end counted, tick and mixing take a median of 86,258 cycles instead of 84,152 in that song and 75,225
instead of 74,767 in `$45`, Battle; the 99th percentiles rise by less than 700. Error feedback
in the rounding was tried and left out: it raises the noise by 3 dB in the audible band.

Over all 83 songs at their opening, every page equals the page at full volume to within its rounding, and
21 songs hold this level for the 8 seconds measured. The cost is about 610 cycles a page,
and some 9,000 once in the page that ends it. IWRAM use is unchanged: the loop that
steps a DS song through a page moved to the cartridge.

## Sample voicing

The S-DSP reads every sample through a four-point Gaussian kernel: 4 dB down at
a quarter of the sample's rate and 17 dB at half. The mixer's linear read falls
8 dB at half the rate and its nearest read 4 dB, so near-native samples came out
too bright, while the 1/2 to 1/8 rate copies, whose half rate is much lower,
came out too dull. `voicing_taps` (`tools/extract_music.py`) filters each
stored copy by the ratio of the two responses, with at most 4 dB of boost, so
the tone matches at no run-time cost. Copies are filtered from the 16-bit
samples and each is scaled to the full 8-bit range with its own zone volume.
Noise and the swept pulse are not filtered. Wave sizes are unchanged.

The copy is chosen so that the step stays within 1.4 samples (`MIP_STEP_MAX`)
instead of 1.25: between those steps the slower copy added images of its own
top octave, audible on the celesta arpeggio of song `$01`.

Only the rate copies that something plays are stored. `tools/checks/sample_copies.py` plays
every song and sound effect in the native mixer, records the copy chosen for each
note, and writes `data/music-sample-copies.json`; the extractor leaves the other copies
out. A sound effect can be played at one to three times its pitch, so every copy between the
lowest and highest one recorded is kept as well. This removes 410,814 of 1,860,236 wave
bytes. The copies that remain are the same bytes as before. A key-on counts its level from the
rate of the instrument's first table entry, so where the full-rate copy is left out the
entries start at the finest copy that is stored. `--check` compares the list with a new sweep.

Level against the SNES driver by band, in dB:

| Song | 3.1-4.2 kHz before | After | 4.2-5.2 kHz before | After | 5.2-6.6 kHz before | After |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `$01` | -2.6 | 0.0 | -1.6 | -0.2 | 0.6 | 0.0 |
| `$06` | -1.9 | 0.1 | -5.0 | -1.2 | -6.4 | -1.1 |
| `$13` | -2.1 | -0.2 | -5.9 | -2.3 | -2.3 | 0.1 |
| `$1E` | -2.5 | -0.1 | -2.3 | -0.6 | -2.1 | -0.6 |
| `$10` | -2.6 | -0.2 | -2.9 | 0.0 | -3.0 | -1.1 |
| `$45` | -0.6 | 0.1 | -0.5 | -0.6 | -1.1 | -1.0 |

With each burst aligned to the SNES on its own, song `$01` goes from 15 real
bursts to none and `$0A` from 20 to 1. Over 66 sound effects the median band
error falls from 2.1 to 1.3 dB. In quiet songs (`$08`, `$12`, `$2E`) the level
above 4 kHz stays higher than the original's.

## Cost

The GBA's 32-bit IWRAM serves the ARM mixer, its accumulators, and the two
DirectSound DMA pages per channel. Emerald's reconstructed m4a engine also
copies its mixer into fast RAM. The echo line stays in EWRAM (12.8 KB), and
the paired instrument, mip and noise waves stay in ROM (1.4 MB).
[Tonc ARM timing](https://gbadev.net/tonc/asm.html),
[GBATEK DirectSound](https://mgba-emu.github.io/gbatek/#gba-sound-channel-a-and-b---dma-sound),
[Emerald m4a](https://github.com/pret/pokeemerald/blob/master/src/m4a.c).

The interpolated mixer updates two stereo pairs per loop. Pitch modulation
exchanges one sequencer slice at a time, so its two scratch rows need just
71 samples each. Output rounding uses the fixed gain's power-of-two shift
and carry bit. The pass-through echo keeps the same signed rounding and
saturation with fewer shifts. When the delay is zero, voices mix directly
into the dry buffer. The [foreground banks](performance.md#foreground-iwram-banks)
make space for the audio buffers.

The dry and echo-send accumulators hold one sequencer slice (at most 71
stereo samples, 568 bytes each), not the whole 224-sample frame: after each
slice is mixed, the echo runs over it and it is converted into its place in
the DMA page. EVOL and EFB therefore apply from the tick that sets them, as
S-DSP register writes do, and a delay change waiting on the old echo's fade
still takes effect at the end of the frame. Music Box DS playback is mixed
and converted in the same 71-sample pieces. A slice with no fade pending and
its FIR set goes straight to the IWRAM echo loop; the mixer reads the cycle
timer inline rather than through a cartridge call.

Measured with `tools/checks/audio_capture.py` on songs `$12` (Leene's Bell, strong
feedback), `$1E`, `$0A` and `$45`, `$12` changing to `$1E` mid-song (the
DIV-004 echo fade), and four effects over `$0A` with the battle set: 10 s
each, 133,728 stereo samples, every sample identical to the cartridge from
before the change. IWRAM `.iwram` fell from 22,480 to 20,568 bytes
(-1,912: the two buffers save 2,448, the per-slice calls and inline timer
reads cost 536). The VBlank cost fell slightly in every case:

| Median mGBA cycles per VBlank | Before | After |
| --- | ---: | ---: |
| `$12` | 69,430 | 69,202 |
| `$1E` | 89,628 | 89,403 |
| `$0A` | 54,225 | 54,038 |
| `$45` | 58,924 | 58,726 |
| `$12` to `$1E` | 70,448 | 70,220 |
| Effects over `$0A` | 54,634 | 54,423 |

The two 224-byte DMA pages per channel stay in IWRAM: in EWRAM each byte the
conversion stores costs two more cycles and sound DMA would stall the CPU
on every FIFO refill, about 900 to 1,400 cycles a frame.

| mGBA cycles per VBlank | Before median | After median | Before peak | After peak |
| --- | ---: | ---: | ---: | ---: |
| Median across 82 songs (240 VBlanks per song) | 74,607 | 67,115 | | |
| Battle 1 `$45` (1,500 VBlanks) | 83,296 | 75,479 | 109,567 | 101,566 |
| House theme `$1E` with pause and resume | 88,732 | 80,481 | 146,145 | 116,632 |
| Wind `$1A` with pitch modulation | 108,354 | 101,449 | 169,820 | 141,769 |
| Ambient `$52` with pitch modulation | 120,594 | 110,156 | 146,970 | 119,580 |

The stereo DMA pages matched byte for byte and the soft-clip counts matched
in the before-and-after song captures, including longer runs covering song
save, battle effects, resume and pause. The same comparison matched all 384
effects with populated entries in the USA ROM's two effect tables, using
about 2.6 seconds of playback per effect. The counters measure the emulated
ARM's mixing handler. A complete GBA frame has 280,896 cycles.

### Short loops read fast

An effect voice read about five source samples a step over a short loop (the
battle set's `$68` and `$6A`, Lavos's opening tech in the Ocean Palace) laps
its loop many times in one slice. `mix_voice` used to split the slice at each
lap, and each piece was a call and a software division from the cartridge,
about 190 cycles: those voices cost 67 to 73 cycles a sample against 39 for
the music's. A slice that would lap at least `WRAP_LAPS` (4) times now goes to
`audio_mix_run_wrap` in `src/audio/audio_mix.s`, which steps one sample at a time and
wraps after each step (`pos -= loop` while `pos >= end`), the positions the
split runs read. That version selected the wrapping loop inside the
wave-end branch and called it through `mix_voice_laps`.

Measured on the Ocean Palace Lavos fight (700 VBlanks, in-process mGBA core):

| Mixer cycles per VBlank | Before | After |
| --- | ---: | ---: |
| Voice mixing, median | 65,174 | 65,743 |
| Voice mixing, peak | 91,853 | 80,456 |
| Whole handler over 120,000 | 52 VBlanks | 14 VBlanks |

The median moved by +0.9%: every voice's cost shifted by about 0.5 cycles a
sample with `mix_voice`'s place in the cartridge, the same whether or not the
new path ran. Resident IWRAM `.iwram` grew by 120 bytes (21,064 to 21,184).
Lossless: a check build ran both paths on every slice that takes the new one,
mixing the old into the accumulators and the new into a copy, over 2,500 frames
of each fight: 396 slices in the Lavos fight and 4 in the Magus fight, every
sample and the final position equal. `tools/checks/audio_capture.py` recordings of
`$45` with `$68`/`$6A` six times in 10 s, and of `$12`, `$1E` and `$0A`, are
byte-identical before and after.

### Short driver samples

The notes of a looping driver sample of at most 1,000 samples are single tones of few
samples a cycle. Its reduced copies keep their bandwidth but up to four times their samples
(`fine_copy()` in `tools/extract_music.py`), because straight lines between four samples a
cycle add tones of their own. In the save point's chime `$0B` what does not belong to the
original fell from -18.9 to -26.4 dB. Of the other effects that changed, 32 improved and
one (`$175`) is 1.2 dB worse. The mixer's mean cost over fifteen scenes stayed within
0.03%, apart from one fight that ran a different course.

### Resident mixer and sequencer

Common event handlers and note steps execute as ARM in `pass`. Larger and
less frequent handlers execute as Thumb in ROM through
`__event_cold_from_arm`. Moving the whole event switch to ROM initially saved
2,080 resident bytes and raised the largest measured VBlank peak by 7,160
cycles. Keeping commonly executed handlers in IWRAM reduced that increase
to 1,729 cycles. The event split saved 1,360 bytes and changed the measured
median by at most 20 cycles.

The plain-voice dispatcher uses the linked `Voice` offsets to load its
source position, bounds and gains once. It branches to the interpolated,
nearest or wrapping loop in IWRAM. A first plain voice can initialize its
accumulator row directly. Modulated voices and split or wrapping runs add
into a cleared row. The DMA conversion and echo reads can therefore consume
each row without clearing it afterwards. Music Box clears its dry row and
supplies an empty echo send when it starts during a fading SNES echo tail.

| Linked build | Resident IWRAM | Largest bank | `_iwram_used` |
| --- | ---: | ---: | ---: |
| Original source with the short-loop mixer | 21,232 | 8,256 | 29,488 |
| Event split | 19,872 | 8,256 | 28,128 |
| Voice dispatch | 20,032 | 8,256 | 28,288 |
| First row store and bulk clear | 20,416 | 8,256 | 28,672 |
| Echo arithmetic, two-sample output and four-sample voice loops, with ROM debug bookkeeping | 20,152 | 8,256 | 28,408 |
| Silent echo and the additional event split | 20,200 | 8,256 | 28,456 |

The ROM bookkeeping adds about 90–127 cycles per VBlank and frees 352
resident bytes. The pass-through echo loop saves about 1,780 cycles per
VBlank of use. The two-sample output conversion saves about 440. The
four-sample voice loops save up to 1,005 median cycles per VBlank on the
test songs. In a forced short-loop voice fixture, holding the Q14 fraction
mask in a register saves 216 cycles per VBlank with identical PCM.

Whole mixer median / peak cycles per VBlank from in-process mGBA captures.
The original timing build includes the short-loop mixer already in source.
Each WAV also matches the earlier retained cartridge capture byte for byte.

| Capture | Original | Event split | Voice dispatch | First row store | Tighter loops | Silent echo |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `$12` | 69,610 / 77,404 | 69,611 / 77,400 | 66,497 / 76,075 | 65,351 / 75,005 | 62,600 / 72,872 | 62,633 / 69,896 |
| `$1E` | 90,233 / 117,100 | 90,229 / 118,262 | 83,153 / 115,295 | 82,636 / 114,484 | 79,650 / 111,754 | 79,679 / 108,069 |
| `$0A` | 54,378 / 101,390 | 54,358 / 102,190 | 52,202 / 99,978 | 50,093 / 98,042 | 47,753 / 95,612 | 47,788 / 92,941 |
| `$45` | 59,515 / 99,437 | 59,519 / 99,433 | 56,966 / 93,438 | 54,661 / 91,247 | 52,195 / 88,153 | 52,228 / 88,188 |
| `$45` + `$68`/`$6A` | 63,180 / 99,437 | 63,183 / 99,433 | 59,986 / 93,438 | 58,147 / 91,247 | 55,612 / 88,153 | 55,642 / 88,188 |
| `$1A` | 103,387 / 137,913 | 103,384 / 139,380 | 102,485 / 138,588 | 102,784 / 138,778 | 102,234 / 138,074 | 73,973 / 113,343 |
| `$52` | 113,896 / 126,190 | 113,878 / 126,185 | 109,039 / 118,793 | 108,375 / 118,331 | 105,229 / 115,291 | 105,255 / 115,329 |
| `$22` (FIR 2) | 78,248 / 111,994 | 78,250 / 113,334 | 77,225 / 112,446 | 77,268 / 112,453 | 76,715 / 111,629 | 48,466 / 86,850 |
| `$47` | 82,863 / 125,769 | 82,865 / 127,498 | 82,616 / 127,191 | 83,057 / 127,497 | 80,920 / 125,610 | 80,958 / 122,235 |
| `$12` → `$1E` | 76,284 / 121,812 | 76,289 / 121,812 | 72,366 / 117,083 | 71,294 / 116,095 | 68,566 / 113,199 | 68,588 / 113,232 |
| `$5C` (Music Box) | 58,480 / 90,321 | 58,478 / 90,317 | 58,480 / 90,318 | 58,594 / 90,446 | 58,284 / 90,130 | 58,293 / 90,150 |
| Effect set A | 32,637 / 79,159 | — | 32,042 / 78,800 | 31,952 / 78,953 | 29,821 / 76,813 | 29,873 / 76,882 |
| Effect set B | 32,713 / 74,403 | — | 32,096 / 75,072 | 32,030 / 75,267 | 29,896 / 73,385 | 29,969 / 73,551 |

Peak sequencer-step and tick cycles at the initial event split.

| Capture | Step before / after | Tick before / after |
| --- | ---: | ---: |
| `$12` | 7,419 / 7,998 | 19,062 / 19,062 |
| `$1E` | 16,694 / 17,864 | 33,080 / 34,254 |
| `$0A` | 13,336 / 14,130 | 24,441 / 25,223 |
| `$45` | 13,130 / 13,459 | 29,315 / 29,627 |
| `$45` + `$68`/`$6A` | 13,130 / 13,459 | 29,315 / 29,627 |
| `$1A` | 17,932 / 19,398 | 32,362 / 33,826 |
| `$52` | 19,249 / 20,533 | 30,944 / 32,228 |
| `$22` (FIR 2) | 12,998 / 14,340 | 22,844 / 24,185 |
| `$47` | 22,028 / 23,740 | 35,100 / 36,830 |
| `$12` → `$1E` | 16,696 / 17,867 | 30,602 / 31,765 |
| `$5C` (Music Box) | 0 / 0 | 0 / 0 |

### Silent delay lines

A resized line starts with zero delay samples and FIR history. Until an
echo-enabled voice writes its send row, the mixer can advance the ring
cursor and convert the dry row directly. A pending fade still advances
the old echo's counters. The initial guard kept processing the line after
its first send until the next resize.

In the isolated trial, the skip saved about 28,000 median cycles per VBlank
on songs `$1A` and `$22`. On Magus's song it added about 100 cycles to the
already optimized mixer, which still saves 5,445 median cycles relative to
the original source. The shared mixer also saves 7,287 median cycles in
Battle 1 and 7,538 when the tested effects play over it.

| Capture | Original median / peak | Final median / peak |
| --- | ---: | ---: |
| `$28` (Magus) | 49,043 / 91,713 | 43,598 / 85,602 |
| `$1E` pause and resume | 50,836 / 117,100 | 46,673 / 108,069 |
| `$12` → `$5C` | 59,771 / 95,196 | 59,220 / 93,153 |

The comparison cartridge ran the original and current plain mixers on
7,072 identical input slices. This included 2,185 first-write slices and
eight short-loop candidates. It also ran the full echo routine on 5,105
slices that the silent-line guard skips. The row contents, voice positions,
voice activity and echo cursor comparisons reported zero mismatches. The
two effect batches match across all 384 populated effect slots. A separate
fixture kept the delay line wet while selecting FIR sets 1, 2 and 3, then
tested echo-enabled voices with a zero-length line. Each case matched
40,320 stereo samples.

An envelope-gain cache trial preserved the WAVs and saved 90 median cycles
on Magus's song, with higher tick peaks in several captures. The sequencer
keeps computing gains with the usual ADSR update. Fusing interpolated
voices would require register spills in the per-sample loop. The four-sample
plain-voice loops reduce branch overhead within each voice. The first
write to a row can skip loading the old accumulator values.

### Echo resets and decayed tails

A delay change resets the cursor and filter history and marks the delay
slots as unwritten. The first pass clears only the slots each slice is
about to read. This spreads the 12,852-byte clear across sequencer
slices. A line that receives no send can stay silent without
initializing any slots.

The ARM pass-through tail loop handles zero send directly. It reduces the
two divisions toward zero to one division by 128, saturates the signed
16-bit result, and reports whether it wrote any nonzero samples. After a
full turn of zero writes and zero filter history, a slice can skip the
echo calculation while advancing the cursor and any fade. Filtered spans
with feedback keep processing because their history can feed the ring.
Scanning their writes separately raised the forced wet FIR peaks by
about 6,000 to 8,000 cycles per frame. When an interpolated voice
initializes a dry or send row, it shares a branch across two samples and
holds the Q14 mask in a register.

| Workload in mGBA | Measurement, cycles per VBlank | Before | After |
| --- | --- | ---: | ---: |
| Wind `$1A` | Peak | 112,830 | 82,954 |
| House theme `$1E` | Peak | 108,063 | 92,511 |
| House theme with an extended pause | Median | 32,154 | 17,425 |
| Stop and let Leene's Bell decay | Median | 27,678 | 12,949 |
| Battle 1 `$45` with effects | Median | 69,227 | 68,598 |
| All 82 songs, 360 VBlanks each | Median of song medians | 64,543 | 64,164 |

Sixty-seven song medians improved. In the 360-VBlank survey, the largest
median increase was 1,114 cycles on `$20` and the largest peak increase
was 2,576 cycles on `$45`. The build uses 21,040 resident IWRAM bytes
and 30,640 bytes including the work banks, up 176 bytes. The optional
actor-profiling build uses 30,704 bytes. EWRAM is 258,140 bytes in both
standard builds. The cartridge grew by 656 bytes to 20,570,612 bytes.

The baseline and optimized builds produced 25,011,840 identical stereo
DMA samples across the 82 songs, all 384 populated sound effects from
the verified USA ROM and 16 targeted captures. The captures include
pause and resume, echo fades and a DS Music Box transition. The echo
cursor, delay and fade counters also matched throughout those scripts.
Ten forced wet FIR and signed-feedback tests matched another 403,200
stereo samples and the delay contents and filter history.

A 600-refresh Battle 1 trace matched 67,061 sound DMA words from the
first nonzero word onward and all 268,182 overlapping FIFO bytes from
the first nonzero sample. Both FIFOs stayed supplied after startup. Timer
0 started 2,288 cycles later in the linked build, so absolute-time
mGBA PWM captures differ even with the same FIFO byte stream and sample
interval.

The mixer keeps full-precision echo. A stored delay value of 1 with a wet
level of 64 contributes 4 to the dry accumulator, which can move it across
an 8-bit output rounding boundary. In paused playback of `$12`, `$1E`
and `$45`, every delay slot reached magnitude 1 or less four to twelve
VBlanks before the line became exactly zero. A near-zero gate can change
rounded output, and a packed ring would add decoding to the mixer.

### Separate one-count echo trials

The lossless cartridge and the trials use the same source and generated
assets. The control cartridge matched the playable ROM byte for byte.
The trials operate on the zero-send pass-through tail. One rounds stored
feedback of ±1 to zero on each write. The other waits for a full ring of
writes within ±1 and silent filter history, then invalidates the ring at
the slice boundary. The echo samples and filter settings retain their
existing formats.

The table reports the change in **total VBlank IRQ cycles** on the
specified interval in mGBA. Positive values are extra work. Commands
were issued on the same refresh in all builds.

| Workload | Refreshes | Round writes | Discard quiet ring |
| --- | ---: | ---: | ---: |
| Battle 1 with effects | 1,500 | +88,476 | +41,658 |
| Return to the saved song after battle | 80 | +2,021 | +427 |
| Battle 1 to Magus with the same delay | 80 | +2,251 | +545 |
| Transition to DS Music Box | 80 | +4,100 | +1,824 |
| House theme just after pause | 180 | +4,909 | −52,127 |

The Music Box transition's peak rose from 101,060 cycles to 102,416
with rounded writes and 101,968 with the ring cutoff. In three
4,000-refresh live battles every prefill met its DMA deadline. Magus
had 65 late commits in the control and ring-cutoff builds and 67 with
rounded writes. Dragon Tank had zero and Ocean Palace Lavos had 110
in all three.

Across 19 scripted captures, rounded writes changed 116 of 6,791,680
individual left or right DMA samples and the ring cutoff changed 33.
The largest observed delta was one 8-bit output step. In the
pause/resume/transition FIFO trace the corresponding differences were 89
and 33 bytes, with both FIFOs supplied after startup. The link layouts
shifted the Timer 0 startup phase by 312 and 208 cycles respectively.
In a separate 360-refresh sweep of 82 SNES songs, 23 had a sample
difference with rounded writes and all 82 matched with the ring cutoff.
The playable cartridge uses the lossless mixer.

The linked song records, sequences and waves are in cartridge ROM.
IWRAM holds shared mixer code and working buffers. The 512 scene song
records from the verified USA ROM assign seven song IDs to one scene
and 45 to zero scenes. The latter include the title and Magus music,
which can be started by other routes. An offline, lossless DEFLATE
sizing pass on those linked sequences reduced the one-scene group
from 6,850 to 3,417 bytes and the zero-scene group from 48,049 to
23,519 bytes before decoder and metadata cost. The largest sequence
in the two groups is 4,818 bytes. The audio control has 956 spare
EWRAM bytes, and the mixer reads sequences directly while playing.

A separate lossless trial placed the shared pitch-modulation scratch rows
in EWRAM. It freed 280 linked IWRAM bytes, used 284 more EWRAM bytes,
and matched every captured DMA sample. The median mixer cost of
`$1A` rose from 73,250 to 75,043 cycles. Ocean Palace Lavos went
from 110 to 124 late commits across 4,000 refreshes. This is a
RAM-versus-mixer-work tradeoff in shared state. The later colour-wave
build has 140 spare EWRAM bytes, below the 284 bytes needed by this move.

### Foreground prefill trial

The trial reserved a third 448-byte stereo page and sealed the command
queue after battle rendering. Prefill ran with at least 72 scanlines left
before VBlank. If VBlank interrupted the mix, it started DMA on the
previously committed page and left the foreground to finish the new page.
A forced crossing test exercised this handoff 1,776 times without a
missed playback deadline. With matched commands on the same VBlanks, the
DMA pages matched for battle effects, pause and resume, and a Music Box
transition.

| 4,000-frame mGBA replay | Late commits before | Late commits with prefill |
| --- | ---: | ---: |
| Magus, A every 24 frames | 409 | 389 |
| Magus, A every 37 frames | 373 | 322 |
| Dragon Tank, A every 24 frames | 20 | 2 |
| Yakra, A every 24 frames | 41 | 14 |

The live Magus replay queued its first tested effect two VBlanks earlier.
More importantly, the emulator's rendered audio differed even with
identical queued commands and the same ROM toggled between prefill and
IRQ mixing. The rotating third-page trial differed in 332 of 655,060
stereo frames. Keeping the original DMA page rotation and copying a
staged page at VBlank still differed in 424 frames. The trial was reverted
on the byte-identity requirement.

#### FIFO and Timer 0 trace

On mGBA revision `7a12d6d`, the same ROM with prefill enabled and disabled
fetched the same 67,056 DMA words and consumed the same 268,178 FIFO
bytes at identical scheduled Timer 0 overflows. After startup neither
FIFO ran dry. The last word began at offset 220 of each 224-byte page.
The DMA disable and rearm writes ran 471–512 cycles before the next
Timer 0 overflow, outside the refill boundary in this capture.

The rendered differences came from mGBA's PWM sample placement.
`GBAAudioSampleFIFO` uses the callback's current time when choosing the PWM
slot. Foreground work changes how late a Timer 0 callback is serviced.
In one traced overflow, the same byte (`0xF8`) reached channel A at
scheduled cycle 7,351,288. The callback ran three cycles late with prefill
off and nine cycles late with it on. Those service times put the very
same byte in different PWM slots. mGBA already accounts for callback
lateness when scheduling the associated DMA refill.
[mGBA FIFO implementation](https://raw.githubusercontent.com/mgba-emu/mgba/7a12d6d/src/gba/audio.c).

A local diagnostic core added the callback lateness to the time remaining
before the PWM event. That places the sample using the scheduled
overflow. The retry matched all 655,060 rendered stereo frames in each
of three command scripts covering battle effects, a Music Box transition,
and pause and resume. The 4,000-frame pacing runs reproduced the late
commit counts above, with no DMA deadline misses or stage bank damage.
The unpatched historical core produced the original 332 frame differences.
The bundled [mGBA core](debugging.md) now uses the scheduled overflow time.

#### Stopping a repeating DMA

On the console, a start request that arrives in the same cycle as the clearing
of a DMA's enable bit can lock the DMA and the CPU with it. The AGB Programming
Manual gives the safe order: take away the start timing and the repeat first,
then the enable bit. mGBA does not model the lock. `platform_dma_stop()` in
`src/core/platform.h` keeps that order for the HBlank and movie channels, and
the VBlank interrupt does the same for sound. The sound DMA stops 485 to 491
cycles before the next request, so a collision there is unlikely.

#### Three-page mixer

In play (the field and running battles), the foreground can seal the sound command queue
after publishing its video work. Prefill starts with at least eight scanlines
left before the next VBlank, also when the frame's own VBlank has already passed: a
refusal there would leave the mix to the interrupt, about 100,000 cycles at the start of
the next frame, and make that frame late as well. The foreground can write only the page held by
neither DMA nor the previous VBlank's committed mix. VBlank starts DMA on
that committed mix, then publishes the prefilled page or runs the mixer
itself. If the foreground mix crosses VBlank, it has until the following
DMA flip to finish. The sole command producer is parked across the cutoff.
Native sequences (the sequence host, while C3's main thread builds the next
picture) mix ahead the same way; see "Audio mixed ahead" in
`native-epoch-crash.md`. The debugger sound-test path continues to mix in VBlank.

##### Reserve pages

A heavy tech can run five to twenty frames in a row a little over one refresh. Each hands its
excess to the next, until one is late. While a battle script runs, `audio_prepare_present`
therefore puts up to two more pages by, and a frame that finds one ready mixes nothing.

- A reserve page is mixed only if the frame after it still fits: its work is taken to be the
  most of the last four frames (`platform_frame_work`) and 48 lines more
  (`RESERVE_MARGIN_LINES`).
- The pages are 896 bytes of the battle scratch that no block uses
  (`render_battle_audio_pages`), so they cost no RAM. Outside battle scripts none is mixed.
- Each page holds the sound commands back by one more refresh, so an effect in a tech can
  sound up to two refreshes (33 ms) later than without them.

All 83 songs, each with effects played over it, give the same samples as before the change.

Field play used to mix in VBlank. On the Ocean Palace Lavos checkpoint, 6,400 updates
driven the same way took 6,500 video frames with 97 late before field prefill and 6,435
with 33 after it (see "Lavos field colour-wave timing" in `color-tint.md`).

The third stereo page costs 448 bytes. The linked comparison used 29,328
IWRAM bytes with prefill and 28,696 before it, including the largest
foreground bank. The 4,000-frame Magus, Dragon Tank, and Yakra replays
reproduced the pacing gains in the table above on the patched core.
There were no missed DMA deadlines or bank corruption.

The bundled core rendered 655,060 identical stereo frames per script
for effects, a Music Box transition, and pause and resume. Replaying
recorded commands from Magus, Dragon Tank, and Yakra produced another
790,020 identical rendered stereo frames per fight with prefill on and
off. Those comparisons use the same commands on the same VBlanks.
Free-running battles can submit effects on different VBlanks when faster
presentation changes when the game advances an action.

The 24-line threshold uses a portion of the current refresh even when
the mix needs time after the next VBlank. In the combined 4,000-refresh
Magus replay, 121 foreground mixes crossed VBlank and every page met its
DMA deadline. An identical-command fixture supplied a 32-line budget to
both thresholds. The two paths produced 802,368 identical DMA page bytes
and 1,965,180 identical stereo output frames across the three scenarios.

With the optimized echo and first-voice loops and the current renderer,
the 4,000-refresh Magus run recorded 83 late commits at 24 scanlines and
71 at eight. A one-scanline threshold also recorded 71 and crossed into
VBlank 13 more times. Every prefill met its DMA deadline in the Magus,
Dragon Tank and Ocean Palace Lavos replays. Across the full change, late
commits fell from 84 to 71 in Magus and from 120 to 110 in Ocean Palace
Lavos. Dragon Tank committed on every refresh in both builds.

The checkpoint replay passed 663 checks and matched 105 of 106 capture
files. The differing capture was during the Magus entrance. A 105-refresh
trace at that checkpoint contained 11 distinct images shared by the two
builds.

## Not implemented yet

- **Ambient songs `$19 $1A $22 $47`** (wind and machinery under some scenes, built on the driver's samples 4 and 8, noise and pitch modulation) came much closer once the driver samples' loops were unrolled and the noise band-limited (chroma 0.79–0.96, previously 0.47–0.66). They still differ somewhat: their samples are hiss with most energy above a quarter of their rate, which the S-DSP folds back down when it reads them fast and the mip copies filter out. The echo FIR was ruled out earlier: an exact 8-tap FIR resampled to the GBA rate changed nothing and doubled their mixing cost, so sets 1–3 stay one-pole approximations.
- **FIR coefficient slides** (`F8` with a tick count) switch at once.
- **Effect-set reloads after oversized songs** (`C7:04D2`: on the GBA nothing is ever overwritten), and the driver's meter and mute-mask commands.
- **Battle animation sounds:** the battle uses native choreography, so the original animation scripts' sound opcodes (`C1:619C`, ids from the CD scripts) are not run. Only the flinch effect `$AA` is wired.
- **Overworld region table** (`$7E1B9B`) beyond the scene record.

