; SPDX-License-Identifier: GPL-2.0-only
; Legacy SSE writes the low XMM part only, even on upper-clearing hosts.
%if __BITS__ = 64
default rel
%endif
global _start

%macro CHECK 3
    vmovdqu [actual], ymm%1
%assign i 0
%rep 4
    mov eax, [actual+4*i]
    cmp eax, [%2+4*i]
    jne fail
%assign i i+1
%endrep
%rep 4
    mov eax, [actual+4*i]
%if %3
    test eax, eax
%else
    cmp eax, [initial+4*i]
%endif
    jne fail
%assign i i+1
%endrep
%endmacro

%macro SCALAR 3
    vmovdqu ymm0, [%2]
    %1 xmm0, [%2]
    CHECK 0, %3, 0
    vmovdqu ymm0, [%2]
    vmovdqa xmm0, xmm0
    %1 xmm0, [%2]
    CHECK 0, %3, 1
    vmovdqu ymm0, [%2]
    vmovdqu ymm1, [%2]
    %1 xmm0, xmm1
    CHECK 0, %3, 0
    CHECK 1, %2, 0
    vmovdqu ymm0, [%2]
    %1 xmm0, xmm0
    CHECK 0, %3, 0
%endmacro

%macro LOADS 1
    vmovdqu ymm%1, [initial]
    movss xmm%1, [single]
    CHECK %1, movss_result, 0
    vmovdqu ymm%1, [initial]
    movsd xmm%1, [double]
    CHECK %1, movsd_result, 0
    vmovdqu ymm%1, [initial]
    movaps xmm%1, [single]
    CHECK %1, single, 0
    movss [actual], xmm%1
    movsd [actual], xmm%1
    CHECK %1, single, 0
    movd xmm%1, eax
    CHECK %1, movd_result, 0
    pxor xmm%1, xmm%1
    CHECK %1, zero, 0
%endmacro

section .text
_start:
    mov ebx, 1
    LOADS 0
    LOADS 7
%if __BITS__ = 64
    LOADS 15
%endif

    mov ebx, 2
    SCALAR addss, single, add_ss
    SCALAR subss, single, sub_ss
    SCALAR mulss, single, mul_ss
    SCALAR addsd, double, add_sd
    SCALAR subsd, double, sub_sd
    SCALAR mulsd, double, mul_sd

    mov ebx, 3
    vmovdqu ymm0, [initial]
    vmovdqu ymm1, [initial]
    paddd xmm0, xmm1
    CHECK 0, add_d, 0
    vmovdqu ymm0, [initial]
    cvtdq2ps xmm0, xmm1
    CHECK 0, cvt_ps, 0
    vmovdqa xmm0, xmm0
    jmp next_tb
