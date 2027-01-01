/* The Theater page's movies. A movie needs nearly all working RAM, so the game
   is not kept: a small record survives it, the cartridge restarts, and main
   opens the Theater page again from that record. */
#include "theater.h"
#include "game.h"
#include "movie_player.h"
#include "platform.h"

enum { THEATER_MOVIES = 10, RETURN_MAGIC = 0x54414548 };

/* Movies by DS movie number; build/generated/theater_movies.s. */
extern const void *const ct_theater_movies[THEATER_MOVIES];

typedef struct RestartRecord {
    uint32_t magic;
    uint32_t check;
    TheaterReturn back;
} RestartRecord;

/* RAM is undefined at power on, so the record carries a checksum. */
static RestartRecord record __attribute__((section(".restart_record"), aligned(4)));

static uint32_t record_check(void)
{
    const uint8_t *bytes = (const uint8_t *)&record.back;
    uint32_t sum = RETURN_MAGIC;
    for (unsigned i = 0; i < sizeof(record.back); i++) {
        sum = sum * 31 + bytes[i];
    }
    return sum;
}

void theater_play(unsigned number, const TheaterReturn *back, int snes)
{
    record.back = *back;
    record.check = record_check();
    record.magic = RETURN_MAGIC;
    if (number < THEATER_MOVIES) {
        enum { SECOND_ENDING = 2 };
        extern const uint8_t ct_sword_caption[];
        const uint8_t *caption = snes && number == SECOND_ENDING ? ct_sword_caption : 0;
        (void)movie_play(ct_theater_movies[number], GAME_KEY_B | GAME_KEY_START, caption);
    } else {
        REG16(0x04000208) = 0;
    }
    platform_restart();
}

int theater_returned(TheaterReturn *back)
{
    int valid = record.magic == RETURN_MAGIC && record.check == record_check();
    record.magic = 0;
    if (valid) {
        *back = record.back;
    }
    return valid;
}
