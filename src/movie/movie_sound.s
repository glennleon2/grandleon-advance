.syntax unified
.cpu arm7tdmi
.arm
.section .movie_fast.sound, "ax", %progbits
.align 2

@ void movie_decode_slices(int8_t *out, const uint32_t *in, unsigned slices,
@                          const int32_t levels[][8], SoundState *state)
@
@ Each sample is a prediction from the four before it plus a level, and the
@ weights of the prediction then move by a sixteenth of that level, by the sign
@ of the sample they belong to. Coder and range are tools/MovieEncode.cs's:
@ its SoundPath keeps every sample within 16 bits, so nothing is limited here.
@
@ A slice is two words of ten 3-bit codes each, from the lowest bits up. Their
@ top two bits hold the low and the high half of the slice's scale.

.equ LEVELS_SHIFT, 5                @ bytes of a scale's eight levels

@ The next sample replaces \oldest; the rest are in order of age.
.macro sample oldest, second, third, newest
    mul     r2, \oldest, r8
    mla     r2, \second, r9, r2
    mla     r2, \third, r10, r2
    mla     r2, \newest, r11, r2
    and     r12, r3, #7
    ldr     r12, [r1, r12, lsl #2]
    mov     r3, r3, lsr #3
    cmp     \oldest, #0
    addpl   r8, r8, r12, asr #4
    submi   r8, r8, r12, asr #4
    cmp     \second, #0
    addpl   r9, r9, r12, asr #4
    submi   r9, r9, r12, asr #4
    cmp     \third, #0
    addpl   r10, r10, r12, asr #4
    submi   r10, r10, r12, asr #4
    cmp     \newest, #0
    addpl   r11, r11, r12, asr #4
    submi   r11, r11, r12, asr #4
    add     \oldest, r12, r2, asr #13
    add     r12, \oldest, #128      @ round to the eight bits played
    mov     r12, r12, asr #8
    strb    r12, [r0], #1
.endm

@ Four samples, after which the registers are in order again.
.macro four_samples
    sample  r4, r5, r6, r7
    sample  r5, r6, r7, r4
    sample  r6, r7, r4, r5
    sample  r7, r4, r5, r6
.endm

.global movie_decode_slices
.type movie_decode_slices, %function
movie_decode_slices:
    push    {r1-r11, lr}            @ in, slices and levels at sp
    ldr     r12, [sp, #48]
    ldmia   r12, {r4-r11}           @ history, weights
1:  ldr     r12, [sp]
    ldmia   r12!, {r3, lr}
    str     r12, [sp]
    mov     r2, lr, lsr #30
    mov     r2, r2, lsl #2
    orr     r2, r2, r3, lsr #30
    ldr     r1, [sp, #8]
    add     r1, r1, r2, lsl #LEVELS_SHIFT
    four_samples
    four_samples
    sample  r4, r5, r6, r7
    sample  r5, r6, r7, r4
    mov     r3, lr
    sample  r6, r7, r4, r5
    sample  r7, r4, r5, r6
    four_samples
    four_samples
    ldr     r2, [sp, #4]
    subs    r2, r2, #1
    str     r2, [sp, #4]
    bne     1b
    ldr     r12, [sp, #48]
    stmia   r12, {r4-r11}
    pop     {r1-r11, lr}
    bx      lr
.pool
.size movie_decode_slices, .-movie_decode_slices