next_tb:
    pxor xmm0, xmm0
    CHECK 0, zero, 1
    CHECK 1, initial, 0

    ; Exercise translations with several intermediate writes to one result.
    mov ebx, 6
    vmovdqu ymm0, [initial]
    pslld xmm0, 1
    CHECK 0, add_d, 0
    vmovdqu ymm0, [initial]
    pslld xmm0, [shift_one]
    CHECK 0, add_d, 0
    vmovdqu ymm0, [pack_words]
    packsswb xmm0, [pack_words]
    CHECK 0, packed_bytes, 0
    vmovdqu ymm0, [pack_words]
    packsswb xmm0, xmm0
    CHECK 0, packed_bytes, 0
    vmovdqu ymm0, [pack_words]
    pshufhw xmm0, xmm0, 0x1b
    CHECK 0, shuffled_high, 0
    vmovdqu ymm0, [initial]
    pshuflw xmm0, [pack_words], 0x1b
    CHECK 0, shuffled_low, 0
    vmovdqu ymm0, [initial]
    shufps xmm0, [blend_src], 0x1b
    CHECK 0, shuffled_ps, 0
    vmovdqu ymm0, [initial]
    shufpd xmm0, [blend_src], 1
    CHECK 0, shuffled_pd, 0
    vmovdqu ymm0, [initial]
    unpcklpd xmm0, [blend_src]
    CHECK 0, unpacked_lpd, 0
    vmovdqu ymm0, [initial]
    unpckhpd xmm0, [blend_src]
    CHECK 0, unpacked_hpd, 0
    vmovdqu ymm0, [initial]
    mov eax, 17
    pinsrd xmm0, eax, 3
    CHECK 0, inserted_d, 0

    ; Read-only SSE must leave both halves intact. UCOMISD sets ZF here.
    mov ebx, 7
    vmovdqu ymm0, [double]
    ucomisd xmm0, [double]
    jne fail
    CHECK 0, double, 0

    ; Test narrow loads and packed conversion after a pending AVX zero.
    mov ebx, 8
    vmovdqu ymm0, [initial]
    vmovdqa xmm0, xmm0
    movsd xmm0, [double]
    CHECK 0, movsd_result, 1
    vmovdqu ymm0, [cvt_ps_full]
    cvtps2dq xmm0, xmm0
    CHECK 0, initial, 0

    mov ebx, 4
    vmovdqu ymm0, [initial]
    vmovdqu ymm1, [initial]
    vmovdqu ymm3, [initial]
    pcmpistrm xmm1, [letters], 8
    CHECK 0, zero, 0
    CHECK 1, initial, 0
    CHECK 3, initial, 0
    vmovdqu ymm0, [initial]
    vmovdqa xmm0, xmm0
    mov eax, 16
    mov edx, 16
    pcmpestrm xmm1, [letters], 8
    CHECK 0, zero, 1
    CHECK 1, initial, 0
    CHECK 3, initial, 0

    mov ebx, 5
    vmovdqu ymm0, [initial]
    vmovdqu ymm2, [initial]
    ; Both the inline and C helper implementations must preserve YMMH.
    aesimc xmm0, [zero]
    CHECK 0, zero, 0
    CHECK 2, initial, 0
    movaps xmm0, [zero]
    aesenc xmm0, [zero]
    CHECK 0, aesenc_zero, 0
    movaps xmm0, [zero]
    aesenclast xmm0, xmm0
    CHECK 0, aesenc_zero, 0
    movaps xmm0, [zero]
    aesdec xmm0, [zero]
    CHECK 0, aesdec_zero, 0

    mov ebx, 9
    vmovdqu ymm0, [initial]
    blendps xmm0, [blend_src], 0xf
    CHECK 0, blend_src, 0
    blendpd xmm0, [initial], 0x2
    CHECK 0, blend_d, 0
    vmovdqu ymm0, [pack_words]
    pblendw xmm0, [blend_words], 0xff
    CHECK 0, blend_words, 0
    pblendw xmm0, [pack_words], 0x3f
    CHECK 0, blend_w, 0

    xor ebx, ebx
fail:
%if __BITS__ = 64
    mov edi, ebx
    mov eax, 60
    syscall
%else
    mov eax, 1
    int 0x80
%endif

section .rodata align=32
%define HIGH 0x12345678, 0x89abcdef, 0xfedcba98, 0x76543210
initial: dd 1, 2, 3, 4, HIGH
single: dd 2.0, 0x55667788, 0x99aabbcc, 0xddeeff00, HIGH
double: dq 2.0, 0x1122334455667788
        dd HIGH
movss_result: dd 2.0, 0, 0, 0
movsd_result: dq 2.0, 0
movd_result: dd 0x76543210, 0, 0, 0
align 16
zero: dd 0, 0, 0, 0
add_ss:
mul_ss: dd 4.0, 0x55667788, 0x99aabbcc, 0xddeeff00
sub_ss: dd 0, 0x55667788, 0x99aabbcc, 0xddeeff00
add_sd:
mul_sd: dq 4.0, 0x1122334455667788
sub_sd: dq 0, 0x1122334455667788
add_d: dd 2, 4, 6, 8
cvt_ps: dd 1.0, 2.0, 3.0, 4.0
cvt_ps_full: dd 1.0, 2.0, 3.0, 4.0, HIGH
align 16
shift_one: dq 1, 0
pack_words: dw 1, 2, 3, 4, 5, 6, 7, 8
            dd HIGH
packed_bytes: db 1, 2, 3, 4, 5, 6, 7, 8, 1, 2, 3, 4, 5, 6, 7, 8
shuffled_high: dw 1, 2, 3, 4, 8, 7, 6, 5
shuffled_low: dw 4, 3, 2, 1, 5, 6, 7, 8
inserted_d: dd 1, 2, 3, 17
align 16
aesenc_zero: times 16 db 0x63
aesdec_zero: times 16 db 0x52
blend_src: dd 5, 6, 7, 8
shuffled_ps: dd 4, 3, 6, 5
shuffled_pd: dd 3, 4, 5, 6
unpacked_lpd: dd 1, 2, 5, 6
unpacked_hpd: dd 3, 4, 7, 8
blend_d: dd 5, 6, 3, 4
blend_words: dw 9, 10, 11, 12, 13, 14, 15, 16
blend_w: dw 1, 2, 3, 4, 5, 6, 15, 16
letters: times 16 db 'a'

section .bss align=32
actual: resb 32
section .note.GNU-stack noalloc noexec nowrite progbits
