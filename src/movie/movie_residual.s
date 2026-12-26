.syntax unified
.cpu arm7tdmi
.arm
.section .movie_fast.residual, "ax", %progbits
.align 2

@ void movie_add_residual(uint8_t *to, const uint16_t *codes, MovieBits *bits, const uint32_t *scales)
@
@ Read one 8x8 block's coefficients from the stream, transform them and add
@ them to the picture at `to`. tools/MovieEncode.cs does the same arithmetic in
@ Coder.Reconstruct.
@
@ A code table entry is length << 12 | last << 11 | run << 5 | level. Level 0
@ escapes to raw bits: 1 for last, 6 for run and 10 for the signed level.
@ A scale is factor << 16 | 0x100 << row | row << 3 | column.

.equ STRIDE, 240
.equ CODE_BITS, 11
.equ PIXEL_MAX, 247
.equ HALF, 64 * 4                  @ from the coefficients to the half block
.equ LANES, HALF + 32 * 4          @ and to the finished differences

.macro refill
    cmp     r5, #16
    ldrhlt  r3, [r6], #2
    rsblt   r12, r5, #16
    orrlt   r4, r4, r3, lsl r12
    addlt   r5, r5, #16
.endm

@ \out = \high >> 3 in the upper lane plus \low >> 3.
.macro pack out, low, high
    mov     \out, \high, asr #3
    mov     \out, \out, lsl #16
    add     \out, \out, \low, asr #3
.endm

@ \sum gets the pixels in \pixels (every other byte) plus the differences in
@ \sum, both lanes offset by 512.
.macro add_lanes sum, pixels, shift
    and     \sum, r12, \sum, lsr #6
.if \shift
    and     r8, lr, \pixels, lsr #\shift
.else
    and     r8, lr, \pixels
.endif
    add     \sum, \sum, r8
.endm

@ Limit both lanes of \sum, still offset by 512, to 0..PIXEL_MAX.
.macro limit_lanes sum
    mov     r8, \sum, lsl #16
    mov     r8, r8, lsr #16
    mov     r9, \sum, lsr #16
    cmp     r8, #512
    movlo   r8, #512
    cmp     r8, #(512 + PIXEL_MAX + 1)
    movhs   r8, #(512 + 240)
    addhs   r8, r8, #(PIXEL_MAX - 240)
    cmp     r9, #512
    movlo   r9, #512
    cmp     r9, #(512 + PIXEL_MAX + 1)
    movhs   r9, #(512 + 240)
    addhs   r9, r9, #(PIXEL_MAX - 240)
    orr     \sum, r8, r9, lsl #16
.endm

@ Z is clear if a lane of r2-r5 is outside 512..512 + PIXEL_MAX. Sums stay in
@ 256..1279, where bits 8 and 10 tell; r10 is 255 - PIXEL_MAX in both lanes.
.macro test_lanes
    orr     r8, r2, r3
    orr     r8, r8, r4
    orr     r8, r8, r5
    add     r9, r2, r10
    orr     r8, r8, r9
    add     r9, r3, r10
    orr     r8, r8, r9
    add     r9, r4, r10
    orr     r8, r8, r9
    add     r9, r5, r10
    orr     r8, r8, r9
    tst     r8, #0x05000000
    tsteq   r8, #0x00000500
.endm

@ Join the lanes, drop their offsets (r11) and store eight pixels.
.macro store_lanes
    add     r2, r2, r3, lsl #8
    sub     r2, r2, r11
    add     r4, r4, r5, lsl #8
    sub     r3, r4, r11
    stmia   r0, {r2, r3}
    add     r0, r0, #STRIDE
.endm

.global movie_add_residual
.type movie_add_residual, %function
movie_add_residual:
    push    {r0, r2, r4-r11, lr}
    mov     r7, r3
    ldmia   r2, {r4-r6}             @ cache, count, next
    ldr     r8, =movie_block
    mov     r9, #0
1:  refill
    mov     r3, r4, lsr #(32 - CODE_BITS)
    mov     r3, r3, lsl #1
    ldrh    r10, [r1, r3]
    mov     r12, r10, lsr #12
    mov     r4, r4, lsl r12
    sub     r5, r5, r12
    ands    r11, r10, #31
    beq     7f
    movs    r4, r4, lsl #1          @ the sign; a code leaves at least 5 bits
    rsbcs   r11, r11, #0
    sub     r5, r5, #1
    and     r3, r10, #0x7E0
    add     r7, r7, r3, lsr #3
