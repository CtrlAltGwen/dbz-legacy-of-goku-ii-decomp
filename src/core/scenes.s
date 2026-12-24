.syntax unified
.cpu arm7tdmi
.thumb
.section .outer,"ax"
scene_loop:
    movs r0, #0xb8
    bl scene_loop + (0x1f53c - 0x11b34)
    adds r4, r0, #0
    beq submit
    adds r0, r4, #0
    bl scene_loop + (0xb7d0 - 0x11b34)
    str r5, [r4]
submit:
    adds r0, r4, #0
    bl scene_loop + (0x1f77e - 0x11b34)
    bl scene_loop + (0x1f744 - 0x11b34)
    b scene_loop

.section .inner,"ax"
.balign 4
run_scene:
    push {r4-r6, lr}
    ldr r5, [pc, #232]
    ldr r4, [pc, #232]
    movs r6, #1
tick:
    ldr r0, [r5]
    ldr r1, [r0]
    ldr r2, [r1, #12]
    adds r1, r2, r1
    bl run_scene + (0x221da - 0x1f744)
    ldr r0, [r4, #12]
    bl run_scene + (0x21088 - 0x1f744)
    adds r1, r6, #0
    ldr r0, [r4, #4]
    bl run_scene + (0x211f0 - 0x1f744)
    ldr r0, [r4, #8]
    bl run_scene + (0x1f3ac - 0x1f744)
    ldr r0, [r5]
    ldr r1, [r0]
    ldr r2, [r1, #20]
    adds r1, r2, r1
    bl run_scene + (0x221da - 0x1f744)
    cmp r0, #0
    beq tick
    pop {r4-r6, pc}
