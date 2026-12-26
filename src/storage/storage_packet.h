#ifndef CTA_STORAGE_PACKET_H
#define CTA_STORAGE_PACKET_H
#include <stdint.h>

/* A stored packet is two little-endian words followed by the payload:
     word 0: payload bytes + 4
     word 1: expanded bytes << 8 | method
   tools/storage_codec.py writes them. */
enum {
    CT_PACKET_LZ4 = 0x50,
    /* LZ4 whose literal runs, matches and distances are all whole words
       (tools/pack_scene_maps.py). Any LZ4 decoder reads it; the word
       expander below reads it several times faster. */
    CT_PACKET_LZ4_WORDS = 0x54,
    CT_PACKET_DEFLATE = 0x60,
    CT_PACKET_HEADER_BYTES = 8
};

/* Expand a packet into RAM. Returns 1 only when exactly `size` bytes were
   produced; the destination must not be read after a failure. */
int ct_storage_unpack(void *output, unsigned size, const void *packet);

/* Expand a CT_PACKET_LZ4_WORDS payload into word-aligned RAM. It lives in
   storage work bank and trusts its input: only build-verified packets,
   with PLATFORM_WORK_STORAGE loaded. ct_storage_unpack selects that bank
   on the field path and falls back to the checked decoder otherwise. */
void ct_storage_expand_words(uint32_t *output, const uint8_t *payload, const uint8_t *end);

#endif
