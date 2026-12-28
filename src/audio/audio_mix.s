.syntax unified
.cpu arm7tdmi
.arm
.section .iwram.audio_mix, "ax", %progbits
.align 2

.equ MIX_FRACTION_BITS, 14
.equ MIX_FRACTION_SHIFT, 32 - MIX_FRACTION_BITS
.equ MIX_FRACTION_ONE, 1 << MIX_FRACTION_BITS

@ One aligned ROM read gives both neighbours for Q14 interpolation.
@ Use the sample difference as Rs so ARM7 can terminate the multiply early.
.macro interpolate result, scratch, pair, pcm, pos, frac_mask
    mov     \scratch, \pos, lsr #MIX_FRACTION_BITS
    add     \scratch, \pcm, \scratch, lsl #1
    ldrsh   \pair, [\scratch]     @ next*256 + (sample & 0xFF)
.ifb \frac_mask
    mov     \scratch, \pos, lsl #MIX_FRACTION_SHIFT
.else
    and     \scratch, \pos, \frac_mask
.endif
    mov     \result, \pair, lsl #24
    mov     \result, \result, asr #24
    rsb     \pair, \result, \pair, asr #8
.ifb \frac_mask
    mov     \scratch, \scratch, lsr #MIX_FRACTION_SHIFT
.endif
    mul     \pair, \scratch, \pair
    add     \result, \result, \pair, asr #MIX_FRACTION_BITS
.endm

@ Offsets checked against Voice in audio.c. The seven words load together.
.equ VOICE_PCM, 0
.equ VOICE_POS, 4
.equ VOICE_STEP, 8
.equ VOICE_END, 12
.equ VOICE_ACTIVE, 45
.equ VOICE_INTERP, 49
.equ WRAP_LAPS_SHIFT, 2
.equ SLICE_VOICE, 0
.equ SLICE_REMAINING, 4
.equ SLICE_FIRST, 8

@ AudioModRun.step_max and .loop, and where the pitch-modulation loops keep the run.
.equ MOD_STEP_MAX, 28
.equ MOD_LOOP, 32
.equ MOD_STACK_RUN, 4
.equ MOD_STACK_STEP_MAX, 8

.macro nearest result, scratch, pair, pcm, pos, unused_frac_mask
    mov     \scratch, \pos, lsr #MIX_FRACTION_BITS
    ldrsb   \result, [\pcm, \scratch]
.endm

.macro mix_pair fetch
    \fetch  r11, r12, r7, r0, r1
    add     r1, r1, r2
    \fetch  lr, r12, r7, r0, r1
    add     r1, r1, r2
    ldmia   r3, {r7-r10}
    mla     r7, r4, r11, r7
    mla     r8, r6, r11, r8
    mla     r9, r4, lr, r9
    mla     r10, r6, lr, r10
    stmia   r3!, {r7-r10}
.endm

@ Mix the remainder first, then accumulate two stereo pairs per branch.
@ The run leaves r1 at the next source position and r3 at the next stereo pair.
.macro mix_run fetch
    tst     r5, #1
    beq     1f
    \fetch  r11, r12, r7, r0, r1
    add     r1, r1, r2
    ldmia   r3, {r7, r8}
    mla     r7, r4, r11, r7
    mla     r8, r6, r11, r8
    stmia   r3!, {r7, r8}
1:  movs    r5, r5, lsr #1
    beq     .Lrun_done
2:  mix_pair \fetch
    subs    r5, r5, #1
    bne     2b
    b       .Lrun_done
.endm

@ Steps below one source sample. The pair under the position stays in cur and delta:
@ value = cur + (next - cur) * frac, as in interpolate. frac is the Q14 fraction in the
@ top bits, so its carry says the position reached the next sample; that sample is the
@ old neighbour, and only the new neighbour is read. next is the neighbour's address.
.macro slow_value result, temp, frac, cur, delta
    mov     \temp, \frac, lsr #MIX_FRACTION_SHIFT
