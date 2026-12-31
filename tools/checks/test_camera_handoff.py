"""Manual camera handoffs retain the scripted crop, and scripted scenes show their speaker."""

import struct
import unittest

import toolpath  # noqa: F401
from arm_program import build_program
from cartridge import ROOT
from gba_oracle import GbaOracle

PROGRAM = r"""
#include "world.c"
static const uint8_t enemy_record[7] = {0};
const uint16_t ct_opening_sprite_indices[512] = {0};
const uint16_t ct_opening_sprite_count = 0;
const CtOpeningSprite ct_opening_sprites[1] = {{0}};

const uint8_t *battle_enemy_record(unsigned sprite)
{
    return sprite == 500 ? enemy_record : 0;
}

unsigned dialogue_speaker(const EventVm *v)
{
    return v->dialogue_actor;
}

int world_ambient_camera_x(const WorldAmbient *a)
{
    (void)a;
    return 0;
}

int world_ambient_camera_y(const WorldAmbient *a)
{
    (void)a;
    return 0;
}

unsigned world_ambient_vehicle_mode(const WorldAmbient *a)
{
    (void)a;
    return 0;
}

int world_ambient_has_party(const WorldAmbient *a)
{
    (void)a;
    return 0;
}

void *memset(void *target, int value, size_t size)
{
    volatile unsigned char *bytes = target;
    while (size--) {
        *bytes++ = (unsigned char)value;
    }
    return target;
}

static WorldState fixture;
static const CtOpeningScene rooms[] = {{.id = 138, .y = 16, .width = 256, .height = 464},
                                       {.id = 116, .y = 272, .width = 432, .height = 224},
                                       {.id = 156, .y = 272, .width = 256, .height = 224}};
void test(void);

void test(void)
{
    volatile uint32_t *mail = (void *)0x02000000;
    for (unsigned room = 0; room < sizeof(rooms) / sizeof(rooms[0]); room++) {
        memset(&fixture, 0, sizeof(fixture));
        fixture.scene = &rooms[room];
        fixture.events.system[0x119] = 15;
        int source_y = room ? 272 : 56;
        fixture.events.system[0x1d0e] = (uint8_t)(source_y / 8);
        fixture.camera_base_x = fixture.camera_x = 8;
        fixture.camera_base_y = fixture.camera_y = (int16_t)(source_y + 36);
        fixture.camera_source_y = (int16_t)source_y;
        fixture.player.x = 88;
        fixture.player.y = (int16_t)(source_y + 83);
        fixture.camera_held = 1;
        fixture.camera_scripted = CAMERA_SCRIPTED_X | CAMERA_SCRIPTED_Y;
        fixture.camera_hold_y = 0;
        camera_release(&fixture);
        mail[0] = 0xdead0001;
        if (fixture.camera_scripted || !fixture.camera_held || fixture.camera_hold_y != 36) {
            for (;;) {}
        }
        int previous = fixture.camera_y;
        for (unsigned step = 0; step < 100; step++) {
            fixture.player.y++;
            fixture.camera_lead_way = 1;
            camera_release(&fixture);
            camera_hold_frame(&fixture);
            mail[0] = 0xdead0002;
            if (fixture.camera_y < previous) {
                for (;;) {}
            }
            previous = fixture.camera_y;
        }
        mail[0] = 0xdead0003;
        if (fixture.camera_y == source_y + 36) {
            for (;;) {}
        }
    }
    memset(&fixture, 0, sizeof(fixture));
    fixture.scene = &rooms[0];
    fixture.events.system[0x1d0e] = 7;
    fixture.player.y = 106;
    fixture.camera_held = 1;
    fixture.camera_scripted = CAMERA_SCRIPTED_X | CAMERA_SCRIPTED_Y;
    mail[0] = 0xdead0004;
    if (camera_scripted_crop(&fixture, 36) != 0) {
        for (;;) {}
    }
    fixture.player.y = 140;
    if (camera_scripted_crop(&fixture, 36) != 0) {
        for (;;) {}
    }
    fixture.camera_scripted = CAMERA_SCRIPTED_X | CAMERA_SCRIPTED_Y | CAMERA_CENTERED_DS;
    if (camera_scripted_crop(&fixture, 20) != 20) {
        for (;;) {}
    }
    fixture.camera_scripted = CAMERA_SCRIPTED_X | CAMERA_SCRIPTED_Y | CAMERA_BATTLE_VIEW;
    fixture.player.y = 106;
    if (camera_scripted_crop(&fixture, 36) != 36) {
        for (;;) {}
    }
    fixture.camera_scripted = CAMERA_SCRIPTED_X | CAMERA_SCRIPTED_Y;
    fixture.events.actor_count = 1;
    fixture.events.actors[0].visible = 1;
    fixture.events.actors[0].positioned = 1;
    fixture.events.actors[0].sprite = 500;
    if (camera_scripted_crop(&fixture, 36) != 36) {
        for (;;) {}
    }
    static const CtOpeningScene mountains = {.id = 274, .width = 256, .height = 1024};
    memset(&fixture, 0, sizeof(fixture));
    fixture.scene = &mountains;
    fixture.events.system[0x1d0e] = 4;
    fixture.events.system[0x119] = 15;
    fixture.events.global[0x156] = 1;
    fixture.events.actors[6].visible = 1;
    fixture.events.actors[6].y = 238;
    fixture.player.x = 128;
    fixture.player.y = 169;
    fixture.camera_y = 68;
    fixture.camera_held = 1;
    fixture.camera_hold_y = 36;
    mystic_rescue_framing(&fixture);
    mail[0] = 0xdead0005;
    if (fixture.camera_y != 83 || fixture.camera_hold_y != 51) {
        mail[1] = fixture.camera_y;
        mail[2] = fixture.camera_hold_y;
        for (;;) {}
    }
    fixture.events.actors[6].y = 300;
    camera_hold_frame(&fixture);
    mystic_rescue_framing(&fixture);
    if (fixture.camera_y != 83) {
        mail[0] = 0xdead0502;
        mail[1] = fixture.camera_y;
        mail[2] = fixture.camera_hold_y;
        for (;;) {}
    }
    static const CtOpeningScene memory = {.id = 205, .width = 512, .height = 1024};
    memset(&fixture, 0, sizeof(fixture));
    fixture.scene = &memory;
    fixture.events.system[0x1d0a] = 12;
    fixture.events.system[0x1d0e] = 9;
    fixture.events.actor_count = 3;
    fixture.events.actors[0] =
        (EventActor){.sprite = 6, .visible = 1, .positioned = 1, .x = 216, .y = 128};
    fixture.events.actors[1] =
        (EventActor){.sprite = 60, .visible = 1, .positioned = 1, .x = 216, .y = 215};
    fixture.events.actors[2] =
        (EventActor){.sprite = 61, .visible = 1, .positioned = 1, .x = 200, .y = 224};
    fixture.camera_y = 110;
    cyrus_memory_framing(&fixture);
    mail[0] = 0xdead0006;
    if (fixture.camera_y != 84 || fixture.camera_hold_y != 12) {
        for (;;) {}
    }
    static const CtOpeningScene castle = {.id = 165, .width = 256, .height = 768};
    memset(&fixture, 0, sizeof(fixture));
    fixture.scene = &castle;
    fixture.events.system[0x119] = 15;
    field_camera_set(&fixture.events, 1, 400);
    fixture.player.x = 127;
    fixture.player.y = 526;
    fixture.events.actor_count = 1;
    fixture.events.player_locked = 1;
    fixture.events.actors[0].visible = 1;
    fixture.events.actors[0].positioned = 1;
    fixture.events.actors[0].x = 127;
    fixture.events.actors[0].y = 526;
    fixture.camera_base_y = fixture.camera_y = 414;
    fixture.camera_source_y = 400;
    fixture.camera_held = 1;
    fixture.camera_hold_y = 14;
    camera_scroll_begin(&fixture, 0, -8);
    mail[0] = 0xdead0008;
    if (!(fixture.camera_scripted & CAMERA_SCENERY_PAN)) {
        for (;;) {}
    }
    int previous_y = fixture.camera_y;
    for (int source_y = 400; source_y >= 48; --source_y) {
        field_camera_set(&fixture.events, 1, source_y);
        camera_hold_frame(&fixture);
        fixture.camera_y = (int16_t)(source_y + camera_scripted_crop(&fixture, 36));
        mail[0] = 0xdead0007;
        if (fixture.camera_y > previous_y || fixture.camera_hold_y != 14 ||
            fixture.camera_y != source_y + 14) {
            for (;;) {}
        }
        previous_y = fixture.camera_y;
    }
    /* The same intent applies to other rooms, without a scene allowlist. */
    static const uint16_t reveal_rooms[] = {240, 119, 135, 205, 274};
    for (unsigned i = 0; i < sizeof(reveal_rooms) / sizeof(reveal_rooms[0]); ++i) {
        static CtOpeningScene reveal;
        reveal = castle;
        reveal.id = reveal_rooms[i];
        fixture.scene = &reveal;
        fixture.camera_scripted = 0;
        field_camera_set(&fixture.events, 1, 400);
        fixture.camera_base_y = fixture.camera_y = 414;
        fixture.camera_source_y = 400;
        camera_scroll_begin(&fixture, 0, -8);
        mail[0] = 0xdead0009;
        if (!(fixture.camera_scripted & CAMERA_SCENERY_PAN) || fixture.camera_hold_y != 14) {
            for (;;) {}
        }
    }
    fixture.events.actors[0].moving = 1;
    if (camera_scenery_pan(&fixture, -8)) {
        mail[0] = 0xdead0010;
        for (;;) {}
    }
    fixture.events.actors[0].moving = 0;
    fixture.events.actors[0].sprite = 500;
    if (camera_scenery_pan(&fixture, -8)) {
        mail[0] = 0xdead0011;
        for (;;) {}
    }
    /* Leene Square's strength game: one still view while object $1A plays it. */
    static const CtOpeningScene square = {.id = 5, .width = 768, .height = 768};

    enum { BELL = 0x1A, BELL_WAITING = 0x05E9, BELL_PLAYING = 0x0601 };

    memset(&fixture, 0, sizeof(fixture));
    fixture.scene = &square;
    fixture.events.system[0x119] = 15;
    field_camera_set(&fixture.events, 1, 448);
    fixture.player.x = 88;
    fixture.player.y = 591;
    fixture.events.threads[BELL].pc = BELL_WAITING;
    fixture.events.player_locked = 1;
    camera_frame(&fixture);
    mail[0] = 0xdead0012;
    if (fixture.camera_y != 491 || fixture.camera_returning) {
        for (;;) {}
    }
    fixture.events.threads[BELL].pc = BELL_PLAYING;
    camera_frame(&fixture);
    mail[0] = 0xdead0013;
    if (fixture.camera_y != 484 || fixture.camera_returning != 2) {
        for (;;) {}
    }
    fixture.camera_returning = 0;
    for (int row = 584; row <= 634; row++) {
        fixture.player.y = (int16_t)row;
        fixture.camera_lead_way = 1;
        camera_hold_begin(&fixture);
        camera_frame(&fixture);
        mail[0] = 0xdead0014;
        if (fixture.camera_y != 484 || fixture.camera_x || fixture.camera_returning) {
            for (;;) {}
        }
    }
    fixture.player.y = 591;
    fixture.events.player_locked = 0;
    camera_frame(&fixture);
    mail[0] = 0xdead0015;
    if (fixture.camera_y != 491 || fixture.camera_returning != 2 || fixture.camera_held ||
        fixture.camera_scripted) {
        for (;;) {}
    }

    /* The apparatus retains room for Marle; the investigation lowers the
       crop once Taban is below the apparatus, before Lucca walks off it. */
    static const CtOpeningScene telepod = {.id = 8, .width = 256, .height = 256};
    memset(&fixture, 0, sizeof(fixture));
    fixture.scene = &telepod;
    fixture.events.system[0x119] = 15;
    fixture.events.global[STORY_CHAPTER] = 10;
    fixture.events.player_locked = 1;
    fixture.events.threads[14].pc = 0x04DD;
    fixture.player.x = 111;
    fixture.player.y = 159;
    fixture.camera_base_y = fixture.camera_y = 8;
    fixture.camera_held = 1;
    fixture.camera_hold_y = 25;
    camera_frame(&fixture);
    mail[0] = 0xdead0016;
    if (fixture.camera_y != 8) {
        for (;;) {}
    }
    fixture.events.threads[14].pc = 0x04EE;
    previous_y = fixture.camera_y;
    int previous_step = 0;
    for (unsigned frame = 0; frame < 80; frame++) {
        camera_frame(&fixture);
        camera_glide(&fixture, 0, previous_y, 0, CT_PAN_HOLD);
        int step = fixture.camera_y - previous_y;
        mail[0] = 0xdead0017;
        if (step < 0 || step > 3 || absolute(step - previous_step) > 1) {
            for (;;) {}
        }
        previous_step = step;
        previous_y = fixture.camera_y;
    }
    mail[0] = 0xdead0018;
    if (fixture.camera_y != 48 || fixture.camera_hold_y != 48 || fixture.camera_returning) {
        for (;;) {}
    }
    fixture.events.global[STORY_CHAPTER] = 12;
    fixture.events.player_locked = 0;
    camera_frame(&fixture);
    mail[0] = 0xdead0019;
    if (fixture.camera_y != 48) {
        for (;;) {}
    }
    fixture.player.y++;
    camera_release(&fixture);
    camera_frame(&fixture);
    if (fixture.camera_y != 48) {
        for (;;) {}
    }
    /* Taking the pendant returns to the apparatus through the same glide. */
    fixture.events.player_locked = 1;
    previous_step = 0;
    for (unsigned frame = 0; frame < 80; frame++) {
        previous_y = fixture.camera_y;
        camera_frame(&fixture);
        camera_glide(&fixture, 0, previous_y, 0, CT_PAN_HOLD);
        int step = fixture.camera_y - previous_y;
        mail[0] = 0xdead001a;
        if (step > 0 || step < -3 || absolute(step - previous_step) > 1) {
            for (;;) {}
        }
        previous_step = step;
    }
    if (fixture.camera_y != 8 || fixture.camera_returning) {
        mail[0] = 0xdead001b;
        for (;;) {}
    }
    /* A speaker the box or the crop's edge hides comes into view, inside the source
       view, and stays there between lines until the script walks the lead. */
    static const CtOpeningScene hall = {.id = 300, .width = 256, .height = 448};

    enum { LEAD, UPPER, LOWER, FAR };

    memset(&fixture, 0, sizeof(fixture));
    fixture.scene = &hall;
    fixture.events.system[0x119] = 15;
    field_camera_set(&fixture.events, 1, 64);
    fixture.player.x = 128;
    fixture.player.y = 200;
    fixture.events.actor_count = 4;
    static const int16_t rows[] = {200, 135, 270, 420};
    for (unsigned i = 0; i < 4; i++) {
        fixture.events.actors[i] =
            (EventActor){.visible = 1, .positioned = 1, .x = 128, .y = rows[i]};
    }
    speaker_view_forget(&fixture);
    camera_frame(&fixture);
    mail[0] = 0xdead001c;
    if (fixture.camera_y != 100) {
        for (;;) {}
    }
    fixture.events.dialogue_active = 1;
    fixture.dialogue_box = WORLD_BOX_TOP;
    fixture.events.dialogue_actor = UPPER;
    camera_frame(&fixture);
    mail[0] = 0xdead001d;
    /* The head, at row 103, needs a view from row 60; the source view starts at 64. */
    if (fixture.camera_y != 64 || fixture.camera_returning != 2) {
        for (;;) {}
    }
    fixture.events.dialogue_active = 0;
    fixture.dialogue_box = WORLD_BOX_NONE;
    camera_frame(&fixture);
    mail[0] = 0xdead001e;
    if (fixture.camera_y != 64) {
        for (;;) {}
    }
    fixture.events.dialogue_active = 1;
    fixture.dialogue_box = WORLD_BOX_BOTTOM;
    fixture.events.dialogue_actor = LOWER;
    camera_frame(&fixture);
    mail[0] = 0xdead001f;
    if (fixture.camera_y != 115) {
        for (;;) {}
    }
    /* Nobody the source view leaves out moves the crop. */
    fixture.events.dialogue_actor = FAR;
    fixture.events.dialogue_index = 1;
    camera_frame(&fixture);
    mail[0] = 0xdead0020;
    if (fixture.camera_y != 115) {
        for (;;) {}
    }
    fixture.events.dialogue_active = 0;
    fixture.dialogue_box = WORLD_BOX_NONE;
    fixture.camera_lead_way = 1;
    camera_frame(&fixture);
    mail[0] = 0xdead0023;
    if (fixture.camera_y != 115) {
        for (;;) {}
    }
    /* The lead walks above the tighter lower crop. */
    fixture.events.actors[LEAD].y = 140;
    for (unsigned frame = 0; frame <= CONVERSATION_PAUSE; frame++) {
        camera_frame(&fixture);
    }
    mail[0] = 0xdead0021;
    if (fixture.camera_y != 100 || fixture.speaker_shift) {
        for (;;) {}
    }
    /* A line in the player's own time leaves the view alone. */
    fixture.events.system[0x11f] = 1;
    fixture.events.dialogue_active = 1;
    fixture.dialogue_box = WORLD_BOX_TOP;
    fixture.events.dialogue_actor = UPPER;
    camera_frame(&fixture);
    mail[0] = 0xdead0022;
    if (fixture.camera_y != 100) {
        for (;;) {}
    }
    /* No previous speaker is represented by 0xFF, never an actor slot. */
    ViewRange range;

    mail[0] = 0xdead0024;
    if (speaker_view_range(&fixture, NO_SPEAKER, WORLD_BOX_BOTTOM, &range)) {
        for (;;) {}
    }
    /* The forest guard speaks as he leaves through the map's north edge. */
    static const CtOpeningScene forest = {.id = 19, .width = 768, .height = 1024};

    fixture.scene = &forest;
    fixture.events.system[0x11f] = 0;
    field_camera_set(&fixture.events, 1, 0);
    fixture.events.actors[UPPER].y = 16;
    fixture.dialogue_box = WORLD_BOX_BOTTOM;
    speaker_view_forget(&fixture);
    camera_frame(&fixture);
    mail[0] = 0xdead0025;
    if (fixture.camera_y != 0 || !world_box_hides_speaker(&fixture, WORLD_BOX_TOP) ||
        world_box_hides_speaker(&fixture, WORLD_BOX_BOTTOM)) {
        for (;;) {}
    }
    /* The beam's fixed crop leaves the Queen just inside its upper edge.
       A bottom box shows her; a top box covers her. Janus needs the reverse. */
    static const CtOpeningScene palace = {.id = 423, .width = 256, .height = 448};

    fixture.scene = &palace;
    field_camera_set(&fixture.events, 1, 32);
    fixture.camera_y = 64;
    fixture.events.actors[UPPER].y = 94;
    fixture.events.dialogue_actor = UPPER;
    mail[0] = 0xdead0026;
    if (!world_box_hides_speaker(&fixture, WORLD_BOX_TOP) ||
        world_box_hides_speaker(&fixture, WORLD_BOX_BOTTOM)) {
        for (;;) {}
    }
    fixture.events.actors[UPPER].y = 197;
    mail[0] = 0xdead0027;
    if (world_box_hides_speaker(&fixture, WORLD_BOX_TOP) ||
        !world_box_hides_speaker(&fixture, WORLD_BOX_BOTTOM)) {
        for (;;) {}
    }
    /* A scroll can reverse which box edge has room for the same speaker. */
    fixture.scene = &hall;
    fixture.events.actors[UPPER].y = 243;
    field_camera_set(&fixture.events, 1, 32);
    mail[0] = 0xdead0028;
    if (world_box_hides_speaker(&fixture, WORLD_BOX_TOP) ||
        !world_box_hides_speaker(&fixture, WORLD_BOX_BOTTOM)) {
        for (;;) {}
    }
    field_camera_set(&fixture.events, 1, 185);
    mail[0] = 0xdead0029;
    if (!world_box_hides_speaker(&fixture, WORLD_BOX_TOP) ||
        world_box_hides_speaker(&fixture, WORLD_BOX_BOTTOM)) {
        for (;;) {}
    }
    /* The trial's E6 scroll and the speaker glide must both stay inside the
       256 by 211 pixels drawn by the source, including the jury's last row. */
    static const CtOpeningScene court = {.id = 27, .width = 256, .height = 336};
    memset(&fixture, 0, sizeof(fixture));
    fixture.scene = &court;
    fixture.events.system[0x119] = 15;
    for (int top = 0; top <= 112; ++top) {
        field_camera_set(&fixture.events, 1, top);
        fixture.camera_x = 24;
        fixture.camera_y = (int16_t)(top + 64);
        source_crop_bound(&fixture, 0, top);
        mail[0] = 0xdead0030;
        if (fixture.camera_x != 16 || fixture.camera_y != top + 51) {
            for (;;) {}
        }
        fixture.camera_x = -4;
        fixture.camera_y = (int16_t)(top - 4);
        source_crop_bound(&fixture, 0, top);
        mail[0] = 0xdead0031;
        if (fixture.camera_x || fixture.camera_y != top) {
            for (;;) {}
        }
    }
    fixture.camera_returning = 2;
    camera_glide(&fixture, 32, 192, 30, CT_PAN_HOLD);
    mail[0] = 0xdead0032;
    if (fixture.camera_x > 16 || fixture.camera_y > 163) {
        for (;;) {}
    }
    fixture.camera_returning = 2;
    camera_glide(&fixture, -10, 16, 30, CT_PAN_HOLD);
    mail[0] = 0xdead0033;
    if (fixture.camera_x < 0 || fixture.camera_y < 112) {
        for (;;) {}
    }
    /* E7 names the destination immediately, but C0/91AC scrolls the source
       one pixel at a time. Check both directions and cuts on arrival. */
    static const CtOpeningScene shots[] = {
        {.id = 5}, {.id = 8}, {.id = 19}, {.id = 27}, {.id = 88}, {.id = 108},
        {.id = 112}, {.id = 113}, {.id = 119}, {.id = 131}, {.id = 135}, {.id = 140},
        {.id = 165}, {.id = 205}, {.id = 206}, {.id = 271}, {.id = 274}, {.id = 467}
    };
    for (unsigned i = 0; i < sizeof(shots) / sizeof(shots[0]); ++i) {
        memset(&fixture, 0, sizeof(fixture));
        fixture.scene = shots + i;
        fixture.events.scene = shots[i].id;
        fixture.events.system[0x119] = 15;
        fixture.camera_seeking = 1;
        fixture.events.system[0x1d00] = 1;
        for (int step = 0; step <= 192; ++step) {
            int forward = step <= 96;
            int left = 32 + (forward ? step : 192 - step);
            int top = 160 - left;
            field_camera_set(&fixture.events, 0, left);
            field_camera_set(&fixture.events, 1, top);
            fixture.events.system[0x1d02] = forward ? 16 : 4;
            fixture.events.system[0x1d03] = forward ? 4 : 16;
            fixture.camera_seek_x = forward ? 136 : 40;
            fixture.camera_seek_y = forward ? 62 : 158;
            if (!step || step == 97) {
                fixture.camera_returning = step ? 2 : CAMERA_CUT;
            }
            int old_x = fixture.camera_x, old_y = fixture.camera_y;
            camera_frame(&fixture);
            camera_glide(&fixture, old_x, old_y, 96, CT_PAN_HOLD);
            mail[0] = 0xdead0040 + i;
            if (fixture.camera_x < left || fixture.camera_x + 240 > left + 256 ||
                fixture.camera_y < top || fixture.camera_y + 160 > top + 211 ||
                fixture.camera_base_x < left || fixture.camera_base_x > left + 16 ||
                fixture.camera_base_y < top || fixture.camera_base_y > top + 51) {
                for (;;) {}
            }
        }
    }
    /* E6 has scrolled the source view since the last crop was made. The held crop
       keeps its place in the view instead of falling back by the scroll's step. */
    memset(&fixture, 0, sizeof(fixture));
    fixture.scene = &hall;
    fixture.camera_source_y = 100;
    fixture.camera_base_y = fixture.camera_y = 130;
    field_camera_set(&fixture.events, 1, 107);
    camera_hold_begin(&fixture);
    mail[0] = 0xdead0060;
    if (fixture.camera_hold_y != 30) {
        for (;;) {}
    }
    /* The view returns from a fight at two pixels a frame at most on top of a
       running lead's steps, and changes speed by one. */
    enum { RUN_STEP = 2, RETURN_FRAMES = 60 };

    memset(&fixture, 0, sizeof(fixture));
    fixture.scene = &hall;
    fixture.events.system[0x119] = 15;
    fixture.events.system[0x11f] = 1;
    field_camera_set(&fixture.events, 1, 200);
    fixture.player.x = 128;
    fixture.player.y = 336;
    fixture.camera_y = 200;
    fixture.camera_x = 8;
    fixture.camera_returning = 2;
    fixture.camera_after_fight = GENTLE_RETURN_FRAMES;
    previous_step = 0;
    for (int frame = 0; frame < RETURN_FRAMES; frame++) {
        previous_y = fixture.camera_y;
        fixture.player.y -= RUN_STEP;
        field_camera_set(&fixture.events, 1, 200 - RUN_STEP * (frame + 1));
        camera(&fixture);
        int step = fixture.camera_y - previous_y + RUN_STEP;
        mail[0] = 0xdead0061;
        /* The first frame starts from the still view of the fight. */
        if (frame && (step < 0 || step > 2 || absolute(step - previous_step) > 1)) {
            for (;;) {}
        }
        previous_step = frame ? step : 1;
    }
    mail[0] = 0xdead0062;
    if (fixture.camera_y != fixture.player.y - 100 || fixture.camera_returning) {
        for (;;) {}
    }
    /* Lower Truce Canyon: the view stays at the source view's top once the hawk has
       gone, and follows a lead who walks further down than the arrival row. */
    static const CtOpeningScene canyon = {.id = 112, .width = 512, .height = 512};

    memset(&fixture, 0, sizeof(fixture));
    fixture.scene = &canyon;
    fixture.events.system[0x119] = 15;
    fixture.events.system[0x11f] = 1;
    field_camera_set(&fixture.events, 0, 256);
    field_camera_set(&fixture.events, 1, 80);
    fixture.player.x = 440;
    fixture.player.y = 216;
    fixture.camera_x = fixture.camera_base_x = 272;
    fixture.camera_y = fixture.camera_base_y = fixture.camera_source_y = 80;
    fixture.camera_source_x = 256;
    for (unsigned frame = 0; frame < 40; frame++) {
        camera(&fixture);
        mail[0] = 0xdead0063;
        if (fixture.camera_y != 80) {
            for (;;) {}
        }
    }
    for (int row = 217; row <= 280; row++) {
        previous_y = fixture.camera_y;
        fixture.player.y = (int16_t)row;
        field_camera_set(&fixture.events, 1, row - 136);
        camera(&fixture);
        mail[0] = 0xdead0064;
        if (fixture.camera_y < previous_y || fixture.camera_y > previous_y + 3) {
            for (;;) {}
        }
    }
    mail[0] = 0xdead0065;
    if (fixture.camera_y != 180) {
        for (;;) {}
    }
    mail[0] = 0x600d600d;
    for (;;) {}
}
"""


class CameraHandoff(unittest.TestCase):
    def test_scripted_and_held_crops_do_not_recenter_on_departure(self):
        folder = ROOT / "build/camera-handoff-test"
        folder.mkdir(exist_ok=True)
        source = folder / "test.c"
        source.write_text(PROGRAM)
        rom = build_program(
            folder, [source, ROOT / "src/field/camera_pan.c"], warnings=("-fno-ipa-ra",)
        )
        with GbaOracle(rom) as oracle:
            oracle.run(900)
            result = struct.unpack("<I", oracle.read(0x02000000, 4))[0]
        self.assertEqual(result, 0x600D600D, hex(result))


if __name__ == "__main__":
    unittest.main()
