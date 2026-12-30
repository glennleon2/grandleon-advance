#include "dialogue_portrait.h"
#include "story_state.h"
uint32_t portrait_test_count, portrait_test_fail_line;
#define CHECK(c)                                \
    do {                                        \
        ++portrait_test_count;                  \
        if (!(c)) {                             \
            portrait_test_fail_line = __LINE__; \
            return 1;                           \
        }                                       \
    } while (0)

enum { CASTLE_BANK = 0x374F20, ZEAL_BANK = 0x384A50, OLD_MAN_SPRITE = 24, MARLE_SPRITE = 1, LUCCA_SPRITE = 2,
       AYLA_SPRITE = 5, FAIR_BANK = 0x3CBA00, CANDY_MESSAGE = 0x42,
       NOTE_SCENE = 40, PRISON_SCENE = 29, PRISON_BANK = 0x384650, MANUAL_MESSAGE = 0x2C, NO_ONE_SPRITE = 300,
       SPEKKIO_FROG_SPRITE = 480, RAT_SCENE = 221, RAT_BANK = 0x1EC000, RAT_MESSAGE = 1 };

/* The portrait of the page that ends at `offset`. */
static int face(EventVm *vm, const char *source, unsigned offset)
{
    vm->dialogue_source = source;
    vm->dialogue_offset = (uint16_t)offset;
    return dialogue_portrait(vm);
}

/* The completed world suite's arena: another EventVm would not fit. */
extern EventVm *world_test_events(void);

