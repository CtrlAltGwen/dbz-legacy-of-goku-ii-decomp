.syntax unified
.cpu arm7tdmi
.arm
.section .reset,"ax"
reset:
    mov r0, #0x92
    msr cpsr_c, r0
    ldr sp, irq_sp
    mov r0, #0x1f
    msr cpsr_c, r0
    ldr sp, sys_sp
    mov r0, #64, 12
    ldr r1, waitcnt
    str r1, [r0, #0x204]
    mov r1, #0
    stmdb sp!, {r1}
    str sp, [r0, #0xd4]
    ldr r1, zero_start
    str r1, [r0, #0xd8]
    ldr r1, zero_size
    lsrs r1, r1, #2
    orr r1, r1, #0x85000000
    strne r1, [r0, #0xdc]
    ldr r1, rom_block
    str r1, [r0, #0xd4]
    ldr r1, iwram
    str r1, [r0, #0xd8]
    ldr r1, copy_size
    lsrs r1, r1, #2
    orr r1, r1, #132, 8
    strne r1, [r0, #0xdc]
    add sp, sp, #4
    ldr lr, entry
    b reset + (0x23b4c - 0xc0)
irq_sp:     .word 0x03007fa0
sys_sp:     .word 0x03007e00
waitcnt:    .word 0x4014
zero_start: .word 0x03000e7c
zero_size:  .word 0x2aa0 + 3
rom_block:  .word 0x087d6f2c
iwram:      .word 0x03000000
copy_size:  .word 0xe7c + 3
entry:      .word 0x08011a8d

.section .irq,"ax"
dispatch_irq:
    mov r3, #64, 12
    ldr r2, [r3, #0x200]!
    ldrh r1, [r3, #8]
    mrs r0, spsr
    push {r0-r5, lr}
    mov r0, #1
    strh r0, [r3, #8]
    and r1, r2, r2, lsr #16
    @ Priority DMA3 IRQ hidden in the manager.
    mov ip, #0x9f
    mov r4, #40
    ands r0, r1, #64, 28
    bne acknowledge
    mov ip, #0x1f
    .irp slot,0,1,2,3,4,5,6,7,8,9,11,12
        mov r4, #(4 * \slot)
        .if \slot < 8
            ands r0, r1, #(1 << \slot)
        .else
            ands r0, r1, #(64 << (\slot % 2)), (30 - 2 * ((\slot - 8) / 2))
        .endif
        bne mask
    .endr
    ands r0, r1, #128, 26
    beq restore
halt: b halt
mask:
    bic r2, r2, r0
acknowledge:
    orr r2, r2, r0, lsl #16
    str r2, [r3]
    ldr r1, handlers
    ldrh r5, [r1, #56]
    orr r5, r5, r0
    strh r5, [r1, #56]
    mrs r5, cpsr
    bic r0, r5, #128
    orr r0, r0, ip
    msr cpsr_c, r0
    str lr, [sp, #-4]!
    adr lr, thumb_return + 1
    ldr r0, [r1, r4]
    adr r4, arm_return
    bx r0
arm_return:
    ldr lr, [sp], #4
    msr cpsr_fsxc, r5
restore:
    pop {r0-r5, lr}
    strh r2, [r3]
    strh r1, [r3, #8]
    msr spsr_fsxc, r0
    bx lr
.thumb
thumb_return:
    bx r4
    .hword 0
handlers: .word 0x03000e3c