.ifc \result,\temp
    mul     \result, \delta, \temp
.else
    mul     \result, \temp, \delta
.endif
    add     \result, \cur, \result, asr #MIX_FRACTION_BITS
.endm

.macro slow_advance temp, next, frac, step, cur, delta
    adds    \frac, \frac, \step
    ldrsbcs \temp, [\next, #2]!
    addcs   \cur, \cur, \delta
    subcs   \delta, \temp, \cur
.endm

@ pcm, pos, step become the neighbour's address, the fraction and its step.
.macro slow_begin
    mov     r7, r1, lsr #MIX_FRACTION_BITS
    add     r0, r0, r7, lsl #1
    ldrsb   r11, [r0], #1
    ldrsb   r12, [r0]
    sub     r12, r12, r11
    mov     r1, r1, lsl #MIX_FRACTION_SHIFT
    mov     r2, r2, lsl #MIX_FRACTION_SHIFT
.endm

@ The position back in r1, and pcm in r7; r12 is the voice.
.macro slow_position
    ldr     r7, [r12, #VOICE_PCM]
    sub     r0, r0, r7             @ 2 * index + 1
    mov     r0, r0, lsr #1
    mov     r1, r1, lsr #MIX_FRACTION_SHIFT
    orr     r1, r1, r0, lsl #MIX_FRACTION_BITS
.endm

.macro mix_slow_first
    slow_value lr, r7, r1, r11, r12
    mul     r7, r4, lr
    mul     r8, r6, lr
    stmia   r3!, {r7, r8}
    slow_advance lr, r0, r1, r2, r11, r12
.endm

.macro mix_slow_pair
    slow_value lr, r7, r1, r11, r12
    ldmia   r3, {r7-r10}
    mla     r7, r4, lr, r7
    mla     r8, r6, lr, r8
    slow_advance lr, r0, r1, r2, r11, r12
    slow_value lr, lr, r1, r11, r12
    mla     r9, r4, lr, r9
    mla     r10, r6, lr, r10
    slow_advance lr, r0, r1, r2, r11, r12
    stmia   r3!, {r7-r10}
.endm

@ First voice in a row: initialize the stereo pair from products alone.
.macro mix_first_sample fetch, frac_mask
    \fetch  r11, r12, r7, r0, r1, \frac_mask
    add     r1, r1, r2
    mul     r7, r4, r11
    mul     r8, r6, r11
    stmia   r3!, {r7, r8}
.endm

.global audio_mix_voice
.type audio_mix_voice, %function
audio_mix_voice:
    push    {r0, r2-r11, lr}       @ Voice pointer, two scratch words, saved registers
    mov     r12, r0
    mov     r3, r1
    mov     r5, r2
    ldmia   r12, {r0-r2, r7-r10}   @ pcm, pos, step, end, loop, gain_l, gain_r
    mov     r4, r9
    mov     r6, r10
.Lwave_end:
    cmp     r1, r7
    blo     .Lrun_bounds
    cmp     r8, #0
    beq     .Ldeactivate_voice
    sub     r1, r1, r8
    b       .Lwave_end
.Lrun_bounds:
    mla     r9, r2, r5, r1
    cmp     r9, r7
    bhi     .Lsplit_run
    ldr     r10, [sp, #SLICE_FIRST]
    cmp     r10, #0
    bne     .Lfirst_run
.Lrun:
    str     r10, [sp, #SLICE_REMAINING]
    ldrb    r12, [r12, #VOICE_INTERP]
    cmp     r12, #0
    beq     .Lnearest_run
    cmp     r2, #MIX_FRACTION_ONE
    blo     .Lslow_run
    mix_run interpolate
.Lnearest_run:
    mix_run nearest

.Lrun_done:
    ldr     r12, [sp, #SLICE_VOICE]
    ldr     r5, [sp, #SLICE_REMAINING]
    cmp     r5, #0
    beq     .Lvoice_done
    ldr     r7, [r12, #VOICE_END]
    ldr     r8, [r12, #(VOICE_END + 4)]
    b       .Lwave_end

.Lsplit_run:
    @ A split or wrapping voice can leave a tail, so initialize the whole row.
    ldr     r9, [sp, #SLICE_FIRST]
    cmp     r9, #0
    beq     1f
    mov     r9, r1
    mov     r11, r3
    mov     r0, r3
    mov     r1, r5
    bl      audio_mix_clear
    mov     r10, #0
    str     r10, [sp, #SLICE_FIRST]
    ldr     r12, [sp, #SLICE_VOICE]
    ldr     r0, [r12, #VOICE_PCM]
    ldr     r2, [r12, #VOICE_STEP]
    mov     r1, r9
    mov     r3, r11
1:  @ Four or more laps cost less with a wrap per sample than a divide per lap.
    mul     r9, r2, r5
    cmp     r8, #0
    beq     .Ldivide_run
    cmp     r8, r9, lsr #WRAP_LAPS_SHIFT
    bhi     .Ldivide_run
    ldrb    r9, [r12, #VOICE_INTERP]
    cmp     r9, #0
    bne     .Lwrap_run
.Ldivide_run:
    @ ceil((end - pos) / step) samples fit before the wave end: no more than the
    @ slice holds, so eight quotient bits do.
    sub     r9, r7, r1
    sub     r9, r9, #1
    add     r9, r9, r2
    mov     r11, #0
    .irp    bit, 7, 6, 5, 4, 3, 2, 1, 0
    cmp     r9, r2, lsl #\bit
    subhs   r9, r9, r2, lsl #\bit
    adc     r11, r11, r11
    .endr
    sub     r10, r5, r11
    mov     r5, r11
    b       .Lrun

.Lslow_run:
    slow_begin
    movs    r5, r5, lsr #1
    bcc     1f
    slow_value lr, r7, r1, r11, r12
    ldmia   r3, {r7, r8}
    mla     r7, r4, lr, r7
    mla     r8, r6, lr, r8
    stmia   r3!, {r7, r8}
    slow_advance lr, r0, r1, r2, r11, r12
    cmp     r5, #0
    beq     .Lslow_done
1:  tst     r5, #1
    bne     3f
2:  mix_slow_pair
3:  mix_slow_pair
    subs    r5, r5, #2
    bhi     2b
.Lslow_done:
    ldr     r12, [sp, #SLICE_VOICE]
    slow_position
    ldr     r5, [sp, #SLICE_REMAINING]
    cmp     r5, #0
    beq     .Lvoice_done
    mov     r0, r7
    mov     r2, r2, lsr #MIX_FRACTION_SHIFT
    ldr     r7, [r12, #VOICE_END]
    ldr     r8, [r12, #(VOICE_END + 4)]
    b       .Lwave_end

.Lwrap_run:
    mov     r9, r7
    mov     r10, r8
    mov     lr, #MIX_FRACTION_ONE
    sub     lr, lr, #1             @ Q14 fractional mask stays live across the wrap loop.
1:  interpolate r11, r12, r7, r0, r1, lr
    ldmia   r3, {r7, r8}
    mla     r7, r4, r11, r7
    mla     r8, r6, r11, r8
    stmia   r3!, {r7, r8}
    add     r1, r1, r2
2:  cmp     r1, r9
    subhs   r1, r1, r10
    bhs     2b
    subs    r5, r5, #1
    bne     1b
    ldr     r12, [sp, #SLICE_VOICE]
    b       .Lvoice_done

.Lfirst_run:
    ldrb    r12, [r12, #VOICE_INTERP]
    cmp     r12, #0
    beq     .Lnearest_first
    cmp     r2, #MIX_FRACTION_ONE
    blo     .Lslow_first
.Linterpolate_first:
    mov     r9, #MIX_FRACTION_ONE
    sub     r9, r9, #1
    @ Share one branch across two interpolated samples.
    tst     r5, #1
    bne     2f
1:  mix_first_sample interpolate, r9
2:  mix_first_sample interpolate, r9
    subs    r5, r5, #2
    bhi     1b
    b       .Lstore_done
.Lslow_first:
    slow_begin
    tst     r5, #1
    bne     2f
1:  mix_slow_first
2:  mix_slow_first
    subs    r5, r5, #2
    bhi     1b
    ldr     r12, [sp, #SLICE_VOICE]
    slow_position
    b       .Lvoice_done
.Lnearest_first:
1:  mix_first_sample nearest
    subs    r5, r5, #1
    bne     1b
.Lstore_done:
    ldr     r12, [sp, #SLICE_VOICE]
.Lvoice_done:
    str     r1, [r12, #VOICE_POS]
.Lvoice_return:
    pop     {r0, r2-r11, lr}
    bx      lr

.Ldeactivate_voice:
    strb    r8, [r12, #VOICE_ACTIVE]
    ldr     r12, [sp, #SLICE_FIRST]
    cmp     r12, #0
    beq     .Lvoice_return
    mov     r0, r3
    mov     r1, r5
    bl      audio_mix_clear
    b       .Lvoice_return
.size audio_mix_voice, .-audio_mix_voice

.global audio_mix_clear
.type audio_mix_clear, %function
audio_mix_clear:
    mov     r2, #0
    mov     r3, #0
    tst     r1, #1
    stmiane r0!, {r2, r3}
    movs    r1, r1, lsr #1
    bxeq    lr
    push    {r4, lr}
    mov     lr, #0
    mov     r4, #0
    @ Enter at the last one to four stores, then clear eight samples per branch.
    rsb     r12, r1, #0
    and     r12, r12, #3
    add     r1, r1, #3
    mov     r1, r1, lsr #2
    add     pc, pc, r12, lsl #2
    nop
1:  stmia   r0!, {r2-r4, lr}
    stmia   r0!, {r2-r4, lr}
    stmia   r0!, {r2-r4, lr}
    stmia   r0!, {r2-r4, lr}
    subs    r1, r1, #1
    bne     1b
    pop     {r4, lr}
    bx      lr
.size audio_mix_clear, .-audio_mix_clear

@ unsigned audio_mix_mod_run(int32_t *mix, unsigned n, const int16_t *in,
@                            int16_t *out, AudioModRun *r)
@ audio_mix_run with S-DSP pitch modulation: n samples, stopping early only at the end
@ of a wave without a loop.
@ r = {pcm, pos, end, step, gain_l, gain_r, mod_gain, step_max, loop}.
@ out (if not null) records this voice's output, sample*mod_gain/128, for the
@ next voice; in (if not null) is the previous voice's, and bends this step
@ to step + step*in/32768, at most step_max. Returns the samples mixed and stores pos back.
.global audio_mix_mod_run
.type audio_mix_mod_run, %function
audio_mix_mod_run:
    push    {r4-r11, lr}
    ldr     r12, [sp, #36]
    ldmia   r12, {r4-r10}           @ pcm, pos, end, step, gain_l, gain_r, mod_gain
    ldr     lr, [r12, #MOD_STEP_MAX]
    push    {r1, r12, lr}
1:  cmp     r5, r6
    bhs     3f
    interpolate r12, lr, r11, r4, r5
    ldmia   r0, {r11, lr}
    mla     r11, r8, r12, r11
    mla     lr, r9, r12, lr
    stmia   r0!, {r11, lr}
    cmp     r3, #0
    mulne   r11, r10, r12
    movne   r11, r11, asr #7
    strhne  r11, [r3], #2
    cmp     r2, #0
    addeq   r5, r5, r7
    beq     2f
    ldrsh   r11, [r2], #2
    smull   r11, lr, r7, r11        @ step*in, 64-bit: steps reach 2^17
    mov     r11, r11, lsr #15
    orr     r11, r11, lr, lsl #17
    add     r11, r11, r7
    bic     r11, r11, r11, asr #31  @ never backwards
    ldr     lr, [sp, #MOD_STACK_STEP_MAX]
    cmp     r11, lr
    movhi   r11, lr
    add     r5, r5, r11
2:  subs    r1, r1, #1
    bne     1b
.Lmod_done:
    pop     {r11, r12, lr}
    str     r5, [r12, #4]
    sub     r0, r11, r1
    pop     {r4-r11, lr}
    bx      lr
3:  ldr     r11, [sp, #MOD_STACK_RUN]
    ldr     r11, [r11, #MOD_LOOP]
    cmp     r11, #0
    subne   r5, r5, r11
    bne     1b
    b       .Lmod_done
.size audio_mix_mod_run, .-audio_mix_mod_run

@ The same without interpolation, for unpitched percussion.
.global audio_mix_mod_run_nearest
.type audio_mix_mod_run_nearest, %function
audio_mix_mod_run_nearest:
    push    {r4-r11, lr}
    ldr     r12, [sp, #36]
    ldmia   r12, {r4-r10}           @ pcm, pos, end, step, gain_l, gain_r, mod_gain
    ldr     lr, [r12, #MOD_STEP_MAX]
    push    {r1, r12, lr}
1:  cmp     r5, r6
    bhs     3f
    nearest r12, r11, lr, r4, r5
    ldmia   r0, {r11, lr}
    mla     r11, r8, r12, r11
    mla     lr, r9, r12, lr
    stmia   r0!, {r11, lr}
    cmp     r3, #0
    mulne   r11, r10, r12
    movne   r11, r11, asr #7
    strhne  r11, [r3], #2
    cmp     r2, #0
    addeq   r5, r5, r7
    beq     2f
    ldrsh   r11, [r2], #2
    smull   r11, lr, r7, r11        @ step*in, 64-bit: steps reach 2^17
    mov     r11, r11, lsr #15
    orr     r11, r11, lr, lsl #17
    add     r11, r11, r7
    bic     r11, r11, r11, asr #31  @ never backwards
    ldr     lr, [sp, #MOD_STACK_STEP_MAX]
    cmp     r11, lr
    movhi   r11, lr
    add     r5, r5, r11
2:  subs    r1, r1, #1
    bne     1b
    b       .Lmod_done
3:  ldr     r11, [sp, #MOD_STACK_RUN]
    ldr     r11, [r11, #MOD_LOOP]
    cmp     r11, #0
    subne   r5, r5, r11
    bne     1b
    b       .Lmod_done
.size audio_mix_mod_run_nearest, .-audio_mix_mod_run_nearest

@ void audio_echo_run(int32_t *mix, int32_t *send, int16_t *line, unsigned n,
@                     int32_t evol, int32_t efb)
@ S-DSP echo for FIR set 0 (pass-through), n stereo samples, no wrap inside:
@   line = sat16((send + line*efb/32) / 4), divisions rounding toward zero;
@   mix += send + (line*evol >> 4), using the old line value.
.global audio_echo_run
.type audio_echo_run, %function
audio_echo_run:
    push    {r4-r11, lr}
    ldr     r10, [sp, #36]          @ evol
    ldr     r11, [sp, #40]          @ efb
    mov     lr, #0x7F00
    orr     lr, lr, #0xFF
1:  ldrsh   r4, [r2]
    ldrsh   r5, [r2, #2]
    ldmia   r1!, {r6, r7}           @ send left, right
    muls    r8, r4, r11
    addmi   r8, r8, #31            @ Signed division truncates toward zero.
    muls    r9, r5, r11
    addmi   r9, r9, #31
    adds    r8, r6, r8, asr #5
    addmi   r8, r8, #3
    adds    r9, r7, r9, asr #5
    addmi   r9, r9, #3
    mov     r8, r8, asr #2
    mov     r9, r9, asr #2
    mov     r12, r8, asr #15        @ Saturate to int16.
    cmp     r12, r8, asr #31
    eorne   r8, lr, r8, asr #31
    mov     r12, r9, asr #15
    cmp     r12, r9, asr #31
    eorne   r9, lr, r9, asr #31
    strh    r8, [r2], #2
    strh    r9, [r2], #2
    mul     r8, r4, r10
    mul     r9, r5, r10
    ldmia   r0, {r4, r5}
    add     r4, r4, r6
    add     r5, r5, r7
    add     r4, r4, r8, asr #4
    add     r5, r5, r9, asr #4
    stmia   r0!, {r4, r5}
    subs    r3, r3, #1
    bne     1b
    pop     {r4-r11, lr}
    bx      lr
.size audio_echo_run, .-audio_echo_run

@ With zero send, the two truncating divisions reduce to one by 128.
@ Only -32768 * -128 can exceed the signed 16-bit range after division.
@ Return the OR of the stored samples, zero only when all writes were zero.
.global audio_echo_tail_run
.type audio_echo_tail_run, %function
audio_echo_tail_run:
    push    {r4-r8, lr}
    ldr     r8, [sp, #24]           @ signed feedback
    mov     r12, #0
1:  ldrsh   r4, [r1]
    ldrsh   r5, [r1, #2]
    muls    r6, r4, r8
    addmi   r6, r6, #127
    muls    r7, r5, r8
    addmi   r7, r7, #127
    mov     r6, r6, asr #7
    mov     r7, r7, asr #7
    cmp     r6, #32768
    subeq   r6, r6, #1
    cmp     r7, #32768
    subeq   r7, r7, #1
    strh    r6, [r1], #2
    strh    r7, [r1], #2
    orr     r12, r12, r6
    orr     r12, r12, r7
    mul     r6, r4, r3
    mul     r7, r5, r3
    ldmia   r0, {r4, r5}
    add     r4, r4, r6, asr #4
    add     r5, r5, r7, asr #4
    stmia   r0!, {r4, r5}
    subs    r2, r2, #1
    bne     1b
    mov     r0, r12
    pop     {r4-r8, lr}
    bx      lr
.size audio_echo_tail_run, .-audio_echo_tail_run

@ unsigned audio_finish_run(int32_t *mix, int8_t *left, int8_t *right, unsigned n,
@                           const uint8_t *soft, unsigned shift)
@ Fixed 2x gain, rounded: (acc * 512 + 0x8000) >> 16 = (acc + 64) >> 7 for shift 7.
@ Round with the last shifted-out bit. The one's-complement clip magnitude
@ leaves [-97, 96] linear; samples outside it take the cold path below.
.macro soft_clip sample
    eor     r12, \sample, \sample, asr #31
    sub     r12, r12, #96
    cmp     r12, #416
    movgt   r12, #416
    ldrb    r12, [r10, r12]
    cmp     \sample, #0
    movge   \sample, r12
    mvnlt   \sample, r12
    add     r9, r9, #1
.endm

.macro finish_sample
    ldmia   r0!, {r5, r6}
    movs    r7, r5, asr r11
    adc     r7, r7, #0
    movs    r8, r6, asr r11
    adc     r8, r8, #0
    add     r12, r7, #97
    cmp     r12, #193
    blhi    .Lclip_left
    add     r12, r8, #97
    cmp     r12, #193
    blhi    .Lclip_right
    strb    r7, [r1], #1
    strb    r8, [r2], #1
.endm

.global audio_finish_run
.type audio_finish_run, %function
audio_finish_run:
    push    {r5-r11, lr}
    add     r10, sp, #32
    ldmia   r10, {r10, r11}         @ soft-clip table, shift
    mov     r9, #0
    tst     r3, #1
    bne     .Lfinish_second
.Lfinish_pair:
    finish_sample
.Lfinish_second:
    finish_sample
    subs    r3, r3, #2
    bhi     .Lfinish_pair
    mov     r0, r9
    pop     {r5-r11, lr}
    bx      lr
.Lclip_left:
    soft_clip r7
    bx      lr
.Lclip_right:
    soft_clip r8
    bx      lr
.size audio_finish_run, .-audio_finish_run
