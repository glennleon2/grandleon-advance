#ifndef CTA_AUDIO_H
#define CTA_AUDIO_H
#include <stdint.h>

/* Native GBA music: the original sequence bytecode, interpreted on the ARM at
   the original 190.5 Hz tick, voiced by the original samples and mixed to
   DirectSound A (left) / B (right) at 13379 Hz, 224 samples per frame.
   Sound effects run the driver's effect bytecode on voices 4-7. */
enum { AUDIO_RATE = 13379, AUDIO_FRAME_SAMPLES = 224, AUDIO_TRACKS = 8 };

/* Debugger-visible state, see docs/debugging.md. */
extern volatile uint32_t g_audio_debug[24];

/* Start DirectSound and install the audio VBlank handlers. */
void audio_init(void);

/* A mixed page kept beyond the resident ones. */
enum { AUDIO_RESERVE_PAGES = 2 };

typedef struct AudioReservePage {
    int8_t left[AUDIO_FRAME_SAMPLES] __attribute__((aligned(4)));
    int8_t right[AUDIO_FRAME_SAMPLES];
} AudioReservePage;

/* Prepare a page after presenting, while command production waits for the named VBlank.
   With `reserve`, AUDIO_RESERVE_PAGES pages that stay the audio's for as many VBlanks
   after the last call, time to spare goes into pages for the frames after it. */
void audio_prepare_present(uint32_t vblank, AudioReservePage *reserve);
/* Requests are queued for the audio frame committed at the next VBlank.
   An original sound command ($1E00-$1E03): $10/$11/$14/$15 play, $80-$83 fades, $88 condition,
   $F0/$F1 stop. */
void audio_command(uint8_t command, uint8_t a, uint8_t b, uint8_t c);
/* A location record's song with this bit set leaves the music as it is. */
enum { AUDIO_SONG_KEEP = 0x80 };
/* The song a location's own record asks for, AUDIO_SONG_KEEP included. */
uint8_t audio_scene_song(uint16_t scene);
/* Field scene load (original C0/1B53): full volume, then the location's song unless its record says
 * keep. */
void audio_scene(uint16_t scene);
/* Original event opcodes E8-EE with their operand bytes. */
void audio_event(uint8_t opcode, uint8_t a, uint8_t b, uint8_t c);
uint8_t audio_song(void);
/* The song command $14/$15 saved for a later start to resume, 0xFF none. */
uint8_t audio_saved_song(void);
/* The music fade level (0-255) in effect once any running fade ends. */
uint8_t audio_music_level(void);
/* Native equivalents of the driver's output ports 1/3, published before
   each sequencer tick (SPC $02C5-$02DE). Low byte is the music fade count;
   high byte folds active music voices into bits0-3 and effects into4-7. */
uint16_t audio_status(void);
/* Normal-driver output port2 (SPC $02D4): high nibble is the largest FA
   condition seen, low nibble is the F9 song marker ($7B). Published before
   each sequencer tick, including pause. C3 F5 waits on its low nibble. */
uint8_t audio_port2(void);
/* Config "Sound" Mono ($2990 bit 3): every voice centred, as the driver's
   mono mode does. Takes effect at the next mixed tick. */
void audio_set_mono(int mono);

#endif
