.syntax unified
.cpu arm7tdmi
.arm
.section .movie_fast.motion, "ax", %progbits
.align 2

@ void movie_predict16(uint8_t *to, const uint8_t *from, int x, int y)
@ void movie_predict8(uint8_t *to, const uint8_t *from, int x, int y)
@
@ Copy a square of a 240-byte-wide picture from (x, y) half pixels past `from`.
@ `to` is word aligned. Half positions average packed bytes: across rounds up,
@ down rounds down, as tools/MovieEncode.cs does.
@
@ r0 to, r1 from (word aligned), r2 / r3 the shifts that align two words,
@ r9 0xFEFEFEFE, r12 rows left.

.equ STRIDE, 240

@ \a = the four bytes at the wanted alignment from words \a and \b.
.macro align_word a, b
    mov     \a, \a, lsr r2
    orr     \a, \a, \b, lsl r3
.endm

@ \a = average of \a and the bytes one to its right, rounding up.
.macro average_across a, b, t, u
    mov     \t, \a, lsr #8
    orr     \t, \t, \b, lsl #24
    orr     \u, \a, \t
    eor     \t, \a, \t
    and     \t, \t, r9
    sub     \a, \u, \t, lsr #1
.endm

@ \above = average of \above and \a, rounding down.
.macro average_down above, a, t
    and     \t, \above, \a
    eor     \above, \above, \a
    and     \above, \above, r9
    add     \above, \t, \above, lsr #1
.endm

@ Resolve the source address and alignment, then branch by half position.
.macro enter name
    push    {r4-r11, lr}
    mov     r12, r3, asr #1
    rsb     r12, r12, r12, lsl #4
    add     r1, r1, r12, lsl #4
    add     r1, r1, r2, asr #1
    and     r12, r2, #1
    and     lr, r3, #1
    orr     r12, r12, lr, lsl #1
    ands    r2, r1, #3
    bic     r1, r1, #3
    mov     r2, r2, lsl #3
    rsb     r3, r2, #32
    ldr     r9, =0xFEFEFEFE
    orreq   r12, r12, #4            @ aligned
    add     pc, pc, r12, lsl #2
    nop
    b       \name\()_whole
    b       \name\()_across
    b       \name\()_down
    b       \name\()_both
    b       \name\()_aligned
    b       \name\()_across
    b       \name\()_down
    b       \name\()_both
.endm

.macro next_row label
    add     r0, r0, #STRIDE
    subs    r12, r12, #1
    bne     \label
.endm

@ Eight pixels wide with the row above kept in registers; two rows a pass.
.macro strip_row new0, new1, across
    ldmia   r1, {\new0, \new1, r8}
    add     r1, r1, #STRIDE
    align_word \new0, \new1
    align_word \new1, r8
.if \across
    mov     r8, r8, lsr r2
    average_across \new0, \new1, r10, r11
    average_across \new1, r8, r10, r11
.endif
.endm

.macro strip across
    ldmia   r1, {r4, r5, r8}
    add     r1, r1, #STRIDE
    align_word r4, r5
    align_word r5, r8
.if \across
    mov     r8, r8, lsr r2
    average_across r4, r5, r10, r11
    average_across r5, r8, r10, r11
.endif
1:  strip_row r6, r7, \across
    average_down r4, r6, r10
    average_down r5, r7, r10
    stmia   r0, {r4, r5}
    add     r0, r0, #STRIDE
    strip_row r4, r5, \across
    average_down r6, r4, r10
    average_down r7, r5, r10
    stmia   r0, {r6, r7}
    add     r0, r0, #STRIDE
    subs    r12, r12, #2
    bne     1b
.endm

@ Two strips cover sixteen pixels.
.macro strips across
    mov     r12, #16
    strip   \across
    sub     r0, r0, #(16 * STRIDE)
    add     r0, r0, #8
    sub     r1, r1, #(16 * STRIDE)
    sub     r1, r1, #(STRIDE - 8)
    mov     r12, #16
    strip   \across
    pop     {r4-r11, lr}
    bx      lr
.endm

.global movie_predict16
.type movie_predict16, %function
movie_predict16:
    enter   p16
p16_aligned:
    mov     r12, #8
1:
.rept 2
    ldmia   r1, {r4-r7}
    add     r1, r1, #STRIDE
    stmia   r0, {r4-r7}
    add     r0, r0, #STRIDE
.endr
    subs    r12, r12, #1
    bne     1b
    pop     {r4-r11, lr}
    bx      lr
p16_whole:
    mov     r12, #16
1:  ldmia   r1, {r4-r8}
    add     r1, r1, #STRIDE
    align_word r4, r5
    align_word r5, r6
    align_word r6, r7
    align_word r7, r8
    stmia   r0, {r4-r7}
    next_row 1b
    pop     {r4-r11, lr}
    bx      lr
p16_across:
    mov     r12, #16
1:  ldmia   r1, {r4-r8}
    add     r1, r1, #STRIDE
    align_word r4, r5
    align_word r5, r6
    align_word r6, r7
    align_word r7, r8
    mov     r8, r8, lsr r2
    average_across r4, r5, r10, r11
    average_across r5, r6, r10, r11
    average_across r6, r7, r10, r11
    average_across r7, r8, r10, r11
    stmia   r0, {r4-r7}
    next_row 1b
    pop     {r4-r11, lr}
    bx      lr
p16_down:
    strips  0
p16_both:
    strips  1
.pool
.size movie_predict16, .-movie_predict16

.global movie_predict8
.type movie_predict8, %function
movie_predict8:
    enter   p8
p8_aligned:
    mov     r12, #4
1:
.rept 2
    ldmia   r1, {r4, r5}
    add     r1, r1, #STRIDE
    stmia   r0, {r4, r5}
    add     r0, r0, #STRIDE
.endr
    subs    r12, r12, #1
    bne     1b
    pop     {r4-r11, lr}
    bx      lr
p8_whole:
    mov     r12, #8
1:  ldmia   r1, {r4, r5, r6}
    add     r1, r1, #STRIDE
    align_word r4, r5
    align_word r5, r6
    stmia   r0, {r4, r5}
    next_row 1b
    pop     {r4-r11, lr}
    bx      lr
p8_across:
    mov     r12, #8
1:  ldmia   r1, {r4, r5, r6}
    add     r1, r1, #STRIDE
    align_word r4, r5
    align_word r5, r6
    mov     r6, r6, lsr r2
    average_across r4, r5, r10, r11
    average_across r5, r6, r10, r11
    stmia   r0, {r4, r5}
    next_row 1b
    pop     {r4-r11, lr}
    bx      lr
p8_down:
    mov     r12, #8
    strip   0
    pop     {r4-r11, lr}
    bx      lr
p8_both:
    mov     r12, #8
    strip   1
    pop     {r4-r11, lr}
    bx      lr
.pool
.size movie_predict8, .-movie_predict8
