# World-map labels and year knowledge

The USA SNES ROM is the authority for this behavior. REA evidence binds SHA256
`06d1c2b06b716052c5596aaa0c2e5632a027fee1a9a28439e509f813c30829a9`.
The location name uses the original label font and colors; the year placard
uses our normal compact text font. Both keep the original placement and
separate location/year presentation.

## Location name

Original C2:5628 selects the entrance's C6:F400 name. The banner is an OBJ
object with no background window, centered by its measured text width:

```
x = player world X - camera X - floor(text width /2)
y = player world Y - camera Y -48
```

C2:57C6's six original pieces all carry local Y=-48. The source OAM builder
clips at screen edges rather than moving the label inward. C2:2D18..2D29
sets palette colors 1..3: shadow14A5, antialias294A, body6B5A.

C2:5DC4 draws the name in the FF bank's 8x12 font. Each glyph is twelve rows
of 2bpp pixels, up to twelve wide: the left eight columns at FF:2060 + code*24
and columns 8..11 in a nibble of FF:3860 + (code/2)*24 (even codes the left
nibble, odd codes the right). The shadow, antialias and body are drawn into
the glyphs. C2:5E28 advances by C2:60E6[code-A0] (the space, EF, is 4).
`tools/extract_world_labels.py` exports the glyphs by ASCII code as
`ct_world_label_font` with `ct_world_label_advance`, 4,704 bytes in all. The
GBA writes only the ink pixels into the label canvas, so neighbouring glyphs'
blank columns overlap as on the SNES, and centres the summed advances.

## Which stops show it

C2:32CD finds the entrance whose 16x16 cell holds the miniature, but C2:329F
drops the name and the entrance unless `$0282` bit 1 is set. C2:3757-376E
latches that bit on each 8-pixel arrival: both of the top pair of property cells,
(x-8,y-8) and (x,y-8), must carry bit 2. Most entrances work from one stop of
the record's four: Crono's house from (440,272), not (432,272), and a few records
have none. The port keeps the latch in `world_entrance_gate`.

Leaving a location keeps the latch from the entrance the party used. On the
SNES (house-exit oracle: enter Crono's house from (440,272), walk out) `$0282`
still reads 2 on the frame the world map loads and 0 on the next, while the
screen stays black for about 45 frames before fading in. The party arrives at
(440,280), off the flagged cells, so no name appears. The GBA draws the map on
its first frame, so the scene load clears `world_entrance_gate`; otherwise the
old name showed for one frame. An exit that lands on flagged cells shows its
name from the first frame and keeps it.

## Long idle

The miniature has its own idle routine, separate from the placard. C2:35BD
counts frames with no direction held in $02B1, and every direction press
clears it at C2:3697 (a refused step included), as does world entry at
C2:2C3B. Below 240 the routine selects the ordinary standing animation for
the facing (C2:3987, table C2:39AA). At 240, C2:35CB starts animation A2
(C3:E1B8) once and parks the count at FE/FF: the miniature faces the camera
and raises its arms, C3:E240 and C3:E23B for 8, 8, 8, 8 and 24 frames,
looping until the next press. The GBA extracts A2 as the miniature's third
action and keeps the same counter. On the SNES (the house-exit oracle state)
it starts about four seconds after the last step.

C2:35CB starts A2 with a fixed index, not one offset by the facing, so the
miniature turns to the camera from every direction; the facing byte ($28)
is left alone and the next press resumes it. An oracle probe from the
house-exit state, one step up, down, left and right, gave the same timing in
all four: the step ends on frame 5, $02B1 is 1 on frame 6, A2 (C3:E1B8)
starts on frame 245 (the 240th still frame), its frames change after 8, 8, 8,
8 and 24 frames, and it loops on frame 301. The port draws A2 in every
facing from the same counter. The followers keep their own counters,
$02B2 and $02B3, with idles A3 (C2:3CA5) and A4 (C2:3CC5); the world map
does not show them.

C3:E240 draws OBJ chip 60. That is not packet tile 60, which is the start of
Robo's band in the C6:FDF0 world-PC packet: world entry loads Crono's extra
pose, packet tiles E0,E1/F0,F1, into OBJ tiles 60,61/70,71 (original VRAM
2C00). The extractor remaps that range the same way.

## Idle year placard

The year is an ambient world object, separate from the name. Its script is
loaded through C6:FFE0; object animation IDs75..7B select original date
graphics through C3:E000. Its screen anchor is(8,192), with a16px-high framed
plate. The GBA preserves the32px bottom margin at(8,128), reflowing the source
bevel/rivets around our normal font. No screenshot supplies the frame pixels.

The hidden script arm increments counter1BF7. Once it reaches120, the next
object visit uses the drawing arm. The original movement routine C2:36E7
resets the counter when a walking step starts; the plate remains visible while
standing still and disappears when walking. The GBA mirrors that saturated
counter and first subsequent show visit, pausing it with field overlays.

| Era | Before knowledge | Revealed by |
| --- | --- | --- |
| Present |1000 A.D. already available| New Game |
| Middle Ages |`?`| Persistent global1F6 bit0 |
| Future |`?`| Story reaches0x36 |

The initial600 A.D. reveal is scene114, actor8 in Truce's north residence.
After the year600 dialogue, its original read/set/write sequence changes
7F:01F6 bit0. C2:26D6 mirrors that byte into1BAD for the world script; it is
not global index7. A later castle event also sets the same persistent flag.
FRAM serialization already includes this flag.

The Select overview uses separate strings such as `A.D. 600` and `??????`.
Those strings do not define the walking map's year placard or its position.

Local retained evidence includes `build/re/rea-world-banner-placement-mcp.json`,
`rea-world-text-palette-mcp.json`, `rea-year-*.json`, direct decompressed world
script packets and `world-year-findings.md`. The native implementation uses
hardware OBJs and the existing double-buffered text canvas. The placard's
frame is written to that canvas as whole 8-pixel tile words, with a precomputed
repeating middle. Drawing it one pixel at a time cost ~170k cycles and dropped
a frame each time the placard appeared; it now costs ~28k, and the canvas
bytes are unchanged.
