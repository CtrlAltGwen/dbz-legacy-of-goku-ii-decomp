.syntax unified
.cpu arm7tdmi
.thumb
.balign 4
.org 0x8bc8
init_record:
.org 0x8f40
load_record:
    push {r4-r6, lr}
    sub sp, #368
    adds r4, r0, #0
    mov r0, sp
    adds r6, r1, #0
    mov r5, sp
    bl init_record
    movs r2, #255
    adds r2, #105
    muls r2, r6
    movs r3, #255
    ldr r0, storage
    adds r3, #105
    adds r2, #16
    adds r1, r5, #0
    ldr r0, [r0]
    bl read_storage
    movs r6, #255
    adds r6, #101
    adds r1, r6, #0
    mov r0, sp
    bl save_checksum
    adds r1, r6, #0
    ldr r1, [r1, r5]
    cmp r0, r1
    bne invalid
    adds r2, r6, #0
    adds r1, r5, #0
    adds r0, r4, #0
    bl copy_block
loaded:
    add sp, #368
    pop {r4-r6, pc}
invalid:
    adds r0, r4, #0
    bl init_record
    b loaded
.org 0x9104
storage: .word 0x0802a84c

.org 0x17170
ready_2:
    adds r1, r0, #0
    ldr r0, globals
    ldr r0, [r0, #8]
    ldr r0, [r0, #12]
    cmp r0, #0
    bne check_ki
ready_return:
    bx lr
check_ki:
    movs r3, #4
    ldrsh r1, [r1, r3]
    movs r0, #1
    cmp r1, #2
    bge ready_return
    movs r0, #0
    bx lr
start_2:
    push {r3, lr}
    ldrh r2, [r0, #4]
    subs r2, #2
    strh r2, [r0, #4]
    adds r0, r1, #0
    ldr r1, [r1]
    ldr r2, [r1, #40]
    adds r2, r2, r1
    movs r1, #34
    bl call_r2
    pop {r3, pc}
.org 0x17384
globals: .word 0x0802d738

.macro respond
    ldr r0, [r0, #4]
    ldr r1, [r0]
    ldr r2, [r1, #36]
    adds r3, r2, r1
    adds r2, r6, #0
    adds r1, r5, #0
    bl call_r3
    cmp r0, #0
    bne answered
    subs r4, #1
.endm
.org 0x1e61a
first_response:
    push {r3-r7, lr}
    ldr r4, [r0, #4]
    adds r7, r0, #0
    adds r6, r2, #0
    adds r5, r1, #0
    subs r4, #1
    bmi second
    adds r1, r7, #4
    str r1, [sp]
first_loop:
    ldr r1, [sp]
    lsls r0, r4, #2
    adds r0, r0, r1
    respond
    bpl first_loop
second:
    ldr r0, second_offset
    adds r7, r7, r0
    ldr r4, [r7]
    subs r4, #1
    bmi unanswered
second_loop:
    lsls r0, r4, #2
    adds r0, r0, r7
    respond
    bpl second_loop
unanswered:
    movs r0, #0
answered:
    pop {r3-r7, pc}
.org 0x1e7f4
second_offset: .word 0x40c

.org 0x218f8
state: .word 0x03003890
add_a: .word 0x02cbbc71
add_b: .word 0x0632d80f

.org 0x219d6
read_storage:
.org 0x219ee
save_checksum:
    push {r0, r1, r4-r7, lr}
    sub sp, #4
    adds r6, r0, #0
    ldr r0, [sp, #8]
    ldr r1, chunk_size
    movs r5, #0
    movs r4, #1
    cmp r0, #0
    str r1, [sp]
    ble finish
chunk:
    ldr r0, [sp]
    ldr r1, [sp, #8]
    cmp r1, r0
    bge full
    add r0, sp, #8
    b count
full:
    mov r0, sp
count:
    ldr r0, [r0]
    subs r7, r1, r0
    str r7, [sp, #8]
    cmp r0, #0
    ble reduce
sum:
    ldrb r1, [r6]
    adds r6, #1
    subs r0, #1
    adds r4, r1, r4
    adds r5, r5, r4
    cmp r0, #0
    bgt sum
reduce:
    adds r0, r4, #0
    bl modulo
    adds r4, r0, #0
    adds r0, r5, #0
    bl modulo
    adds r5, r0, #0
    cmp r7, #0
    bgt chunk
finish:
    lsls r0, r5, #16
    orrs r0, r4
    add sp, #12
    pop {r4-r7, pc}
.org 0x21a54
chunk_size: .word 5552
.org 0x221dc
call_r2:
.org 0x221de
call_r3:
.org 0x22358
copy_block:
.org 0x283a0
modulo:
