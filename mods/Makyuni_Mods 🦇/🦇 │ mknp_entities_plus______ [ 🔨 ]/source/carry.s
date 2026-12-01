/* carry.s -- ball-direct force driver, injected into mknp_entities_plus.dll
 * by EXTENDING .rdata (code) and .bss (state). No new section headers.
 * Hooked at event_collide entry (0x1000CFD0, slot 12): the game hands
 * us the ball in ECX. Validate + push +50 X. No board, no list.
 *
 * Assemble: i686-w64-mingw32-as --32 carry.s -o carry.o
 * Link:     i686-w64-mingw32-ld -Ttext 0x10061AC0 --section-start .bss=0x10062080 -e _detour carry.o -o carry.pe
 * Extract:  i686-w64-mingw32-objcopy -O binary --only-section=.text carry.pe carry.bin
 */
.text

.equ G_API,      0x10037D98
.equ LOG_MOD,    0x100179E0
.equ NC_SNPRINTF,0x1001B460
.equ IBR,        0x100640C8
.equ VQ,         0x100640DC
.equ GMFN,       0x100640B4
.equ CFA,        0x10064090
.equ GFS,        0x100640B0
.equ RF,         0x100640CC
.equ CH,         0x10064088
.equ EF_CONT,    0x1000CFD6
.equ MYBASE,     0x10001000

.equ UPDATE_LIST, 0x2578
.equ BALL_LIST,   0x29D4
.equ PAUSED,      0x874
.equ SWIRL_VT,    0x4D5518
.equ OF_X, 0x10D8
.equ OF_Y, 0x10DC
.equ OF_Z, 0x10E0
.equ OF_A, 0x10E4
.equ OF_BX, 0x164
.equ OF_BY, 0x168
.equ OF_BZ, 0x16C

/* ---------------- entry detour ---------------- */
.globl _detour
_detour:
    pushal
    call _eip
_eip:
    pop %ecx
    sub $_eip, %ecx
    /* pool clear: g_bub_count = 0 every frame (PIC, no reloc).
     * Stale/dangling pool entries block new spawns (idle bubbles stop
     * after a pit visit). Clearing forces every spawn gate open;
     * native code owns bubble lifecycle (drives + frees), mod tracking
     * is just a cap. Runs in both paths (before jz). */
    mov %ecx, %edx
    add $0x10031DC4, %edx
    movl $0, (%edx)
    /* swirl carry: per-frame +X push + one-time hop, pause-gated.
     * Board via G_API/slot-0x26 (thiscall), validated. Whole body
     * runs inside the SEH ring above: any fault bails silently. */
    push %ebp
    mov %esp, %ebp
    sub $160, %esp
    movups %xmm0, -48(%ebp)
    movups %xmm1, -64(%ebp)
    mov %ecx, -68(%ebp)
    /* SEH RING: any fault in the body below resumes at seh_fault
     * (silent bail, full restore + exit). All addresses computed
     * bias-relative: zero relocs, ASLR-proof. */
    mov -68(%ebp), %eax
    add $seh_handler, %eax
    push %eax
    mov %fs:0, %eax
    push %eax
    mov %esp, %fs:0
    mov %esp, -72(%ebp)
    /* RUN HEARTBEAT: proves the hook fires per-frame (1 line per
     * ~512 runs). Compare against TICK lines in the log. */
    mov -68(%ebp), %edi
    add $_tbl_board, %edi
    incl 32(%edi)
    mov 32(%edi), %eax
    test $0x1FF, %eax
    jnz _norunlog
    call _getstrR
    .ascii "CARRY: run\0"
_getstrR:
    pop %eax
    call LOG_MOD
