#include "dialogue_portrait.h"
#include "dialogue_control.h"
#include "story_state.h"

enum {
    PARAMETER = 1,
    INDENT_CONTROL = 2,
    PARTY_NAME = 0x13,
    PARTY_NAMES = 7,
    LEADER_NAME = 0x1A,
    SECOND_NAME = 0x1B,
    THIRD_NAME = 0x1D
};

/* The message's next character, past the operands of a control. */
static const char *text_next(const char *s)
{
    unsigned c = (unsigned char)*s++;
    unsigned operands = c == PARAMETER ? 1 : dialogue_is_pause(c) ? 2 : 0;

    while (operands-- && *s) {
        ++s;
    }
    return s;
}

static int page_ends(char c)
{
    return c == '\f' || c == '\v';
}

/* The name code of the member that a "name of party slot n" code stands for. */
static unsigned party_name_code(const EventVm *v, unsigned code)
{
    if (code == LEADER_NAME) {
        return PARTY_NAME + (v->system[SAVED_PARTY] & 7);
    }
    if (code >= SECOND_NAME && code <= THIRD_NAME) {
        return PARTY_NAME + (v->system[SAVED_PARTY + code - SECOND_NAME] & 7);
    }
    return code;
}

/* Whether a page opens with `name` and a colon. */
static int page_names(const EventVm *v, const char *page, const char *name)
{
    while (*name) {
        unsigned c = (unsigned char)*page++;
        /* SNES speaker captions use capitals. Both scripts share the portrait
           rows, whose initial letter selects the search range. */
        unsigned expected = (unsigned char)*name++;
        if (expected >= 'a' && expected <= 'z' && c >= 'A' && c <= 'Z') {
            c += 'a' - 'A';
        }
        if (c != expected) {
            return 0;
        }
        if (c == PARAMETER && party_name_code(v, (unsigned char)*page++) != (unsigned char)*name++) {
            return 0;
        }
    }
    return *page == ':';
}

/* Whether a page opens with a name at all: a short run of words and a colon. A line
   set in from the edge is a heading or a choice. */
static int page_is_named(const char *page)
{
    enum { NAME_LENGTH = 24 };

    if (*page == ' ') {
        return 0;
    }
    for (unsigned length = 0; length < NAME_LENGTH && *page; ++length) {
        if (*page == ':') {
            return length != 0;
        }
        if (*page == '\n' || *page == '\r' || *page == '.' || *page == '!' || *page == '?' ||
            page_ends(*page)) {
            return 0;
        }
        page = text_next(page);
    }
    return 0;
}

/* The opening of the last page, up to the one on screen, that names its speaker. */
static const char *named_page(const EventVm *v)
{
    const char *s = v->dialogue_source;
    const char *end = s + v->dialogue_offset;
    const char *named = 0;
    int opens = 1;

    while (s < end && *s) {
        if (opens && *s != '\n' && *s != INDENT_CONTROL) {
            opens = 0;
            if (page_is_named(s)) {
                named = s;
            }
        }
        if (page_ends(*s)) {
            opens = 1;
        }
        s = text_next(s);
    }
    return named;
}

/* How many pages of the message come before the one on screen. */
static unsigned pages_before(const EventVm *v)
{
    const char *s = v->dialogue_source;
    const char *end = s + v->dialogue_offset;
    unsigned pages = 0;

    while (s < end && *s) {
        pages += page_ends(*s) != 0;
        s = text_next(s);
    }
    return pages;
}

/* Whether a message is a notice, set in from the margin, rather than speech. */
static int message_is_notice(const char *s)
{
    enum { MARGIN = 4 };

    if (*s == INDENT_CONTROL) {
        return 1;
    }
    for (unsigned i = 0; i < MARGIN; ++i) {
        if (s[i] != ' ') {
            return 0;
        }
    }
    return 1;
}

static unsigned object_sprite(const EventVm *v, unsigned object)
{
    const EventActor *actor = v->actors + object;

    if (object >= v->actor_count || !actor->defined || !actor->visible) {
        return DIALOGUE_ANY_ID;
    }
    return actor->sprite;
}

/* The room's own object says lines that several people share, such as the chant around the
   statue of Medina: the one spoken to calls it. Members call it for what they find. */
static unsigned caller_sprite(const EventVm *v)
{
    enum { FIRST_OTHER_SPRITE = 7 };

    unsigned caller = v->dialogue_actor < v->actor_count ? v->threads[v->dialogue_actor].caller : 0;
    unsigned sprite = caller ? object_sprite(v, caller - 1) : DIALOGUE_ANY_ID;

    return sprite < FIRST_OTHER_SPRITE ? DIALOGUE_ANY_ID : sprite;
}

