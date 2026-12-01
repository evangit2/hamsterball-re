/* carry.s -- Swirl ball-drag carry driver, injected into mknp_entities_plus.dll
 * by EXTENDING .rdata (code) and .bss (state). No new section headers.
 * Hooked at the live per-frame TICK fn entry (0x10016DD0).
 * (entity_frame 0x10008240 proved dead: zero callers, alive probe
 * never logged. TICK logs every frame, board via G_API slot 0x26.)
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
.equ EF_CONT,    0x10016DDA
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
    /* swirl carry: native kinematic drag (0x43B330-verified). Runs
     * every frame on both paths (before jz). No mod absolutes
     * (board from saved EAX, game imms only), no calls, SSE+integer
     * only, ecx preserved for jz. orl guarantees bail (body stays
     * dead, same as before). */
    mov (%esp), %esi
    push %ebp
    mov %esp, %ebp
    sub $160, %esp
    movups %xmm0, -48(%ebp)
    movups %xmm1, -64(%ebp)
    /* board query (mirrors the mod's own getter at 0x10003830):
     * G_API object -> vtable slot 0x26 -> validated board or NULL.
     * All addresses bias-relative (%ecx = load bias): no relocs,
     * no placeholders, no merge-script bake. */
    mov %ecx, %edx
    add $0x10037D98, %edx
    mov (%edx), %edx
    test %edx, %edx
    jz _noboard
    mov (%edx), %eax
    call *0x98(%eax)
    test %eax, %eax
    jz _noboard
    mov %eax, %esi
    mov %ecx, %edx
    add $0x100640C8, %edx
    push $0x4400
    push %esi
    call *(%edx)
    add $8, %esp
    test %eax, %eax
    jnz _noboard
    jmp _boardok
_noboard:
    xor %esi, %esi
    /* NOBOARD PROBE: hook runs but the G_API/slot-0x26 query failed.
     * Distinguishes dead-hook (neither line) from dead-query. */
    mov %ecx, %edi
    add $_tbl_board, %edi
    cmpl $0, 48(%edi)
    jne _boardok
    movl $1, 48(%edi)
    call _getstr2
    .ascii "CARRY: noboard\0"
_getstr2:
    pop %eax
    call LOG_MOD
_boardok:
    test %esi, %esi
    jz _drag_end
    mov 0x29D8(%esi), %eax
    test %eax, %eax
    jle _drag_end
    cmp $20, %eax
    jg _drag_end
    mov %eax, -4(%ebp)
    mov 0x2DE0(%esi), %eax
    cmp $0x10000, %eax
    jb _drag_end
    mov %eax, -8(%ebp)
    mov 0x257C(%esi), %eax
    test %eax, %eax
    jle _drag_end
    cmp $200, %eax
    jg _drag_end
    mov %eax, -12(%ebp)
    mov 0x2984(%esi), %eax
    cmp $0x10000, %eax
    jb _drag_end
    mov %eax, -16(%ebp)
    mov %ecx, %edi
    add $_tbl_board, %edi
    mov (%edi), %eax
    cmp %esi, %eax
    je _tblok
    mov %esi, (%edi)
    movl $0, 4(%edi)
    movl $0, 8(%edi)
    movl $0, 12(%edi)
    movl $0, 24(%edi)
    movl $0, 28(%edi)
    movl $0, 40(%edi)
    movl $0, 44(%edi)
    movl $0, 56(%edi)
    movl $0, 60(%edi)
    movl $0, 52(%edi)
    movl $0, 48(%edi)
_tblok:
    /* ALIVE PROBE v1ce: one log line per board from inside the detour.
     * log_mod takes the string in EAX (bare call, no stack args —
     * same shape the mod itself uses). call/pop gets the string
     * address with no absolute; E8 to log_mod is rel32, valid
     * because the merge parks code at the link address. */
    cmpl $0, 48(%edi)
    jne _drag_ball
    movl $1, 48(%edi)
    call _getstr
    .ascii "CARRY: detour alive\0"
_getstr:
    pop %eax
    call LOG_MOD
    /* pause gate: ball writes only while the sim runs. */
    cmpb $0, 0x874(%esi)
    jne _drag_end
    xor %ebx, %ebx
