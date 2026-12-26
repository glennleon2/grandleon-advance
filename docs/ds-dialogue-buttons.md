# DS dialogue button substitutions

The source controls `C6 99` through `C6 9C` decode to glyphs `0199` through
`019C`. They substitute the current configured action button, rather than
printing one fixed letter. The native renderer's glyph handler is ARM9
`02038B64`. Its branch table at `02038B94` dispatches these four glyphs through
the entries at `02038C20` through `02038C2C`.

## Native bindings

The initialization at `0202E8B0` reads the configuration pointer through
`020708D0` and stores four byte pointers in dialogue context `02070908`:

| Source control | Context pointer | Configuration byte | Default byte | Default label |
| --- | ---: | ---: | ---: | --- |
| `C699` | `74` | `04` | `80` | A |
| `C69A` | `78` | `06` | `08` | B |
| `C69B` | `7C` | `05` | `40` | X |
| `C69C` | `80` | `08` | `04` | Y |

`02029788` publishes the configuration at root state offset `0880`. The
default initializer `0202A158` through `0202A194` writes those button values
at root offsets `0884`, `0886`, `0885` and `0888` respectively.

The getter reads each selected byte, then maps values `80`, `08`, `40` and
`04` to label strings at `0205FA58`, `0205FA5E`, `0205FA61` and `0205FA64`.
Those strings contain the Shift-JIS fullwidth letters A, B, X and Y. This
explains why replacing every input control with a fixed source letter would
lose the DS configuration behavior.

All addresses here use the actual ARM9 load base `02000000`, as recorded by
the supplied ROM header. The earlier saved `dialogue-native-controls.txt`
analysis used `02004000`, so its displayed code and literal addresses are
`4000` higher than the corresponding addresses in this report. Its ARM9
image bytes and hash still refer to the same decoded image.

## Existing GBA controls

The three first-rejected messages with `C699` are `mesi0` rows 3 and 4 and
`mest0` row 121. They describe catching the rat, activating the switch and
using a Gate. Their source default is A, and the existing port uses A for
these actions. `mesi0` row 41 also contains `C699` in its later pages.

The only `C69C` occurrences in the compiled banks are `mesi0` rows 36 and 41.
Both describe the Epoch time gauge. The port opens that gauge with R:

- `src/world/world.c`, `vehicle_keys`, maps `GAME_KEY_R` to source input `0001`.
- `src/world/world_vehicle.inc`, the branch following the `C2/45C7` comment, opens
  screen mode `08` when that input is set.
- `tools/checks/world_vehicle_route_test.py` already replays R to open the gauge
  and B to cancel it.

The gauge's destination selection uses the Control Pad. Its input adapter
repurposes the physical shoulders, so the source instruction naming L and R
as destination selectors must also be adapted in these two messages.

The corresponding GBA instruction text is:

```text
Press the R Button to display the Time Gauge.
Then, use the +Control Pad to select an era.
```

The relevant pages of row 41 become:

```text
R Button:
Display time gauge.

+Control Pad:
Select destination in time.

A Button:
Board, disembark, or activate time warp.
```

The introductory and final pages remain the source text. Mapping `C69C`
to R is specific to these Epoch instructions. The port's missing X/Y face
buttons have other mappings in the dance, mimic and Factory activities;
this does not establish one global GBA replacement for source Y or X.
No `C69A` or `C69B` mapping is needed by the remaining message set.

## Factory codes

The Factory's terminals take the SNES face buttons, and `field_event_keys` in
`src/world/world.c` reads L as X and R as Y there. The three messages that name the
buttons are written with the GBA ones at extraction, by `FACTORY_CODES` in
`tools/dream_text.py`:

| Message | Source | Port |
| --- | --- | --- |
| `mesk3` 62, crane prompt | A, B, X, or Y | A, B, L, or R |
| `mesk3` 63, door code | X A B Y | L A B R |
| `mesk3` 64, crane codes | X A / B B | L A / B B |

The crane prompt also drops "labeled with the letters", so it fits one window.
The door's own prompt, `mess0` 57, names no button and keeps the DS wording.

## Verification

`tools/checks/test_ds_button_bindings.py` verifies the native dispatch entries,
context pointer assignments, configuration base, default byte assignments
and all four source label strings. Its three tests pass. These are static
source checks; they do not claim a DS runtime replay or an executed GBA
dialogue branch.

Focused instruction observations are retained in
`build/re/nds/remaining-buttons-rea-evidence.json`, bound to ARM9 SHA-256
`4c5b89f97ef65ff14f0da9b3b27412857f875e8b2f9bd4b29233ce2379dddfb5`:

- Pointer initialization: `ev_15e476766d7bc6b89d9b441e86a79ad7888d90b5b4eefe43973d258d73188e30`.
- Getter and label pointers: `ev_7c37bec7cecf8e12f0299ab5540aa707f0d420cc5c3628b15cdf46a7d2cba1d3`.
- Configuration and defaults: `ev_2a089242d0677cce842566c4e4522aaaf8a3753f6767b91fc31cadfdd800f5fc`.
- Complete four-glyph dispatch: the final observation in the retained bundle.
