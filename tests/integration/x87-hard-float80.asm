; SPDX-License-Identifier: GPL-2.0-only
%ifndef TEST_FPUTAG
%define TEST_FPUTAG 0
%endif
%ifidn __OUTPUT_FORMAT__, elf64
BITS 64
default rel
%else
BITS 32
%endif

; Duplicate ST0, compare with a binary64 approximation, and allow an
; absolute difference of 2^-48. The other checks compare the exact bits.
%macro near 1
    fld qword [%1]
    fsubp st1, st0
    fabs
    fld qword [tolerance]
    fcomip st0, st1
    jbe .exit
    jp .exit
    fstp st0
%endmacro

section .text
global _start
_start:
    fninit
    mov ebx, 1
    fld tword [large_integer]
    fld1
    faddp st1, st0
    fstp tword [result]
    cmp dword [result], 2
    jne .exit
    cmp dword [result + 4], 0x80000000
    jne .exit
    cmp word [result + 8], 0x403e
    jne .exit

    mov ebx, 2
    fild dword [three]
    fild dword [five]
    fprem1                         ; 5 - 2*3 = -1, quotient bits 010
    fnstsw ax
    and eax, 0x4700
    cmp eax, 0x4000
    jne .exit
    near minus_one
    fstp st0
    fild dword [three]
    fld tword [power80]
    fprem
    fnstsw ax
    test ax, 0x0400
    jz .exit
