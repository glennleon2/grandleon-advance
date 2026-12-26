#ifndef CTA_DREAM_VM_H
#define CTA_DREAM_VM_H
#include <stdint.h>

enum { CT_DREAM_SERVICE_OFFSET = 0x2E00, CT_DREAM_SERVICE_BYTES = 0x50 };

/* DS extents include widened operands. Zero rejects an unsupported/truncated
   instruction; callers must not fall back to the original extent table. */
unsigned dream_vm_length(const uint8_t *body, unsigned pc, unsigned size);
/* Native selector initializer02143AC0, checked against paired original ROM
   instructions. Only reviewed Vortex/Eclipse selectors are admitted. */
int dream_vm_address(unsigned page, unsigned offset, uint32_t *address);
/* Resolve the DS field opcodes' shared consumables to native inventory IDs. */
unsigned dream_field_item_id(unsigned packed_id);
unsigned dream_service_read(const uint8_t *system, unsigned index);
/* Returns1 for a write,13 at the verified final ending handoff, or-1 for a
   rejected source progress write. Unrelated service writes return1. */
int dream_service_write(uint8_t *system, unsigned script, unsigned file_pc, unsigned opcode,
                        unsigned a, unsigned index, int battle_won, unsigned portal_flags);
#endif
