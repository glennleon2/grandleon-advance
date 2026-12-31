/* Keeping whoever speaks in a scripted scene beside the message box. Part of world.c. */

enum { BOX_ROWS = 40, SPEAKER_MARGIN = 3, CONVERSATION_PAUSE = 60, NO_SPEAKER = 0xFF };

/* Rows a view may start at. */
typedef struct ViewRange {
    int first, last;
} ViewRange;

/* A script holds the lead and shows a room, not a fight or a stage with its own camera. */
static int speaker_view_applies(const WorldState *w)
{
    return !w->events.system[0x11f] && !w->scene->world_map && !w->attract_demo &&
           !battle_magus_stage(&w->events);
}

/* The source view the camera shows, or the one an E7 seek is on its way to. */
static int speaker_source_view(const WorldState *w, unsigned axis)
{
    const EventVm *v = &w->events;

    return w->camera_seeking && v->system[0x1d00] == 1 ? v->system[0x1d02 + axis] * 8
                                                       : field_camera_pixel(v, axis);
}

/* The forest guard leaves through the north edge while speaking. A small
   extension above that map shows his head without moving the source object. */
static int speaker_view_first(const WorldState *w)
{
    enum { GUARDIA_FOREST = 19, NORTH_HEADROOM = 20 };

    int source = speaker_source_view(w, 1);

    return w->scene->id == GUARDIA_FOREST && source == 0 ? -NORTH_HEADROOM : source;
}

/* The rows a view can start at to show all of an actor in the part a box at `box` leaves free.
   Returns 0 for an actor the source view does not show either, or one too tall. */
static int speaker_view_range(const WorldState *w, unsigned object, int box, ViewRange *range)
{
    enum { SOURCE_W = 256, SOURCE_LINES_DRAWN = 211, TALLEST = CROP_H - BOX_ROWS };

    if (object >= w->events.actor_count) {
        return 0;
    }
    const EventActor *a = w->events.actors + object;
    int column = a->x - speaker_source_view(w, 0), row = a->y - speaker_source_view(w, 1);
    int free_first = box == WORLD_BOX_TOP ? BOX_ROWS : 0;
    int free_last = box == WORLD_BOX_BOTTOM ? CROP_H - BOX_ROWS : CROP_H;
    int bounds[4];

    if (!a->visible || !a->positioned || a->dead) {
        return 0;
    }
    actor_standing_bounds(a, bounds);
    if (column < 0 || column >= SOURCE_W || row <= 0 || row + bounds[1] >= SOURCE_LINES_DRAWN ||
        bounds[3] - bounds[1] + 2 * SPEAKER_MARGIN > TALLEST) {
        return 0;
    }
    range->first = a->y + bounds[3] + SPEAKER_MARGIN - free_last;
    range->last = a->y + bounds[1] - SPEAKER_MARGIN - free_first;
    return 1;
}

/* Narrow a range to the rows another one allows too, where there are any. */
static int view_range_narrow(ViewRange *range, ViewRange other)
{
    other.first = other.first > range->first ? other.first : range->first;
    other.last = other.last < range->last ? other.last : range->last;
    if (other.first > other.last) {
        return 0;
    }
    *range = other;
    return 1;
}

/* Narrow a range to the rows that also show another actor. */
static void speaker_view_share(const WorldState *w, unsigned object, ViewRange *range)
{
    ViewRange other;

    if (speaker_view_range(w, object, w->dialogue_box, &other)) {
        view_range_narrow(range, other);
    }
}

/* Leave a walker room for the next steps, so the view moves once and not with each of them. */
static void walker_view_ahead(const WorldState *w, unsigned object, ViewRange *range)
{
    enum { ROOM_AHEAD = 20 };

    ViewRange roomy = {range->first + ROOM_AHEAD, range->last - ROOM_AHEAD};

    if (w->events.actors[object].moving) {
        view_range_narrow(range, roomy);
    }
}

