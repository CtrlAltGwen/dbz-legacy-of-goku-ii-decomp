.syntax unified
.cpu arm7tdmi
.thumb

.equ align_mode, 0
.equ line_height, 1
.equ pen_x, 4
.equ pen_y, 8
.equ font, 12
.equ clip_top, 20
.equ clip_bottom, 28
.equ draw, 32

.macro measure_line
.Lmeasure\@ :
    ldrb r3, [r2]
    adds r2, #1
    lsls r3, r3, #1
    ldrh r3, [r6, r3]
    lsls r3, r3, #1
    ldrh r3, [r6, r3]
    adds r0, r3, r0
    adds r0, #1
    subs r1, #1
    bcs .Lmeasure\@
.endm

.macro render_line pos, free
    ldrb r1, [r4, #align_mode]
    cmp r1, #0
    beq .Lleft\@
    cmp r1, #1
    beq .Lcenter\@
    cmp r1, #2
    bne .Lready\@
    ldr r1, [r4, #pen_x]
    subs r0, r1, r0
    str r0, [sp, #\pos]
.Lready\@ :
    mov r6, ip
    b .Lletter\@
.Lleft\@ :
.if \free
    ldr r1, [r4, #pen_x]
    str r1, [sp, #\pos]
    ldrb r1, [r5]
    cmp r1, #0
    bne .Lready\@
    ldr r1, [r4, #pen_x]
    adds r0, r1, r0
    str r0, [r4, #pen_x]
.else
    ldr r0, [r4, #pen_x]
    str r0, [sp, #\pos]
.endif
    b .Lready\@
.Lcenter\@ :
    adds r0, #1
    ldr r1, [r4, #pen_x]
    asrs r0, r0, #1
    subs r0, r1, r0
    str r0, [sp, #\pos]
    b .Lready\@
.Lletter\@ :
    ldrb r1, [r7]
    adds r7, #1
    adds r0, r4, #0
    ldr r3, [r4, #draw]
.if \pos
    add r2, sp, #\pos
.else
    mov r2, sp
.endif
    bl dispatch
    subs r6, #1
    bne .Lletter\@
.endm

 @ 0801FAE6
draw_text:
    push {r4-r7, lr}
    adds r7, r1, #0
    adds r4, r0, #0
    adds r5, r1, #0
    sub sp, #12
    b scan
advance:
    adds r5, #1
scan:
    ldrb r0, [r5]
    cmp r0, #0
    beq end_line
    cmp r0, #10
    bne advance
end_line:
    subs r0, r5, r7
    mov ip, r0
    beq next_line
    mov r1, ip
    adds r2, r7, #0
    movs r0, #0
    ldr r6, [r4, #font]
    subs r1, #1
    measure_line
    ldr r1, [r4, #pen_y]
    subs r1, #12
    str r1, [sp, #8]
    render_line 4, 1
next_line:
    ldrb r0, [r5]
    cmp r0, #0
    beq done
    ldrb r1, [r4, #line_height]
    ldr r0, [r4, #pen_y]
    adds r7, r5, #1
    adds r0, r0, r1
    str r0, [r4, #pen_y]
    adds r5, r7, #0
    b scan
done:
    add sp, #12
    pop {r4-r7, pc}
.size draw_text, .-draw_text

.org 0x1fbb2 - 0x1fae6
draw_wrapped:
    push {r0-r2, r4-r7, lr}
    adds r4, r0, #0
    ldr r0, [r0, #pen_y]
    adds r7, r2, #0
    subs r0, #12
    sub sp, #8
    str r0, [sp, #4]
row:
    ldr r0, [sp, #4]
    ldr r1, [r4, #clip_bottom]
    cmp r0, r1
    bge finished
skip_spaces:
    ldrb r0, [r7]
    cmp r0, #0
    beq finished
    cmp r0, #32
    bne start
    adds r7, #1
    b skip_spaces
start:
    adds r5, r7, #0
    movs r0, #0
    movs r2, #0
word:
    ldrb r3, [r5]
    cmp r3, #0
    beq cut
    cmp r3, #10
    bne space
    adds r5, #1
    b cut
space:
    cmp r3, #32
    bne width
    adds r2, r5, #0
width:
    ldr r1, [r4, #font]
    lsls r3, r3, #1
    ldrh r3, [r1, r3]
    lsls r3, r3, #1
    ldrh r1, [r1, r3]
    adds r1, #1
    adds r0, r1, r0
    ldr r1, [sp, #12]
    cmp r0, r1
    ble fits
    cmp r2, #0
    beq cut
    adds r5, r2, #0
cut:
    subs r0, r5, r7
    mov ip, r0
    beq down
    ldr r0, [sp, #4]
    ldr r1, [r4, #clip_top]
    subs r1, #16
    cmp r0, r1
    ble down
    mov r1, ip
    adds r2, r7, #0
    movs r0, #0
    subs r1, #1
    ldr r6, [r4, #font]
    b measure
fits:
    adds r5, #1
    b word
measure:
    measure_line
    render_line 0, 0
down:
    ldrb r1, [r4, #line_height]
    ldr r0, [sp, #4]
    adds r0, r0, r1
    str r0, [sp, #4]
    ldrb r1, [r4, #line_height]
    ldr r0, [r4, #pen_y]
    adds r0, r0, r1
    str r0, [r4, #pen_y]
    adds r7, r5, #0
    b row
finished:
    add sp, #20
    pop {r4-r7, pc}
.size draw_wrapped, .-draw_wrapped

.org 0x221de - 0x1fae6
dispatch:
