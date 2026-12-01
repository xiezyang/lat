; SPDX-License-Identifier: GPL-2.0-only
; Consecutive x87 operations must retain sticky flags, conditions and TOP.
%ifidn __OUTPUT_FORMAT__, elf64
BITS 64
default rel
%else
BITS 32
%endif
%assign case_id 0
%macro check_sw 2
%assign case_id case_id + 1
    mov ebx, case_id
    fnstsw ax
    and ax, %1
    cmp ax, %2
    jne fail
%endmacro
section .text
global _start
_start:
    fninit
    fld1
%rep 12
    fld1
    faddp st1, st0
%endrep
    check_sw 0x383f, 0x3800
    fstp qword [result]
    mov ebx, 40
    cmp dword [result + 4], 0x402a0000 ; 13.0
    jne fail

    ; Check flags separately as well: an incorrect bit permutation can still
    ; accidentally pass an all-bits-set sticky-status check.
    fninit
    fld tword [minus_one]
    fsqrt
    check_sw 0x3f, 1
    fninit
    fld tword [tiny]
    fld1
    faddp st1, st0
    check_sw 0x3f, 0x22
    fninit
    fld1
    fldz
    fdivp st1, st0
    check_sw 0x3f, 4
    fninit
    fld tword [largest]
    fld tword [two]
    fmulp st1, st0
    check_sw 0x3f, 0x28
    fninit
    fld tword [tiny]
    fld tword [half]
    fmulp st1, st0
    check_sw 0x3f, 0x32
    fninit
    fld1
    fld tword [three]
    fdivp st1, st0
    check_sw 0x3f, 0x20

    ; Accumulate every exception bit without observing SW between operations.
    fninit
    fld tword [tiny]
    fld1
    faddp st1, st0
    fstp tword [result]
    fldz
    fldz
    fdivp st1, st0
    fstp tword [result]
    fld1
    fldz
    fdivp st1, st0
    fstp tword [result]
    fld tword [largest]
    fld tword [two]
    fmulp st1, st0
    fstp tword [result]
    fld tword [tiny]
    fld tword [half]
    fmulp st1, st0
    fstp tword [result]
    check_sw 0x383f, 0x003f

    ; A condition-code update must survive subsequent arithmetic and be cleared
    ; by a second comparison, even when exception bits did not change.
    fninit
    fld1
    fld1
    fcom st1
    fadd st0, st1
    check_sw 0x4500, 0x4000
    fcom st1
    fadd st0, st1
    check_sw 0x4500, 0

    ; Control-word changes must invalidate the old rounding mode.
    fninit
    fldcw [round_down]
    fld qword [two_half]
    fistp dword [result]
    mov ebx, 41
    cmp dword [result], 2
    jne fail
    fldcw [round_up]
    fld qword [two_half]
    fistp dword [result]
    mov ebx, 42
    cmp dword [result], 3
    jne fail

    ; DM=0 takes the arithmetic helper even for normal values. Its result and
    ; SW must be visible to the following pop and consecutive inline operation.
    fninit
    fldcw [unmasked_d]
    fld1
    fld1
    faddp st1, st0
    fld1
    faddp st1, st0
    fstp qword [result]
    check_sw 0x383f, 0
    mov ebx, 43
    cmp dword [result + 4], 0x40080000 ; 3.0
    jne fail

    ; Free every logical register at every TOP, including wrapped indices.
%assign top 0
%rep 8
%assign stn 0
%rep 8
    fninit
%rep 8
    fld1
%endrep
%rep top
    fincstp
%endrep
    ffree st %+ stn
    fnstenv [image]
    mov ebx, 44
    cmp word [image + 8], 3 << (((top + stn) % 8) * 2)
    jne fail
%assign stn stn + 1
%endrep
%assign top top + 1
%endrep
    ; FFREEP frees ST(i) and the old ST(0), then advances TOP.
    fninit
%rep 8
    fld1
%endrep
    fincstp
    ffreep st7
    fnstenv [image]
    mov ebx, 45
    cmp word [image + 8], 0x000f
    jne fail
    mov ax, [image + 4]
    and ax, 0x3800
    cmp ax, 0x1000
    jne fail

    xor ebx, ebx
fail:
%ifidn __OUTPUT_FORMAT__, elf64
    mov edi, ebx
    mov eax, 60
    syscall
%else
    mov eax, 1
    int 0x80
%endif
section .data
align 16
tiny: dq 1
      dw 0
largest: dq 0xffffffffffffffff
         dw 0x7ffe
two: dq 0x8000000000000000
     dw 0x4000
half: dq 0x8000000000000000
      dw 0x3ffe
minus_one: dq 0x8000000000000000
           dw 0xbfff
three: dq 0xc000000000000000
       dw 0x4000
two_half: dq 0x4004000000000000
round_down: dw 0x077f
round_up: dw 0x0b7f
unmasked_d: dw 0x037d
section .bss
align 16
result: resb 16
image: resb 32
