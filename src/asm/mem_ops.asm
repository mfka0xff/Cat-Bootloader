default rel
bits 64

global memcpy
global fast_memcpy
global memmove
global fast_memmove
global memset
global fast_memset
global memcmp
global fast_memcmp
global fast_memzero

section .text

memcpy:
fast_memcpy:
    mov rax, rcx
    test r8, r8
    jz .done
    cmp r8, 64
    jb .small
    push rdi
    push rsi
    mov rdi, rcx
    mov rsi, rdx
    mov rcx, r8
    shr rcx, 6
.loop64:
    movdqu xmm0, [rsi]
    movdqu xmm1, [rsi + 16]
    movdqu xmm2, [rsi + 32]
    movdqu xmm3, [rsi + 48]
    movdqu [rdi], xmm0
    movdqu [rdi + 16], xmm1
    movdqu [rdi + 32], xmm2
    movdqu [rdi + 48], xmm3
    add rsi, 64
    add rdi, 64
    dec rcx
    jnz .loop64
    mov rcx, r8
    and rcx, 63
    rep movsb
    pop rsi
    pop rdi
    ret
.small:
    push rdi
    push rsi
    mov rdi, rcx
    mov rsi, rdx
    mov rcx, r8
    rep movsb
    pop rsi
    pop rdi
.done:
    ret

memmove:
fast_memmove:
    mov rax, rcx
    test r8, r8
    jz .done
    cmp rcx, rdx
    je .done
    jb .forward
    lea r9, [rdx + r8]
    cmp rcx, r9
    jae .forward
    push rdi
    push rsi
    lea rdi, [rcx + r8 - 1]
    lea rsi, [rdx + r8 - 1]
    mov rcx, r8
    std
    rep movsb
    cld
    pop rsi
    pop rdi
    ret
.forward:
    jmp fast_memcpy
.done:
    ret

memset:
fast_memset:
    mov rax, rcx
    test r8, r8
    jz .done
    cmp r8, 32
    jb .small
    movzx r9d, dl
    imul r9d, r9d, 0x01010101
    movd xmm0, r9d
    pshufd xmm0, xmm0, 0
    mov r10, rcx
    mov r11, r8
.loop32:
    cmp r11, 32
    jb .tail
    movdqu [r10], xmm0
    movdqu [r10 + 16], xmm0
    add r10, 32
    sub r11, 32
    jmp .loop32
.tail:
    test r11, r11
    jz .done
    push rdi
    mov rdi, r10
    mov rcx, r11
    mov al, dl
    rep stosb
    pop rdi
    mov rax, r10
    sub rax, r8
    add rax, r11
    ret
.small:
    push rdi
    mov rdi, rcx
    mov r9, rcx
    mov rcx, r8
    mov al, dl
    rep stosb
    mov rax, r9
    pop rdi
.done:
    ret

memcmp:
fast_memcmp:
    xor eax, eax
    test r8, r8
    jz .done
.loop8:
    cmp r8, 8
    jb .loop1
    mov r9, [rcx]
    mov r10, [rdx]
    cmp r9, r10
    jne .loop1
    add rcx, 8
    add rdx, 8
    sub r8, 8
    jmp .loop8
.loop1:
    test r8, r8
    jz .done
    movzx r9d, byte [rcx]
    movzx r10d, byte [rdx]
    sub r9d, r10d
    jnz .diff
    inc rcx
    inc rdx
    dec r8
    jmp .loop1
.diff:
    mov eax, r9d
.done:
    ret

fast_memzero:
    mov r8, rdx
    xor edx, edx
    jmp fast_memset
