# Offline DS movie decoding

`python tools/checks/nds_movies.py` exports every picture of all ten cartridge
MODS files as 256x192 RGB888, at their original rate of about 15 pictures a
second. The sound is exported as complete 32 kHz 16-bit stereo in a WAV file and
as one signed little-endian file per channel. Pictures are decoded in order,
because most are changes to the ones before them.

`tools/ModsExtract.cs` is a wrapper around the sources of
[Gericom/MobiclipDecoder](https://github.com/Gericom/MobiclipDecoder) at commit
`c88b67d3cca93de03d286f67f01ee40da605f5ae`, which `tools/setup_toolchain.py`
fetches. The .NET Framework compiler builds it on Windows, and Mono elsewhere.
The decoder hands its pictures over in the bitmap type of the Windows graphics
library; `tools/DecodedPicture.cs` provides the few members it uses, so that no
system needs that library. The provenance of each movie records the hashes of
all compiled sources, the original file, its header and the outputs. Stale
exports are moved to a separate directory instead of being reused.

For these sources, the packet header's audio count is a count of groups, each
containing one SX packet per channel. The wrapper decodes `count × channels`.
This is established by exhausting each packet through at most three alignment
bytes and comparing decoded sample duration with the source frame clock.
The upstream interactive Form1 loop decodes only `count`, which produces half
of the stereo audio and leaves source bytes unused. The offline wrapper does
not copy that bug. All ten exports have equal channel lengths; no silence
padding or source sample truncation is needed.

The complete export contains9,411 frames, about627.4 seconds. Header and packet
bounds, exact frame and audio packet counts, PCM format, both channel contents,
duration agreement and output identities are checked. Outputs are under
`build/generated/nds/movies-decoded/`, with `manifest.json` indexing them.
Partial failed exports remain visibly separate and are never accepted as a
verified cache. Decoder failures propagate rather than becoming blank frames
or silent audio.

This is an offline asset conversion pipeline. It does not establish native
GBA movie playback or pixel-exact agreement with Nintendo DS hardware. Native
compression, resolution, timing and audio adaptation require their own playback
validation.