_norunlog:
    /* ball-direct force v1cr: event_collide hands us the ball in ECX
     * (thiscall). pushal saved it at 8(%ebp). No board, no list,
     * no query — validate and push. */
    mov 8(%ebp), %esi
    test %esi, %esi
    jz _drag_end
    mov -68(%ebp), %edx
    add $0x100640C8, %edx
    push $0x800
    push %esi
    call *(%edx)
    add $8, %esp
    test %eax, %eax
    jnz _drag_end
    mov -68(%ebp), %edi
    add $_tbl_board, %edi
    cmpl $0, 52(%edi)
    jne _doforce
    movl $1, 52(%edi)
    call _getstrH
    .ascii "CARRY: hit\0"
_getstrH:
    pop %eax
    call LOG_MOD
_doforce:
    movss 0x170(%esi), %xmm0
    mov $0x42480000, %eax
    movd %eax, %xmm1
    addss %xmm1, %xmm0
    movss %xmm0, 0x170(%esi)
    jmp _drag_end
_drag_end:
    mov -72(%ebp), %esp
    pop %eax
    mov %eax, %fs:0
    add $4, %esp
    movups -48(%ebp), %xmm0
    movups -64(%ebp), %xmm1
    mov %ebp, %esp
    pop %ebp
    popal
    push %edi
    push %esi
    push %ebx
    sub $0x10, %esp
    jmp EF_CONT

/* SEH fault resume: unlink the ring and exit silently. Frame always
 * exists here (SEH covers only post-frame code). */
seh_fault:
    mov -72(%ebp), %esp
    pop %eax
    mov %eax, %fs:0
    add $4, %esp
    /* fault probe: once per board, proves silent faults happen. */
    mov -68(%ebp), %edi
    add $_tbl_board, %edi
    cmpl $0, 36(%edi)
    jne _drag_end
    movl $1, 36(%edi)
    call _getstrF
    .ascii "CARRY: fault\0"
_getstrF:
    pop %eax
    call LOG_MOD
    movups -48(%ebp), %xmm0
    movups -64(%ebp), %xmm1
    mov %ebp, %esp
    pop %ebp
    popal
    push %edi
    push %esi
    push %ebx
    sub $0x10, %esp
    jmp EF_CONT

/* SEH handler: point Context.Eip at seh_fault (bias-relative, no
 * relocs), return ExceptionContinueExecution. */
seh_handler:
    call _sh_next
_sh_next:
    pop %eax
    sub $_sh_next, %eax
    add $seh_fault, %eax
    mov 0xC(%esp), %edx
    mov %eax, 0xB8(%edx)
    xor %eax, %eax
    ret

/* per-swirl prev-angle table (linker-placed in .text ext, relocated
 * by the same transplant; never executed: detour exits via jmp). */
_tbl_board:
    .long 0
    .long 0
    .space 56

/* ---------------- float sin(x radians), xmm0 in/out ---------------- */
_sc_sin:
    push %ebp
    mov %esp, %ebp
    push %ebx
    sub $16, %esp
    movss %xmm0, -4(%ebp)
    movss _f_pi, %xmm1
    movss _f_2pi, %xmm2
1:
    movss -4(%ebp), %xmm0
    ucomiss %xmm1, %xmm0
    jbe 2f
    subss %xmm2, %xmm0
    movss %xmm0, -4(%ebp)
    jmp 1b
2:
    movss -4(%ebp), %xmm0
    movss _f_negpi, %xmm1
    ucomiss %xmm1, %xmm0
    jae 3f
    addss %xmm2, %xmm0
    movss %xmm0, -4(%ebp)
    jmp 2b
3:
    movss %xmm0, %xmm1
    mulss %xmm0, %xmm1
    movss %xmm1, %xmm2
    mulss %xmm0, %xmm2
    movss %xmm2, %xmm3
    mulss %xmm1, %xmm3
    movss %xmm3, %xmm4
    mulss %xmm1, %xmm4
    mulss _f_1o6, %xmm2
    subss %xmm2, %xmm0
    mulss _f_1o120, %xmm3
    addss %xmm3, %xmm0
    mulss _f_1o5040, %xmm4
    subss %xmm4, %xmm0
    add $16, %esp
    pop %ebx
    pop %ebp
    ret

