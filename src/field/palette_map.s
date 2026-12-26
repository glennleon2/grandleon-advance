@ Palette curves over a run of colours.
.syntax unified
.cpu arm7tdmi
.arm
.section .iwram.palette_map, "ax", %progbits
.align 2

@ void palette_map_span(uint16_t *dst, const uint16_t *src, unsigned count,
@                       const uint8_t curve[3][32])
@ Each channel through its own 32-entry curve. The masks leave every channel where a
@ load can shift it into an index, so a colour takes three table loads and no more.
.global palette_map_span
.type palette_map_span, %function
palette_map_span:
    cmp     r2, #0
    bxeq    lr
    push    {r4-r6, lr}
    add     r4, r3, #32             @ green
    add     r5, r3, #64             @ blue
1:  ldrh    r12, [r1], #2
    and     lr, r12, #0x001F
    ldrb    r6, [r3, lr]
    and     lr, r12, #0x03E0
    ldrb    lr, [r4, lr, lsr #5]
    and     r12, r12, #0x7C00
    ldrb    r12, [r5, r12, lsr #10]
    orr     r6, r6, lr, lsl #5
    orr     r6, r6, r12, lsl #10
    strh    r6, [r0], #2
    subs    r2, r2, #1
    bne     1b
    pop     {r4-r6, lr}
    bx      lr
.size palette_map_span, .-palette_map_span
