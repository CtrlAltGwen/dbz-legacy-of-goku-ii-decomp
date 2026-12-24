.syntax unified
.cpu arm7tdmi
.thumb
.section .dma_words,"ax"
dma_copy_words:
    push {r4-r7}
    movs r6, #1
    lsls r6, r6, #12
    movs r7, #33
    lsls r7, r7, #10
chunk:
    adds r4, r6, #0
    cmp r3, r6
    bhs send
    adds r4, r3, #0
send:
    subs r3, r3, r4
    str r2, [r0]
    str r1, [r0, #4]
    lsrs r5, r4, #2
    strh r5, [r0, #8]
    strh r7, [r0, #10]
    adds r1, r1, r4
    adds r2, r2, r4
    cmp r3, #0
    bne chunk
    pop {r4-r7}
    bx lr

.section .block,"ax"
copy_block:
    bx pc
    .hword 0
.arm
    push {r4, lr}
    subs r2, r2, #32
    blo tail
bulk:
    .rept 2
        ldmcs r1!, {r3, r4, ip, lr}
        stmcs r0!, {r3, r4, ip, lr}
    .endr
    subscs r2, r2, #32
    bhs bulk
tail:
    lsls ip, r2, #28
    ldmcs r1!, {r3, r4, ip, lr}
    stmcs r0!, {r3, r4, ip, lr}
    ldmmi r1!, {r3, r4}
    stmmi r0!, {r3, r4}
    pop {r4, lr}
    lsls ip, r2, #30
    ldrcs r3, [r1], #4
    strcs r3, [r0], #4
    bxeq lr
    lsls r2, r2, #31
    ldrbmi r2, [r1], #1
    ldrbcs r3, [r1], #1
    ldrbcs ip, [r1], #1
    strbmi r2, [r0], #1
    strbcs r3, [r0], #1
    strbcs ip, [r0], #1
    bx lr

.section .div10,"ax"
.thumb
unsigned_div10:
    bx pc
    .hword 0
.arm
    sub r1, r0, #10
    sub r0, r0, r0, lsr #2
    add r0, r0, r0, lsr #4
    add r0, r0, r0, lsr #8
    add r0, r0, r0, lsr #16
    lsr r0, r0, #3
    add r2, r0, r0, lsl #2
    subs r1, r1, r2, lsl #1
    addpl r0, r0, #1
    addmi r1, r1, #10
    bx lr
