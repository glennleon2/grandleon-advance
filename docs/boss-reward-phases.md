# Scripted boss exits and reserve experience

Golem Boss's countdown exit and an early player defeat have different rewards
in the original USA ROM. The native host previously treated both as ordinary
kills and omitted reserve experience after a win. Prepared matched encounters
and executable original-instruction fixtures establish the corrected rules.

## Scripted removal

The countdown ends with `0A 93 00` at CC:C817. C1:9CD5 clears current HP,
sets the defeated status and removes both the live identity at AF02 and the
reward identity at AF0D. It leaves AE85's existing ordinary-defeat flags alone.
An attack that defeats the boss before that instruction retains its reward
identity instead. The distinction applies to XP, tech points, gold and drops.

The native `enemy_depart` previously called ordinary `die`, crediting 2,500 XP,
40 TP and 2,000 gold for Golem Boss's scripted exit. The host now removes the
reward identity while retaining the actor for its programmed effect. A high
bit in the existing loot-state byte records AF0D's removed identity; no extra
RAM is allocated. A prior ordinary credit for that identity is withdrawn,
other enemies' credits remain intact, and drops are excluded. C1:9E98's revive
scan cannot restore an identity that C1:9CD5 removed, so the native scan also
excludes it. Original normal defeat flags remain separate from removal.

All original `0A` users share this correction: Mud Imp, Retinite, Side Kick,
Shitake, Rubble, Blue Beast, Red Beast, Turret, Flea Plus and Golem Boss. The
escape does not acquire normal-kill rewards, and an ordinary player kill keeps
its rewards. The actor's original disappearance program and waits still run.

## Reserve XP

C1:F9EB checks the recruited mask at 29AF and the inverse battle-seat map at
B1BE. Recruited characters outside the active battle receive `floor(XP*15/20)`;
an active character is excluded even when knocked out. It grants no reserve
tech points. F908 adds the XP before F623's field-KO growth check. Zero current
HP alone does not exclude a reserve; field status bit 80 suppresses growth
without discarding the XP.

The host applies that eligibility rule once at victory and shares the existing
level-growth implementation. Active award behavior stays on its existing path.
Unlike the active-PC caller at F945, F9EB calls F623 only once: a reserve gains
at most one level per victory. Excess XP remains in the total but does not
reduce the new level's countdown. For example, Crono's fresh sheet given a
65,535-XP victory receives 49,151 reserve XP, reaches level 2 and retains the
full 40-XP countdown. The matched late-game fixture exposed the same distinction:
Crono's source countdown is 16,270 after leveling, rather than 16,176 after
spending the excess 94. The reserve path preserves this original behavior.
Original-instruction fixtures cover all seven character identities, recruitment
and seat combinations, rounding through 65,535 XP, and the field-KO distinction.
ARM fixtures cover growth without HP/MP restoration, no reserve TP, exclusion
of an active KO and unrecruited members, and one award per victory.

## Matched encounter observations

The default reference retains the restored Blackbird file's original sheets and
inventory. The early-defeat fixture copies only original inventory and all seven
character sheets from `ctsave16-lavos.srm`, file 3, into the prepared wing save
before boot. It preserves the wing's party, flags and entry and recomputes the
original checksum. The resource-save SHA-256 is
`cc5fa36da8185128e510c63f637842c77cf09dde413a196c3ab770656abff203`.
Neither fixture patches the original ROM or writes combat memory after boot.
Native system bytes are seeded once before entry staging; controller input
drives the subsequent fight and return. These are prepared references, not
earned Blackbird routes.

| Route | Gold gained | Active Marle/Lucca/Robo XP each | Reserve Crono/Frog/Ayla XP each | Unrecruited Magus XP |
| --- | ---: | ---: | ---: | ---: |
| Wait for departure | 0 | 0 | 0 | 0 |
| Attack until departure | 0 | 0 | 0 | 0 |
| Defeat with attacks before departure | 2,000 | 2,500 | 1,875 | 0 |

Source and native gold, all seven XP/TP totals, levels, HP/MP maxima and remaining
XP countdowns match in every route.
The 13 countdown/fear messages retain their normal-program order; attacks also
exercise DC's reaction after DB's turn-count flag. Both machines return to
scene 271. Full effect-frame parity and every reaction interleaving remain open.

The native recorded phase/AI/message/HP edges are identical before and after
these fixes: 46 edges for waiting, 97 for attacking until departure and 96 for
early defeat. Entry and zero-HP frame numbers do not move. Relative to source
entry, zero HP is two frames earlier for waiting, 142 earlier while attacking
until departure, and 148 later for early defeat. Those observations are retained
without adding source hardware stalls to native scheduling.

The source and native reports, frozen controls and inputs are retained under
`build/boss-scripted-death/`. These comparisons do not establish complete
phase-by-phase parity for every boss; see [the encounter audit](boss-phase-parity.md).

## Cartridge and regression measurements

The same-source control includes the existing checkpoint and presentation
updates. Its cartridge is 32,530,256 bytes; both reward fixes produce 32,530,480
bytes, a 224-byte increase. Initialized EWRAM remains 1,152 bytes, BSS 258,820
bytes and resident IWRAM 21,024 bytes. No buffer, scene-entry operation, audio
data change or per-frame discovery work is added.

The corrected cartridge's 43 non-Magus runtime samples cover 140,744 observed
frames without faults, missed commits, frame-budget overruns or avoidable
source-visible clipping. Peak work plus IRQ cost is 261,642 cycles against
the 280,896-cycle budget. The prepared Golem routes peak at 156,310 cycles
when waiting, 215,080 when attacking until departure and 214,904 for early
defeat. The checkpoint replay passes 724 checks with scene 172 excluded from
encounter loading and still included in compiled catalog verification.

The required `python tools/build.py --tests` build passes. Both the
standalone mGBA 0.10.5 Qt runner (`tools/checks/emulator_test.py --unit`) and the
independent headless core execute all 1,247,901 ARM assertions with zero failing
suites. The unit cartridge SHA-256 is
`cba2dd98f589dc4f307a0c29821dca8b2e9b20779554620484a0448a7689c6da`.
The corrected eligibility fixture compares awards against the ROM template's
existing XP rather than assuming every character starts at zero.

All 116 checkpoint pictures are byte-identical to the same-source control.
The 48 focused source/reference tests, repository Ruff and edited C units'
additional `-Wshadow -Wmissing-prototypes` checks pass. The playable cartridge
SHA-256 is `e59b7bad19a3bf7c7cc9640eb0a68ba1ea2db4299c8d88b60171118a009b6321`.
Its 335 frozen source inputs match the working tree at publication. The
consolidated record is `build/boss-scripted-death/verification.json`; the prior
playable cartridge and matching ELF/symbols/map remain under
`build/boss-scripted-death/previous-playable/bade477c406aaf35/`.