/* ---------------- int parse_key(buf,len,key,keylen,min,max,dest) ------ */
_parse_key:
    push %ebp
    mov %esp, %ebp
    push %ebx
    push %esi
    push %edi
    sub $8, %esp
    mov 8(%ebp), %esi
    mov 12(%ebp), %eax
    mov 20(%ebp), %ebx
    sub %ebx, %eax
    mov %eax, %edx
    movl $0, -4(%ebp)
10:
    mov -4(%ebp), %eax
    cmp %edx, %eax
    jg 19f
    mov 16(%ebp), %edi
    xor %ecx, %ecx
11:
    cmp %ebx, %ecx
    jge 12f
    mov -4(%ebp), %eax
    add %ecx, %eax
    mov (%esi,%eax,1), %al
    mov (%edi,%ecx,1), %ah
    cmp %ah, %al
    jne 18f
    inc %ecx
    jmp 11b
12:
    mov -4(%ebp), %eax
    add %ebx, %eax
    mov %eax, %edx
13:
    cmp 12(%ebp), %edx
    jge 19f
    mov (%esi,%edx,1), %al
    cmp $48, %al
    jb 14f
    cmp $57, %al
    jbe 15f
14:
    cmp $45, %al
    je 15f
    inc %edx
    jmp 13b
15:
    xor %ebx, %ebx
    xor %ecx, %ecx
    cmpb $45, (%esi,%edx,1)
    jne 16f
    mov $1, %ecx
    inc %edx
16:
    cmp 12(%ebp), %edx
    jge 17f
    movzbl (%esi,%edx,1), %eax
    sub $48, %eax
    cmp $9, %eax
    ja 17f
    imul $10, %ebx, %ebx
    add %eax, %ebx
    inc %edx
    jmp 16b
17:
    test %ecx, %ecx
    jz 171f
    neg %ebx
171:
    cmp 24(%ebp), %ebx
    jge 172f
    mov 24(%ebp), %ebx
172:
    cmp 28(%ebp), %ebx
    jle 173f
    mov 28(%ebp), %ebx
173:
    mov 32(%ebp), %eax
    mov %ebx, (%eax)
    mov $1, %eax
    jmp 191f
18:
    mov -4(%ebp), %eax
    inc %eax
    mov %eax, -4(%ebp)
    jmp 10b
19:
    xor %eax, %eax
191:
    add $8, %esp
    pop %edi
    pop %esi
    pop %ebx
    pop %ebp
    ret

/* ---------------- read set file (defaults stay on any failure) -------- */
_read_set:
    push %ebp
    mov %esp, %ebp
    push %ebx
    push %esi
    push %edi
    sub $32, %esp
    lea -32(%ebp), %ebx
    push $28
    push %ebx
    push $MYBASE
    call *VQ
    mov 4(%ebx), %esi
    push $260
    push $_pathbuf
    push %esi
    call *GMFN
    test %eax, %eax
    jz 29f
    lea _pathbuf, %edi
    add %eax, %edi
    dec %edi
20:
    cmpb $92, (%edi)
    je 21f
    cmp $_pathbuf, %edi
    jbe 29f
    dec %edi
    jmp 20b