static int view_range_shows(const ViewRange *range, int row)
{
    return row >= range->first - SPEAKER_MARGIN && row <= range->last + SPEAKER_MARGIN;
}

/* The Ocean Palace's beam is drawn from the crop's fixed place in the source view (camera). */
static int speaker_crop_fixed(const WorldState *w)
{
    enum { OCEAN_PALACE_BEAM = 423 };

    return w->scene->id == OCEAN_PALACE_BEAM || !speaker_view_applies(w);
}

int world_box_hides_speaker(const WorldState *w, int box)
{
    ViewRange range;
    int first = speaker_source_view(w, 1), last = first + CROP_SPAN_Y;

    if (w->scene->world_map || w->attract_demo || battle_magus_stage(&w->events) ||
        !speaker_view_range(w, dialogue_speaker(&w->events), box, &range)) {
        return 0;
    }
    if (speaker_crop_fixed(w)) {
        first = last = w->camera_y;
    }
    /* A head already clipped by the source edge cannot fit in full. Judge the
       exposed part instead, allowing a fifth of its height at either edge. */
    unsigned speaker = dialogue_speaker(&w->events);
    int bounds[4];

    actor_standing_bounds(w->events.actors + speaker, bounds);
    int clipped = (bounds[3] - bounds[1]) / 5;

    return last < range.first - SPEAKER_MARGIN - clipped ||
           first > range.last + SPEAKER_MARGIN + clipped;
}

/* Find the speaker once for each page. */
static void speaker_note(WorldState *w)
{
    const EventVm *v = &w->events;
    uint16_t page = (uint16_t)(v->dialogue_offset * 32u + v->dialogue_index + 1u);

    if (page == w->speaker_page) {
        return;
    }
    w->speaker_page = page;
    unsigned speaker = dialogue_speaker(v);
    if (speaker != w->speaker) {
        w->speaker_before = w->speaker;
        w->speaker = (uint8_t)speaker;
    }
}

static void speaker_view_forget(WorldState *w)
{
    w->speaker_page = 0;
    w->speaker = w->speaker_before = NO_SPEAKER;
    w->speaker_shift = 0;
    w->speaker_quiet = CONVERSATION_PAUSE;
}

/* Whether the lead is cut off although the speaker's rows have room for both. */
static int speaker_view_lacks_lead(const WorldState *w, ViewRange speaker, int row)
{
    ViewRange lead;
    int source = speaker_source_view(w, 1);

    return speaker_view_range(w, w->events.player_actor, w->dialogue_box, &lead) &&
           !view_range_shows(&lead, row) &&
           view_range_narrow(&lead, (ViewRange){source, source + CROP_SPAN_Y}) &&
           view_range_narrow(&speaker, lead);
}

/* How far the view must move from `row` to show the speaker, and with them the lead
   and whoever spoke before where the free rows have room. */
static int speaker_view_move(const WorldState *w, int row)
{
    ViewRange range;
    int source = speaker_source_view(w, 1), target;

    if (!speaker_view_range(w, w->speaker, w->dialogue_box, &range) ||
        (view_range_shows(&range, row) && !speaker_view_lacks_lead(w, range, row))) {
        return 0;
    }
    walker_view_ahead(w, w->speaker, &range);
    speaker_view_share(w, w->events.player_actor, &range);
    speaker_view_share(w, w->speaker_before, &range);
    target = clamp(row, range.first, range.last);
    return clamp(target, speaker_view_first(w), source + CROP_SPAN_Y) - row;
}

/* A script moves this actor: it runs a function that was called, not its own idle one. */
static int actor_is_directed(const WorldState *w, unsigned object)
{
    enum { IDLE_PRIORITY = 7 };

    return w->events.actors[object].moving && w->events.threads[object].priority < IDLE_PRIORITY &&
           object != w->events.player_actor;
}

/* How far the view must move from `row` to show the actors a script walks about between
   lines, as far as the lead and the last speaker stay in it. Once a conversation has
   paused, the lead comes back into it. A scroll or a seek shows what its script chose. */
