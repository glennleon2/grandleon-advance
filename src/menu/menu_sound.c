#include "menu_sound.h"
#include "audio.h"

/* Effects of command $18 play on voices 7-6, those of $19 on voices 5-4. */
enum { PLAIN_EFFECT = 0x18, SECOND_EFFECT = 0x19, CENTRE = 0x80 };

enum {
    SELECT_EFFECT = 0x00,
    REFUSED_EFFECT = 0x01,
    HP_EFFECT = 0x06,
    MP_EFFECT = 0x07,
    TRADED_EFFECT = 0x55,
    SAVED_EFFECT = 0x8A,
    EQUIPPED_EFFECT = 0xB5
};

static uint8_t answered;

static void play(unsigned command, unsigned effect)
{
    audio_command((uint8_t)command, (uint8_t)effect, CENTRE, 0);
    answered = 1;
}

void menu_sound_begin(void)
{
    answered = 0;
}

void menu_sound_end(int changed)
{
    if (changed && !answered) {
        menu_sound_select();
    }
}

void menu_sound_select(void)
{
    play(PLAIN_EFFECT, SELECT_EFFECT);
}

void menu_sound_refused(void)
{
    play(PLAIN_EFFECT, REFUSED_EFFECT);
}

void menu_sound_equipped(void)
{
    play(PLAIN_EFFECT, EQUIPPED_EFFECT);
}

void menu_sound_traded(void)
{
    play(PLAIN_EFFECT, TRADED_EFFECT);
}

void menu_sound_restored(int hp)
{
    play(SECOND_EFFECT, hp ? HP_EFFECT : MP_EFFECT);
}

void menu_sound_saved(void)
{
    play(SECOND_EFFECT, SAVED_EFFECT);
}