21:
    inc %edi
    lea _s_setname, %esi
    cld
    mov $29, %ecx
    rep movsb
    push $0
    push $0
    push $3
    push $1
    push $1
    push $0x80000000
    push $_pathbuf
    call *CFA
    cmp $-1, %eax
    je 29f
    mov %eax, %ebx
    push $0
    push %ebx
    call *GFS
    cmp $1024, %eax
    ja 28f
    test %eax, %eax
    jz 28f
    mov %eax, %esi
    push $0
    push $_nread
    push %esi
    push $_filebuf
    push %ebx
    call *RF
    push %ebx
    call *CH
    push $_st_en
    push $1
    push $0
    push $7
    push $_k_enabled
    push %esi
    push $_filebuf
    call _parse_key
    add $28, %esp
    push $_st_dir
    push $1
    push $0
    push $9
    push $_k_direction
    push %esi
    push $_filebuf
    call _parse_key
    add $28, %esp
    push $_st_H
    push $500
    push $10
    push $6
    push $_k_height
    push %esi
    push $_filebuf
    call _parse_key
    add $28, %esp
    push $_st_R
    push $1000
    push $10
    push $6
    push $_k_radius
    push %esi
    push $_filebuf
    call _parse_key
    add $28, %esp
    jmp 29f
28:
    push %ebx
    call *CH
29:
    add $32, %esp
    pop %edi
    pop %esi
    pop %ebx
    pop %ebp
    ret

/* ---------------- carry_main(board) ----------------
 * Parked in .deadcode: never extracted into the DLL (objcopy takes
 * only .text), never runs (sole caller _ok is dead via orl-bail).
 * Code preserved here, not deleted. */
.section .deadcode,"ax"
_carry_main:
    push %ebp
    mov %esp, %ebp
    push %ebx
    push %esi
    push %edi
    sub $192, %esp
    mov 8(%ebp), %eax
    cmp $0x10000, %eax
    jb 99f
    mov %eax, -4(%ebp)
    push $0x4400
    push %eax
    call *IBR
    test %eax, %eax
    jnz 99f
    mov -4(%ebp), %eax
    cmp _st_board, %eax
    je 30f
    lea _st_obj, %edi
    cld
    xor %eax, %eax
    mov $48, %ecx
    rep stosl
    mov -4(%ebp), %eax
    mov %eax, _st_board
    movl $150, _st_R
    movl $60, _st_H
    movl $0, _st_dir
    movl $1, _st_en
    call _read_set
    lea -184(%ebp), %ebx
    push _st_en
    push _st_dir
    push _st_H
    push _st_R
    mov -4(%ebp), %eax
    push %eax
    push $_s_board
    push $128
    push %ebx
    call NC_SNPRINTF
    add $28, %esp
    push %ebx
    mov %ebx, %eax
    call LOG_MOD
    add $4, %esp
30:
    cmpl $0, _st_en
    je 99f
    mov -4(%ebp), %eax
    cmpl $0, PAUSED(%eax)
    jne 99f
    mov -4(%ebp), %eax
    lea UPDATE_LIST(%eax), %esi
    mov 4(%esi), %ebx
    test %ebx, %ebx
    jle 99f
    cmp $2000, %ebx
    ja 99f
    mov 0x40C(%esi), %esi
    mov %ebx, %eax
    shl $2, %eax
    push %eax
    push %esi
    call *IBR
    test %eax, %eax
    jnz 99f
    movl $0, -8(%ebp)
31:
    mov -8(%ebp), %eax
    cmp %ebx, %eax
    jge 99f
    mov (%esi,%eax,4), %eax
    mov %eax, -48(%ebp)
    cmp $0x10000, %eax
    jb 38f
    push $0x10F0
    push %eax
    call *IBR
    test %eax, %eax
    jnz 38f
    mov -48(%ebp), %eax
    mov (%eax), %ecx
    cmp $SWIRL_VT, %ecx
    jne 38f
    movss OF_X(%eax), %xmm0
    movss %xmm0, -12(%ebp)
    movss OF_Y(%eax), %xmm0
    movss %xmm0, -16(%ebp)
    movss OF_Z(%eax), %xmm0
    movss %xmm0, -20(%ebp)
    movss OF_A(%eax), %xmm0
    ucomiss %xmm0, %xmm0
    jp 38f
    movss %xmm0, -24(%ebp)
    xor %ecx, %ecx
    mov $-1, %edx
