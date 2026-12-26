# Health and safety page

At power on the cartridge shows a health and safety page, then continues into
the original title's black lead-in (112 frames) and the title. The page is
shown once per power on: a soft reset, a game over or the title's own return
paths go straight to the lead-in.

## Source

`tools/make_health_page.py` draws the page and writes
`health_warning_assets.c`. Its text, layout and warning triangle are in that
file, and its letters in `data/health-page-letters.txt`: a heavy sheet for the
heading, a tall one, and small capitals. All of them were drawn for this port, in
the style of the page of later GBA cartridges, whose wording it keeps.

## Storage

The inked rows are stored at 1bpp in bands of one ink each: body text (slot 1),
the address (slot 2) and the prompt (slot 3, which pulses). A deflate packet
holds them. At power on the packet is inflated into the render scratch
(`render_storage_scratch`) and expanded once into 600 BG0 4bpp tiles in a 30x20
map. Nothing is decoded after that; each frame only sets BLDCNT/BLDY and, while
the prompt pulses, queues one palette word.

## Timing

Later GBA cartridges set the pace, in frames after the page appears:

| Frame | What happens |
| --- | --- |
| 0-29 | Fades in from white: BLDY = 16 - ceil(t*16/30), whitening. |
| 120 | "Press any button to continue." starts pulsing. Buttons count only from here. |
| 120 on | One pulse per 60 frames: the prompt goes from paper to black in 30 frames (ceil(t*16/30) of 16) and back. |
| press | Fades to black over 30 frames: BLDY = ceil(t*16/30), darkening. |

Opening the developer checkpoint menu during the page dismisses it; leaving
the menu resumes the black lead-in.

## Test harness

Tests that boot to the title without input call
`tools/checks/emulator_test.py:pass_health_warning`, which presses A until the
page's phase (`health_warning.phase`) is done. `skip_startup` needs no
change: its Start presses dismiss the page.
