# Native combat data and arithmetic

`tools/extract_battle_assets.py` reads the verified local USA cartridge using
the same SHA-256/SHA-1/CRC checks as the field asset tools. It emits only ignored
local `build/generated/battle_assets.c` and `battle_manifest.json`. No ROM bytes
are added to the source tree. All generated tables are `const`, remain in GBA
cartridge ROM, and allocate zero work RAM. The two original data banks plus RNG,
instruction lengths and ASCII names occupy 138,731 ROM bytes before alignment.

The primary C reference is BelthasarProject commit
[`9dcdf6261fa1b85ad282bfa82222350008633032`](https://github.com/TemplarServant/BelthasarProject/tree/9dcdf6261fa1b85ad282bfa82222350008633032),
particularly [`src/battle/battle.c`](https://github.com/TemplarServant/BelthasarProject/blob/9dcdf6261fa1b85ad282bfa82222350008633032/src/battle/battle.c)
and [`src/menu.c`](https://github.com/TemplarServant/BelthasarProject/blob/9dcdf6261fa1b85ad282bfa82222350008633032/src/menu.c).
The downloaded reference is read-only under ignored `build/reference/battle/`.
The native arithmetic adaptations retain the upstream attribution; its MIT
notice is preserved in `third_party/belthasar/LICENSE`. That license covers the
reference code, not the game's content.

## Table addresses

The immutable CC bank preserves the original AI's 16-bit pointers without
relocating scripts or allocating a desktop WRAM image. File offsets below are
headerless HiROM offsets. `src/battle/battle_data.h` exposes byte-record views, with an
explicit little-endian word accessor to avoid padding/alignment assumptions.

| Original address | File offset | Record |
| --- | --- | --- |
| CC:0000 | 0x0C0000 | C2:956E's complete 0x280-byte PC/new-game template |
| CC:0262 | 0x0C0262 | Weapon data, 5 bytes; item IDs below 0x5A |
| CC:047E | 0x0C047E | Armor data, 3 bytes; IDs 0x5A..0x7A |
| CC:04E1 | 0x0C04E1 | Helmet data, 3 bytes; IDs 0x7B..0x93 |
| CC:052C | 0x0C052C | Accessory data, 4 bytes; IDs 0x94..0xBB |
| CC:05CC | 0x0C05CC | Consumable effects, 4 bytes; index item ID minus 0xBC |
| CC:06A4 / 08C0 / 0986 | 0x0C06A4 / 08C0 / 0986 | Weapon/armor/helmet stat bonuses, 6 bytes |
| CC:0ABC | 0x0C0ABC | Consumable battle-use flag and price, 3 bytes |
| CC:1BB5 | 0x0C1BB5 | Consumable target groups |
| CC:1BEB / 213F | 0x0C1BEB / 213F | PC action records11 / effect headers12 |
| CC:2583 | 0x0C2583 | Character ID to default attack action |
| CC:258A / 25C2 / 25FA | 0x0C258A / 25C2 / 25FA | HP, MP and core-stat growth |
| CC:2632 / 26FA / 276A | 0x0C2632 / 26FA / 276A | XP thresholds, TP costs, single-tech ranges |
| CC:2778 | 0x0C2778 | Party masks and requirements for combination techs |
| CC:29D7 | 0x0C29D7 | Stat-bonus flag/amount pairs |
| CC:2E31 | 0x0C2E31 | Eight battle-speed rows of16 ATB corrections |
| CC:4700 | 0x0C4700 | 256 enemy stat records, 23 bytes |
| CC:5E00 | 0x0C5E00 | 256 enemy reward records, 7 bytes |
| CC:6500 | 0x0C6500 | Original fixed-width enemy names, 11 bytes |
| CC:6FCA / 7AC9 | 0x0C6FCA / 7AC9 | Enemy tech action records11 / headers12 |
| CC:88CA / 89C6 | 0x0C88CA / 89C6 | Enemy physical action records11 / headers12 |
| CC:8B08 | 0x0C8B08 | AI pointers, 256 little-endian words in bankCC |
| FD:BA4A / BA61 | 0x3DBA4A / BA61 | AI action instruction lengths23 / original RNG256 |
| E4:2600 / 2800 | 0x242600 / 2800 | Assembly-pose and dwell-window pointers |
| E4:F600 | 0x24F600 | Enemy field/sprite records, 10 bytes |

Enemy stats are HP word0, level2, flags3..7, stamina8, speed9, magic10, hit11,
evade12, magic defence13, attack14, physical defence15, elemental resistance
bytes16..19, class immunity20, battle flags21 and alternate attack selector22.
The immunity byte and alternate attack selector are separate fields.
Rewards are XP word0, gold word2, dropped item4, charm item5 and TP6.

PC sheets are80 bytes: current/max HP words3/5, current/max MP words7/9,
power11, stamina12, speed13, magic14, hit15, evade16, magic defence17,
level18, lifetime XP19..21, lifetime TP22..24, equipment39..42,
remaining XP word43 and remaining TP word45. The tail of the original0x280-byte
template includes learned-tech counts and masks. It is not an eighth playable
character. Clearing that tail erases Robo's two, Frog's one and Magus's three
already learned single techs.

## Stat and progression implementation

`battle_stats_new_game` copies that whole template and starts the original
empty inventory. The opening event scripts supply their own later rewards.
The independent original Truce Canyon capture contains only the pendant0xD6,
quantity1; it contains no free healing items.

`battle_stats_pc` recomputes base stats and equipment bonuses at battle entry.
It applies the original stat flag pairs and per-stat ceilings, then calculates
physical defence from stamina, armor and helmet. The original attack damage
formulas retain power/hit and weapon power as separate operands. Its public
attack-display value is their direct sum, avoiding C1:FC98's incidental read
through a battle-seat address. Transient ailments start clear; the existing
persistent status/death state is retained.

Default PC attacks follow character -> CC:2583 action -> first action effect
-> CC:213F header. Marle/Lucca therefore use the ranged formula, and Ayla her
own formula. Enemy physical opcode1 selects action0 unless operand1 is1, in
which case it selects enemy stat byte22. Enemy opcode2 uses its operand as a
tech action. A terminator or unsupported selector returns failure without
substituting another attack. Action flags and the PC's critical multiplier
come from the original metadata; techs do not inherit basic-attack criticals.

`battle_stats_reward` applies the supplied PC's XP share, source HP/MP/stat
growth, TP countdowns, the magic-unlock gate and party combination requirements.
Leveling increases maximum resources without refilling current HP/MP. Speed
does not grow. Learned IDs stay in the original count/mask tables, so reward
text and later tech menus can read the same state.

`battle_stats_pose` reads original assembly windows and durations directly
from bankE4, using the original battle-facing index. The caller supplies its
action window/cursor and converts facing to the field renderer's convention.
Enemy durations use CC:FBCE's original dwell remap. The data's presence alone
does not implement every attack animation or special visual effect.

## Items

`battle_items.c` implements original C1:BF46/D490/D4AD/DA37/DB5E effects without
owning inventory. The engine commits/consumes the item separately. Targets use
the original CC:1BB5 group: living selected ally0, living whole party1, fallen
selected ally3. Enemy seats are excluded.

CC:0ABC byte0 bit7 controls battle usability. Its following word is a price,
not a healing amount. The effect comes from CC:05CC:

- Byte0 bit7 restores resources; bit2 cures/revives; bit6 applies a status.
- Byte1 bit7 selects HP and bit6 MP.
- HP amount is `(byte3 & 63) * (byte2 & 15)`; MP is `10 * (byte2 & 15)`.
- Multiplier15 restores the resource maximum. HP is capped at999 for PCs.
- The HP remainder modulo50, or MP remainder modulo10, adds an original RNG
  draw over the base amount. Ordinary Tonic/Ether variants need no draw.
- Cure byte3 bit7 clears death; the cure masks are status&C0, ailments=0,
  third status byte&C2. Revive folds death clearing into status&40 and its
  bit6 also restores50HP. It is not a percentage heal.

Tonic/Mid Tonic/Full Tonic restore50/200/500HP. Ether variants restore10/30/60MP.
Elixir/MegaElixir restore HP and MP; HyperEther restores MP; Lapis restores200HP
to the living party. Shelter is field-only. Barrier/Shield are original usable
items, but their category4 timed status service remains an explicit unsupported
result in this helper; it does not apply a permanent approximation.

The popup receives the original requested amount even when the actual increase
is clamped. A no-effect committed item is still consumed by the caller.

## Independent checks and limits

`tools/checks/test_battle_assets.py` runs11 checks. The fixture
`build/oracle/canyon-battle-32184.wram` was produced through ordinary controller
input on unmodified SNES9x. Its three Blue Imp blocks match every extracted
stat byte, and its original Crono block confirms power5, stamina8, speed13,
magic5, hit8, evade8, magic defence2, physical defence16, weapon power3 and
critical rate10. Blue Imp is enemy0x0C: HP13, attack4, defence127, XP2, gold12,
TP1. Gato is enemy0x92: HP76, XP10, gold0, TP1. Rewards are summed from records.

`tools/checks/test_battle_math_rom.py` independently executes original65816 arithmetic
leaves, including C1:DA37 and DB5E. It confirms Tonic -50HP, Ether -10MP,
Elixir -70HP/-99MP for maximum70/99, zero RNG draws for those items, the
nonmultiple custom heal's variance draw, and the two cure masks above.
`tests/test_battle_items.c` runs the native helper with those fixtures plus
resource clamps, all-party targeting, invalid/dead targets and unsupported
status items. Root test-ROM integration executes the C on mGBA.

Preserving all original records does not mean every enemy AI instruction,
multi-effect tech, status timer, resistance, reward drop or animation is
implemented. The extractor's two introductory AI hex strings are diagnostics;
the runtime retains the whole bank rather than delimiting arbitrary scripts
with a raw byte search. Combat performance must be measured on the generated
GBA cartridge; a small RAM footprint alone is not a frame-rate guarantee.
