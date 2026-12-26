#ifndef CTA_SHOP_ASSETS_H
#define CTA_SHOP_ASSETS_H
#include <stdint.h>
/* Local extraction of the item descriptions and the item-name type icons.
   Text is drawn with the port font; only the 8px equipment pictures are SNES. */
/* What each item is and does, one line of the small font (tools/item_details.py). */
extern const char *const ct_shop_lines[242];
extern const char *const ct_shop_names[242];
extern const uint8_t ct_shop_types[242], ct_shop_icons[16][64];
extern const uint8_t ct_shop_power[148], ct_shop_bonus[188];
extern const uint8_t ct_shop_stat_offsets[7], ct_shop_stat_caps[7];
extern const uint16_t ct_shop_ayla_power[100];

/* A compact, four-pixel-aligned Mode4 picture with a signed feet anchor.
   Only down-facing shop poses are retained; the field still uses native
   GBA OBJ tiles. Each 8bpp row contains local palette indices0..15. */
typedef struct CtShopSpriteFrame {
    const uint32_t *pixels;
    int8_t x, y;
    uint8_t width, height;
    uint8_t air; /* the first empty row between a leaping figure and its shadow, or 0 */
} CtShopSpriteFrame;

typedef struct CtShopSpriteAnim {
    const CtShopSpriteFrame *const *frames;
    const uint8_t *durations;
    uint8_t count;
} CtShopSpriteAnim;

extern const CtShopSpriteAnim ct_shop_party_anims[7][2]; /* animation0,0B */

enum {
    CT_WINDOW_EDGE_WORDS = 2,
    CT_WINDOW_REPEAT_WORDS = 8,
    CT_WINDOW_STRIP_WORDS = 2 * CT_WINDOW_EDGE_WORDS + CT_WINDOW_REPEAT_WORDS
};

typedef struct CtPortWindow {
    const uint16_t *rows;
    uint8_t x, y, width, height;
} CtPortWindow;

/* Each theme row selects a strip with two edges and a repeating centre. */
extern const uint32_t ct_port_window_strips[][CT_WINDOW_STRIP_WORDS];
/* Every bitmap menu, shop and map window: tools/extract_shop_assets.py
   PORT_WINDOWS, shaded by gba_video.window_shade. */
extern const CtPortWindow ct_page_windows[3], ct_member_windows[5], ct_developer_windows[2],
    ct_map_windows[2], ct_shop_windows[6];
extern const CtPortWindow ct_arena_windows[1], ct_arena_items_windows[2];

/* The field menu's member card and list, its full-width list, the footer that
   holds a description over the buttons, and the party page's two columns. */
enum {
    MEMBER_CARD_WINDOW,
    MEMBER_LIST_WINDOW,
    MEMBER_BAG_WINDOW,
    MEMBER_FOOTER_WINDOW,
    PARTY_ACTIVE_WINDOW
};

extern const CtPortWindow ct_party_reserve_windows[1], ct_tech_windows[2];

enum { ARENA_MATCH_BANNER };

/* Shared dialogue-style panels for battle mode and the file picker. */
extern const CtPortWindow ct_battle_mode_windows[1], ct_file_windows[11], ct_field_root_windows[3];

enum { CT_PORT_WINDOW_INKS = 12 * 8, CT_FILE_WINDOW_COLOURS = 32 };

typedef struct CtFileWindowTheme {
    uint16_t colours[CT_FILE_WINDOW_COLOURS];
    uint8_t inks[CT_PORT_WINDOW_INKS];
} CtFileWindowTheme;

extern const CtFileWindowTheme ct_file_window_themes[16];

/* Native naming backgrounds share a tile bank between the two prompt states. */
enum {
    CT_NAMING_MAX_TILES = 431,
    CT_NAMING_BG_BYTES = CT_NAMING_MAX_TILES * 64,
    CT_NAMING_OBJ_BYTES = 2624,
    CT_NAMING_MAP_BYTES = 8192,
    CT_NAMING_PORTRAIT_TILES = 36,
    CT_NAMING_HAND_TILE = 36,
    CT_NAMING_ARROW_TILE = 40,
    CT_NAMING_GLYPH_TILE = 44
};

