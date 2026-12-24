@ Floating library of the original compiler, 08028508 to 08028BA7. Reassembled by the byte
@ by library_test.py. Routines pass their cases limits by ip and indicators, without equivalent
@ C; float.c resumes the two that the game calls.
.syntax unified
.cpu arm7tdmi
.section r_28508,"ax"
r_28508_start:

.thumb
    bx pc
    movs r0, r0
.arm

@ 0802850C. Limit case described in ip: notes the word d-state 030038B4, then default result or
@ signal.
float_signal:
    tst ip, #16
    moveq r2, r1
    push {r0, r1, r2, r3}
    push {r0, r1}
    push {r2, r3, ip, lr}
    bl r_28508_start - (0x28508 - 0x22f4c)
    pop {r2, r3, ip, lr}
    mov r2, r0
    pop {r0, r1}
    ldr r1, [r2]
    bic r3, ip, r1, lsl #18
    ands r3, r3, #192, 10
    orrne ip, ip, #64, 8
    lsl r3, ip, #1
    lsr r3, r3, #27
    orr r1, r1, r3
    and r3, r1, #112, 14
    orr ip, ip, r3
    str r1, [r2]
    and r3, ip, #15
    teq r3, #8
    andne r3, ip, #112
    orrne ip, ip, r3, lsl #3
    moveq r3, #128, 22
    bicseq r3, r3, ip
    orreq ip, ip, #192, 16
    tst ip, #128, 10
    bne L285b4
    tst ip, #64, 10
    bne L285a4
    tst ip, #64, 8
    bne L285e0
    tst ip, #128, 12
    bne L285c4
    tst r1, #64, 30
    pop {r0, r1, r2, r3}
    beq L28624
    b float_raise
L285a4:
    tst r1, #64, 28
    pop {r0, r1, r2, r3}
    beq L285f8
    b float_raise
L285b4:
    tst r1, #128, 28
    pop {r0, r1, r2, r3}
    beq L285f0
    b float_raise
L285c4:
    tst r1, #128, 30
    pop {r0, r1, r2, r3}
    bne float_raise
    tst ip, #16
    eorne r2, r1, r3
    eoreq r2, r0, r2
    b L28604
L285e0:
    tst r1, #64, 26
    pop {r0, r1, r2, r3}
    beq L285f0
    b float_raise
L285f0:
    tst ip, #16
    bx lr
L285f8:
    tst ip, #128
    andne r2, r1, #128, 8
    andeq r2, r0, #128, 8
L28604:
    and r2, r2, #128, 8
    tst ip, #16
    adrne r0, L2864c
    ldmne r0, {r0, r1}
    orrne r1, r1, r2
    ldreq r0, L2865c
    orreq r0, r0, r2
    bx lr
L28624:
    tst ip, #128
    andne r2, r1, #128, 8
    andeq r2, r0, #128, 8
    tst ip, #16
    adrne r0, L28664
    ldmne r0, {r0, r1}
    orrne r1, r1, r2
    ldreq r0, L2866c
    orreq r0, r0, r2
    b float_convert_result
L2864c:
    .word 0x00000000
    .word 0x7ff00000
    .word 0xffffffff
    .word 0x7fefffff
L2865c:
    .word 0x7f800000
    .word 0x7f7fffff
L28664:
    .word 0x00000000
    .word 0x7ff80000
L2866c:
    .word 0x7fc00000

.thumb
    bx pc
    movs r0, r0
.arm

@ 08028674. At least one operand is not a number.
float_nan_pair:
    mov r3, #128, 16
    add r2, r3, r0, lsl #1
    add r3, r3, r1, lsl #1
    cmn r2, #128, 16
    cmnls r3, #128, 16
    bhi float_signal
    cmp r2, #128, 16
    movcs r0, r1
    b float_convert_result

.thumb
    bx pc
    movs r0, r0
.arm

@ 0802869C. Same, one operand.
float_nan_one:
    tst r0, #64, 16
    beq float_signal
    and r2, ip, #79
    cmp r2, #72
    bne float_convert_result
    b float_signal

.thumb
    bx pc
    movs r0, r0
.arm

@ 080286B8. r0 → integer. Version C: float_to_int.
float_to_int_rom:
    asrs r2, r0, #23
    lsl r3, r0, #8
    orrne r3, r3, #128, 8
    bmi L286d8
    rsbs r2, r2, #158
    bls L286f8
    lsr r0, r3, r2
    bx lr
L286d8:
    cmp r0, #-822083584
    bhi L286f8
    ands r2, r2, #255
    biceq r3, r3, #128, 8
    mov r0, #0
    rsbs r2, r2, #158
    sub r0, r0, r3, lsr r2
    bx lr
L286f8:
    ldr ip, L2871c
    lsl r1, r0, #1
    cmp r1, #-16777216
    orrhi ip, ip, #64, 22
    bhi float_nan_one
    bne float_signal
    b L28714
L28714:
    ldr ip, L2871c
    b float_signal
L2871c:
    .word 0x04020048

