.syntax unified
.cpu arm7tdmi
.arm
.section .gba_header, "ax", %progbits
.global _start
_start:
    b reset
    .space 188, 0

.section .text.startup, "ax", %progbits
.align 2
/* Also the way back from a movie: everything but the mailbox section is
   loaded or cleared again (platform_restart in platform.h). */
.global platform_restart
.type platform_restart, %function
platform_restart:
reset:
    /* Set both BIOS exception and application stacks. CPU IRQs are unmasked
       in system mode; IME stays 0 until audio_init installs its handler. */
    msr cpsr_c, #0xd3
    ldr sp, =0x03007fe0
    msr cpsr_c, #0x1f
    ldr sp, =0x03007e00
    ldr r0, =0x04000208
    mov r1, #0
    strh r1, [r0]

    ldr r0, =_liwram
    ldr r1, =_siwram
    ldr r2, =_eiwram
4:  cmp r1, r2
    ldrlo r3, [r0], #4
    strlo r3, [r1], #4
    blo 4b

    ldr r0, =_sidata
    ldr r1, =_sdata
    ldr r2, =_edata
1:  cmp r1, r2
    ldrlo r3, [r0], #4
    strlo r3, [r1], #4
    blo 1b
    ldr r1, =_sbss
    ldr r2, =_ebss
    mov r3, #0
2:  cmp r1, r2
    strlo r3, [r1], #4
    blo 2b
    /* The linker reserves 03007800..03007E00 for the application stack,
       also used by the audio IRQ. Paint it before the first C call so
       read-only emulator probes can measure the actual high-water mark. */
    ldr r1, =0x03007800
    ldr r2, =0x03007e00
    ldr r3, =0xa55a5aa5
5:  cmp r1, r2
    strlo r3, [r1], #4
    blo 5b
    ldr r0, =main
    mov lr, pc
    bx r0
3:  b 3b
.pool

