.syntax unified
 @ 08008FD4
.cpu arm7tdmi
.thumb
@ Called instead of the +12 method of the scene, r0 = object.
hook:
    push {r0-r3, lr}
    ldr r1, =TABLE
    str r1, [r0]
    ldr r0, =RECORD
    ldr r1, =POSITION
    ldr r2, =0x08008fd5
    bl call_r2
    ldr r0, =ORIGINAL
    mov ip, r0
    ldr r0, [sp, #0]
    ldr r1, [sp, #4]
    ldr r2, [sp, #8]
    ldr r3, [sp, #12]
    bl call_ip
    add sp, #16
    pop {r1}
    bx r1
call_r2:
    bx r2
call_ip:
    bx ip
.ltorg
