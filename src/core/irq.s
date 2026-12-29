.syntax unified
.cpu arm7tdmi
.arm
.section .iwram.irq, "ax", %progbits
.align 2

@ BIOS IRQ vector target (0x03007FFC). The BIOS already saved r0-r3, r12 and
@ lr on the small IRQ stack. VBlank work (page flip, music mixing) can take
@ tens of thousands of cycles and a deep call chain, so it runs on the system
@ stack, below the interrupted code. Only serial and HBlank IRQs may preempt
@ VBlank work; HBlank's is a short palette-row write (platform_hblank).
.global platform_irq
.type platform_irq, %function
platform_irq:
    ldr     r0, =0x04000200
    ldr     r1, [r0]                @ IE | IF << 16
    and     r1, r1, r1, lsr #16     @ pending and enabled
    strh    r1, [r0, #2]            @ acknowledge IF
    tst     r1, #6                  @ HBlank/VCount: the handler (ROM) writes a palette row or a scroll
    beq     3f
    tst     r1, #4                  @ VCount first: platform_vcount runs a due HBlank handler too
    ldrne   r3, =platform_vcount
    ldreq   r3, platform_hblank_handler
    cmp     r3, #0x04000000       @ IWRAM lies below the I/O base.
    tstlo   r1, #0x81
    bxeq    r3                     @ IWRAM leaf, no VBlank or serial pending.
    push    {r1, lr}
    mov     lr, pc
    bx      r3
    pop     {r1, lr}
3:
    ldr     r2, =0x03007FF8         @ BIOS IntrWait flags
    ldrh    r3, [r2]
    orr     r3, r3, r1
    strh    r3, [r2]
    tst     r1, #0x81
    bxeq    lr
    mrs     r2, spsr
    push    {r2, lr}
    msr     cpsr_c, #0x9F           @ system mode, IRQ masked
    push    {r4, r5, r6, lr}                @ lr_sys belongs to the interrupted code
    mov     r4, r1
    tst     r4, #0x80
    beq     1f
    ldr     r3, =platform_serial_irq
    mov     lr, pc
    bx      r3
1:
    tst     r4, #1
    beq     2f
    ldr     r5, =0x04000200
    ldrh    r6, [r5]
    and     r2, r6, #0x86           @ serial, HBlank and VCount (palette rows) may preempt
    strh    r2, [r5]
    msr     cpsr_c, #0x1F           @ serial can interrupt the audio mixer
    ldr     r3, =platform_vblank
    mov     lr, pc
    bx      r3
    msr     cpsr_c, #0x9F
    strh    r6, [r5]
2:
    pop     {r4, r5, r6, lr}
    msr     cpsr_c, #0x92           @ back to IRQ mode, IRQ masked
    pop     {r2, lr}
    msr     spsr_fsxc, r2
    bx      lr
.pool
@ The handler of HBlank and of the raster's VCount line: platform_hblank, or platform_hblank_wave while a layer's
@ scroll changes per line. VBlank sets it while those interrupts are off.
.global platform_hblank_handler
platform_hblank_handler:
    .word   platform_hblank
.size platform_irq, .-platform_irq

@ Line + 1's palette row at line's HBlank, for a register raster that leaves no DMA
@ free. After line 159 it turns its own interrupt off, so the VBlank lines cost nothing.
@ The BIOS saved r0-r3 and r12.
@ void platform_copy_tiles(const uint16_t *indices, const uint32_t *pool, volatile void *dest,
@                          unsigned count)
@ Dictionary tiles go straight to VRAM, one burst each: most runs are a tile long, and
@ setting up a DMA costs more than the copy. Interrupts wait for one tile at most.
.global platform_copy_tiles
.type platform_copy_tiles, %function
platform_copy_tiles:
    cmp     r3, #0
    bxeq    lr
    push    {r4-r10, lr}
1:  ldrh    r12, [r0], #2
    add     r12, r1, r12, lsl #5
    ldmia   r12, {r4-r10, lr}
    stmia   r2!, {r4-r10, lr}
    subs    r3, r3, #1
    bne     1b
    pop     {r4-r10, lr}
    bx      lr
.size platform_copy_tiles, .-platform_copy_tiles

.global platform_hblank_palette_row
.type platform_hblank_palette_row, %function
platform_hblank_palette_row:
    mov     r3, #0x04000000
    ldrh    r3, [r3, #6]            @ VCOUNT
    cmp     r3, #159
    bhi     1f
    ldr     r0, platform_palette_row
    ldr     r12, =0x05000110        @ VIDEO_TINT_FIRST
    ldmia   r0!, {r1, r2}
    stmia   r12!, {r1, r2}
    ldmia   r0!, {r1, r2}
    stmia   r12, {r1, r2}
    ldr     r1, platform_palette_row + 8
    cmp     r0, r1
    ldreq   r0, platform_palette_row + 4
    str     r0, platform_palette_row
    cmp     r3, #159
    bxne    lr
1:
    mov     r3, #0x04000000
    ldrh    r0, [r3, #4]
    bic     r0, r0, #0x10
    strh    r0, [r3, #4]
    bx      lr
.pool
.global platform_palette_row
platform_palette_row:
    .word   0, 0, 0
.size platform_hblank_palette_row, .-platform_hblank_palette_row

@ Read the entry for line + 1 in the current scroll period. The BIOS saved r0-r3.
.thumb
.align 2
.global platform_hblank_scroll_page
.type platform_hblank_scroll_page, %function
.thumb_func
platform_hblank_scroll_page:
    movs    r3, #4
    lsls    r3, #24
    ldrh    r0, [r3, #6]
    cmp     r0, #160
    bhs     1f
    ldr     r3, =platform_scroll_irq_page
    ldmia   r3!, {r1, r2}
    ldr     r3, [r3]
    ands    r0, r3
    adds    r1, r1, r0
    ldrh    r1, [r1, r0]
    strh    r1, [r2]
    bx      lr
1:
    ldrh    r0, [r3, #4]
    movs    r1, #0x10
    bics    r0, r1
    strh    r0, [r3, #4]
    bx      lr
.pool
.size platform_hblank_scroll_page, .-platform_hblank_scroll_page