typedef struct CtNamingBackground {
    const uint32_t *tiles;
    const uint16_t (*maps)[1024];
    uint16_t tile_count;
} CtNamingBackground;

extern const CtNamingBackground ct_naming_backgrounds[8];
extern const uint16_t ct_naming_bg_palettes[8][256];
extern const uint16_t ct_naming_obj_palettes[9][16];
extern const uint32_t ct_naming_portraits[7][288];
extern const uint32_t ct_naming_icons[2][32];
extern const uint32_t ct_naming_glyphs[96][16], ct_naming_underline[8];

/* Element badges (tools/element_badges.py): 48x16 index images, values
   0-15 into their own palette, in the order Light, Shadow, Water, Fire,
   Mecha. ct_character_badges gives each character's badge (Crono .. Magus),
   CT_ELEMENT_BADGE_NONE for none. */
enum {
    CT_ELEMENT_BADGE_W = 48,
    CT_ELEMENT_BADGE_H = 16,
    CT_ELEMENT_BADGE_COUNT = 6,
    CT_ELEMENT_BADGE_NONE = 255
};

extern const uint8_t ct_element_badges[CT_ELEMENT_BADGE_COUNT]
                                      [CT_ELEMENT_BADGE_W * CT_ELEMENT_BADGE_H];
extern const uint16_t ct_element_badge_palettes[CT_ELEMENT_BADGE_COUNT][16];
extern const uint8_t ct_character_badges[7];

/* Buttons and pictures of the DS menus (tools/item_type_icons.py): index
   images that share one palette, entry 0 transparent. Each button is a pair of
   pictures, up then pressed. */
enum {
    CT_MENU_ICON_SIZE = 16,
    CT_MENU_ICON_COLOURS = 16,
    CT_WIDE_BUTTON_W = 32,
    CT_WIDE_BUTTON_H = 8
};

enum CtMenuButton {
    CT_BUTTON_A,
    CT_BUTTON_B,
    CT_BUTTON_L,
    CT_BUTTON_R,
    CT_BUTTON_ICONS,
    CT_BUTTON_START = CT_BUTTON_ICONS,
    CT_BUTTON_SELECT,
    CT_BUTTON_COUNT
};

extern const uint16_t ct_menu_icon_palette[CT_MENU_ICON_COLOURS];
extern const uint8_t ct_button_icons[CT_BUTTON_ICONS * 2][CT_MENU_ICON_SIZE * CT_MENU_ICON_SIZE];
extern const uint8_t ct_wide_buttons[(CT_BUTTON_COUNT - CT_BUTTON_ICONS) * 2]
                                    [CT_WIDE_BUTTON_W * CT_WIDE_BUTTON_H];
/* Each ShopItemType's lit and dimmed pictures. */
extern const uint8_t ct_item_tab_icons[12][CT_MENU_ICON_SIZE * CT_MENU_ICON_SIZE];
/* The weapon each character carries, Crono .. Magus. */
extern const uint8_t ct_weapon_icons[7][CT_MENU_ICON_SIZE * CT_MENU_ICON_SIZE];

/* The element pictures and their colours, in the order of ct_element_badges:
   the DS's Light, Shadow, Water and Fire, then a gear for Robo and a question
   mark for Ayla in the same style. */
enum { CT_ELEMENT_ICONS = 6 };

extern const uint8_t ct_element_icons[CT_ELEMENT_ICONS][CT_MENU_ICON_SIZE * CT_MENU_ICON_SIZE];
extern const uint16_t ct_element_icon_palettes[CT_ELEMENT_ICONS][CT_MENU_ICON_COLOURS];

#endif
