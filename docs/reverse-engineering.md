# Static reverse engineering of the original program

The SNES oracle (`tools/snes_oracle.py`) and RAM dumps show *what* the original does. Static analysis shows *how*: the 65816 routines behind a behaviour, their branches and the tables they read. Use both. Find a routine statically, then confirm it against oracle captures before porting it.

| Tool | Target | Entry point |
| --- | --- | --- |
| Ghidra 12.1.4 + [ghidra-snes](https://github.com/joshleaves/ghidra-snes) 1.3.0 | SNES ROM: HiROM map, 65816 disassembly, decompilation, xrefs, labels | `scripts/ghidra-snes.ps1` |
| Rizin 0.9.1 (`snes` arch) | SNES ROM: fast linear 65816 disassembly, byte search | REA `execute_rizin_command` or `rizin.exe` |
| Arm GNU objdump (existing toolchain) | GBA ELF: symbols, sections, DWARF, disassembly | REA `inspect_with_objdump` |
| [REA](https://github.com/morluto/rea) 6.7.0 (`rea-agents`) | MCP/CLI front end for Rizin and objdump; records each result as Evidence with the artifact SHA256 | MCP server `rea` or the `rea` command |

## Install

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/setup-re-tools.ps1
npm install --global rea-agents@6.7.0
```

The setup script downloads Ghidra, Temurin JDK 21, Rizin and the ghidra-snes source, checks their pinned SHA256s (`tools/re-tools-lock.json`), and extracts them under ignored `tools/re/`. It then builds ghidra-snes against Ghidra 12.1.4 and precompiles its SLEIGH spec. Upstream's prebuilt release targets 12.0.4, and Ghidra loads only extensions whose version matches its own. That build fetches Gradle 9.3.1 and the build plugins from their official repositories. The script makes no PATH or registry changes. `-VerifyOnly` rechecks the archives and installed files.

REA finds Ghidra and Java by itself. Give it the Rizin and objdump paths in the
calling shell, or in the MCP client's settings:

```powershell
$env:REA_RIZIN_COMMAND = Join-Path $PWD 'tools\re\rizin-win-installer-clang_cl-64\bin\rizin.exe'
$env:REA_OBJDUMP_COMMAND = Join-Path $PWD 'tools\bin\arm-none-eabi-objdump.exe'
rea execute-rizin-command "$PWD\build\re\ct-usa.sfc" 'e scr.color=0; e asm.arch=snes; e asm.bits=16; omb. 0xC00000; pd 4 @ 0xC0FF00' --json
rea inspect-with-objdump "$PWD\build\Grandleon Advance (USA).elf" file_headers --json
```

## Ghidra: the SNES program

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/ghidra-snes.ps1 -Import
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/ghidra-snes.ps1 dump C10089 1 1 40 0000 7E
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/ghidra-snes.ps1 xrefs C10089
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/ghidra-snes.ps1 label C10089 mul8x8_ad_ae
```

`-Import` creates the persistent project `build/ghidra/ChronoTrigger` from a plainly named copy, `build/re/ct-usa.sfc`. `analyzeHeadless.bat` cannot pass `(USA)` through cmd.exe. The loader reports `mode=HiROM` and maps `C0-FF:0000-FFFF`, the `00:8000-FFFF` mirror, WRAM `7E-7F` and the MMIO registers by name. Import then disassembles the reset vector. Execution reaches `C0:FF00` (`sei; clc; xce; jml $FDC000`).

`dump <addr> [m] [x] [count] [dp] [dbr]` disassembles from `addr` with the given accumulator/index widths (1 = 8-bit). It prints the contiguous listing and the decompiled function, and saves the new code to the project. The 65816 has no width information in its opcodes, so give the M/X state the caller establishes. The oracle's register capture at that PC is authoritative. Ghidra follows `REP`/`SEP` from there. Passing the direct page and data bank folds DP-relative operands into fixed addresses. The decompiler then prints `uBus000077 = uBus0000ad; WRMPYA = ...` instead of conditional `in_DP` arithmetic. Without them, decompilation is noisy, and very large functions such as the reset initializer at `FD:C000` can fail with a low-level error. The listing is still correct.

The project accumulates disassembly and labels across runs. One Ghidra process may hold it at a time. Close the Ghidra GUI before running the script (`tools/re/ghidra_12.1.4_PUBLIC/ghidraRun.bat`, open `build/ghidra/ChronoTrigger.gpr`). The NMI and IRQ vectors jump to WRAM trampolines at `$000500`/`$000504`. Find their real handlers from oracle state, not from the ROM vectors.

## Rizin through REA

Map the ROM at `$C00000` yourself. Rizin's own SFC loader picks a LoROM view for this HiROM cartridge, and that view is wrong.

```powershell
rea execute-rizin-command "$PWD\build\re\ct-usa.sfc" 'e scr.color=0; e asm.arch=snes; e asm.bits=16; omb. 0xC00000; pd 20 @ 0xC0FF00'
```

Over MCP the same call is `execute_rizin_command` with `path` and `command`. Rizin disassembles linearly and tracks `REP`/`SEP` within the run. It is quick for scanning a bank or searching bytes (`/x`). Use Ghidra when you need flow, xrefs or pseudocode.

### Battle leaf verification

The battle port uses the C reconstruction as a reference, with bounded original-ROM inspection to check its arithmetic. `build/re/rea-battle-leaves-disassembly.json` retains complete REA Evidence `ev_f1a7fbb61ee0afa08b226f8c0eb0fd6eb2c2d0fc062af2b004b700d4aa6a849e`. It binds the original USA ROM SHA256 `06d1c2b06b716052c5596aaa0c2e5632a027fee1a9a28439e509f813c30829a9`, reports exit 0, and confirms the artifact did not change.

| Original address | Observed instructions |
| --- | --- |
| `C1:E0F5` | Selects the damage path, calls `E63B`, forms products with constants 12 and 5 through `C90B`, and divides through `C92A` using 18. The later variance path also divides by 3 before calling `AF22`. |
| `C1:C90B` | Performs 16 rounds of rotate/add multiplication on direct-page operands `$28/$2A`, retaining a two-word result in `$2C/$2E`. |
| `C1:DC64` | Changes a numerator greater than or equal to its denominator to 99/100, calculates an integer percentage through the multiply/divide leaves, then compares against `AF22(100)`. |

These are static observations. Exact carry, overflow, RNG sequencing and damage results still require execution fixtures/oracle comparisons; disassembly does not establish combat frame times.

Direct REA MCP calls also retain the animation/HUD evidence:

- `build/re/rea-battle-arrival-gate-mcp.json`, Evidence
  `ev_c0290d81caaa433484572c018a3572bcb490be992d20fc2d97179f5de70f3768`,
  observes C1:84A3–84BD's movement-mode gate and arrival-latch clear.
- `build/re/rea-battle-atb-gauge.json` and `rea-battle-atb-art.json` observe
  C1:04AE's5D/5E caps with attribute29 and C1:06F0's67–6F fill glyphs with
  charging/ready attribute selection. The raw2bpp graphics and palettes are
  extracted from FF:9230/9240, FF:92D0 and FF:9C68. The native border keeps
  the glyph shapes and maps colours into the existing compact window palette.

These are static ROM observations. The actual mGBA route separately verifies
the rendered border, animation stages, rewards and first-encounter frame cost.

The leaf entries expect an 8-bit accumulator and 16-bit index registers. `asm.bits=16` alone does not set that complete 65816 state. Before each leaf, seed Rizin's decoder by reading the original `REP #$30` at `C1:C92B`, then `SEP #$20` at `C1:C927`. This changes only decoder state; it neither writes the ROM nor executes the target:

```powershell
rea execute-rizin-command "$PWD\build\re\ct-usa.sfc" 'e scr.color=0; e asm.arch=snes; e asm.bits=16; omb. 0xC00000; pd 1 @ 0xC1C92B; pd 1 @ 0xC1C927; pd 80 @ 0xC1E0F5; pd 1 @ 0xC1C92B; pd 1 @ 0xC1C927; pd 17 @ 0xC1C90B; pd 1 @ 0xC1C92B; pd 1 @ 0xC1C927; pd 36 @ 0xC1DC64' --json
```

### Display shadows for the attract demo

The attract extractor needs what each frame actually displayed, but the oracle
saves after the bottom-of-screen IRQ has forced blank and cleared HDMA. Rizin
byte searches for `STA $2100`/`STA $420C` and disassembly of the NMI/IRQ
targets found in the `$0500/$0504` WRAM trampolines gave each engine's shadow
(table in [attract demo](attract-demo.md)). The REA Evidence for the reads:

| Evidence | Observation |
| --- | --- |
| `ev_1a5be7455bce4314f33ea35cb9d2f1dc0859717b2395613de5e11d8f991d58ea` | Field NMI `C0:EA63` ends with `LDA $0128; STA $420C` and `LDA $0119; BNE; LDA #$80; STA $2100`; IRQ `C0:ECE1` waits for HBlank, then `$2100=$80`, `$420C=0` |
| `ev_607109527deb8ce077f92cb754261274a3b70e73f132e1c54087b02e6b2cb6ba` | Title/credits NMI `C3:08B3` (`C3:08D0`): `LDA $038C; STA $420C; LDA $038D; BNE; LDA #$80; STA $2100` |
| `ev_cdaa4832680a6029688786bf698ce579204b981a35717721bfc0c9af9c615354` | IRQs `C3:0529` (forced blank) and `D1:FE97` (`$420C=0`, `$2100=$80`); `C2:0345` is a bare `RTI` |
| `ev_52298b8c6cc5abea588bc48ea2bcb3a8dc97479f7fbbb5ec31e0c4b6f96e5566` | Battle display `CD:0ABF`: `LDA #$FF; STA $420C; LDA $7EBB00; STA $2100`; transition NMI `D1:F4E9`: `LDA $000045; STA $002100` |

The decoder width after `MVN` and `REP/SEP` changes is unreliable in linear
Rizin output (for example the battle NMI around `D1:E7AC`); raw bytes
(`px`) settled those instructions.

## Worked example: the save screen's faces

The 16x16 character faces of the original save/load screen were found by
pairing the oracle with static reads. The slot validator `FF:F9C4` (called
per slot from the load menu at `C2:D16D`) accepts a slot when SRAM
`0x1FF8 + 2n` holds `0xE41B` and `0x1FF0 + 2n` equals `FF:FBE7`'s sum: an
add-with-carry over the slot's words from offset `0x9FE` down to 0. Slots
are copies of WRAM `7E:2400-2DFF` at SRAM `0x0000/0x0A00/0x1400`
(`FF:FBE1`); the party is at slot offset `0x580`. A scratch oracle run that
wrote such a slot before power-on reached the load screen, whose BG1 tiles
`0x1E0-0x1EB` matched ROM bytes at `FF:E55C` (`0x80` per character; the
menu upload list at `C2:FCA0` copies all seven, `0x380` bytes). `C2:D49D`
adds `0xCC84` to `32 * id` for the palette. `gba_video.menu_art` extracts
both. The oracle stays read-only: the SRAM image lived only in that run.

## Boundaries

- REA's Ghidra provider is not usable for these targets on Windows. Its Windows lane admits PE files and raw NMOS 6502 only, and REA rejects both the `.sfc` (`unsupported binary format`) and the GBA ELF. It also has no 65816 or SNES-mapper profile on any host. Use `scripts/ghidra-snes.ps1` for Ghidra on the SNES program.
- The REA 6.7.0 CLI has no `--symbol` flag for `inspect-with-objdump`. MCP accepts `symbol`, or run `tools/bin/arm-none-eabi-objdump.exe --disassemble=<name>` directly.
- 65816 decompilation is an aid to reading, not a source of truth. ghidra-snes calls its language support early. Confirm a ported routine against oracle captures, as the existing replay tests do.
