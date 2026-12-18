default rel
bits 64

global asm_gop_pack_pixel
global asm_gop_fill_rect
global asm_gop_blit_glyph_1x
global asm_gop_blit_glyph_2x
global asm_gop_copy_rows
global asm_gop_present_rect
global asm_gop_blit_mono_bitmap
global asm_gop_draw_box_border

section .text

asm_gop_pack_pixel:
    movzx r10d, cl
    movzx r11d, dl
    and r8d, 0xFF
    cmp r9d, 0
    je .fmt_rgbx
    cmp r9d, 1
    je .fmt_bgrx
    xor eax, eax
    mov ecx, [rsp + 40]
    test ecx, ecx
    jz .chk_g
    bsf edx, ecx
    mov ecx, edx
    mov eax, r10d
    shl eax, cl
    and eax, [rsp + 40]
.chk_g:
    mov ecx, [rsp + 48]
    test ecx, ecx
    jz .chk_b
    bsf edx, ecx
    mov ecx, edx
    mov r9d, r11d
    shl r9d, cl
    and r9d, [rsp + 48]
    or eax, r9d
.chk_b:
    mov ecx, [rsp + 56]
    test ecx, ecx
    jz .done
    bsf edx, ecx
    mov ecx, edx
    mov r9d, r8d
    shl r9d, cl
    and r9d, [rsp + 56]
    or eax, r9d
.done:
    ret
.fmt_rgbx:
    mov eax, r8d
    shl eax, 16
    mov edx, r11d
    shl edx, 8
    or eax, edx
    or eax, r10d
    ret
.fmt_bgrx:
    mov eax, r10d
    shl eax, 16
    mov edx, r11d
    shl edx, 8
    or eax, edx
    or eax, r8d
    ret

asm_gop_fill_rect:
    push rbp
    mov rbp, rsp
    push rbx
    push rdi
    push rsi
    mov r10d, [rbp + 48]
    mov r11d, [rbp + 56]
    mov eax, [rbp + 64]
    test r10d, r10d
    jz .done
    test r11d, r11d
    jz .done
    mov rbx, rcx
    mov ecx, edx
    mov esi, r9d
    imul rsi, rcx
    mov edx, r8d
    add rsi, rdx
    lea rdi, [rbx + rsi * 4]
    movd xmm0, eax
    pshufd xmm0, xmm0, 0
    shl rcx, 2
.row_loop:
    mov rdx, rdi
    mov r8d, r10d
.col_vec16:
    cmp r8d, 16
    jb .col_vec4
    movdqu [rdx], xmm0
    movdqu [rdx + 16], xmm0
    movdqu [rdx + 32], xmm0
    movdqu [rdx + 48], xmm0
    add rdx, 64
    sub r8d, 16
    jmp .col_vec16
.col_vec4:
    cmp r8d, 4
    jb .col_scalar
    movdqu [rdx], xmm0
    add rdx, 16
    sub r8d, 4
    jmp .col_vec4
.col_scalar:
    test r8d, r8d
    jz .next_row
    mov [rdx], eax
    add rdx, 4
    dec r8d
    jmp .col_scalar
.next_row:
    add rdi, rcx
    dec r11d
    jnz .row_loop
.done:
    pop rsi
    pop rdi
    pop rbx
    pop rbp
    ret

asm_gop_blit_glyph_1x:
    push rbp
    mov rbp, rsp
    push rbx
    push rdi
    push rsi
    push r12
    push r13
    mov r10, [rbp + 48]
    mov r11d, [rbp + 56]
    mov r12d, [rbp + 64]
    mov eax, edx
    mov r13, rax
    shl r13, 2
    mov esi, r9d
    imul rsi, rax
    mov edx, r8d
    add rsi, rdx
    lea rdi, [rcx + rsi * 4]
    xor ebx, ebx
.row_loop:
    movzx edx, byte [r10 + rbx]
    xor ecx, ecx
.col_loop:
    mov eax, 7
    sub eax, ecx
    bt edx, eax
    mov eax, r12d
    cmovc eax, r11d
    mov [rdi + rcx * 4], eax
    inc ecx
    cmp ecx, 8
    jb .col_loop
    add rdi, r13
    inc ebx
    cmp ebx, 16
    jb .row_loop
    pop r13
    pop r12
    pop rsi
    pop rdi
    pop rbx
    pop rbp
    ret

