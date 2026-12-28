# Native battle arithmetic

The supplied USA SNES ROM is the authority for `src/battle/battle_math.c`. The pinned BelthasarProject
[`src/battle/battle.c`](https://github.com/TemplarServant/BelthasarProject/blob/9dcdf6261fa1b85ad282bfa82222350008633032/src/battle/battle.c)
(MIT; notice in `third_party/belthasar/LICENSE`) is a navigation and reconstruction
guide, checked against original instructions and isolated opcode execution.
The ROM tables come from the verified USA cartridge through
`battle_data.h`. Combatants retain compact native values and status timers;
the cartridge contains no desktop battle WRAM image,
CPU interpreter, floating point or allocation.

The implemented damage formulas are the original types 1 (melee), 2 (ranged),
3 (magic), 4 (enemy physical), 5 (Ayla). The original effect header selects the
formula, power, defence and hit/evade offsets. They preserve division order,
variance, the minimum-one floor, the 9999 cap, Protect/Magic Wall rounding,
status stat modifiers and the separate critical stream. A miss consumes the hit
draw and skips both variance and critical draws. Critical chance uses the
original inclusive comparison: a draw equal to the weapon's rate succeeds.

Main and critical random cursors are independent indices into original FD/BA61.
Main ranges retain AF22's non-advancing exits, including its unusual 255-byte
span. `CtBattleRng` belongs to the caller, so tests and replay runs are
deterministic. The caller seeds both streams from original 29AD at battle entry
and returns the main cursor there at battle exit.

ATB reload is FD/B807's speed calculation, using original CC/2E31. Initial
gauges subtract the smallest present reload minus one (FD/B8F8). A committed
turn stays latched at zero until its action ends; only the span end reloads
it. This prevents the desktop reference's historical double-turn bug. Haste,
Slow, Sleep and Stop gate the native timer. Periodic poison, Stop, Slow,
Haste, evasion, Magic Wall, MP restoration and Protect use source periods and
expiry counts. HP Down (ailment bit `$10`, C1:8AF3) takes 1 HP every 30 ticks,
15 with Haste and 60 with Slow. It has no expiry, number or pause, and can kill.
Sleep/chaos wake on a landed damage effect. Reapplying a status
re-arms its period without resetting its remaining expiry count, as E006 does;
DBAA's Slow/Haste arbitration applies only to categories0..2. The full original
timer scanner and shuffled turn cursor remain outside the native scheduler.
A timer call is a native idle logic visit; this does not establish a matching
number of SNES video frames.

A fight's start applies two equipment rules from FD/B580 and FD/B3EB. The armor
and helmet records (CC:047E, CC:04E1) carry an effect index in byte 1, enabled when
byte 2 is 1. The index names a CC:2A05 entry whose first byte is a battle-block
offset; the second byte is ORed into it. Prism Helm sets every +23 ailment
immunity, and armor 6C sets bit 6 of +26. Accessory B3 with weapon 3D or 42
sets the critical rate to 50.

Header kinds00/01/02 implement restoration, cure/revival and status application.
The damage tail executes source extra routines2 (scale),8 (status chance),10
(element) and11 (scale then element). Resistance bytes come from the original
enemy row or PC affinity/equipment: zero nullifies; bit7 stages absorption as
a restore. Physical status riders use the original inclusive chance comparison
and immunity masks. Kind05 implements a single resource drain, including Mad
Bat's bite: C1/E77B scales the target's maximum by header+2/20, adds its source
variance draw, floors to one and clamps to the held resource. Target loss and
attacker restoration are staged separately until action close.

## Protection switched off

Effect routine 9 leaves its target at 1 HP and sets `$B1FC` bit 0 (C1:EF30). From
then on C1:DD11 skips Protect and Magic Wall for every hit, on both sides, until
the battle ends. `CtBattle.protection_off` holds the bit.
`tests/test_battle_math.c` checks a hit of 1 with and without it.

## Independent verification

`tools/checks/test_battle_math_rom.py` executes the unchanged original 65816 leaves
from the SHA256-verified local ROM in bounded isolated test scratch memory.
The interpreter is a host test tool and is never linked into the GBA ROM.
It checks original C1/E0F5 formula/variance, DC64 hit, DCAD defence cut, ED89
critical, E575 modifiers and DEF0's retained-divider-word level quirk. It also
executes original DA37 restore, DB5E cure and F623 level-growth leaves. It
includes the critical equality/zero-rate cases missing from the reference's
own cited captures. `tests/test_battle_math.c` pins those outputs on ARM and
adds the unmodified original canyon battle's Crono/Blue Imp stat fixture.

The October26 Cathedral audit also executes complete original C1/D2DE calls
for Naga-ette's Slow kiss, Diablos tech06 and Yakra techs0E/4D/4E, including
their HP staging, rider and RNG cursor. With opening Crono's derived stats
and seed0, their damage/status/RNG results are respectively `1/20/3`,
`10/00/2`, `51/00/1`, `15/00/1` and `15/00/1` (status is hexadecimal).
Other seeds cover the no-Slow branch and cursor wrap. Original D371 pins
Mad Bat drains7 and8 at seeds0 and1, and a4-HP victim caps both sides to4.
The native C fixtures pin the same outputs. C1/25A3 runs independently for
Slash/Flame Toss band sets; CB48/61/7A and CBF6 execute actual combo costs and
Silver/Gold Stud rounding. These are source leaf checks, not a claim that the
entire Cathedral controller route has passed.

The first encounter's ordinary Crono attack has base 33, a 0..1 bonus and
defence 127: 16 or 17 damage before a critical. The Blue Imp attack has base 5,
0..1 bonus and Crono defence 16: 4 or 5 damage. These are outputs of the original
routine chain, rather than values fitted to make the fight finish.

REA's Rizin provider was used read-only against the same original ROM with an
explicit C00000 HiROM mapping. Its evidence ID for the formula disassembly is
`ev_50223664c6aefb38527469e2ed809f950517f56cecdbd795d709525c68fa43be`.
Rizin's initial accumulator-width inference at E0F5 misdecodes immediate
operands until a REP/SEP occurs, so the source-byte executor, original captures
and pinned C were used together; that linear listing alone is not proof of
instruction widths.

Fresh source-bound records are
`rea-cathedral-combat-audit-20261026.json`
(`ev_cd79166615711960d9b8827d3de702dff765d35cd69febcefb87153d85711d07`),
`status/costs`
(`ev_e39ac6c17905d03d739a82548093843b9e934488746819072b60c000c2298ce4`),
and `Mad Bat drain`
(`ev_a23e3661d145cf76ced58560b21e0786451dd42da2b1ade3da80df6da8a44c03`).
Each binds the unchanged original USA SHA256. Rizin decoder state is explicitly
seeded with REP/SEP before each region; opcode execution is the arithmetic check.

The Yakra counter check is also executed from actual C1/9765 with its
`1F 04 01 00` script at A74C. Resolver04 reads the last attacker's seat;
another closer PC does not change the test. Polarity1 passes only outside
48pixels: equality at48 fails,49 passes. The range leaf adds squared axes
in16 bits, dropping carry; the native AI preserves this original quirk
(`183²+183²` becomes1442 and tests inside). `UINT32_MAX` remains the native
no-target sentinel. Original C1/C1DD independently confirms that tech4E's
group08 reaches every living PC. The read-only REA record is
`rea-yakra-counter-range-20261026.json`
(`ev_4030071eea72e9c6401bc466ca252c69b4d29a79b5dac244f65b4aea88978790`).
These checks do not establish the complete nearest/farthest target scanner.

## Weapon effects

A weapon row at `CC:0262` names an extra-effect record at `CC:2A05` and enables
it with bit 0 of its last byte. The action runs it after its own extra effect
when bit 80 of effect header byte 8 is set: basic attacks and physical techs.
`extra_effect()` runs both.

| Routine | Effect | Weapons |
| --- | --- | --- |
| 3 | damage x b/2 against enemy class a | `09`, `3F`, `43` |
| 4 | damage x (fallen allies + 1) | `4E` |
| 5 | last digit of the play clock's seconds | `28` |
| 7 | 80%: status b on enemy class a | `23`, `47` |
| 8 | a%: status b | `18`, `1A`, `27` |
| 14 | a%: half of the enemy's HP; no damage at all to a boss ([DIV-018](source-divergences.md)) | `29` |
| 16 | last digit of the wielder's HP, over b | `39` |
| 19 | critical hits x4, or 9999 when b is 1 | `0E`, `48` |

The Wondershot's digits 5 and 6 differ from the original; see
[DIV-019](source-divergences.md). Ayla's fist is row `44` + level / 24.

## Accessory flags

An accessory record of kind 80 ORs its last byte into the battle block at
`+1D` plus its offset (`FD:B385`-`B39E`). `accessory_flags()` does this at
battle entry. It drives the Amulet's immunity, the Third Eye's evasion, the
GreenDream's single revival with five times Magic in HP (`C1:B30F`), the
Berserker's strength and automatic attacks (`FD:AB49`), the Seraph Song's MP
recovery, and the Sunglasses and Prism Specs.

## Confused party members

`uncontrolled_attack()` in `src/battle/battle_commands.inc` follows `FD:AB30`, for confusion and
the Berserker Ring alike. When the gauge fills, the member makes a basic attack
without a menu. Berserk is tested first and draws a seat from 3 to 10. Confusion
draws one from 0 to 10, so allies count. Both draw again on an empty or fallen
seat, and confusion also on the member itself.

Confusion that lands while the command menu is open closes it and restarts the
gauge (`C1:B41A`). A gauge that is still filling goes on. The member's own
attack does not end the state; a blow that reaches it does (`C1:E63F`). Traced
on the SNES in the Blue Imp fight of the canyon:

| Confused | Gauge | First attack |
| --- | --- | --- |
| menu open | 0, restarts at 72 | when the restarted gauge fills |
| gauge at 30 | goes on | 3 frames after it fills |

## Confused enemies

A confused enemy keeps taking turns, from a shared script in place of its own
(`C1:B4AA`). `enemy_next()` in `src/battle/battle_enemies.inc` plans from it. `CC:8D1E` holds one
condition that always passes and a four-way draw: two basic attacks on the
nearest party member and two on the nearest other enemy. As with any confused
attacker the base damage is quartered, and the attacks arm no reactions
(`C1:8657`).

When confusion starts or ends, the plan the enemy already holds is void
(`C1:B1EC`): the gauge runs out, the turn passes, and only then does the enemy
plan again. `confusion_voids_plan()` does this. On the SNES, in the Blue Imp
fight of the canyon, an imp confused with its first plan made loses that turn,
then attacks another imp in three of its next four turns and the party in one.

With no other enemy left, a plan against one has no target. The original passes
that turn or plans again within a few frames; the port always passes it.

## Explicit boundaries

Unsupported formulas and header kinds, unfamiliar hit-stat selectors, charm,
multi-hit headers, simultaneous HP+MP drain and unported extra routines return
a boundary before consuming random bytes. Type0 currently supports its zero
power form. The full status scanner (including the one-HP periodic drain)
remains separate work. `C1:B4AA` also has a script for berserk enemies,
`CC:8D08`; no enemy starts berserk and no action makes one so, and the port
leaves it out. The combat host
must not substitute an ordinary physical attack for an unsupported effect.
Per-action integer arithmetic is bounded; first-encounter measurements retain
their original scope in [performance](performance.md). Current-build Cathedral
timing and uninterrupted-route proof must be recorded separately.
