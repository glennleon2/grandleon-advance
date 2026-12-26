.syntax unified
.cpu arm7tdmi
.arm
.section .movie_fast.pattern, "ax", %progbits
.align 2

@ const uint16_t *movie_draw_small(uint8_t *to, const uint16_t *codes, const uint8_t *patterns)
@ const uint16_t *movie_draw_large(uint8_t *to, const uint16_t *codes, const uint8_t *patterns)
@
@ Fill an 8x8 block with four 4x4 dictionary patterns or with one 8x8 pattern,
@ each raised by its code's base value. Codes are read backwards from `codes`;
@ the return value is where the next one ends. The encoder admits only codes
@ whose pixels fit a byte, so a word holds four sums.
@
@ A small code is base / 8 << 11 | pattern, a large one base / 2 << 9 | pattern.

.equ STRIDE, 240

@ Four copies of the base in r12.
.macro spread
    orr     r12, r12, r12, lsl #8
    orr     r12, r12, r12, lsl #16
.endm

.macro small_pattern
    ldrh    r12, [r1, #-2]!
    mov     r3, r12, lsl #21
    add     r3, r2, r3, lsr #17
    mov     r12, r12, lsr #11
    mov     r12, r12, lsl #3
    spread
    ldmia   r3, {r4-r7}
    add     r4, r4, r12
    add     r5, r5, r12
    add     r6, r6, r12
    add     r7, r7, r12
    str     r5, [r0, #STRIDE]
    str     r6, [r0, #(2 * STRIDE)]
    str     r7, [r0, #(3 * STRIDE)]
    str     r4, [r0], #4
.endm

.global movie_draw_small
.type movie_draw_small, %function
movie_draw_small:
    push    {r4-r7}
    small_pattern
    small_pattern
    add     r0, r0, #(4 * STRIDE)
    sub     r0, r0, #8
    small_pattern
    small_pattern
    mov     r0, r1
    pop     {r4-r7}
    bx      lr
.size movie_draw_small, .-movie_draw_small

.global movie_draw_large
.type movie_draw_large, %function
movie_draw_large:
    push    {r4-r11}
    ldrh    r12, [r1, #-2]!
    mov     r3, r12, lsl #23
    add     r3, r2, r3, lsr #17
    mov     r12, r12, lsr #9
    mov     r12, r12, lsl #1
    spread
.rept 2
    ldmia   r3!, {r4-r11}
    add     r4, r4, r12
    add     r5, r5, r12
    stmia   r0, {r4, r5}
    add     r0, r0, #STRIDE
    add     r6, r6, r12
    add     r7, r7, r12
    stmia   r0, {r6, r7}
    add     r0, r0, #STRIDE
    add     r8, r8, r12
    add     r9, r9, r12
    stmia   r0, {r8, r9}
    add     r0, r0, #STRIDE
    add     r10, r10, r12
    add     r11, r11, r12
    stmia   r0, {r10, r11}
    add     r0, r0, #STRIDE
.endr
    mov     r0, r1
    pop     {r4-r11}
    bx      lr
.size movie_draw_large, .-movie_draw_large
