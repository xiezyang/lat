; SPDX-License-Identifier: GPL-2.0-only
%ifidn __OUTPUT_FORMAT__, elf64
BITS 64
default rel
%else
BITS 32
%endif

; Check the exception flags, the popped TOP, and the hardware result.
; Only the existing denormal status update leaves an exception for WAIT.
section .text
global _start
_start:
    fninit
%if TEST_CASE == 0
    fldz
    fldz
    fldcw [invalid]
    fdivp st1, st0
%define expected_sw 0x3801
%define expected_low 0
%define expected_high 0xc0000000
%define expected_exp 0xffff
%elif TEST_CASE == 1
    fld1
    fldz
    fldcw [div_zero]
    fdivp st1, st0
%define expected_sw 0x3804
%define expected_low 0
%define expected_high 0x80000000
%define expected_exp 0x7fff
%elif TEST_CASE == 2
    fld1
    fld tword [tiny]
    fldcw [denormal]
    faddp st1, st0
%define expected_sw 0xb8a2
%define expected_low 0
%define expected_high 0x80000000
%define expected_exp 0x3fff
%elif TEST_CASE == 3
    fld1
    fild dword [three]
    fldcw [precision]
    fdivp st1, st0
%define expected_sw 0x3820
%define expected_low 0xaaaaaaab
%define expected_high 0xaaaaaaaa
%define expected_exp 0x3ffd
%elif TEST_CASE == 4
    fld tword [largest]
    fild dword [two]
    fldcw [overflow]
    fmulp st1, st0
%define expected_sw 0x3828
%define expected_low 0
%define expected_high 0x80000000
%define expected_exp 0x7fff
%elif TEST_CASE == 5
    fld tword [least_normal]
    fild dword [three]
    fldcw [underflow]
    fdivp st1, st0
%define expected_sw 0x3830
%define expected_low 0xaaaaaaab
%define expected_high 0x2aaaaaaa
%define expected_exp 0
%endif
    mov ebx, 10
    fnstsw ax
    and ax, 0xb8bf
    cmp ax, expected_sw
    jne fail
    fxsave [state]
    mov ebx, 11
    cmp dword [state + 32], expected_low
    jne fail
    mov ebx, 12
    cmp dword [state + 36], expected_high
    jne fail
    mov ebx, 13
    cmp word [state + 40], expected_exp
    jne fail
%ifidn __OUTPUT_FORMAT__, elf64
    mov eax, 1
    mov edi, 1
    lea rsi, [ready]
    mov edx, 1
    syscall
%else
    mov eax, 4
    mov ebx, 1
    mov ecx, ready
    mov edx, 1
    int 0x80
%endif
    fwait
    xor ebx, ebx
fail:
%ifidn __OUTPUT_FORMAT__, elf64
    mov eax, 60
    mov edi, ebx
    syscall
%else
    mov eax, 1
    int 0x80
%endif

section .rodata
invalid: dw 0x037e
denormal: dw 0x037d
div_zero: dw 0x037b
overflow: dw 0x0377
underflow: dw 0x036f
precision: dw 0x035f
ready: db 'P'
two: dd 2
three: dd 3
tiny: dq 1
      dw 0
least_normal: dq 0x8000000000000000
              dw 1
largest: dq 0xffffffffffffffff
         dw 0x7ffe

section .bss align=16
state: resb 512
section .note.GNU-stack noalloc noexec nowrite progbits
