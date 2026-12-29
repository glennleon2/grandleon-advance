# Battle, dialogue and rest presentation

## Lavos shell detail

Scene 467's stage uses palette row 7 from the original room. Entries 4, 6 and 8
form the red highlight, muted red and dark outline of its flesh. Classifying the
palette by a brightness and red/green threshold turned the muted red and its dark
outline green. Averaging red pixels with nearby green pixels during reduction
removed more of the fine lines.

`tools/lavos_stage_assets.py` keeps that source ramp out of the green conversion
and averages it separately where it covers at least a quarter of an output pixel.
The shell's closed and open mouth pictures use the same rule. The shell palette,
positions and sampler remain shared; there is no per-frame work or new RAM buffer.

The final shell packet stores 12,836 bytes instead of 12,852 and expands to 16,064
bytes instead of 16,128. Decoding the packet read from the linked cartridge equals
the generated tile block byte for byte. The source floor, sky and inner-body data
keep their existing format.

## Camera ownership

Party framing measures the pose saved at battle entry while following the actor's
current feet. Marle's jumping cells therefore do not change the camera's bounds.
Actual movement across the arena still reframes it. Victory and defeat retain the
last battle view while result poses play.

A field camera seek or scripted scroll can leave a held crop different from the
ordinary following crop. On handing control back, the held crop is anchored to the
final scripted view. A scroll whose middle crop cuts off the lead can keep its
fully visible held crop until the script releases it. The first manual step no
longer replaces that view with a centered crop and then raises it again. Battle
seeks keep their formation framing, and DS-centered views keep their own crop.

The Dorino fixture starts at the innkeeper's interaction point, chooses to stay,
waits through the original rest script and walks to the front door as soon as
control returns. It observes 661 rest updates and 346 departure updates. The
camera never moves upward during departure. ARM fixtures also exercise the same
handoff in Truce and Porre room bounds. Ordinary front-door traces in scenes 138,
116 and 156 stay steady until the destination takes the display.

## Dialogue windows

The VM finishes a message before the renderer finishes its four closing frames.
Clearing the L/R side flag at that first boundary moved the remaining closing
frames back to the original edge. The flag now lasts until the renderer opens the
next window. Both L and R retain the selected edge through all four closing frames.

Arena of the Ages binary choices use two columns on one line beneath their
question. Its longer tier lists retain the small vertical answer window. The
layout is shared with the existing answer renderer and controller navigation.

## Reward music and rest tails

[DIV-049](source-divergences.md#div-049-reward-fanfares-return-to-the-saved-bgm-when-they-end)
describes the shared saved-song handoff for reward banners and the dialogue between
them. It is independent of room IDs and gift IDs. The three tracking bytes occupy
existing `WorldState` padding.

The inn sleeping tune is song `2B`; scene 138's original script 183 starts it at
`05E0`. Its fading reverb eventually falls below a whole step of the GBA's byte
output. The SNES mixer's quiet, unvoiced tail now carries fractional output error
between samples, keeping the average signal instead of dropping it into isolated
rounded steps. Exact zero clears the residual and remains silent. Voiced sound,
full-volume output and the DS mixer retain ordinary rounding. Source samples,
sequences and envelopes are unchanged.

The byte converter retains its rounding and soft-clip arithmetic. Its compact loop
is verified against that arithmetic for every slice size from 1 to 71, both output
shifts, both channels and clipped samples. A quarter-step test signal retains its
average, while exact silence and voiced output stay unchanged. The correction
runs from cartridge code; the converter remains resident ARM assembly.

## Budget and verification

The cartridge grows from 33,421,024 to 33,422,072 bytes, leaving 132,360 bytes under
32 MiB. `WorldState` remains 90,064 bytes. Total EWRAM remains 260,776 bytes; IWRAM
falls from 30,712 to 30,672 bytes. The audio residual fits existing alignment space.

The combined Lavos scene-entry trace changes from 254,908 to 254,981 cycles, an
increase of 73 cycles. Scene entry must clear reward ownership so a preceding
room cannot resume an old fanfare's parent song; no expansion buffer is added.

A 900-frame Lavos replay has 900 commits, no late commits or over-budget frames,
and a maximum of 214,868 work-plus-IRQ cycles, against 215,450 before the changes.
The complete Dorino rest fixture measures at most 257,830 main-frame-plus-audio
cycles, below the 280,896-cycle frame budget.

Reproducible focused checks:

- `python tools/checks/test_lavos_shell_details.py`
- `python tools/checks/test_battle_pose_camera.py`
- `python tools/checks/test_camera_handoff.py`
- `python tools/checks/test_reward_music.py`
- `python tools/checks/test_audio_tail_precision.py`
- `python tools/checks/dialogue_swap_close_test.py`
- `python tools/checks/inn_rest_route_test.py`
- `python tools/checks/dialogue_video_test.py`

Build and full verification use `python tools/build.py`, `python tools/build.py
--tests` and `python tools/verify.py`. The additional strict warning pass is clean
for audio and world code. The renderer still has existing shadow warnings in
unrelated field-layer, ambient and RGB helpers; its regular warning-as-error build
passes.
