.set noreorder
.set noat
.text
.globl h_chrtalk,h_npctalk,h_talk,h_draw,h_clear,h_advance,h_blip
/* The hooked calls take a0-a3, t0, t1 (and f12, f13): save them, notify, then go on to the original function. */
.macro SAVE
  addiu $sp,$sp,-64
  sw $ra,0($sp)
  sw $a0,4($sp)
  sw $a1,8($sp)
  sw $a2,12($sp)
  sw $a3,16($sp)
  sw $t0,20($sp)
  sw $t1,24($sp)
  sw $t2,28($sp)
  sw $t3,32($sp)
  swc1 $f12,36($sp)
  swc1 $f13,40($sp)
.endm
.macro RETURN_TO target
  lw $ra,0($sp)
  lw $a0,4($sp)
  lw $a1,8($sp)
  lw $a2,12($sp)
  lw $a3,16($sp)
  lw $t0,20($sp)
  lw $t1,24($sp)
  lw $t2,28($sp)
  lw $t3,32($sp)
  lwc1 $f12,36($sp)
  lwc1 $f13,40($sp)
  j \target
  addiu $sp,$sp,64
.endm
h_chrtalk:            /* ChrTalk: a3 = text, s0 = script context */
  SAVE
  move $a0,$a3
  jal voice_open
  lhu $a1,6(CHRTALK_SCRIPT)
  RETURN_TO game_open_window
h_npctalk:            /* NpcTalk: script context in s2 */
  SAVE
  move $a0,$a3
  jal voice_open
  lhu $a1,6($s2)
  RETURN_TO game_open_window
h_talk:           /* Talk (narrator): script context in s0 */
  SAVE
  move $a0,$a3
  jal voice_open
  lhu $a1,6($s0)
  RETURN_TO game_open_narration
h_draw:           /* inside the text drawing: s2 = window */
  SAVE
  jal voice_draw
  move $a0,WINDOW
  RETURN_TO game_draw_text
h_clear:
  SAVE
  jal voice_clear
  move $a0,WINDOW
  RETURN_TO game_clear_text
h_advance:
  SAVE
  jal voice_advance
  nop
  RETURN_TO game_play_sound
h_blip:
  lui $v0,%hi(voice_mute)
  lw $v0,%lo(voice_mute)($v0)
  bnez $v0,3f
  nop
  j game_play_sound
  nop
3: jr $ra
  nop
