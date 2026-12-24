@ ARM code without C direct equivalent: results in indicators or in three registers, relays, and
@ continuation of the interrupt manager. Each section carries its offset in
@ the cartridge; tools/library_test.py compares it to l-byte.
.syntax unified
.cpu arm7tdmi
.arm

@ 08022FBC. 64-bit difference; caller reads indicators (bge).
.section r_22fbc,"ax"
    subs r0, r0, r2
    sbcs r1, r1, r3
    bx lr

@ 08022FCC. 64 bit equality, in indicator Z.
.section r_22fcc,"ax"
    cmp r1, r3
    cmpeq r0, r2
    bx lr

@ 08022FEC. Unsigned division of 64 bits by 10: quotient in r0 and r1, remains in r2, r3 null.
.section r_22fec,"ax"
    push {r4, r5, lr}
    subs r2, r0, #10
    sbcs r3, r1, #0
    lsr lr, r0, #2
    orr lr, lr, r1, lsl #30
    subs r0, r0, lr
    sbc r1, r1, r1, lsr #2
    .irp shift, 4, 8, 16
        lsr lr, r0, #\shift
        orr lr, lr, r1, lsl #(32 - \shift)
        adds r0, r0, lr
        adc r1, r1, r1, lsr #\shift
    .endr
    adds r0, r0, r1
    adc r1, r1, #0
    lsr r0, r0, #3
    orr r0, r0, r1, lsl #29
    lsr r1, r1, #3
    lsl r4, r1, #2
    orr r4, r4, r0, lsr #30
    adds r5, r0, r0, lsl #2
    adc r4, r4, r1
    adds r5, r5, r5
    adc r4, r4, r4
    subs r2, r2, r5
    sbcs r3, r3, r4
    mov r3, #0
    addmi r2, r2, #10
    popmi {r4, r5, lr}
    bxmi lr
    adds r0, r0, #1
    adc r1, r1, #0
    pop {r4, r5, lr}
    bx lr

@ 08023240. End of program, by ARM debugging call.
.section r_23240,"ax"
    mov r0, #24
    ldr r1, exit_code
    svc 0x123456
    bx lr
    .word 0x121
exit_code: .word 0x20026

@ Relay ARM to Thumb.
.macro far_jump offset, target
    .section r_\offset,"ax"
    ldr ip, [pc]
    bx ip
    .word \target
.endm
far_jump 23b4c, 0x08022225
far_jump 23bac, 0x080231b1
far_jump 23bb8, 0x08023239
far_jump 23bc4, 0x080231f5

@ Thumb relay to fast RAM.
.macro fast_relay offset, target
    .section r_\offset,"ax"
    .thumb
    bx pc
    nop
    .arm
    ldr pc, [pc, #-4]
    .word \target
.endm
fast_relay 23b58, 0x03000000    @ unpack_bytes
fast_relay 23b64, 0x03000348    @ canvas_to_tiles
fast_relay 23b70, 0x030002f0    @ overlay_image
fast_relay 23b7c, 0x03000480    @ rect_to_tiles
fast_relay 23b88, 0x03000958    @ unpack_mapped
fast_relay 23b94, 0x0300029c    @ copy_mapped
fast_relay 23ba0, 0x03000704    @ split_channels

@ Relays of secondary tables: Brings the object back to its beginning before the method.
.macro adjust offset, bytes, target
    .section r_\offset,"ax"
    ldr ip, [pc, #8]
    sub r0, r0, #\bytes
    add ip, pc, ip
    bx ip
    .word \target - 0x08000000 - 0x\offset - 16
.endm
adjust 23cd8, 4, 0x0800f559
adjust 23e2c, 284, 0x0800b09b
adjust 24038, 284, 0x0800e855
adjust 2414c, 284, 0x0800b09b
adjust 242a0, 8, 0x0800eaa9
adjust 24778, 8, 0x0800a657
adjust 24890, 284, 0x0800b09b
adjust 248f0, 4, 0x0800f559
adjust 24950, 4, 0x0800f559
adjust 249b0, 4, 0x0800f559
adjust 24b74, 4, 0x0800f559
adjust 24bd4, 4, 0x0800f559
adjust 24de0, 284, 0x0800e855
adjust 25650, 24, 0x0800ed2b
adjust 25868, 4, 0x0800f559
adjust 258c8, 4, 0x0800f559

@ 03000798 (source 087D76C4). End of a sound block, called by start switch: r3 is worth 04000200
@ and r4 l'adresse de retour. Advance the position, re-launch the two DMAs at each half of
@ the buffer, then call the mixture 08021088 if it is late and inactive.
.section r_7d76c4,"ax"
    ldr r0, sound
    ldr r1, [r0, #4]
    add r1, r1, #16
    str r1, [r0, #4]
    lsls ip, r1, #23
    bne 3f
    lsls r2, r1, #22
    mov r2, #128, 14
    bpl 1f
    str ip, [r3, #-304]!
    add r2, r2, #64, 28
    sub ip, r3, #44
    b 2f
1:  str ip, [r0, #4]
    str ip, [r3, #-316]!
    sub ip, r3, #36
2:  stmdb r3, {r2, ip}
    ldr ip, dma_start
    str ip, [r3]
3:  ldr ip, [r0, #8]
    sub ip, ip, r1
    lsl ip, ip, #22
    cmp ip, #96, 10
    bxne r4
    ldrb ip, [r0]
    cmp ip, #0
    bxne r4
    mrs r2, cpsr
    bic r2, r2, #128
    msr cpsr_c, r2
    ldr r1, mixer
    bx r1
sound:     .word 0x030026bc
dma_start: .word 0xf6400004
mixer:     .word 0x08021089
