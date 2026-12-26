#ifndef CTA_NDS_RUNTIME_ASSETS_H
#define CTA_NDS_RUNTIME_ASSETS_H
#include <stdint.h>
/* Original SNES inventory identity -> DS presentation/discovery identity.
   FFFF denotes an empty or unsupported original slot, never a new DS item. */
extern const uint16_t ct_nds_item_discovery_map[256];
#endif
