.syntax unified
.cpu arm7tdmi
.arm
.section .movie_fast.convert, "ax", %progbits
.align 2

@ void movie_convert(const uint8_t *picture, uint16_t *screen, const uint16_t *colours,
@                    const MovieWork *work)
@
@ Writes 240x134 RGB555 pixels to a mode 3 screen, two lines at a time. MovieWork
@ (src/movie/movie_player.c) lists the 16-pixel blocks to write in each 16 lines, from
@ the top bit down and closed by a set bit: first the blocks whose colours can be
@ added, then those that must be clamped. Its last word is 0 to follow the LCD
@ down the screen, never writing a line it has yet to draw, or MOVIE_AHEAD to
@ write at once.
@
@ A pixel is its level, (luma + dither) >> 3, in all three channels plus the
@ offsets of its colour, one colour to 2x2 pixels. Both the dither and the
@ offsets change from pixel to pixel (tools/encode_movie.py), which shows shades
@ between the 32 levels. ct_movie_offsets holds the offsets of two pixels side by
@ side for five bits each of Co and Cg; the line below has them the other way
@ round. Two pixels are added in one word, so nothing may leave 0..31. Where a
@ colour would, the same sum is looked up in `colours`, clamped.
@
@ The LCD must never catch the converter up. A whole picture of clamped blocks
@ would let it; the encoder allows none (EstimateShowing in tools/MovieEncode.cs).

.equ PICTURE_TOP, 12               @ first screen line of the picture
.equ MOVIE_AHEAD, 1024             @ above any line number
.equ NO_BLOCKS, 0x10000            @ a list with only its closing bit
.equ CLAMPED_LIST, 9 * 4           @ into MovieWork
.equ AHEAD_WORD, 18 * 4

@ The stack: line pairs left, the last LCD line seen, then the arguments kept.
.equ PAIRS, 0
.equ SEEN, 4
.equ COLOURS, 8
.equ WORK, 12

@ \out = the offsets of the colour in byte \mask of r6 (Co) and r7 (Cg).
.macro offsets out, mask, cg, co
    and     r4, r6, #\mask
    and     r5, r7, #\mask
    add     r5, r3, r5, lsr #\cg
    ldr     \out, [r5, r4, \co]
.endm

@ Four lumas in r4 become the levels of pixels 0 and 1 in r4, 2 and 3 in r5.
.macro levels
    and     r5, r12, r4, lsr #11
    and     r4, r12, r4, lsr #3
    eor     r4, r4, r5, lsl #16
    eor     r5, r5, r4, lsr #16
    eor     r4, r4, r5, lsl #16
.endm

@ \out = the levels in \level, in every channel, plus \offset.
.macro add_colour out, level, offset:vararg
    add     \out, \level, \offset
    add     \out, \out, \level, lsl #5
    add     \out, \out, \level, lsl #10
.endm