.thumb
    bx pc
    movs r0, r0
.arm

@ 08028724. r0 × r1. Version C: float_multiply.
float_multiply_rom:
    mov ip, #16711680
    ands r2, ip, r0, lsr #7
    andsne r3, ip, r1, lsr #7
    teqne r2, ip
    teqne r3, ip
    beq L287e8
    teq r0, r1
    orrmi r2, r2, #64, 30
    mov ip, #128, 8
    orr r0, ip, r0, lsl #8
    orr r1, ip, r1, lsl #8
L28750:
    add r2, r2, r3
    umull ip, r3, r0, r1
    sub r2, r2, #128, 16
    cmp ip, #0
    orrne r3, r3, #1
    and ip, r2, #64, 30
    cmp r3, #128, 8
    lslcc r3, r3, #1
    adc r2, r2, r2, asr #16
    lsrs r0, r3, #8
    adc r0, r0, r2, lsl #23
    adc ip, sp, r0, lsl #1
    tstcs r3, #127
    cmpne r2, #252, 16
    bxcc lr
    biceq r0, r0, #1
    cmp r2, #252, 16
    bxcc lr
    bpl L287d0
    lsl r1, r0, #1
    sub r1, r1, #64, 14
    cmp r1, #192, 14
    bxcc lr
    add r0, r0, #96, 8
    tst r3, #127
    rorsne ip, ip, #1
    mvnseq ip, ip, ror #2
    movmi r2, #208, 6
    movpl r2, #240, 6
    tst r3, #255
    moveq r2, #3
    b float_underflow
L287d0:
    add ip, r0, #128, 16
    lsls ip, ip, #1
    bxmi lr
    sub r0, r0, #96, 8
    mov ip, #196, 6
    b float_signal
L287e8:
    and r3, ip, r1, lsr #7
    teq r0, r1
    orrmi r2, r2, #64, 30
    cmp r2, ip
    cmpcc r3, ip
    bcs L28818
    lsls ip, r0, #1
    lslsne ip, r1, #1
    lsleq r0, r2, #23
    bxeq lr
    adr ip, L28750
    b float_normalize
L28818:
    mov ip, #64, 14
    cmn ip, r0, lsl #1
    cmnls ip, r1, lsl #1
    mov ip, #67108867
    bhi float_nan_pair
    b L28830
L28830:
    lsls ip, r0, #1
    lslsne ip, r1, #1
    orrne r2, r2, #255
    lslne r0, r2, #23
    bxne lr
    mov ip, #67108867
    b float_signal

.thumb
    bx pc
    movs r0, r0
.arm

@ 08028850. Normalizes two small operands; return by ip.
float_normalize:
    lsl r0, r0, #8
    lsl r1, r1, #8
    tst r2, #16711680
    bne L288a4
    cmp r0, #64, 22
    subcc r2, r2, #64, 18
    lslcc r0, r0, #16
    tst r0, #-16777216
    subeq r2, r2, #128, 20
    lsleq r0, r0, #8
    tst r0, #240, 8
    subeq r2, r2, #64, 20
    lsleq r0, r0, #4
    tst r0, #192, 8
    subeq r2, r2, #128, 22
    lslseq r0, r0, #2
    lslpl r0, r0, #1
    addmi r2, r2, #64, 22
    tst r3, #16711680
    orrne r1, r1, #128, 8
    movne pc, ip
L288a4:
    orr r0, r0, #128, 8
    cmp r1, #64, 22
    subcc r3, r3, #64, 18
    lslcc r1, r1, #16
    tst r1, #-16777216
    subeq r3, r3, #128, 20
    lsleq r1, r1, #8
    tst r1, #240, 8
    subeq r3, r3, #64, 20
    lsleq r1, r1, #4
    tst r1, #192, 8
    subeq r3, r3, #128, 22
    lslseq r1, r1, #2
    lslpl r1, r1, #1
    addmi r3, r3, #64, 22
    mov pc, ip

.thumb
    bx pc
    movs r0, r0
.arm

@ 080288E8. Result too small: denormalizes and rounds.
float_underflow:
    push {r0, r1}
    push {r2, r3, ip, lr}
    bl r_28508_start - (0x28508 - 0x22f4c)
    pop {r2, r3, ip, lr}
    mov ip, r0
    pop {r0, r1}
    ldr r1, [ip]
    tst r1, #64, 14
    andne r0, r0, #128, 8
    bxne lr
    tst r1, #128, 28
    bne L28a50
    and r3, r0, #128, 8
    orr r3, r3, r0, lsr #23
    bic r3, r3, #64, 30
    rsb r3, r3, #193
    bic r1, r3, #128, 8
    cmp r1, #23
    bgt L2899c
    rsb r3, r3, #32
    lsls r1, r0, r3
    rsb r3, r3, #32
    bic r0, r0, #-16777216
    orr r0, r0, #128, 16
    lsr r0, r0, r3
    and r3, r3, #128, 8
    orr r0, r0, r3
    beq L2898c
    mov r3, r1
    ldr r1, [ip]
    orr r1, r1, #8
    str r1, [ip]
    lsls r1, r3, #1
    bcc L28984
    addne r0, r0, #1
    bne L28984
    mvns r3, r2, asr #31
    addls r0, r0, #1
    biccc r0, r0, #1
