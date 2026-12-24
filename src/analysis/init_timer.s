.syntax unified
.cpu arm7tdmi
.arm
 @ 080000C0
    ldr sp, =0x03007e00
    mov r8, #0x04000000
    ldr r1, =0x4014
    str r1, [r8, #0x204]
    add r8, r8, #0x100
    mov r9, #0x02000000
    mov r1, #0x800000
    str r1, [r8]
    ldr r7, target
    mov r1, #1
    str r1, [r9]
 .ifdef EEPROM
    msr cpsr_c, #0x92
    ldr sp, =0x03007fa0
    msr cpsr_c, #0x1f
    ldr r10, =0x03007ffc
    adr r11, irq
    str r11, [r10]
    ldr sp, =0x03007e00
    ldr r10, =0x03003918
    ldr r11, =0x087d6ec0
    str r11, [r10]
    ldr r10, =0x030038a0
    mov r11, #2
    strb r11, [r10]
    add r11, r8, #8
    str r11, [r10, #8]
    mov r0, #0
    ldr r1, =0x02001000
    ldr r2, =0x08021f7d
    mov lr, pc
    bx r2
    mov r0, #0
    ldr r1, =0x02001000
    bl measure
    ldr r7, =0x08022109
    mov r0, #0
    ldr r1, =0x02001000
 .else
    ldr r0, =0x030010ac
    bl measure
    ldr r0, =0x020010ac
 .endif
    bl measure
    mov r1, #1
    str r1, [r9]
done:
    b done
measure:
    mov r6, lr
    ldrh r4, [r8]
    mov lr, pc
    bx r7
    ldrh r5, [r8]
    sub r5, r5, r4
    str r5, [r9], #4
    bx r6
 .ifdef EEPROM
irq:
    ldr r0, =0x04000202
    mov r1, #32
    strh r1, [r0]
    ldr r0, =0x08021dd5
    bx r0
 .endif
.ltorg
target:
    .word 0x08008bc9
