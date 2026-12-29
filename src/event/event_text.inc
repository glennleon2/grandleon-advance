/* Dialogue text: lookup, names, pages and choices. Part of event_vm.c. */

static const char *lookup_text(uint32_t table, unsigned id)
{
    if (table & 0x80000000u) {
        return dream_text(table & 255, id);
    }
    unsigned lo = 0, hi = event_text_count;
    /* The extractor orders records by (table,index). A message near the
       end of the catalog must not scan hundreds of cartridge records. */
    while (lo < hi) {
        unsigned mid = (lo + hi) >> 1;
        const EventTextRecord *r = event_texts + mid;
        if (r->table < table || (r->table == table && r->index < id)) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo < event_text_count && event_texts[lo].table == table && event_texts[lo].index == id
               ? event_texts[lo].text
               : 0;
}

static void append(char *out, unsigned *n, const char *s)
{
    while (*s && *n < EVENT_TEXT_CAPACITY - 1) {
        out[(*n)++] = *s++;
    }
}

static void number(char *out, unsigned *n, unsigned value)
{
    char b[12];
    unsigned k = 0;
    do {
        b[k++] = (char)('0' + value % 10);
        value /= 10;
    } while (value);
    while (k && *n < EVENT_TEXT_CAPACITY - 1) {
        out[(*n)++] = b[--k];
    }
}

/* An item name as the field message prints it. The name's leading
   "<TYPE>" label stands for the type glyph original names carry as their
   first byte (CC:2EB1): the message prints that glyph as one icon byte
   (DIALOGUE_ICON_FIRST + icon) in front of the bare name. */
static const char *field_item_name(const char *name)
{
    if (*name == '<') {
        const char *end = name;

        while (*end && *end != '>') {
            ++end;
        }
        if (*end) {
            name = end + 1;
        }
    }
    while (*name == ' ') {
        ++name;
    }
    return name;
}

static void append_item_name(char *out, unsigned *n, unsigned item)
{
    const CtArenaEquipment *gear = arena_equipment(item);
    unsigned icon = shop_item_icon(item) - SHOP_ICON_FIRST;

    if (icon < SHOP_ICON_COUNT && *n < EVENT_TEXT_CAPACITY - 1) {
        out[(*n)++] = (char)(DIALOGUE_ICON_FIRST + icon);
    }
    append(out, n, field_item_name(gear ? gear->name : event_item_names[item]));
}

static void page(EventVm *v)
{
    const char *s = v->dialogue_source;
    unsigned p = v->dialogue_offset, n = 0, c, id;
    if (!s) {
        v->dialogue_text[0] = 0;
        return;
    }
    while ((c = (unsigned char)s[p]) != 0 && c != '\f' && c != '\v' &&
           n < EVENT_TEXT_CAPACITY - 20) {
        p++;
        if (c == 1) {
            id = (unsigned char)s[p++];
            if (id >= 0x13 && id <= 0x19) {
                append(v->dialogue_text, &n, v->names[id - 0x13]);
            } else if (id == 0x1A) {
                append(v->dialogue_text, &n, v->names[v->system[SAVED_PARTY] & 7]);
            } else if (id >= 0x1B && id <= 0x1D) {
                append(v->dialogue_text, &n, v->names[v->system[SAVED_PARTY + id - 0x1B] & 7]);
            } else if (id >= 0x0D && id <= 0x0F) {
                unsigned k, value = 0;
                for (k = 0; k < id - 0x0C; k++) {
                    value |= (unsigned)v->system[0x200 + k] << (k * 8);
                }
                number(v->dialogue_text, &n, value);
            } else if (id == 0x1F) {
                append_item_name(v->dialogue_text, &n, v->local[0]);
            } else if (id == 0x20) {
                append(v->dialogue_text, &n, name_letters_name(v->names, EVENT_EPOCH_NAME_SLOT));
            } else if (id == 0x21) {
                const char *name = dream_text_item_name(v->dream_text_item);
                if (name) {
                    append(v->dialogue_text, &n, name);
                }
            }
        } else if (dialogue_is_pause(c)) {
            /* Pause operands remain on the page for the typewriter. */
            v->dialogue_text[n++] = (char)c;
            v->dialogue_text[n++] = s[p++];
            v->dialogue_text[n++] = s[p++];
        } else if (c == 4) {
            --p;
            break;
        } /* 03 00: left unconsumed, the page closes itself. */
        else {
            v->dialogue_text[n++] = (char)c;
        }
    }
    v->dialogue_text[n] = 0;
    v->dialogue_offset = (uint16_t)p;
}

enum { NOTICE_MIN_INDENT = 4 };

int event_dialogue_is_notice(const EventVm *v)
{
    /* The page on screen, names and numbers already substituted: a notice
       can follow spoken pages in one message, as Mom's "Received 200 G!".
       The DS script puts the centring blanks of some notices on a line of
       their own above the words ("    \nObtained 200 G!"). */
    const char *s = v->dialogue_text;
    unsigned spaces = 0;

    if (!v->dialogue_source) {
        return 0;
    }
    while (*s == '\n' || *s == 2 || *s == ' ') {
        spaces += *s == ' ';
        ++s;
    }
    if (spaces < NOTICE_MIN_INDENT || !*s) {
        return 0;
    }
    while (*s) {
        unsigned c = (unsigned char)*s++;
        if (dialogue_is_pause(c)) {
            /* A typing pause and its two-byte count. */
            if (!s[0] || !s[1]) {
                return 0;
            }
            s += 2;
        } else if (c == '\n' || c == '\f' || c == '\v' || c == '\r') {
            return 0;
        }
    }
    return 1;
}

/* The body offset of what a ROM script runs once the window on screen closes,
   or 0. The text op holds its thread's pc until then. */
static unsigned after_dialogue(const EventVm *v)
{
    const EventThread *thread;
    const EventProgram *program = v->program;
    unsigned pc, next;

    if (!v->dialogue_active || !program || v->dialogue_actor >= v->actor_count) {
        return 0;
    }
    if (program->scene >= 512 && dream_event_program(program->scene) == program) {
        return 0;
    }
    thread = v->threads + v->dialogue_actor;
    pc = thread->pc;
    if (thread->builtin || pc >= program->size || program->body[pc] != v->dialogue_op) {
        return 0;
    }
    next = pc + lengths[v->dialogue_op];
    return next < program->size ? next : 0;
}

/* Whether a message has answers only. */
static int answers_only(const char *text)
{
    return text && (*text == '\r' || (text[0] == ' ' && text[1] == ' ' && text[2] != ' '));
}

int event_dialogue_answers_follow(const EventVm *v)
{
    /* The Pit Boss's script passes over another question, then picks one of his lists. */
    enum {
        STEPS = 32,
        RETURN = 0,
        JUMP = 0x10,
        MESSAGE = 0xBB,
        CHOICE = 0xC0,
        BOTTOM_CHOICE = 0xC4
    };

    const EventProgram *program = v->program;
    const EventThread *thread = v->threads + v->dialogue_actor;
    unsigned pc = thread->pc;

    if (!program || v->special_active || v->dialogue_actor >= v->actor_count ||
        thread->builtin || !v->dialogue_source ||
        (v->dialogue_active && (v->dialogue_choice || v->dialogue_source[v->dialogue_offset]))) {
        return 0;
    }
    int ds = program->scene >= 512 && dream_event_program(program->scene) == program;
    const uint8_t *body = program->body;

    for (unsigned step = 0; step < STEPS && pc + 2 < program->size; ++step) {
        unsigned op = body[pc];
        unsigned length = ds ? dream_vm_length(body, pc, program->size) : lengths[op];
        int message = op == MESSAGE || (op >= CHOICE && op <= BOTTOM_CHOICE);

        if (message && !(step == 0 && thread->text_latch)) {
            unsigned index = ds ? load16(body + pc + 1) : body[pc + 1];
            return answers_only(lookup_text(v->text_table, index));
        }
        if (op == RETURN || !length) {
            return 0;
        }
        pc += op == JUMP ? 1u + body[pc + 1] : length;
    }
    return 0;
}

int event_dialogue_waits_sound(const EventVm *v)
{
    /* The sealed boxes' functions (scene 12 body 0x0506, scene 117 body 0x02BE)
       play song 2E with EC, show BB D5 and then poll the sound driver with EE. */
    enum { SOUND_DONE_POLL = 0xED, SOUND_PLAYING_POLL = 0xEE };

    unsigned next = after_dialogue(v);

    return next && (v->program->body[next] == SOUND_DONE_POLL ||
                    v->program->body[next] == SOUND_PLAYING_POLL);
}

const uint8_t *event_notice_sound(EventVm *v)
{
    /* Mother's allowance (script 323 body 0x042D): BB 0D, CD 200 G, E8 B0. */
    enum { GIVE_ITEM = 0xCA, GIVE_GOLD = 0xCD, PLAY_SOUND = 0xE8, ITEM_JINGLE = 0xB0 };

    const uint8_t *body;
    unsigned next = after_dialogue(v);

    if (!next || v->notice_sound_pc || !event_dialogue_is_notice(v)) {
        return 0;
    }
    body = v->program->body;
    while (next < v->program->size && (body[next] == GIVE_ITEM || body[next] == GIVE_GOLD)) {
        next += lengths[body[next]];
    }
    if (next + 1 < v->program->size && body[next] == PLAY_SOUND && body[next + 1] == ITEM_JINGLE) {
        v->notice_sound_pc = (uint16_t)next;
        return body + next + 1;
    }
    return 0;
}

enum { ARENA_GATE_SPEAKER = EVENT_MAX_ACTORS - 1, ARENA_GATE_YES = 2 };

static void open_dialogue(EventVm *v, unsigned actor, unsigned op, unsigned message,
                          unsigned choices, const char *source)
{
    v->dialogue_source = source;
    v->dialogue_actor = (uint8_t)actor;
    v->dialogue_op = (uint8_t)op;
    v->dialogue_index = (uint8_t)message;
    v->dialogue_active = 1;
    v->dialogue_choice = op == 0xC0 || op == 0xC3 || op == 0xC4;
    v->choice_line = v->choice_first = (uint8_t)((choices >> 2) & 3);
    v->choice_last = (uint8_t)(choices & 3);
    v->choice_columns = 1;
    v->dialogue_offset = 0;
    page(v);
}

/* Whether a fight's opening line, where it has one, has been read; opens it at first. */
static int battle_line_read(EventVm *v, unsigned object)
{
    enum { AUTOMATIC_PLACE = 0xBB, ADDED_MESSAGE = 0xFF };
    /* Three dots take a moment to type, so a pause of two units, 30 frames, follows:
       the A press that turned the page before would close the line unseen. */
    static const char silence[] = "...\003AC";

    EventThread *thread = v->threads + object;
    int speaker = source_divergence_battle_speaker(v->scene, thread->pc);

    if (speaker < 0) {
        return 1;
    }
    if (v->dialogue_active) {
        return 0;
    }
    if (thread->text_latch) {
        thread->text_latch = 0;
        return 1;
    }
    open_dialogue(v, (unsigned)speaker, AUTOMATIC_PLACE, ADDED_MESSAGE, 0, silence);
    thread->text_latch = 1;
    return 0;
}

/* Atel283:0503: the End of Time has a tenth pillar of light, on the Arena's tile. It is a
   copy of the Leene Square one and stands there before the Arena opens. */
static void show_arena_gate(EventVm *v)
{
    enum { COPY_TILES = 0xE4, PILLAR_X = 13, PILLAR_TOP = 9, PILLAR_BOTTOM = 10, BOTH_LAYERS = 11 };

    static const uint8_t pillar[] = {
        PILLAR_X, PILLAR_TOP, PILLAR_X, PILLAR_BOTTOM, CT_ARENA_GATE_X, CT_ARENA_GATE_Y - 1,
        BOTH_LAYERS,
    };

    if (v->scene == CT_END_OF_TIME_SCENE) {
        effect(v, 0, COPY_TILES, pillar, sizeof pillar);
    }
}

/* Atel283:06A5: a party that leaves the Arena comes down on its pillar. The original's
   script (0116-01D7) picks the pillar for each Gate and has none for the Arena, whose exit
   sets the same arrival flag. Without a place the party would stand in the map's corner. */
static void arrive_from_arena(EventVm *v)
{
    enum { PREVIOUS_SCENE = 0x105, ARRIVAL_X = 0x0C, ARRIVAL_Y, ARRIVAL_TOP, DROP = 10 };

    if (v->scene == CT_END_OF_TIME_SCENE && read16(v, SYS + PREVIOUS_SCENE) == CT_ARENA_SCENE) {
        v->local[ARRIVAL_X * 2] = CT_ARENA_GATE_X;
        v->local[ARRIVAL_Y * 2] = CT_ARENA_GATE_Y;
        v->local[ARRIVAL_TOP * 2] = CT_ARENA_GATE_Y - DROP;
    }
}

int event_arena_gate(EventVm *v)
{
    if (v->scene != CT_END_OF_TIME_SCENE || v->global[STORY_CHAPTER] < CT_ARENA_GATE_CHAPTER ||
        v->player_actor >= v->actor_count) {
        return 0;
    }
    const EventActor *lead = v->actors + v->player_actor;
    if ((lead->fixed_x >> 8) != CT_ARENA_GATE_X || (lead->fixed_y >> 8) != CT_ARENA_GATE_Y) {
        return 0;
    }
    /* Atel283:1A7E uses choices on lines 2 and 3. */
    const char *prompt = dream_text(CT_END_OF_TIME_MESSAGE_BANK, CT_ARENA_GATE_MESSAGE);
    if (!prompt) {
        return 0;
    }

    enum { GATE_CHOICE_FLAGS = (ARENA_GATE_YES << 2) | (ARENA_GATE_YES + 1) };

    open_dialogue(v, ARENA_GATE_SPEAKER, 0xC3, CT_ARENA_GATE_MESSAGE, GATE_CHOICE_FLAGS, prompt);
    return 1;
}

void event_dialogue_advance(EventVm *v)
{
    unsigned c;
    if (!v->dialogue_active) {
        return;
    }
    c = (unsigned char)v->dialogue_source[v->dialogue_offset];
    if (c == '\f' || c == '\v') {
        v->dialogue_offset++;
        page(v);
        return;
    }
    if (v->scene == CT_END_OF_TIME_SCENE && v->dialogue_actor == ARENA_GATE_SPEAKER &&
        v->dialogue_choice && v->choice_line == ARENA_GATE_YES) {
        v->system[CT_ARENA_SERVICE_OFFSET + CT_ARENA_SERVICE_ENTRY] = CT_ARENA_FIELD_ORIGIN;
        destination(v, CT_ARENA_SCENE, CT_ARENA_ARRIVAL_X, CT_ARENA_ARRIVAL_Y,
                    CT_ARENA_ARRIVAL_FACING);
        v->pending_transition = 1;
    }
    if (v->dialogue_choice) {
        v->actors[v->dialogue_actor].result = v->choice_line;
    }
    if (v->special_active) {
        v->special_active = 0;
        v->threads[v->dialogue_actor].text_latch = 2;
    }
    v->dialogue_active = 0;
    v->system[0x129] = 0;
}

/* C0/A910..A933: an object that is taken away gives up its picture and closes the plain
   message it opened. A script that removes its own object and runs on into the next
   function opens its line for nobody to see, as the telepod's onlookers do. A choice or a
   page fixed to one end of the screen stays. */
static void close_removed_speaker(EventVm *v)
{
    enum { PLAIN_MESSAGE = 0xBB };

    if (v->dialogue_active && !v->special_active && v->dialogue_op == PLAIN_MESSAGE &&
        v->dialogue_actor < v->actor_count && v->actors[v->dialogue_actor].dead) {
        v->dialogue_active = 0;
        v->system[0x129] = 0;
    }
}

/* C0/2096,21D8: 03 00 closes the box and 09/0A turn the page with no press. A question
   whose answers are the next message brings them up by itself. */
int event_dialogue_auto(const EventVm *v)
{
    unsigned c;
    if (!v->dialogue_active || v->special_active || !v->dialogue_source) {
        return 0;
    }
    c = (unsigned char)v->dialogue_source[v->dialogue_offset];
    return c == '\v' || c == 4 || event_dialogue_answers_follow(v);
}

int event_dialogue_choice_page(const EventVm *v)
{
    unsigned c;
    if (!v->dialogue_active || !v->dialogue_choice || !v->dialogue_source) {
        return 0;
    }
    c = (unsigned char)v->dialogue_source[v->dialogue_offset];
    return c != '\f' && c != '\v';
}

void event_dialogue_choose(EventVm *v, int delta)
{
    int count = v->choice_last - v->choice_first + 1;
    int columns = v->choice_columns > 1 ? v->choice_columns : 1;
    int at = v->choice_line - v->choice_first, column = at % columns;

    if (!event_dialogue_choice_page(v)) {
        return;
    }
    at += delta * columns;
    if (at < 0) {
        at = (count - 1) / columns * columns + column;
    } else if (at >= count && at / columns > (count - 1) / columns) {
        at = column;
    }
    /* The last row can lack an answer in the second column. */
    v->choice_line = (uint8_t)(v->choice_first + (at < count ? at : count - 1));
}

void event_dialogue_choose_beside(EventVm *v)
{
    int beside = (v->choice_line - v->choice_first) ^ 1;

    if (event_dialogue_choice_page(v) && v->choice_columns > 1 &&
        v->choice_first + beside <= v->choice_last) {
        v->choice_line = (uint8_t)(v->choice_first + beside);
    }
}

void event_special_close(EventVm *v)
{
    if (!v->special_active) {
        return;
    }
    v->special_active = 0;
    v->dialogue_active = 0;
    v->system[0x129] = 0;
    if (v->dialogue_actor < v->actor_count) {
        v->threads[v->dialogue_actor].text_latch = 2;
    }
}