/* Members who are not in a room have an actor there without a place, which is not
   shown whatever its flags say. */
static int sprite_is_shown(const EventVm *v, unsigned sprite)
{
    for (unsigned i = 0; i < v->actor_count; ++i) {
        const EventActor *actor = v->actors + i;
        if (actor->defined && actor->visible && actor->positioned && actor->sprite == sprite) {
            return 1;
        }
    }
    return 0;
}

/* A script object without a picture often speaks for someone in the room, as for
   Spekkio in his changing forms. The name then says who, and the room which form. */
static int sprite_applies(const EventVm *v, const CtDialogueSpeaker *row, unsigned sprite)
{
    if (row->sprite == DIALOGUE_ANY_ID || row->sprite == sprite) {
        return 1;
    }
    return (row->name || row->message != DIALOGUE_ANY_ID) && sprite == DIALOGUE_ANY_ID &&
           sprite_is_shown(v, row->sprite);
}

static int row_applies(const EventVm *v, const CtDialogueSpeaker *row, unsigned sprite)
{
    return (row->bank == DIALOGUE_ANY_BANK || row->bank == v->text_table) &&
           (row->message == DIALOGUE_ANY_ID || row->message == v->dialogue_index) &&
           (row->scene == DIALOGUE_ANY_ID || row->scene == v->scene) &&
           (!row->first_page || pages_before(v) >= row->first_page) &&
           sprite_applies(v, row, sprite);
}

static int shown_portrait(unsigned portrait)
{
    return portrait == DIALOGUE_NOBODY ? DIALOGUE_NO_PORTRAIT : (int)portrait;
}

int dialogue_portrait(const EventVm *v)
{
    if (!v->dialogue_active || !v->dialogue_source || v->special_active) {
        return DIALOGUE_NO_PORTRAIT;
    }
    const char *page = named_page(v);
    /* Only a row for the very message gives a notice a picture, as for a sheet that
       opens with a centred title. */
    int notice = !page && message_is_notice(v->dialogue_source);
    unsigned sprite = object_sprite(v, v->dialogue_actor);
    unsigned initial = page ? (unsigned char)*page : 0;

    for (unsigned i = ct_dialogue_speaker_first[initial];
         i < ct_dialogue_speaker_first[initial + 1]; ++i) {
        const CtDialogueSpeaker *row = ct_dialogue_speakers + i;
        if (notice && row->message == DIALOGUE_ANY_ID) {
            continue;
        }
        /* Whether the row applies can take a look at everyone in the room, so it is
           asked last. */
        if ((!page || page_names(v, page, row->name)) && row_applies(v, row, sprite)) {
            return shown_portrait(row->portrait);
        }
    }
    if (sprite == DIALOGUE_ANY_ID) {
        sprite = caller_sprite(v);
    }
    if (!page && !notice && sprite < ct_dialogue_sprite_portraits_count) {
        return shown_portrait(ct_dialogue_sprite_portraits[sprite]);
    }
    return DIALOGUE_NO_PORTRAIT;
}

/* Whether an object in the room is drawn with the sprite of a portrait. */
static int object_has_portrait(const EventVm *v, unsigned object, int portrait)
{
    if (object >= v->actor_count) {
        return 0;
    }
    unsigned sprite = object_sprite(v, object);

    return sprite < ct_dialogue_sprite_portraits_count && v->actors[object].visible &&
           v->actors[object].positioned && !v->actors[object].dead &&
           shown_portrait(ct_dialogue_sprite_portraits[sprite]) == portrait;
}

unsigned dialogue_speaker(const EventVm *v)
{
    int portrait = dialogue_portrait(v);

    if (portrait == DIALOGUE_NO_PORTRAIT || object_has_portrait(v, v->dialogue_actor, portrait)) {
        return v->dialogue_actor;
    }
    for (unsigned i = 0; i < v->actor_count; ++i) {
        if (object_has_portrait(v, i, portrait)) {
            return i;
        }
    }
    return v->dialogue_actor;
}

const CtBattleFace *battle_face(unsigned sprite)
{
    for (unsigned i = 0; i < ct_battle_face_sprites_count; ++i) {
        if (ct_battle_face_sprites[i].sprite == sprite) {
            return ct_battle_faces + ct_battle_face_sprites[i].face;
        }
    }
    return 0;
}
