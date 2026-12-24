.syntax unified
.cpu arm7tdmi
.arm
 @ 080000C0
start:
    ldr sp, =0x03007e00
    ldr r4, =0x04000100
    ldr r0, =0x4014
    str r0, [r4, #0x104]
    mov r0, #0x800000
    str r0, [r4]
    add r0, pc, #1
    bx r0
.thumb
    ldr r5, =0x02000000
    ldr r6, =0x03001200
    adr r0, commands
    str r0, [r6]
    adds r0, r6, #0
    adds r0, #36
    str r0, [r6, #4]
    adr r0, methods
    str r0, [r6, #28]

.macro script index, active, finished, mute
    movs r0, #\index
    strh r0, [r6, #8]
.if \active
    adds r0, r6, #0
    adds r0, #28
.else
    movs r0, #0
.endif
    str r0, [r6, #24]
    movs r0, #\finished
    str r0, [r6, #32]
    movs r0, #0
    str r0, [r6, #36]
    ldr r1, =0x030010a0
    movs r0, #\mute
    str r0, [r1]
    adds r0, r6, #0
    ldr r3, =0x0800872f
    ldrh r7, [r4]
    bl call_script
    ldrh r1, [r4]
    subs r1, r1, r7
    ldr r2, [r6, #24]
    ldr r3, [r6, #36]
    stmia r5!, {r0-r3}
.endm

    script 1, 0, 0, 0
    script 1, 0, 0, 1
    script 1, 1, 0, 0
    script 1, 1, 1, 0
    script 0, 0, 0, 0

    ldr r0, =0x08693614
    str r0, [r6, #12]
.macro layout sample, width
    adds r0, r6, #0
    adr r1, \sample
    movs r2, #\width
    adds r3, r6, #0
    adds r3, #40
    ldrh r7, [r4]
    bl call_layout
    ldrh r1, [r4]
    subs r1, r1, r7
    ldr r0, [r6, #44]
    ldr r2, [r6, #48]
    ldr r3, [r6, #52]
    stmia r5!, {r0-r3}
.endm
    layout empty, 80
    layout words, 0
    layout words, 40
    layout words, 255
    layout newline, 255
    layout page, 255

    adds r2, r6, #0
    adds r2, #64
    str r2, [r6, #4]
    adds r2, #180
    adr r0, update
    adds r0, #1
    str r0, [r2]
.irp state,0,1
    movs r0, #\state
    str r0, [r6, #68]
    adds r0, r6, #0
    ldr r3, =0x0800890b
    ldrh r7, [r4]
    bl call_script
    ldrh r1, [r4]
    subs r1, r1, r7
    ldr r2, [r6, #4]
    ldr r3, [r6, #68]
    stmia r5!, {r0-r3}
.endr
    movs r0, #1
    str r0, [r5]
stop:
    b stop
call_script:
    bx r3
call_layout:
    push {r4}
    ldr r4, =0x0801fcad
    mov ip, r4
    pop {r4}
    bx ip

factory:
    adds r0, #28
    bx lr
release:
    bx lr
begin:
    movs r0, #0
    bx lr
.balign 4
update:
    ldr r0, [r0, #4]
    bx lr
.balign 4
methods:
    .word release - methods + 1, begin - methods + 1, update - methods + 1
commands:
    .word 0x080000c0 + command - start, 42
command:
    .word 1
empty:
    .word 0
words:
    .asciz "  Deux mots"
.balign 4
newline:
    .asciz "abc\ndef"
.balign 4
page:
    .asciz "ab\013c"
.ltorg
    .word 0x080000c0 + factory - start + 1
