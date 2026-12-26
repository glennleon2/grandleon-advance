@ The frame's sprite list, sorted for OAM. It runs from the cartridge, whose 16-bit bus
@ fetches a Thumb instruction at a time; see docs/performance.md for the measurements.
.syntax unified
.cpu arm7tdmi
.text
.thumb
.align 2

.equ ENTRY_BYTES, 8
.equ ATTR2, 4
.equ PRIORITIES, 4
.equ HIDDEN, 0x0200             @ attribute 0 of an entry that is not shown

@ void render_oam_sort(uint16_t *sorted, const uint16_t *oam, unsigned count, unsigned limit)
@ Copies `count` entries into `sorted` by priority (attribute 2, bits 10-11), keeping their
@ order within one, and hides the rest up to `limit`. The fourth halfwords, which hold the
@ affine matrices, are left alone.
.global render_oam_sort
.type render_oam_sort, %function
.thumb_func
render_oam_sort:
    push    {r4-r7, lr}
    sub     sp, #(PRIORITIES * 4)
    mov     r4, sp
    movs    r5, #0
    str     r5, [r4, #0]
    str     r5, [r4, #4]
    str     r5, [r4, #8]
    str     r5, [r4, #12]
    lsls    r5, r2, #3
    subs    r3, r3, r2          @ entries to hide
    mov     r12, r3
    cmp     r2, #0
    beq     3f
1:  @ Count each priority, from the last entry back.
    subs    r5, #ENTRY_BYTES
    adds    r3, r1, r5
    ldrh    r3, [r3, #ATTR2]
    lsls    r3, r3, #20
    lsrs    r3, r3, #30
    lsls    r3, r3, #2
    ldr     r6, [r4, r3]
    adds    r6, #ENTRY_BYTES
    str     r6, [r4, r3]
    cmp     r5, #0
    bne     1b
    @ The counts become each priority's next destination.
    ldmia   r4!, {r3, r5, r6}
    subs    r4, #(3 * 4)
    adds    r3, r0, r3
    adds    r5, r3, r5
    adds    r6, r5, r6
    str     r0, [r4, #0]
    str     r3, [r4, #4]
    str     r5, [r4, #8]
    str     r6, [r4, #12]
    lsls    r3, r2, #3
    adds    r0, r0, r3          @ the first entry to hide
2:
    ldr     r3, [r1, #0]
    ldrh    r5, [r1, #ATTR2]
    adds    r1, #ENTRY_BYTES
    lsls    r6, r5, #20
    lsrs    r6, r6, #30
    lsls    r6, r6, #2
    ldr     r7, [r4, r6]
    str     r3, [r7, #0]
    strh    r5, [r7, #ATTR2]
    adds    r7, #ENTRY_BYTES
    str     r7, [r4, r6]
    subs    r2, #1
    bne     2b
3:
    mov     r3, r12
    cmp     r3, #0
    beq     5f
    movs    r2, #(HIDDEN >> 8)
    lsls    r2, r2, #8
4:
    strh    r2, [r0, #0]
    adds    r0, #ENTRY_BYTES
    subs    r3, #1
    bne     4b
5:
    add     sp, #(PRIORITIES * 4)
    pop     {r4-r7}
    pop     {r3}
    bx      r3
.size render_oam_sort, .-render_oam_sort