L28984:
    orr ip, r2, #64, 8
    b float_signal
L2898c:
    mov ip, r2
    tst r2, #64, 8
    bne float_signal
    bx lr
L2899c:
    cmp r1, #-2147483623
    ldr r1, [ip]
    orr r1, r1, #8
    str r1, [ip]
    andvs r0, r3, #128, 8
    bvs L289c8
    lsls r0, r0, #9
    and r0, r3, #128, 8
    add r0, r0, #1
    tsteq r2, #128, 8
    biceq r0, r0, #1
L289c8:
    mov ip, #64, 8
    b float_signal

.thumb
    bx pc
    movs r0, r0
.arm

@ 080289D4. Low overtaking with signal requested. No known jump.
float_denormal_input:
    push {r0, r1}
    push {r2, r3, ip, lr}
    bl r_28508_start - (0x28508 - 0x22f4c)
    pop {r2, r3, ip, lr}
    mov ip, r0
    pop {r0, r1}
    ldr r1, [ip]
    tst r1, #64, 14
    andne r0, r0, #128, 8
    bxne lr
    tst r1, #128, 28
    bxeq lr
    and r1, r0, #128, 8
    orr r1, r1, #96, 8
    tst r0, #16711680
    lsleq r0, r0, #8
    subeq r1, r1, #64, 12
    tst r0, #16711680
    lsleq r0, r0, #8
    subeq r1, r1, #64, 12
    tst r0, #240, 16
    lsleq r0, r0, #4
    subeq r1, r1, #128, 14
    tst r0, #192, 16
    lsleq r0, r0, #2
    subeq r1, r1, #64, 14
    tst r0, #128, 16
    lsleq r0, r0, #1
    addne r1, r1, #128, 16
    bic r0, r0, #128, 16
    orr r0, r0, r1
L28a50:
    orr ip, r2, #128, 10
    b float_raise

.thumb
    bx pc
    movs r0, r0
.arm

@ 08028A5C, 08023238
float_exit:
    b r_28508_start - (0x28508 - 0x23bb8)

.thumb
    bx pc
    movs r0, r0
.arm

@ 08028A64. Adapts the result to the type requested by ip.
float_convert_result:
    and r3, ip, #15
    cmp r3, #9
    moveq r0, #8
    beq float_compare_result
    cmp r3, #8
    bxne lr
    tsteq ip, #64
    beq L28ae0
    tst ip, #64, 22
    bne L28abc
    tst ip, #32
    bne L28ac8
    tst ip, #16
    moveq r2, r0
    movne r2, r1
    mvneq r0, #128, 8
    mvnne r1, #128, 8
    mvnne r0, #0
    tst r2, #128, 8
    mvnne r0, r0
    mvnne r1, r1
    bx lr
L28abc:
    mov r0, #0
    mov r1, #0
    bx lr
L28ac8:
    mvn r0, #0
    mvn r1, #0
    tst r2, #128, 8
    mvnne r0, r0
    mvnne r1, r1
    bx lr
L28ae0:
    tst ip, #16
    ldreq r0, L28af4
    ldrne r1, L28af8
    movne r0, #0
    bx lr
L28af4:
    .word 0x7fc00000
L28af8:
    .word 0x7ff80000

.thumb
    bx pc
    movs r0, r0
.arm

@ 08028B00, 080231F4
float_raise:
    push {ip, lr}
    push {ip, lr}
    bl r_28508_start - (0x28508 - 0x23bc4)
    pop {ip, lr}
    pop {ip, lr}
    and r3, ip, #15
    teq r3, #9
    bxne lr
    b float_compare_result

.thumb
    bx pc
    movs r0, r0
.arm

@ 08028B28. Result of a comparison, in terms of value or indicators.
float_compare_result:
    tst ip, #64, 18
    beq L28b9c
    tst ip, #240, 20
    beq L28b54
    tst r0, #8
    bne L28b48
    rsbs r0, r0, #2
    bx lr
L28b48:
    and r1, ip, #240, 20
    cmp r1, #64, 20
    bx lr
L28b54:
    mov r1, #224, 8
    ands r1, r1, r0, lsl #29
    orrcs r1, r1, #192, 10
    push {r0, r1}
    push {r2, r3, ip, lr}
    bl r_28508_start - (0x28508 - 0x22f4c)
    pop {r2, r3, ip, lr}
    mov ip, r0
    pop {r0, r1}
    ldr r3, [ip]
    bic r3, r3, #240, 8
    orr r3, r3, r1
    str r3, [ip]
    mrs r2, CPSR
    bic r2, r2, #240, 8
    orr r2, r2, r1
    msr CPSR_f, r2
    bx lr
L28b9c:
    ands r0, ip, r0, lsl #16
    movne r0, #1
    bx lr