32:
    cmp $16, %ecx
    jge 33f
    mov _st_obj(,%ecx,4), %eax
    cmp -48(%ebp), %eax
    je 34f
    test %eax, %eax
    jnz 321f
    cmp $-1, %edx
    jne 321f
    mov %ecx, %edx
321:
    inc %ecx
    jmp 32b
33:
    cmp $-1, %edx
    je 38f
    mov -48(%ebp), %eax
    mov %eax, _st_obj(,%edx,4)
    movss -24(%ebp), %xmm0
    movss %xmm0, _st_last(,%edx,4)
    movl $0, _st_seen(,%edx,4)
    mov %edx, %ecx
34:
    mov %ecx, -56(%ebp)
    movss _st_last(,%ecx,4), %xmm1
    movss -24(%ebp), %xmm0
    movss %xmm0, _st_last(,%ecx,4)
    subss %xmm1, %xmm0
    movss _f_zero, %xmm1
    ucomiss %xmm1, %xmm0
    je 38f
    movss _f_02, %xmm1
    ucomiss %xmm1, %xmm0
    jbe 35f
    movss %xmm1, %xmm0
35:
    movss _f_neg02, %xmm1
    ucomiss %xmm1, %xmm0
    jae 36f
    movss %xmm1, %xmm0
36:
    cmpl $0, _st_dir
    je 361f
    xorps _f_sign, %xmm0
361:
    movss %xmm0, -28(%ebp)
    movss _f_halfpi, %xmm1
    addss %xmm1, %xmm0
    call _sc_sin
    movss %xmm0, -32(%ebp)
    movss -28(%ebp), %xmm0
    call _sc_sin
    movss %xmm0, -36(%ebp)
    mov -4(%ebp), %eax
    lea BALL_LIST(%eax), %esi
    mov 4(%esi), %ebx
    test %ebx, %ebx
    jle 38f
    cmp $20, %ebx
    ja 38f
    mov 0x40C(%esi), %esi
    mov %ebx, %eax
    shl $2, %eax
    push %eax
    push %esi
    call *IBR
    test %eax, %eax
    jnz 38f
    movl $0, -52(%ebp)
37:
    mov -52(%ebp), %eax
    cmp %ebx, %eax
    jge 38f
    mov (%esi,%eax,4), %eax
    test %eax, %eax
    jz 371f
    cmp $0x10000, %eax
    jb 371f
    push $0x800
    push %eax
    call *IBR
    test %eax, %eax
    jnz 371f
    mov -52(%ebp), %ecx
    mov (%esi,%ecx,4), %eax
    cvtsi2ss _st_R, %xmm4
    movss %xmm4, %xmm6
    mulss %xmm4, %xmm6
    cvtsi2ss _st_H, %xmm5
    movss OF_BX(%eax), %xmm0
    ucomiss %xmm0, %xmm0
    jp 371f
    movss -12(%ebp), %xmm3
    subss %xmm3, %xmm0
    movss OF_BZ(%eax), %xmm2
    ucomiss %xmm2, %xmm2
    jp 371f
    movss -20(%ebp), %xmm3
    subss %xmm3, %xmm2
    movss OF_BY(%eax), %xmm1
    ucomiss %xmm1, %xmm1
    jp 371f
    movss -16(%ebp), %xmm3
    subss %xmm3, %xmm1
    movss %xmm0, %xmm3
    mulss %xmm0, %xmm3
    movss %xmm2, %xmm4
    mulss %xmm2, %xmm4
    addss %xmm4, %xmm3
    ucomiss %xmm6, %xmm3
    ja 371f
    movss _f_zero, %xmm4
    ucomiss %xmm4, %xmm1
    jae 372f
    xorps _f_sign, %xmm1
