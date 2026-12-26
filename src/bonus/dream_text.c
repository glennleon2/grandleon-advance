#include "dream_text.h"
#include "extras_viewer_assets.h"

const char *dream_text(unsigned bank, unsigned index)
{
    unsigned lo = 0, hi = ct_dream_text_count;
    while (lo < hi) {
        unsigned mid = lo + (hi - lo) / 2;
        const CtDreamText *r = ct_dream_texts + mid;
        if (r->bank < bank || (r->bank == bank && r->index < index)) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo < ct_dream_text_count && ct_dream_texts[lo].bank == bank &&
                   ct_dream_texts[lo].index == index
               ? ct_dream_texts[lo].text
               : 0;
}

const char *dream_text_item_name(unsigned packed_id)
{
    enum { ITEM_CATEGORY_SHIFT = 12, ITEM_LOCAL_MASK = 0xFFF };

    static const struct {
        uint16_t base, count;
    } categories[] = {{0, 111}, {111, 50}, {161, 39}, {200, 59}, {259, 43}, {302, 45}};

    unsigned category = packed_id >> ITEM_CATEGORY_SHIFT;
    unsigned index = packed_id & ITEM_LOCAL_MASK;
    unsigned lo = 0;
    unsigned hi = ct_extras_item_count;

    /* ARM9:02040204 joins category-local IDs to the item.msg name table. */
    if (packed_id > UINT16_MAX || category >= sizeof categories / sizeof *categories ||
        index >= categories[category].count) {
        return 0;
    }
    index += categories[category].base;
    while (lo < hi) {
        unsigned mid = lo + (hi - lo) / 2;
        if (ct_extras_items[mid].discovery_index < index) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    if (lo >= ct_extras_item_count || ct_extras_items[lo].discovery_index != index) {
        return 0;
    }
    const char *name = ct_extras_items[lo].name;
    /* The shared guide uses '?' for item.msg's leading glyph 3E. The
       field message supplies its own spacing before the item name. */
    return name + (name[0] == '?');
}
