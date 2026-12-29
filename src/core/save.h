#ifndef CTA_SAVE_H
#define CTA_SAVE_H
#include <stdint.h>

enum {
    CT_SAVE_FRAM_BYTES = 32768,
    CT_SAVE_SLOTS = 3,
    CT_SAVE_BANK_BYTES = 5120,
    CT_SAVE_SLOT_BYTES = 10240,
    CT_SAVE_COMPLETION_OFFSET = 30720,
    CT_SAVE_COMPLETION_BANK_BYTES = 32,
    CT_SAVE_COMPLETION_WRITES = 25,
    CT_SAVE_SYSTEM_OFFSET = 0x2000,
    CT_SAVE_SYSTEM_BYTES = 0x1000,
    CT_SAVE_GLOBAL_BYTES = 0x200,
    CT_SAVE_NAME_BYTES = 64,
    CT_SAVE_META_BYTES = 32,
    CT_SAVE_HEADER_BYTES = 24,
    CT_SAVE_VEHICLE_BYTES = 19,
    /* Area map quarters seen: four bits per field scene (area_map.h). */
    CT_SAVE_EXPLORED_BYTES = 240,
    CT_SAVE_LEGACY_PAYLOAD_BYTES = CT_SAVE_META_BYTES + CT_SAVE_GLOBAL_BYTES + CT_SAVE_NAME_BYTES +
        CT_SAVE_SYSTEM_BYTES,
    CT_SAVE_V3_PAYLOAD_BYTES = CT_SAVE_LEGACY_PAYLOAD_BYTES + CT_SAVE_VEHICLE_BYTES,
    CT_SAVE_PAYLOAD_BYTES = CT_SAVE_V3_PAYLOAD_BYTES + CT_SAVE_EXPLORED_BYTES,
    CT_SAVE_WRITE_BYTES = CT_SAVE_HEADER_BYTES + CT_SAVE_PAYLOAD_BYTES + 1
};

typedef struct CtSaveCharacter {
    uint16_t hp, max_hp, mp, max_mp;
    uint8_t id, level;
    char name[8];
} CtSaveCharacter;

typedef struct CtSaveSummary {
    uint32_t generation, frames, movement_steps, transitions, visited;
    uint16_t scene, previous_scene;
    int16_t x, y;
    uint8_t facing, selected_party, chapter, previous_x, previous_y, previous_facing, plane, rng,
        era, window_colour;
    uint32_t gold;
    char name[8];
    CtSaveCharacter party[3];
} CtSaveSummary;

/* The journal streams these spans directly to byte-wide FRAM. It allocates
   no payload buffer in scarce EWRAM, and stores no pointers or C structs. */
typedef struct CtSaveData {
    CtSaveSummary summary;
    uint8_t *global, *system;
    /* Optional low-WRAM view for FF:FA7B's027E:2 and0290:17 records. */
    uint8_t *world_system;
    char (*names)[8];
    /* Area map quarters seen; null writes zeros. Version3 files read as zeros. */
    uint8_t *explored;
} CtSaveData;

/* Low-level, device-independent record codec; budget permits interruption
   testing at every byte write. UINT32_MAX means an unrestricted write. */
int ct_save_probe(const volatile uint8_t *fram, unsigned slot, CtSaveSummary *summary);
int ct_save_read(const volatile uint8_t *fram, unsigned slot, CtSaveData *data);
int ct_save_write(volatile uint8_t *fram, unsigned slot, const CtSaveData *data, uint32_t budget);
/* Merge earned collection bits into the selected file without moving its
   saved position, story, inventory or party. The old journal bank survives
   every interrupted write. collection is the port-owned system2F00..2FFF. */
int ct_save_collection_mark(volatile uint8_t *fram, unsigned slot, const uint8_t collection[256],
                            uint32_t budget);
/* Recover the prototype's version1 file before its old bank at16 KiB can
   overlap file2. A completed version2 bank always preserves the old record. */
int ct_save_migrate_legacy(volatile uint8_t *fram, uint32_t budget);
int ct_save_completion_probe(const volatile uint8_t *fram);
int ct_save_completion_mark(volatile uint8_t *fram, uint32_t budget);

struct WorldState;

enum CtSaveStatus { CT_SAVE_NONE, CT_SAVE_OK, CT_SAVE_UNAVAILABLE, CT_SAVE_FAILED };

void save_init(void);
int save_available(unsigned slot);
unsigned save_valid_mask(void);
unsigned save_active_slot(void);
int save_new_game_plus_available(unsigned slot);
int save_new_game_plus_unlocked(void);
/* Called only by a verified ending handoff. Ordinary saves never unlock NG+. */
int save_mark_complete(void);
/* An ending was earned and its completion data has not been offered yet. */
void save_completion_offer(int due);
int save_completion_due(void);
/* Merge collection bits into one committed file; nothing else in it changes. */
int save_record_collection(unsigned slot, const uint8_t collection[256]);
const CtSaveSummary *save_summary(unsigned slot);
int save_world(struct WorldState *world, unsigned slot);
int save_continue(struct WorldState *world, unsigned slot);
/* Open the Arena against a selected file, leaving its saved story location intact. */
int save_enter_arena(struct WorldState *world, unsigned slot);
/* Read a bounded saved system span without entering a scene or changing the active file. */
int save_read_system(unsigned slot, unsigned offset, uint8_t *out, unsigned count);
/* The character names of a file; zero when it holds no valid record. */
int save_read_names(unsigned slot, char names[8][8]);
/* Start at the original opening with FF:FAED's selected-file carryover.
   Requires the committed cart-wide completion marker; never writes a file. */
int save_new_game_plus(struct WorldState *world, unsigned slot);
unsigned save_status(void);
unsigned save_revision(void);
void save_clear_status(void);
#endif