@ 4x2 pixels, two colours.
.macro packed_pixels mask_a, cg_a, co_a, mask_b, cg_b, co_b
    offsets r8, \mask_a, \cg_a, "\co_a"
    offsets r9, \mask_b, \cg_b, "\co_b"
    ldr     r4, [r0, #240]
    add     r4, r4, lr, ror #8
    levels
    add_colour r10, r5, r9, ror #16
    add_colour r5, r4, r8, ror #16
    str     r5, [r2, #480]
    str     r10, [r2, #484]
    ldr     r4, [r0], #4
    add     r4, r4, lr
    levels
    add_colour r10, r5, r9
    add_colour r5, r4, r8
    stmia   r2!, {r5, r10}
.endm

@ One pixel from byte \byte of \luma, with the table's row of its colour in r8.
.macro clamped_pixel luma, byte, store:vararg
    and     r9, r12, \luma, lsr #(\byte * 8 + 1)
    ldrh    r9, [r8, r9]
    strh    r9, \store
.endm

@ 2x2 pixels, one colour. The row's other half is for pixels whose x + y is odd.
.macro clamped_square byte, mask, co, cg
    and     r8, r6, #\mask
    add     r8, r3, r8, \co
    and     r9, r7, #\mask
    add     r8, r8, r9, \cg
    clamped_pixel r4, \byte, [r2], #2
    clamped_pixel r5, (\byte + 1), [r10, #2]
    add     r8, r8, #2
    clamped_pixel r4, (\byte + 1), [r2], #2
    clamped_pixel r5, \byte, [r10], #4
.endm

.macro clamped_pixels mask_a, co_a, cg_a, mask_b, co_b, cg_b
    ldr     r5, [r0, #240]
    ldr     r4, [r0], #4
    add     r5, r5, lr, ror #8
    add     r4, r4, lr
    clamped_square 0, \mask_a, "\co_a", "\cg_a"
    clamped_square 2, \mask_b, "\co_b", "\cg_b"
.endm

.global movie_convert
.type movie_convert, %function
movie_convert:
    push    {r2-r11, lr}
    ldr     r4, [r3, #AHEAD_WORD]
    sub     sp, sp, #8
    str     r4, [sp, #SEEN]
    mov     r2, r1
    add     r1, r0, #(240 * 144)
    ldr     lr, =0x06020400         @ the upper line's dither; the lower one's is a pixel ahead
    mov     r4, #67
next_pair:
    str     r4, [sp, #PAIRS]        @ a multiple of 8 above the last 3
    ldr     r5, [sp, #WORK]
    ldr     r11, [r5]
    ldr     r5, [r5, #CLAMPED_LIST]
    orr     r5, r5, r11
    cmp     r5, #NO_BLOCKS
    beq     pair_done
    ldr     r6, [sp, #SEEN]
    mov     r7, #0x04000000
    rsb     r8, r4, #((PICTURE_TOP + 136) / 2)
1:  ldrh    r5, [r7, #6]
    cmp     r5, r6
    movlo   r6, #MOVIE_AHEAD        @ the LCD is on its next pass, behind this line
    blo     2f
    mov     r6, r5
    cmp     r5, r8, lsl #1          @ wait until it has drawn both lines
    blo     1b
2:  str     r6, [sp, #SEEN]

    cmp     r11, #NO_BLOCKS
    beq     packed_done
    ldr     r3, =ct_movie_offsets
    ldr     r12, =0x001F001F
3:  movs    r11, r11, lsl #1
    beq     5f
    bcc     4f
6:
.rept 2
    ldr     r7, [r1, #120]
    ldr     r6, [r1], #4
    packed_pixels 0xF8, 1, "lsl #4", 0xF800, 9, "lsr #4"
    packed_pixels 0xF80000, 17, "lsr #12", 0xF8000000, 25, "lsr #20"
.endr
    movs    r11, r11, lsl #1
    beq     5f
    bcs     6b
4:  add     r0, r0, #16
    add     r1, r1, #8
    add     r2, r2, #32
    b       3b
5:  sub     r0, r0, #240
    sub     r1, r1, #120
    sub     r2, r2, #480

packed_done:
    ldr     r5, [sp, #WORK]
    ldr     r11, [r5, #CLAMPED_LIST]
    cmp     r11, #NO_BLOCKS
    beq     pair_done
    ldr     r3, [sp, #COLOURS]
    mov     r12, #0x7C
    add     r10, r2, #480
3:  movs    r11, r11, lsl #1
    beq     5f
    bcc     4f
6:
.rept 2
    ldr     r7, [r1, #120]
    ldr     r6, [r1], #4
    clamped_pixels 0xF8, "lsl #9", "lsl #4", 0xF800, "lsl #1", "lsr #4"
    clamped_pixels 0xF80000, "lsr #7", "lsr #12", 0xF8000000, "lsr #15", "lsr #20"
.endr
    movs    r11, r11, lsl #1
    beq     5f
    bcs     6b
4:  add     r0, r0, #16
    add     r1, r1, #8
    add     r2, r2, #32
    add     r10, r10, #32
    b       3b
5:  sub     r0, r0, #240
    sub     r1, r1, #120
    sub     r2, r2, #480

pair_done:
    mov     lr, lr, ror #16         @ the next pair's is two ahead, so no shade forms columns
    add     r0, r0, #480
    add     r1, r1, #240
    add     r2, r2, #960
    ldr     r4, [sp, #PAIRS]
    sub     r4, r4, #1
    and     r5, r4, #7
    teq     r5, #3                  @ 67 = 8 * 8 + 3: a block row ends at 59, 51, ...
    ldreq   r5, [sp, #WORK]
    addeq   r5, r5, #4
    streq   r5, [sp, #WORK]
    cmp     r4, #0
    bne     next_pair
    add     sp, sp, #8
    pop     {r2-r11, lr}
    bx      lr
.pool
.size movie_convert, .-movie_convert

@ Every interrupt runs movie_interrupt(flags) in system mode with interrupts
@ enabled, so the short VBlank sound step can preempt a picture conversion.
.global movie_irq
.type movie_irq, %function
movie_irq:
    mov     r0, #0x04000000
    ldr     r1, [r0, #0x200]!
    and     r1, r1, r1, lsr #16
    strh    r1, [r0, #2]
    mrs     r2, spsr
    push    {r2, lr}
    msr     cpsr_c, #0x1F
    push    {r3, r12, lr}
    mov     r0, r1
    ldr     r3, =movie_interrupt
    mov     lr, pc
    bx      r3
    pop     {r3, r12, lr}
    msr     cpsr_c, #0x92
    pop     {r2, lr}
    msr     spsr_fsxc, r2
    bx      lr
.pool
.size movie_irq, .-movie_irq