uint32_t portrait_run_tests(void)
{
    EventVm *vm = world_test_events();
    portrait_test_count = portrait_test_fail_line = 0;
    vm->dialogue_active = 1;
    vm->special_active = 0;
    vm->text_table = CASTLE_BANK;
    vm->scene = 0;
    vm->actor_count = 1;
    vm->dialogue_actor = 0;
    vm->actors[0].defined = vm->actors[0].visible = 1;
    vm->actors[0].sprite = NO_ONE_SPRITE;
    CHECK(face(vm, 0, 0) == DIALOGUE_NO_PORTRAIT);
    CHECK(face(vm, "It is locked.", 13) == DIALOGUE_NO_PORTRAIT);
    CHECK(face(vm, "Nobody: Hello.", 14) == DIALOGUE_NO_PORTRAIT);
    if (!ct_dialogue_portraits_count) {
        return 0;
    }
    /* Both of Zombor's halves have eyes of their own; an ordinary Imp has none. */
    enum { ZOMBOR_SPRITE = 256 + 0xB3, ZOMBOR_TORSO_SPRITE, IMP_SPRITE = 270, BOX_ROOM = 32 };
    const CtBattleFace *legs = battle_face(ZOMBOR_SPRITE);
    CHECK(legs && battle_face(ZOMBOR_TORSO_SPRITE) && legs != battle_face(ZOMBOR_TORSO_SPRITE));
    CHECK(legs->width && legs->width <= BOX_ROOM && !battle_face(IMP_SPRITE));
    int marle = face(vm, "\001\024: Hi!", 7);
    int crono = face(vm, "\001\023: ...", 7);
    CHECK(marle >= 0 && crono >= 0 && marle != crono);
    /* A slot's name code finds the member who sits there. */
    vm->system[SAVED_PARTY] = 1;
    CHECK(face(vm, "\001\032: Hi!", 7) == marle);
    /* Later pages keep the speaker until another name opens one. */
    CHECK(face(vm, "\001\024: Hi!\fWell?\f\001\023: ...", 13) == marle);
    CHECK(face(vm, "\001\024: Hi!\fWell?\f\001\023: ...", 21) == crono);
    /* The same title is another person in another bank. */
    int leene = face(vm, "Queen: Oh!", 10);
    CHECK(leene >= 0 && leene != marle && leene == face(vm, "Leene: Oh!", 10));
    vm->text_table = ZEAL_BANK;
    CHECK(face(vm, "Queen: Oh!", 10) >= 0 && face(vm, "Queen: Oh!", 10) != leene);
    /* Without a name the speaker's sprite decides; an unknown name does not. */
    vm->actors[0].sprite = OLD_MAN_SPRITE;
    CHECK(face(vm, "Fine weather.", 13) >= 0);
    CHECK(face(vm, "Nobody: Hello.", 14) == DIALOGUE_NO_PORTRAIT);
    /* A notice names nobody, whoever's script shows it. */
    CHECK(face(vm, "    Obtained 200 G!", 19) == DIALOGUE_NO_PORTRAIT);
    CHECK(face(vm, "\002Obtained 200 G!", 16) == DIALOGUE_NO_PORTRAIT);
    /* The tank's manual opens with a centred title and shows its sheets all the same. */
    vm->text_table = PRISON_BANK;
    vm->scene = PRISON_SCENE;
    vm->dialogue_index = MANUAL_MESSAGE;
    CHECK(face(vm, "      Dragon Tank", 17) >= 0);
    vm->dialogue_index = 0;
    CHECK(face(vm, "      Dragon Tank", 17) == DIALOGUE_NO_PORTRAIT);
    /* The rat statue's note shows its sheet once the page with its words opens. */
    vm->text_table = RAT_BANK;
    vm->scene = RAT_SCENE;
    vm->dialogue_index = RAT_MESSAGE;
    vm->actors[0].sprite = NO_ONE_SPRITE;
    CHECK(face(vm, "A statue.\fA note.\f    WARNING:", 9) == DIALOGUE_NO_PORTRAIT);
    CHECK(face(vm, "A statue.\fA note.\f    WARNING:", 17) == DIALOGUE_NO_PORTRAIT);
    CHECK(face(vm, "A statue.\fA note.\f    WARNING:", 30) >= 0);
    vm->text_table = ZEAL_BANK;
    vm->scene = 0;
    /* A member who goes on without a name keeps the face, and another one has theirs. */
    vm->actors[0].sprite = MARLE_SPRITE;
    CHECK(face(vm, "\001\024: Hi!", 7) == marle);
    CHECK(face(vm, "And there is more.", 18) == marle);
    vm->actors[0].sprite = LUCCA_SPRITE;
    int lucca = face(vm, "Is there?", 9);
    CHECK(lucca >= 0 && lucca != marle && lucca == face(vm, "\001\025: Oh.", 7));
    /* A note she reads aloud has nobody's. */
    vm->scene = NOTE_SCENE;
    CHECK(face(vm, "Back soon.", 10) == DIALOGUE_NO_PORTRAIT);
    CHECK(face(vm, "\001\025: Oh.", 7) == lucca);
    vm->scene = 0;
    vm->actors[0].visible = 0;
    CHECK(face(vm, "Fine weather.", 13) == DIALOGUE_NO_PORTRAIT);
    /* An object without a picture speaks for the form that is on screen. */
    int spekkio = face(vm, "Spekkio: Hm?", 12);
    vm->actor_count = 2;
    vm->actors[1].defined = vm->actors[1].visible = 1;
    vm->actors[1].sprite = SPEKKIO_FROG_SPRITE;
    vm->actors[1].positioned = 0;
    CHECK(face(vm, "Spekkio: Hm?", 12) == spekkio);
    vm->actors[1].positioned = 1;
    int frog = face(vm, "Spekkio: Hm?", 12);
    CHECK(spekkio >= 0 && frog >= 0 && frog != spekkio);
    CHECK(face(vm, "Hm?", 3) == DIALOGUE_NO_PORTRAIT);
    /* The candy stall's owner answers through such an object, while Ayla's actor waits
       without a place. */
    vm->text_table = FAIR_BANK;
    vm->dialogue_index = CANDY_MESSAGE;
    vm->actors[1].sprite = AYLA_SPRITE;
    vm->actors[1].positioned = 0;
    int ayla = face(vm, "\001\030: Yes.", 8);
    int owner = face(vm, "Woman: Sure, young miss.", 24);
    CHECK(ayla >= 0 && owner >= 0 && owner != ayla);
    vm->dialogue_index = 0;
    CHECK(face(vm, "Woman: Sure, young miss.", 24) == DIALOGUE_NO_PORTRAIT);
    vm->actors[1].positioned = 1;
    CHECK(face(vm, "Woman: Sure, young miss.", 24) == ayla);
    /* The room's object says the line of whoever called it, but not for a member. */
    vm->threads[0].caller = 2;
    CHECK(face(vm, "Hm?", 3) == DIALOGUE_NO_PORTRAIT);
    vm->actors[1].sprite = SPEKKIO_FROG_SPRITE;
    CHECK(face(vm, "Hm?", 3) == frog);
    CHECK(face(vm, "    Obtained 200 G!", 19) == DIALOGUE_NO_PORTRAIT);
    vm->threads[0].caller = 0;
    CHECK(face(vm, "Hm?", 3) == DIALOGUE_NO_PORTRAIT);
    /* Scene 151 uses boys before the reveal, and the revealed faces after fusion. */
    vm->text_table = 0x18D000;
    vm->scene = 151;
    vm->dialogue_actor = 0;
    vm->actors[0].sprite = 53;
    vm->actors[0].defined = vm->actors[0].visible = vm->actors[0].positioned = 1;
    vm->dialogue_index = 0x14;
    int boy = face(vm, "Gran: Hello.", 12);
    CHECK(boy >= 0);
    vm->dialogue_index = 0x15;
    CHECK(face(vm, "Leon: Hello.", 12) == boy);
    vm->actors[0].sprite = 407;
    vm->dialogue_index = 0x1E;
    int gran = face(vm, "Gran: Hello.", 12);
    vm->actors[0].sprite = 408;
    vm->dialogue_index = 0x1D;
    int leon = face(vm, "Leon: Hello.", 12);
    CHECK(gran >= 0 && leon >= 0 && gran != boy && leon != boy);
    vm->actors[0].sprite = 53;
    for (unsigned message = 0x23; message <= 0x26; ++message) {
        vm->dialogue_index = (uint8_t)message;
        CHECK(face(vm, message & 1 ? "Leon: Hello." : "Gran: Hello.", 12) ==
              (message & 1 ? leon : gran));
    }
    return 0;
}