.repeat:
    fprem
    fnstsw ax
    test ax, 0x0400
    jnz .repeat
    near one
    fstp st0

    mov ebx, 3
    fld qword [half]
    f2xm1
    near sqrt2_minus_one
    mov ebx, 14
    fld1
    fld qword [eight]
    fyl2x
    near log2_eight
    fldz
    fld qword [half]
    fyl2x                          ; +0 * log2(0.5) = -0
    fstp tword [result]
    cmp word [result + 8], 0x8000
    jne .exit
    cmp dword [result], 0
    jne .exit
    cmp dword [result + 4], 0
    jne .exit
    fld1
    fld1
    fyl2x                          ; 1 * log2(1) = +0
    fstp tword [result]
    cmp word [result + 8], 0
    jne .exit
    cmp dword [result], 0
    jne .exit
    cmp dword [result + 4], 0
    jne .exit
    mov ebx, 15
    fld1
    fld qword [quarter]
    fyl2xp1
    near log2_five_quarters
    mov ebx, 16
    fld1
    fld1
    fpatan
    near pi_fourth
    mov ebx, 17
    fnclex
    fld tword [max_finite]
    fld tword [infinity]
    fpatan                         ; atan2(max, +Inf) = +0, no invalid
    fnstsw ax
    test ax, 1
    jnz .exit
    fstp tword [result]
    cmp word [result + 8], 0
    jne .exit
    cmp dword [result + 4], 0
    jne .exit
    cmp dword [result], 0
    jne .exit
    fld tword [infinity]
    fld tword [max_finite]
    fpatan                         ; atan2(+Inf, max) = pi/2
    near pi_half
    fld tword [max_finite]
    fld tword [max_finite]
    fpatan                         ; Scale both before recovering error.
    near pi_fourth

    mov ebx, 4
    fld qword [angle]
    fsincos
    near cos_angle
    near sin_angle
    fld qword [minus_angle]
    fsin
    near minus_sin_angle
    fld qword [angle]
    fcos
    near cos_angle
    fld1
    fptan
    near one
    near tan_one
    fld tword [large_integer]
    fsincos
    fnstsw ax
    test ax, 0x0400
    jz .exit
    fstp tword [result]
    cmp word [result + 8], 0x403e
    jne .exit
    cmp dword [result], 1
    jne .exit

    mov ebx, 5
    fld qword [minus_three_halves]
    fisttp dword [result]
    cmp dword [result], -1
    jne .exit
    fbld [bcd]
    fbstp [result]
    cmp word [result], 0x1234
    jne .exit
    cmp dword [result + 2], 0
    jne .exit
    cmp dword [result + 6], 0
    jne .exit
    mov ebx, 6
    fninit
    fld tword [large_integer]
    pxor xmm0, xmm0
    aesenc xmm0, xmm0
    fstp tword [result]
    cmp dword [result], 1
    jne .exit
    cmp dword [result + 4], 0x80000000
    jne .exit
    cmp word [result + 8], 0x403e
    jne .exit
    mov ebx, 7
    fninit
    fldz
    fild word [negative_int]
    ficom word [negative_int]
    fnstsw ax
    and ax, 0x7d00
    cmp ax, 0x7000                 ; equal, TOP=6
    jne .exit
    ficomp dword [positive_int]
    fnstsw ax
    and ax, 0x7d00
    cmp ax, 0x3900                 ; less, TOP=7
    jne .exit
    ftst
    fnstsw ax
    and ax, 0x7d00
    cmp ax, 0x7800                 ; zero, TOP=7
    jne .exit
    fstp st0

    mov ebx, 8
    fninit
    fld qword [i16_round_up]
    fist word [result]
    cmp word [result], 0x8000
    jne .exit
    fnstsw ax
    and ax, 0x3821
    cmp ax, 0x3801                 ; invalid, no inexact or pop
    jne .exit
    fnclex
    fistp word [result]
    cmp word [result], 0x8000
    jne .exit
    fnstsw ax
    and ax, 0x3821
    cmp ax, 1                      ; invalid and popped
    jne .exit
    fnclex
    fldcw [round_up]
    fld qword [i16_round_up]
    fisttp word [result]
    cmp word [result], 32767
    jne .exit
    fld1
    fld qword [minus_three_halves]
    fisttp dword [result]
    cmp dword [result], -1
    jne .exit
    fld qword [minus_three_halves]
    fisttp qword [result]
    cmp dword [result], -1
    jne .exit
    cmp dword [result + 4], -1
    jne .exit
    fld qword [minus_three_halves]
    fistp dword [result]            ; FISTTP must have restored round-up
    cmp dword [result], -1
    jne .exit
    fistp qword [result]
    cmp dword [result], 1
    jne .exit
    cmp dword [result + 4], 0
    jne .exit
    fnstsw ax
    test ax, 0x3800
    jnz .exit

    mov ebx, 9
    fninit
    fld qword [i16_round_up]
    fldcw [invalid_unmasked]
    mov word [result], 0x1234
    fistp word [result]
    fnstsw ax
    and ax, 0xb881
    cmp ax, 0xb881                 ; pending invalid; TOP stays 7
    jne .exit
    cmp word [result], 0x1234      ; a fault suppresses the write
    jne .exit
    fnclex

    mov ebx, 10
    fninit
    fld tword [below_int64_limit]
    frndint
    fstp tword [result]
    cmp word [result + 8], 0x403e
    jne .exit
    cmp dword [result + 4], 0x80000000
    jne .exit
    cmp dword [result], 0
    jne .exit
    fld tword [large_integer]
    frndint
    fstp tword [result]
    cmp dword [result], 1
    jne .exit
    fld qword [minus_half]
    frndint
    fstp tword [result]
    cmp word [result + 8], 0x8000
    jne .exit
    cmp dword [result], 0
    jne .exit
    cmp dword [result + 4], 0
    jne .exit
    fldcw [round_up]
    fld qword [half]
    frndint
    fistp dword [result]
    cmp dword [result], 1
    jne .exit

    mov ebx, 11
    fninit
    fld tword [large_integer]
    fxtract
    fstp tword [result]
    cmp word [result + 8], 0x3fff
    jne .exit
    cmp dword [result + 4], 0x80000000
    jne .exit
    cmp dword [result], 1
    jne .exit
    fistp dword [result]
    cmp dword [result], 63
    jne .exit
    fld tword [least_subnormal]
    fxtract
    fstp tword [result]
    cmp word [result + 8], 0x3fff
    jne .exit
    cmp dword [result + 4], 0x80000000
    jne .exit
    cmp dword [result], 0
    jne .exit
    fistp dword [result]
    cmp dword [result], -16445
    jne .exit
    fldz
    fchs
    fxtract
    fstp tword [result]
    cmp word [result + 8], 0x8000
    jne .exit
    fstp tword [result]
    cmp word [result + 8], 0xffff
    jne .exit
    cmp dword [result + 4], 0x80000000
    jne .exit
    fnstsw ax
    test ax, 0x3800
    jnz .exit

    mov ebx, 12
    fninit
    fbld [bcd_negative_zero]
    fld st0
    fstp tword [result]
    cmp word [result + 8], 0x8000
    jne .exit
    fbstp [result]
    cmp word [result + 8], 0x8000
    jne .exit
    fbld [bcd_max]
    fbstp [result]
    cmp dword [result], 0x99999999
    jne .exit
    cmp dword [result + 4], 0x99999999
    jne .exit
    cmp word [result + 8], 0x8099
    jne .exit
    fild qword [bcd_overflow]
    fbstp [result]
    cmp dword [result], 0
    jne .exit
    cmp dword [result + 4], 0xc0000000
    jne .exit
    cmp word [result + 8], 0xffff
    jne .exit
    fnstsw ax
    and ax, 0x3801
    cmp ax, 1
    jne .exit

    mov ebx, 13
    fninit
    fild dword [scale_up]
    fld tword [large_integer]
    fscale
    fstp tword [result]
    cmp word [result + 8], 0x5f7e
    jne .exit
    cmp dword [result + 4], 0x80000000
    jne .exit
    cmp dword [result], 1
    jne .exit
    fstp st0
    fild dword [scale_subnormal]
    fld1
    fscale
    fstp tword [result]
    cmp word [result + 8], 0
    jne .exit
    cmp dword [result + 4], 0
    jne .exit
    cmp dword [result], 1
    jne .exit
    fstp st0
    fld qword [minus_three_halves]
    fld tword [large_integer]
    fscale
    fstp tword [result]
    cmp word [result + 8], 0x403d
    jne .exit
    cmp dword [result], 1
    jne .exit
    fstp st0

    ; With tracking enabled, only slot 6 is occupied after FFREE.
    mov ebx, 18
    fninit
    fld1
    fld1
    ffree st1
    ffree st1
    fnstenv [image]