_drag_ball:
    mov -4(%ebp), %eax
    cmp %eax, %ebx
    jge _drag_end
    mov -8(%ebp), %eax
    mov (%eax,%ebx,4), %eax
    cmp $0x10000, %eax
    jb _drag_nextball
    mov %eax, -20(%ebp)
    /* EXPERIMENT v1cd: two independent proofs in one build.
     * (1) LIST: hop the first valid ball +50Y once per board
     * (uses table+4 flag). Hop = ball list works.
     * (2) FIELD: unconditional +1.0 to force_x at +0x170
     * (magnet-proven field) every frame. Slide = field live. */
    mov %ecx, %edi
    add $_tbl_board, %edi
    cmpl $0, 52(%edi)
    jne _nohop
    movl $1, 52(%edi)
    mov -20(%ebp), %eax
    movss 0x168(%eax), %xmm0
    mov $0x42480000, %eax
    movd %eax, %xmm1
    addss %xmm1, %xmm0
    mov -20(%ebp), %eax
    movss %xmm0, 0x168(%eax)
_nohop:
    mov -20(%ebp), %eax
    movss 0x170(%eax), %xmm0
    mov $0x3F800000, %eax
    movd %eax, %xmm1
    addss %xmm1, %xmm0
    mov -20(%ebp), %eax
    movss %xmm0, 0x170(%eax)
    jmp _drag_nextball
    xor %edx, %edx
_drag_obj:
    mov -12(%ebp), %eax
    cmp %eax, %edx
    jge _drag_nextball
    mov -16(%ebp), %eax
    mov (%eax,%edx,4), %eax
    cmp $0x10000, %eax
    jb _drag_nextobj
    cmpl $0x4D5518, (%eax)
    jne _drag_nextobj
    /* swirl carry: native-style kinematic drag (verified vs 0x43B330).
     * Center = obj+0x10D8/DC/E0. Step = per-frame angle delta from
     * obj+0x10E8 (follows native bounce or mod-driven spin, stops
     * when it stops). Rotate offset by delta (D3D +yaw small-angle),
     * pos-write ball X/Z, rotate motion vector (+0xCA4/CAC via
     * +0x1A4) same. */
    /* per-swirl angle delta: follows the actual visual rotation
     * whatever drives it (native bounce or mod sin), stops when it
     * stops, scales with speed. prev angles in _tbl (linker-placed,
     * reloc-fixed, same transplant as before). */
    mov %eax, -24(%ebp)
    movss 0x10E8(%eax), %xmm0
    mov %ecx, %edi
    add $_tbl_board, %edi
    mov -24(%ebp), %eax
    cmp %eax, 8(%edi)
    je _sl0
    cmp %eax, 24(%edi)
    je _sl1
    cmp %eax, 40(%edi)
    je _sl2
    cmp %eax, 56(%edi)
    je _sl3
    movd %xmm0, %eax
    cmpl $0, 8(%edi)
    jne _cl1
    mov -24(%ebp), %eax
    mov %eax, 8(%edi)
    movd %xmm0, %eax
    mov %eax, 12(%edi)
    jmp _drag_nextobj
_cl1:
    cmpl $0, 24(%edi)
    jne _cl2
    mov -24(%ebp), %eax
    mov %eax, 24(%edi)
    movd %xmm0, %eax
    mov %eax, 28(%edi)
    jmp _drag_nextobj
_cl2:
    cmpl $0, 40(%edi)
    jne _cl3
    mov -24(%ebp), %eax
    mov %eax, 40(%edi)
    movd %xmm0, %eax
    mov %eax, 44(%edi)
    jmp _drag_nextobj
_cl3:
    cmpl $0, 56(%edi)
    jne _drag_nextobj
    mov -24(%ebp), %eax
    mov %eax, 56(%edi)
    movd %xmm0, %eax
    mov %eax, 60(%edi)
    jmp _drag_nextobj
_sl0:
    movd %xmm0, %eax
    mov %eax, -44(%ebp)
    mov 12(%edi), %eax
    movd %eax, %xmm1
    subss %xmm1, %xmm0
    mov -44(%ebp), %eax
    mov %eax, 12(%edi)
    jmp _dok
_sl1:
    movd %xmm0, %eax
    mov %eax, -44(%ebp)
    mov 28(%edi), %eax
    movd %eax, %xmm1
    subss %xmm1, %xmm0
    mov -44(%ebp), %eax
    mov %eax, 28(%edi)
    jmp _dok