scale_token:
    ldr     r12, [r7], #4
    mov     r3, r12, lsr #16
    mul     r11, r3, r11
    and     r3, r12, #63
    str     r11, [r8, r3, lsl #2]
    orr     r9, r9, r12
    tst     r10, #0x800
    beq     1b

    ldr     r2, [sp, #4]
    stmia   r2, {r4-r6}
    tst     r9, #63
    beq     flat

@ First pass: each row of coefficients becomes four words of two columns each,
@ x and x + 2, with three fraction bits.
    mov     lr, r9, lsr #8
    and     lr, lr, #0xFF
    tst     r9, #4
    orrne   lr, lr, #0x10000        @ remember that columns 4-7 are used
    tst     r9, #32
    orrne   lr, lr, #0x20000        @ and rows 4-7
    add     r9, r8, #HALF
    tst     lr, #0x10000
    bne     4f

3:  tst     lr, #1
    addeq   r9, r9, #16
    addeq   r8, r8, #32
    beq     9f
    ldmia   r8, {r0-r3}
    mov     r12, #0
    str     r12, [r8]
    str     r12, [r8, #4]
    str     r12, [r8, #8]
    str     r12, [r8, #12]
    add     r8, r8, #32
    add     r0, r0, #4
    add     r4, r0, r2              @ b0
    sub     r5, r0, r2              @ b6
    add     r6, r0, r2, asr #1      @ b2
    sub     r7, r0, r2, asr #1      @ b4
    add     r10, r3, r1
    add     r10, r10, r1, asr #1    @ a7
    sub     r11, r1, r3
    sub     r11, r11, r3, asr #1    @ a3
    rsb     r12, r3, #0             @ a1
    add     r0, r12, r10, asr #2    @ b1
    sub     r10, r10, r12, asr #2   @ b7
    add     r2, r1, r11, asr #2     @ b5
    rsb     r1, r1, #0              @ a5
    add     r11, r11, r1, asr #2    @ b3
    add     r1, r4, r10
    sub     r4, r4, r10
    add     r3, r7, r11
    sub     r7, r7, r11
    add     r12, r6, r2
    sub     r6, r6, r2
    add     r2, r5, r0
    sub     r5, r5, r0
    pack    r0, r1, r3
    pack    r1, r12, r2
    pack    r2, r5, r6
    pack    r3, r7, r4
    stmia   r9!, {r0-r3}
9:  mov     r12, lr, lsr #1
    and     r12, r12, #0x7F
    bic     lr, lr, #0xFF
    orrs    lr, lr, r12
    tst     lr, #0xFF
    bne     3b
    b       columns

4:  tst     lr, #1
    addeq   r9, r9, #16
    addeq   r8, r8, #32
    beq     9f
    ldmia   r8, {r0-r7}
    mov     r12, #0
.rept 8
    str     r12, [r8], #4
.endr
    add     r0, r0, #4
    add     r10, r0, r4             @ a0
    sub     r0, r0, r4              @ a4
    rsb     r4, r6, r2, asr #1      @ a2
    add     r6, r2, r6, asr #1      @ a6
    add     r2, r10, r6             @ b0
    sub     r6, r10, r6             @ b6
    add     r10, r0, r4             @ b2
    sub     r0, r0, r4              @ b4
    sub     r4, r5, r3
    sub     r4, r4, r7
    sub     r4, r4, r7, asr #1      @ a1
    add     r11, r1, r7
    sub     r11, r11, r3
    sub     r11, r11, r3, asr #1    @ a3
    sub     r12, r7, r1
    add     r12, r12, r5
    add     r12, r12, r5, asr #1    @ a5
    add     r3, r3, r5
    add     r3, r3, r1
    add     r3, r3, r1, asr #1      @ a7
    add     r1, r4, r3, asr #2      @ b1
    sub     r3, r3, r4, asr #2      @ b7
    add     r5, r11, r12, asr #2    @ b3
    rsb     r12, r12, r11, asr #2   @ b5
    add     r4, r2, r3
    sub     r2, r2, r3
    add     r3, r0, r5
    sub     r0, r0, r5
    add     r5, r10, r12
    sub     r10, r10, r12
    add     r12, r6, r1
    sub     r6, r6, r1
    pack    r1, r4, r3
    pack    r3, r5, r12
    pack    r5, r6, r10
    pack    r7, r0, r2
    stmia   r9!, {r1, r3, r5, r7}
9:  mov     r12, lr, lsr #1
    and     r12, r12, #0x7F
    bic     lr, lr, #0xFF
    orr     lr, lr, r12
    tst     lr, #0xFF
    bne     4b

@ Second pass: down two columns at once. The factors are whole numbers (12, 10,
@ 6, 3 and 8, 4), so a packed pair adds and shifts like one number: a borrow
@ from the lower lane cancels out in the end. Results have six fraction bits.
@ Row 0 also carries the rounding and the offset of 512.
columns:
    ldr     r8, =(movie_block + HALF)
    ldr     r11, =0x10041004
    mov     r9, #4
    tst     lr, #0x20000
    bne     6f

5:  ldr     r1, [r8, #16]
    ldr     r2, [r8, #32]
    ldr     r3, [r8, #48]
    ldr     r0, [r8]
    mov     r12, #0
    str     r12, [r8, #16]
    str     r12, [r8, #32]
    str     r12, [r8, #48]
    str     r12, [r8], #4
    add     r0, r0, r11
    sub     r4, r1, r3, lsl #1
    add     r4, r4, r4, lsl #1      @ 3 x1 - 6 x3
    add     r5, r1, r1, lsl #1
    add     r6, r3, r3, lsl #2
    add     r5, r6, r5, lsl #1
    mov     r5, r5, lsl #1          @ 12 x1 + 10 x3
    add     r6, r1, r1, lsl #2
    add     r7, r3, r3, lsl #1
    rsb     r6, r7, r6, lsl #1      @ 10 x1 - 3 x3
    add     r7, r0, r2
    sub     r3, r0, r2
    add     r1, r2, r0, lsl #1
    rsb     r2, r2, r0, lsl #1
    add     r10, r5, r7, lsl #3
    str     r10, [r8, #(LANES - HALF - 4)]
    rsb     r5, r5, r7, lsl #3
    str     r5, [r8, #(LANES - HALF - 4 + 112)]
    add     r10, r6, r1, lsl #2
    str     r10, [r8, #(LANES - HALF - 4 + 16)]
    rsb     r6, r6, r1, lsl #2
    str     r6, [r8, #(LANES - HALF - 4 + 96)]
    mov     r2, r2, lsl #2
    add     r10, r2, r4, lsl #1     @ 6 x1 - 12 x3
    str     r10, [r8, #(LANES - HALF - 4 + 32)]
    sub     r2, r2, r4, lsl #1
    str     r2, [r8, #(LANES - HALF - 4 + 80)]
    add     r10, r4, r3, lsl #3
    str     r10, [r8, #(LANES - HALF - 4 + 48)]
    rsb     r4, r4, r3, lsl #3
    str     r4, [r8, #(LANES - HALF - 4 + 64)]
    subs    r9, r9, #1
    bne     5b
    b       add_block

6:  ldr     r0, [r8]
    ldr     r2, [r8, #32]
    ldr     r4, [r8, #64]
    ldr     r6, [r8, #96]
    add     r0, r0, r11
    add     r1, r0, r4
    sub     r3, r0, r4
    add     r5, r6, r2, lsl #1
    mov     r5, r5, lsl #2          @ 8 x2 + 4 x6
    sub     r7, r2, r6, lsl #1
    add     r10, r5, r1, lsl #3     @ e0
    rsb     r5, r5, r1, lsl #3      @ e3
    mov     r3, r3, lsl #3
    add     r12, r3, r7, lsl #2     @ e1
    sub     r3, r3, r7, lsl #2      @ e2
    push    {r3, r5, r10, r12}
    ldr     r1, [r8, #16]
    ldr     r2, [r8, #48]
    ldr     r4, [r8, #80]
    ldr     r6, [r8, #112]
    mov     r12, #0
    str     r12, [r8, #16]
    str     r12, [r8, #32]
    str     r12, [r8, #48]
    str     r12, [r8, #64]
    str     r12, [r8, #80]
    str     r12, [r8, #96]
    str     r12, [r8, #112]
    str     r12, [r8], #4
    @ 12 x1 + 10 x3 + 6 x5 + 3 x7
    add     r0, r4, r1, lsl #1
    add     r0, r0, r0, lsl #1      @ 6 x1 + 3 x5
    add     r3, r2, r2, lsl #2      @ 5 x3
    add     r0, r0, r3
    mov     r0, r0, lsl #1
    add     r0, r0, r6
    add     r0, r0, r6, lsl #1
    @ 10 x1 - 3 x3 - 12 x5 - 6 x7
    add     r3, r1, r1, lsl #2      @ 5 x1
    add     r5, r6, r4, lsl #1
    add     r5, r5, r5, lsl #1      @ 6 x5 + 3 x7
    sub     r3, r3, r5
    mov     r3, r3, lsl #1
    sub     r3, r3, r2
    sub     r3, r3, r2, lsl #1
    @ 6 x1 - 12 x3 + 3 x5 + 10 x7
    sub     r5, r1, r2, lsl #1
    add     r5, r5, r5, lsl #1      @ 3 x1 - 6 x3
    add     r7, r6, r6, lsl #2      @ 5 x7
    add     r7, r7, r5
    mov     r7, r7, lsl #1
    add     r7, r7, r4
    add     r7, r7, r4, lsl #1
    @ 3 x1 - 6 x3 + 10 x5 - 12 x7
    add     r4, r4, r4, lsl #2      @ 5 x5
    add     r5, r5, r4, lsl #1
    add     r6, r6, r6, lsl #1
    sub     r5, r5, r6, lsl #2
    pop     {r1, r2, r10, r12}      @ e2, e3, e0, e1
    add     r4, r10, r0
    str     r4, [r8, #(LANES - HALF - 4)]
    sub     r4, r10, r0
    str     r4, [r8, #(LANES - HALF - 4 + 112)]
    add     r4, r12, r3
    str     r4, [r8, #(LANES - HALF - 4 + 16)]
    sub     r4, r12, r3
    str     r4, [r8, #(LANES - HALF - 4 + 96)]
    add     r4, r1, r7
    str     r4, [r8, #(LANES - HALF - 4 + 32)]
    sub     r4, r1, r7
    str     r4, [r8, #(LANES - HALF - 4 + 80)]
    add     r4, r2, r5
    str     r4, [r8, #(LANES - HALF - 4 + 48)]
    sub     r4, r2, r5
    str     r4, [r8, #(LANES - HALF - 4 + 64)]
    subs    r9, r9, #1
    bne     6b

add_block:
    ldr     r0, [sp]
    ldr     r1, =(movie_block + LANES)
    ldr     r10, =((255 - PIXEL_MAX) * 0x00010001)
    ldr     r11, =0x02020200        @ 0x02000200 * 0x101, modulo a word
    ldr     r12, =0x03FF03FF
    ldr     lr, =0x00FF00FF
1:  ldmia   r1!, {r2-r5}
    ldmia   r0, {r6, r7}
    add_lanes r2, r6, 0
    add_lanes r3, r6, 8
    add_lanes r4, r7, 0
    add_lanes r5, r7, 8
    test_lanes
    bne     3f
2:  store_lanes
    tst     r1, #127                @ movie_block's lanes end on such a boundary
    bne     1b
    pop     {r0, r2, r4-r11, lr}
    bx      lr
3:  limit_lanes r2
    limit_lanes r3
    limit_lanes r4
    limit_lanes r5
    b       2b

@ An escaped token.
7:  mov     r11, r4, lsr #31
    mov     r10, r11, lsl #11       @ last, where the test looks for it
    mov     r4, r4, lsl #1
    sub     r5, r5, #1
    refill
    mov     r3, r4, lsr #26
    add     r7, r7, r3, lsl #2
    mov     r4, r4, lsl #6
    sub     r5, r5, #6
    refill
    mov     r11, r4, asr #22
    mov     r4, r4, lsl #10
    sub     r5, r5, #10
    b       scale_token
.pool

@ Only the first coefficient: every pixel gets the same difference.
flat:
    ldr     r3, [r8]
    mov     r12, #0
    str     r12, [r8]
    add     r3, r3, #4
    bic     r3, r3, #7
    add     r3, r3, #32
    mov     r3, r3, asr #6
    add     r3, r3, #512
    orr     r12, r3, r3, lsl #16
    ldr     r0, [sp]
    ldr     r10, =((255 - PIXEL_MAX) * 0x00010001)
    ldr     r11, =0x02020200
    ldr     lr, =0x00FF00FF
    mov     r1, #8
1:  ldmia   r0, {r6, r7}
    and     r2, lr, r6
    add     r2, r2, r12
    and     r3, lr, r6, lsr #8
    add     r3, r3, r12
    and     r4, lr, r7
    add     r4, r4, r12
    and     r5, lr, r7, lsr #8
    add     r5, r5, r12
    test_lanes
    bne     3f
2:  store_lanes
    subs    r1, r1, #1
    bne     1b
    pop     {r0, r2, r4-r11, lr}
    bx      lr
3:  limit_lanes r2
    limit_lanes r3
    limit_lanes r4
    limit_lanes r5
    b       2b
.pool
.size movie_add_residual, .-movie_add_residual

@ Coefficients (64 words), half block (32) and differences (32). Both of the
@ first two are zero between blocks.
.section .movie_fast.block, "aw", %progbits
.align 7
movie_block:
    .space  512
