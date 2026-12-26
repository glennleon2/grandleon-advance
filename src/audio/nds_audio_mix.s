.syntax unified
.arm
.section .iwram,"ax",%progbits
.align 2
.global nds_mix_voice_run
.type nds_mix_voice_run,%function
/* out, pcm, Q12position, Q12step; n, Q12end, Q12loop, left, right.
   Return the new position, or FFFFFFFF when a one-shot finishes. */
nds_mix_voice_run:
    push {r4-r11,lr}
    ldr r4,[sp,#36]
    ldr r5,[sp,#40]
    ldr r6,[sp,#44]
    ldr r7,[sp,#48]
    ldr r8,[sp,#52]
1:  cmp r2,r5
    blo 2f
    cmp r6,r5
    bhs 4f
    sub r2,r2,r5
    add r2,r2,r6
    b 1b
2:  mov r10,r2,lsr #12
    add r11,r10,#1
    cmp r11,r5,lsr #12
    movhs r11,r6,lsr #12
    cmphs r6,r5
    movhs r11,r10
    ldrsb r9,[r1,r10]
    ldrsb r12,[r1,r11]
    sub r12,r12,r9
    mov r11,r2,lsl #20
    mov r11,r11,lsr #20
    mul r12,r11,r12
    add r9,r9,r12,asr #12
    ldm r0,{r10,r11}
    mla r10,r9,r7,r10
    mla r11,r9,r8,r11
    stmia r0!,{r10,r11}
    add r2,r2,r3
    subs r4,r4,#1
    bne 1b
    mov r0,r2
    pop {r4-r11,lr}
    bx lr
4:  mvn r0,#0
    pop {r4-r11,lr}
    bx lr
.size nds_mix_voice_run,.-nds_mix_voice_run