_sl2:
    movd %xmm0, %eax
    mov %eax, -44(%ebp)
    mov 44(%edi), %eax
    movd %eax, %xmm1
    subss %xmm1, %xmm0
    mov -44(%ebp), %eax
    mov %eax, 44(%edi)
    jmp _dok
_sl3:
    movd %xmm0, %eax
    mov %eax, -44(%ebp)
    mov 60(%edi), %eax
    movd %eax, %xmm1
    subss %xmm1, %xmm0
    mov -44(%ebp), %eax
    mov %eax, 60(%edi)
_dok:
    movd %xmm0, %eax
    and $0x7FFFFFFF, %eax
    cmp $0x3E4CCCCD, %eax
    jbe _dok2
    movd %xmm0, %eax
    and $0x80000000, %eax
    or $0x3E4CCCCD, %eax
    movd %eax, %xmm0
_dok2:
    movss %xmm0, -40(%ebp)
    # EXPERIMENT: constant +X push while on top (no spin dependence).
    # Gates above already ensured ball within R150/H150 of center.
    mov -20(%ebp), %eax
    movss 0x170(%eax), %xmm0
    mov $0x3F800000, %eax
    movd %eax, %xmm1
    addss %xmm1, %xmm0
    mov -20(%ebp), %eax
    movss %xmm0, 0x170(%eax)
    jmp _drag_nextobj
    mov -20(%ebp), %eax
    movss 0x164(%eax), %xmm0
    mov -24(%ebp), %eax
    movss 0x10D8(%eax), %xmm1
    subss %xmm1, %xmm0
    movss %xmm0, -28(%ebp)
    mov -20(%ebp), %eax
    movss 0x16C(%eax), %xmm0
    mov -24(%ebp), %eax
    movss 0x10E0(%eax), %xmm1
    subss %xmm1, %xmm0
    movss %xmm0, -32(%ebp)
    movss -28(%ebp), %xmm0
    mulss %xmm0, %xmm0
    movss -32(%ebp), %xmm1
    mulss %xmm1, %xmm1
    addss %xmm1, %xmm0
    sqrtss %xmm0, %xmm0
    movd %xmm0, %eax
    cmp $0x43160000, %eax
    ja _drag_nextobj
    mov -20(%ebp), %eax
    movss 0x168(%eax), %xmm0
    mov -24(%ebp), %eax
    movss 0x10DC(%eax), %xmm1
    subss %xmm1, %xmm0
    movd %xmm0, %eax
    and $0x7FFFFFFF, %eax
    cmp $0x43160000, %eax
    ja _drag_nextobj
    movss -40(%ebp), %xmm0
    movss -28(%ebp), %xmm1
    movss -32(%ebp), %xmm2
    movaps %xmm0, %xmm3
    mulss %xmm2, %xmm3
    addss %xmm1, %xmm3
    mulss %xmm1, %xmm0
    subss %xmm0, %xmm2
    mov -24(%ebp), %eax
    movss 0x10D8(%eax), %xmm0
    addss %xmm3, %xmm0
    mov -20(%ebp), %eax
    movss %xmm0, 0x164(%eax)
    mov -24(%ebp), %eax
    movss 0x10E0(%eax), %xmm0
    addss %xmm2, %xmm0
    mov -20(%ebp), %eax
    movss %xmm0, 0x16C(%eax)
    mov -20(%ebp), %eax
    mov 0x1A4(%eax), %eax
    test %eax, %eax
    jz _drag_nextobj
    cmp $0x10000, %eax
    jb _drag_nextobj
    movss 0xCA4(%eax), %xmm1
    movss 0xCAC(%eax), %xmm2
    movss -40(%ebp), %xmm0
    movaps %xmm0, %xmm3
    mulss %xmm2, %xmm3
    addss %xmm1, %xmm3
    mulss %xmm1, %xmm0
    subss %xmm0, %xmm2
    mov -20(%ebp), %eax
    mov 0x1A4(%eax), %eax
    movss %xmm3, 0xCA4(%eax)
    movss %xmm2, 0xCAC(%eax)
_drag_nextobj:
    inc %edx
    jmp _drag_obj
_drag_nextball:
    inc %ebx
    jmp _drag_ball
_drag_end:
    movups -48(%ebp), %xmm0
    movups -64(%ebp), %xmm1
    mov %ebp, %esp
    pop %ebp
    popal
    push %ebp
    push %edi
    push %esi
    push %ebx
    sub $0x9C, %esp
    jmp EF_CONT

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