asm_gop_blit_glyph_2x:
    push rbp
    mov rbp, rsp
    push rbx
    push rdi
    push rsi
    push r12
    push r13
    mov r10, [rbp + 48]
    mov r11d, [rbp + 56]
    mov r12d, [rbp + 64]
    mov eax, edx
    mov r13, rax
    shl r13, 2
    mov esi, r9d
    imul rsi, rax
    mov edx, r8d
    add rsi, rdx
    lea rdi, [rcx + rsi * 4]
    xor ebx, ebx
.row_loop:
    movzx edx, byte [r10 + rbx]
    xor ecx, ecx
.col_loop:
    mov eax, 7
    sub eax, ecx
    bt edx, eax
    mov eax, r12d
    cmovc eax, r11d
    mov [rdi + rcx * 8], eax
    mov [rdi + rcx * 8 + 4], eax
    mov rsi, rdi
    add rsi, r13
    mov [rsi + rcx * 8], eax
    mov [rsi + rcx * 8 + 4], eax
    inc ecx
    cmp ecx, 8
    jb .col_loop
    lea rdi, [rdi + r13 * 2]
    inc ebx
    cmp ebx, 16
    jb .row_loop
    pop r13
    pop r12
    pop rsi
    pop rdi
    pop rbx
    pop rbp
    ret

asm_gop_copy_rows:
    push rbp
    mov rbp, rsp
    push rdi
    push rsi
    mov r10d, [rbp + 48]
    mov r11d, [rbp + 56]
    test r10d, r10d
    jz .done
    test r11d, r11d
    jz .done
    mov eax, edx
    mov rdx, rax
    shl rdx, 2
    mov esi, r8d
    imul rsi, rax
    lea rdi, [rcx + rsi * 4]
    mov esi, r9d
    imul rsi, rax
    lea rsi, [rcx + rsi * 4]
    mov r8d, r10d
    shl r8, 2
.row_loop:
    mov r9, r8
    mov rcx, rdi
    mov rax, rsi
.copy_q:
    cmp r9, 8
    jb .copy_b
    mov r10, [rax]
    mov [rcx], r10
    add rax, 8
    add rcx, 8
    sub r9, 8
    jmp .copy_q
.copy_b:
    test r9, r9
    jz .next_row
    mov r10b, [rax]
    mov [rcx], r10b
    inc rax
    inc rcx
    dec r9
    jmp .copy_b
.next_row:
    add rdi, rdx
    add rsi, rdx
    dec r11d
    jnz .row_loop
.done:
    pop rsi
    pop rdi
    pop rbp
    ret

asm_gop_present_rect:
    push rbp
    mov rbp, rsp
    push rbx
    push rdi
    push rsi
    push r12
    push r13
    push r14
    push r15
    mov r10d, [rbp + 48]
    mov r11d, [rbp + 56]
    mov r12d, [rbp + 64]
    mov r13d, [rbp + 72]
    test r12d, r12d
    jz .done
    test r13d, r13d
    jz .done

    mov edx, edx
    mov eax, edx
    mov r14, rax
    shl r14, 2
    mov r9d, r9d
    mov eax, r9d
    mov r15, rax
    shl r15, 2

    mov eax, r11d
    imul rax, rdx
    mov ebx, r10d
    add rax, rbx
    lea rdi, [rcx + rax * 4]

    mov eax, r11d
    imul rax, r9
    add rax, rbx
    lea rsi, [r8 + rax * 4]

.row_loop:
    mov rdx, rdi
    mov rcx, rsi
    mov r8d, r12d
.copy64:
    cmp r8d, 16
    jb .copy16
    movdqu xmm0, [rcx]
    movdqu xmm1, [rcx + 16]
    movdqu xmm2, [rcx + 32]
    movdqu xmm3, [rcx + 48]
    movdqu [rdx], xmm0
    movdqu [rdx + 16], xmm1
    movdqu [rdx + 32], xmm2
    movdqu [rdx + 48], xmm3
    add rcx, 64
    add rdx, 64
    sub r8d, 16
    jmp .copy64
.copy16:
    cmp r8d, 4
    jb .copy4
    movdqu xmm0, [rcx]
    movdqu [rdx], xmm0
    add rcx, 16
    add rdx, 16
    sub r8d, 4
    jmp .copy16
.copy4:
    test r8d, r8d
    jz .next_row
    mov eax, [rcx]
    mov [rdx], eax
    add rcx, 4
    add rdx, 4
    dec r8d
    jmp .copy4
.next_row:
    add rdi, r14
    add rsi, r15
    dec r13d
    jnz .row_loop
    sfence
.done:
    pop r15
    pop r14
    pop r13
    pop r12
    pop rsi
    pop rdi
    pop rbx
    pop rbp
    ret