static int directed_view_move(const WorldState *w, int row)
{
    const EventVm *v = &w->events;
    int source = speaker_source_view(w, 1), moves = 0;
    ViewRange range = {source, source + CROP_SPAN_Y}, lead;

    if (v->system[0x1d00] == 1 || v->system[0x1d24] || v->system[0x1d25] ||
        (w->camera_scripted & CAMERA_BATTLE_VIEW)) {
        return 0;
    }
    if (speaker_view_range(w, v->player_actor, WORLD_BOX_NONE, &lead)) {
        moves = w->speaker_quiet == CONVERSATION_PAUSE && !view_range_shows(&lead, row);
        moves &= view_range_narrow(&range, lead);
    }
    if (w->speaker_quiet < CONVERSATION_PAUSE) {
        speaker_view_share(w, w->speaker, &range);
    }
    for (unsigned i = 0; i < v->actor_count; i++) {
        ViewRange walker;

        if (!actor_is_directed(w, i) || !speaker_view_range(w, i, WORLD_BOX_NONE, &walker) ||
            view_range_shows(&walker, row)) {
            continue;
        }
        walker_view_ahead(w, i, &walker);
        moves |= view_range_narrow(&range, walker);
    }
    return moves ? clamp(row, range.first, range.last) - row : 0;
}

/* Whether the lead has stopped. A scripted walk moves by fractions of a pixel and stands
   still on some of its frames, so that takes a few frames to tell. */
static int lead_stands(WorldState *w)
{
    enum { STILL_FRAMES = 16 };

    if (w->camera_lead_way || w->events.actors[w->events.player_actor].moving) {
        w->speaker_lead_still = 0;
    } else if (w->speaker_lead_still < STILL_FRAMES) {
        ++w->speaker_lead_still;
    }
    return w->speaker_lead_still == STILL_FRAMES;
}

static int lead_shown_at(const WorldState *w, int row)
{
    ViewRange lead;

    return speaker_view_range(w, w->events.player_actor, w->dialogue_box, &lead) &&
           view_range_shows(&lead, row);
}

/* The scenes are staged for 224 rows, and the crop shows 160 of them with the message box
   over 40. While a script holds the lead, move the crop the least that shows the speaker,
   or between lines the actors the script walks about, inside the source view. It stays
   there, so a conversation does not pull it back and forth, until a pause in which the
   script walks the lead out of it. The lead's next steps take the view over from where
   it is. */
static void speaker_framing(WorldState *w)
{
    enum { WALK_STEP = 3 };

    const EventVm *v = &w->events;
    int shift = w->speaker_shift, source;

    if (!speaker_view_applies(w)) {
        if (shift && v->system[0x11f] && !w->camera_scripted && !w->camera_seeking) {
            w->camera_held = 0;
            camera_hold_begin(w); /* from the row shown last, which has the shift */
            camera_hold_frame(w);
        }
        speaker_view_forget(w);
        return;
    }
    if (event_dialogue_boxed(v) && w->dialogue_box) {
        speaker_note(w);
        w->speaker_quiet = 0;
        shift += speaker_view_move(w, w->camera_y + shift);
    } else {
        w->speaker_page = 0;
        w->speaker_quiet += w->speaker_quiet < CONVERSATION_PAUSE;
        if (!lead_stands(w)) {
            int keep =
                w->speaker_quiet < CONVERSATION_PAUSE || lead_shown_at(w, w->camera_y + shift);

            shift = keep ? shift : 0;
        } else {
            shift += directed_view_move(w, w->camera_y + shift);
        }
    }
    if (!shift && !w->speaker_shift) {
        return;
    }
    if (absolute(shift - w->speaker_shift) > WALK_STEP) {
        w->camera_returning = 2;
    }
    w->speaker_shift = (int8_t)shift;
    source = speaker_source_view(w, 1);
    w->camera_y = (int16_t)clamp(w->camera_y + shift, speaker_view_first(w), source + CROP_SPAN_Y);
}