%if TEST_FPUTAG
    cmp word [image + 8], 0xcfff
%else
    cmp word [image + 8], 0xffff
%endif
    jne .exit
    fxsave [image]
%if TEST_FPUTAG
    cmp byte [image + 4], 0x40
%else
    cmp byte [image + 4], 0
%endif
    jne .exit
    mov byte [image + 4], 0x40      ; Seed slot 6 even without tracking.
    fninit
    fxrstor [image]

    ; The restored tags must survive a syscall.
%ifidn __OUTPUT_FORMAT__, elf64
    mov eax, 39                    ; getpid
    syscall
%else
    mov eax, 20                    ; getpid
    int 0x80
%endif
    fxam
    fnstsw ax
    and ax, 0x7d00
    cmp ax, 0x3400                 ; TOP=6, normal value
    jne .exit
    fstp st0
    fxam
    fnstsw ax
    and ax, 0x7d00
%if TEST_FPUTAG
    cmp ax, 0x7900                 ; TOP=7, empty
%else
    cmp ax, 0x3c00                 ; TOP=7, classified by value, not tag.
%endif
    jne .exit
    fxsave [image]
%if TEST_FPUTAG
    cmp byte [image + 4], 0         ; The pop emptied slot 6.
%else
    cmp byte [image + 4], 0x40      ; The pop did not change the tag.
%endif
    jne .exit

    mov ebx, 19
    pxor mm0, mm0
    fxsave [image]
    cmp byte [image + 4], 0xff
    jne .exit
    emms
    fxsave [image]
    cmp byte [image + 4], 0
    jne .exit

    ; With TOP=7, ST(1) wraps to physical slot 0. FFREE and FFREEP
    ; explicitly update their operand even without tracking.
    mov ebx, 22
    fninit
    fincstp
    fld1
    fld1
    fxsave [image]
    mov byte [image + 4], 0x81
    fxrstor [image]
    ffree st1
    ffree st1
    fxsave [image]
    cmp byte [image + 4], 0x80
    jne .exit
    ffreep st0
    fnstsw ax
    test ax, 0x3800               ; TOP wraps from 7 back to 0.
    jnz .exit
    fxsave [image]
    cmp byte [image + 4], 0
    jne .exit