asm_gop_blit_mono_bitmap:
    push rbp
    mov rbp, rsp
    push rbx
    push rdi
    push rsi
    push r12
    push r13
    push r14
    push r15
    sub rsp, 32

    mov r10, [rbp + 48]
    mov r11d, [rbp + 56]
    mov r12d, [rbp + 64]
    mov r13d, [rbp + 72]
    mov r14d, [rbp + 80]
    mov r15d, [rbp + 88]

    test r11d, r11d
    jz .done
    test r12d, r12d
    jz .done
    test r13d, r13d
    jz .done

    mov edx, edx
    mov eax, edx
    shl rax, 2
    mov [rsp + 8], rax

    mov esi, r9d
    imul rsi, rdx
    mov r8d, r8d
    add rsi, r8
    lea rdi, [rcx + rsi * 4]

    lea eax, [r11d + 7]
    shr eax, 3
    mov [rsp + 0], rax

    xor esi, esi
.bmp_y:
    cmp esi, r12d
    jae .done
    mov rax, [rsp + 0]
    imul rax, rsi
    lea r8, [r10 + rax]

    xor ebx, ebx
.scale_y:
    cmp ebx, r13d
    jae .next_bmp_y

    mov rdx, rdi
    xor r9d, r9d
.bmp_x:
    cmp r9d, r11d
    jae .end_bmp_x
    mov eax, r9d
    shr eax, 3
    movzx eax, byte [r8 + rax]
    mov ecx, r9d
    and ecx, 7
    mov ch, 7
    sub ch, cl
    mov cl, ch
    shr eax, cl
    test eax, 1
    mov eax, r15d
    cmovnz eax, r14d

    mov ecx, r13d
.scale_x:
    mov [rdx], eax
    add rdx, 4
    dec ecx
    jnz .scale_x

    inc r9d
    jmp .bmp_x
.end_bmp_x:
    add rdi, [rsp + 8]
    inc ebx
    jmp .scale_y
.next_bmp_y:
    inc esi
    jmp .bmp_y
.done:
    add rsp, 32
    pop r15
    pop r14
    pop r13
    pop r12
    pop rsi
    pop rdi
    pop rbx
    pop rbp
    ret

asm_gop_draw_box_border:
    push rbp
    mov rbp, rsp
    push rbx
    push r12
    push r13
    push r14
    push r15
    sub rsp, 88

    mov r12, rcx
    mov r13d, edx
    mov r14d, r8d
    mov r15d, r9d
    mov ebx, [rbp + 48]
    mov eax, [rbp + 56]
    mov [rsp + 64], eax
    mov eax, [rbp + 64]
    mov [rsp + 68], eax
    mov eax, [rbp + 72]
    mov [rsp + 72], eax

    test ebx, ebx
    jz .done
    mov eax, [rsp + 64]
    test eax, eax
    jz .done
    mov eax, [rsp + 68]
    test eax, eax
    jz .done

    mov rcx, r12
    mov edx, r13d
    mov r8d, r14d
    mov r9d, r15d
    mov [rsp + 32], rbx
    mov eax, [rsp + 68]
    mov [rsp + 40], rax
    mov eax, [rsp + 72]
    mov [rsp + 48], rax
    call asm_gop_fill_rect

    mov rcx, r12
    mov edx, r13d
    mov r8d, r14d
    mov r9d, r15d
    add r9d, [rsp + 64]
    sub r9d, [rsp + 68]
    mov [rsp + 32], rbx
    mov eax, [rsp + 68]
    mov [rsp + 40], rax
    mov eax, [rsp + 72]
    mov [rsp + 48], rax
    call asm_gop_fill_rect

    mov rcx, r12
    mov edx, r13d
    mov r8d, r14d
    mov r9d, r15d
    mov eax, [rsp + 68]
    mov [rsp + 32], rax
    mov eax, [rsp + 64]
    mov [rsp + 40], rax
    mov eax, [rsp + 72]
    mov [rsp + 48], rax
    call asm_gop_fill_rect

    mov rcx, r12
    mov edx, r13d
    mov r8d, r14d
    add r8d, ebx
    sub r8d, [rsp + 68]
    mov r9d, r15d
    mov eax, [rsp + 68]
    mov [rsp + 32], rax
    mov eax, [rsp + 64]
    mov [rsp + 40], rax
    mov eax, [rsp + 72]
    mov [rsp + 48], rax
    call asm_gop_fill_rect

.done:
    add rsp, 88
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    pop rbp
    ret
