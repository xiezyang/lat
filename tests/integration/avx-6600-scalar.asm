; SPDX-License-Identifier: GPL-2.0-only
; Check all 256 bits with nonzero old upper halves and different input lanes.
%if __BITS__ = 64
default rel
%endif
global _start

%macro CHECK 5
    vmovdqu [actual], ymm%1
    cmp dword [actual], %2
    jne fail
    cmp dword [actual+4], %3
    jne fail
    cmp dword [actual+8], %4
    jne fail
    cmp dword [actual+12], %5
    jne fail
    mov eax, [actual+16]
    or eax, [actual+20]
    or eax, [actual+24]
    or eax, [actual+28]
    jnz fail
%endmacro

%macro CHECK_ARITH 3
%ifidni %2, sd
    CHECK %1, 0, %3, 0x12345678, 0x76543210
%else
    CHECK %1, %3, 0x13579bdf, 0x12345678, 0x76543210
%endif
%endmacro

%macro ARITH 4
    ; src1 = 6, src2 = 2. The source registers contain different upper lanes.
    vmovdqu ymm1, [%2_one]
    vmovdqu ymm2, [%2_two]
    vmovdqu ymm0, [%2_two]
    %1 xmm0, xmm1, xmm2
    CHECK_ARITH 0, %2, %3
    %1 xmm2, xmm1, xmm2
    CHECK_ARITH 2, %2, %3
    %1 xmm1, xmm1, [%2_two]
    CHECK_ARITH 1, %2, %3
    vmovdqu ymm1, [%2_one]
    vmovdqu ymm2, [%2_two]
    %1 xmm1, xmm1, xmm2
    CHECK_ARITH 1, %2, %3
    vmovdqu ymm1, [%2_one]
    %1 xmm0, xmm1, xmm1
    CHECK_ARITH 0, %2, %4
    vmovdqu ymm1, [%2_one]
    %1 xmm1, xmm1, xmm1
    CHECK_ARITH 1, %2, %4
    ; An earlier XMM VEX instruction may still have a deferred upper clear.
    vmovdqu ymm0, [%2_two]
    vmovdqa xmm0, xmm0
    vmovdqu ymm1, [%2_one]
    %1 xmm0, xmm1, [%2_two]
    CHECK_ARITH 0, %2, %3
%endmacro

section .text
_start:
    ARITH vaddsd, sd, 0x40200000, 0x40280000
    ARITH vsubsd, sd, 0x40100000, 0
    ARITH vmulsd, sd, 0x40280000, 0x40420000
    ARITH vaddss, ss, 0x41000000, 0x41400000
    ARITH vsubss, ss, 0x40800000, 0
    ARITH vmulss, ss, 0x41400000, 0x42100000
    ; Raw bits (including a signaling NaN) are copied, not converted.
    vmovdqu ymm0, [sd_one]
    vmovsd xmm0, [raw]
    CHECK 0, 1, 0x7ff00000, 0, 0
    vmovdqu ymm0, [ss_one]
    vmovss xmm0, [raw+8]
    CHECK 0, 0x7f800001, 0, 0, 0
    xor ebx, ebx
    jmp exit
fail:
    mov ebx, 1
exit:
%if __BITS__ = 64
    mov edi, ebx
    mov eax, 60
    syscall
%else
    mov eax, 1
    int 0x80
%endif

section .rodata align=32
sd_one: dd 0, 0x40180000, 0x12345678, 0x76543210, 1, 2, 3, 4
sd_two: dd 0, 0x40000000, 0x89abcdef, 0xfedcba98, 5, 6, 7, 8
ss_one: dd 0x40c00000, 0x13579bdf, 0x12345678, 0x76543210, 1, 2, 3, 4
ss_two: dd 0x40000000, 0x2468ace0, 0x89abcdef, 0xfedcba98, 5, 6, 7, 8
raw: dq 0x7ff0000000000001
     dd 0x7f800001

section .bss align=32
actual: resb 32
section .note.GNU-stack noalloc noexec nowrite progbits