%ifidn __OUTPUT_FORMAT__, elf64
    ; A faulting store must not pop. Its signal frame is populated from
    ; the live host state, not the state at the last syscall.
    mov ebx, 20
    mov eax, 13                    ; rt_sigaction(SIGSEGV, &action, 0, 8)
    mov edi, 11
    lea rsi, [action]
    xor edx, edx
    mov r10d, 8
    syscall
    test rax, rax
    js .exit
    fninit
    fld tword [large_integer]
    xor edi, edi
    fstp tword [rdi]
.after_fault:
    cmp byte [seen_fault], 1
    jne .exit
    fstp tword [result]
    cmp word [result + 8], 0x403e
    jne .exit
    mov rax, [large_integer]
    cmp qword [result], rax
    jne .exit
%endif
    xor ebx, ebx
.exit:
%ifidn __OUTPUT_FORMAT__, elf64
    mov edi, ebx
    mov eax, 60
    syscall
%else
    mov eax, 1
    int 0x80
%endif

%ifidn __OUTPUT_FORMAT__, elf64
fault_handler:
    mov ebx, 21
    mov rcx, [rdx + 224]           ; ucontext's fpregs pointer
    test rcx, rcx
    jz _start.exit
%if TEST_FPUTAG
    cmp byte [rcx + 4], 0x80       ; Only physical slot 7 is occupied.
%else
    cmp byte [rcx + 4], 0          ; The push did not change the tag.
%endif
    jne _start.exit
    mov ax, [rcx + 2]
    and ax, 0x3800
    cmp ax, 0x3800                 ; Hardware TOP was 7.
    jne _start.exit
    mov rax, [large_integer]
    cmp qword [rcx + 32], rax
    jne _start.exit
    cmp word [rcx + 40], 0x403e
    jne _start.exit
    lea rax, [_start.after_fault]
    mov [rdx + 168], rax           ; Change the saved RIP.
    mov byte [seen_fault], 1
    fninit
    ret

restorer:
    mov eax, 15                    ; rt_sigreturn
    syscall
    ud2
%endif

section .rodata
large_integer: dq 0x8000000000000001
               dw 0x403e
power80: dq 0x8000000000000000
         dw 0x404f
three: dd 3
five: dd 5
bcd: dw 0x1234
     dq 0
minus_one: dq -1.0
minus_three_halves: dq -1.5
one: dq 1.0
half: dq 0.5
quarter: dq 0.25
eight: dq 8.0
sqrt2_minus_one: dq 0.4142135623730950488
log2_eight: dq 3.0
log2_five_quarters: dq 0.32192809488736234787
pi_fourth: dq 0.7853981633974483096
pi_half: dq 1.5707963267948966192
max_finite: dq 0xffffffffffffffff
            dw 0x7ffe
infinity: dq 0x8000000000000000
          dw 0x7fff
tolerance: dq 0.000000000000003552713678800501
angle: dq 10000000000.0
minus_angle: dq -10000000000.0
sin_angle: dq -0.4875060250875106915
minus_sin_angle: dq 0.4875060250875106915
cos_angle: dq 0.8731196226768560012
tan_one: dq 1.5574077246549022305
negative_int: dw -123
positive_int: dd 123456
i16_round_up: dq 32767.75
round_up: dw 0x0b7f
invalid_unmasked: dw 0x037e
below_int64_limit: dq 0xffffffffffffffff
                   dw 0x403d
least_subnormal: dq 1
                 dw 0
minus_half: dq -0.5
bcd_negative_zero: dq 0
                   dw 0x8000
bcd_max: dq 0x9999999999999999
         dw 0x8099
bcd_overflow: dq 1000000000000000000
scale_up: dd 8000
scale_subnormal: dd -16445
%ifidn __OUTPUT_FORMAT__, elf64
action: dq fault_handler, 0x04000004, restorer, 0
%endif

section .bss
align 16
image: resb 512
result: resb 10
%ifidn __OUTPUT_FORMAT__, elf64
seen_fault: resb 1
%endif
section .note.GNU-stack noalloc noexec nowrite progbits