372:
    ucomiss %xmm5, %xmm1
    ja 371f
    movss -32(%ebp), %xmm3
    movss -36(%ebp), %xmm4
    movss %xmm0, %xmm5
    mulss %xmm3, %xmm5
    movss %xmm2, %xmm6
    mulss %xmm4, %xmm6
    addss %xmm6, %xmm5
    movss -12(%ebp), %xmm6
    addss %xmm6, %xmm5
    movss %xmm5, OF_BX(%eax)
    movss %xmm0, %xmm5
    mulss %xmm4, %xmm5
    movss %xmm2, %xmm6
    mulss %xmm3, %xmm6
    subss %xmm5, %xmm6
    movss -20(%ebp), %xmm5
    addss %xmm5, %xmm6
    movss %xmm6, OF_BZ(%eax)
    mov -56(%ebp), %ecx
    cmpl $0, _st_seen(,%ecx,4)
    jne 371f
    movl $1, _st_seen(,%ecx,4)
    movss -28(%ebp), %xmm0
    mulss _f_1000, %xmm0
    cvttss2si %xmm0, %eax
    push %eax
    mov -48(%ebp), %eax
    push %eax
    push $_s_obj
    push $128
    lea -184(%ebp), %eax
    push %eax
    call NC_SNPRINTF
    add $20, %esp
    lea -184(%ebp), %eax
    push %eax
    mov %eax, %eax
    call LOG_MOD
    add $4, %esp
371:
    mov -52(%ebp), %eax
    inc %eax
    mov %eax, -52(%ebp)
    jmp 37b
38:
    mov -8(%ebp), %eax
    inc %eax
    mov %eax, -8(%ebp)
    jmp 31b
99:
    add $192, %esp
    pop %edi
    pop %esi
    pop %ebx
    pop %ebp
    ret

/* ---------------- read-only data (stays in .text) ---------------- */
_f_pi:      .float 3.14159265
_f_negpi:   .float -3.14159265
_f_2pi:     .float 6.28318531
_f_halfpi:  .float 1.57079633
_f_1o6:     .float 0.16666667
_f_1o120:   .float 0.008333333
_f_1o5040:  .float 0.0001984127
_f_02:      .float 0.2
_f_neg02:   .float -0.2
_f_zero:    .float 0.0
_f_1000:    .float 1000.0
_f_sign:    .long 0x80000000, 0, 0, 0
_s_hook:    .ascii "  CARRY: hook\n\0"
_s_board:   .ascii "  CARRY: board=0x%X R=%d H=%d rev=%d en=%d\0"
_s_obj:     .ascii "  CARRY: obj=0x%X dA=%d\0"
_s_setname: .ascii "mknp_swirl_carry_set.jsonc\0"
_k_radius:  .ascii "radius\0"
_k_height:  .ascii "height\0"
_k_direction: .ascii "direction\0"
_k_enabled: .ascii "enabled\0"

/* ---------------- writable state (loader-zeroed .bss) ---------------- */
.section .bss
.lcomm _st_board, 4
.lcomm _st_obj, 64
.lcomm _st_last, 64
.lcomm _st_seen, 64
.lcomm _st_R, 4
.lcomm _st_H, 4
.lcomm _st_dir, 4
.lcomm _st_en, 4
.lcomm _pathbuf, 260
.lcomm _filebuf, 1024
.lcomm _nread, 4

    .text
    .globl _htar
_htar:
    flds 0x2D0(%esi)
    flds 0x168(%esi)
    fsubp %st, %st(1)
    pushl $0x42820000
    flds (%esp)
    addl $4, %esp
    fxch %st(1)
    fcomip %st(1)
    fstp %st(0)
    jbe HSKIP
    movl %esi, %ecx
    pushl %ecx
    lea -0x1B8(%ebp), %esi
    movl $0x405190, %eax
    call *%eax
    popl %ecx
    movb $0, 0x2CD(%ecx)
    jmp HTOLOG
HSKIP:
    jmp HTOCONT
HTOLOG:
    jmp 0x10009615
HTOCONT:
    jmp 0x10009638
