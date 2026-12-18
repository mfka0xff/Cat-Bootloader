default rel
bits 64

extern fast_memcpy

global asm_dp_byte_len
global asm_dp_find_node
global asm_dp_build_file_dp
global asm_format_boot_var_name
global asm_format_guid_ascii
global asm_format_i64_ascii
global asm_parse_i64_ascii
global asm_wildcard_match_ci
global asm_slugify_ascii

section .rodata
hex_lower: db "0123456789abcdef"
hex_upper_u16: dw '0','1','2','3','4','5','6','7','8','9','A','B','C','D','E','F'

section .text

asm_dp_byte_len:
    xor eax, eax
    test rcx, rcx
    jz .done
    xor r8d, r8d
.loop:
    cmp r8, 4096
    ja .fail
    movzx r9d, byte [rcx + r8 + 2]
    movzx r10d, byte [rcx + r8 + 3]
    shl r10d, 8
    or r9d, r10d
    cmp r9d, 4
    jb .done_cur
    mov al, byte [rcx + r8]
    mov dl, byte [rcx + r8 + 1]
    add r8, r9
    cmp al, 0x7F
    jne .loop
    cmp dl, 0xFF
    jne .loop
    mov rax, r8
    ret
.done_cur:
    mov rax, r8
    ret
.fail:
    xor eax, eax
.done:
    ret

asm_dp_find_node:
    xor eax, eax
    test rcx, rcx
    jz .done
    xor r9d, r9d
.loop:
    cmp r9, 4096
    jae .done
    movzx r10d, byte [rcx + r9 + 2]
    movzx r11d, byte [rcx + r9 + 3]
    shl r11d, 8
    or r10d, r11d
    cmp r10d, 4
    jb .done
    cmp byte [rcx + r9], dl
    jne .chk_end
    cmp byte [rcx + r9 + 1], r8b
    jne .chk_end
    lea rax, [rcx + r9]
    ret
.chk_end:
    cmp byte [rcx + r9], 0x7F
    jne .next
    cmp byte [rcx + r9 + 1], 0xFF
    je .done
.next:
    add r9, r10
    jmp .loop
.done:
    xor eax, eax
    ret

asm_dp_build_file_dp:
    push rbp
    mov rbp, rsp
    push rbx
    push r12
    push r13
    push r14
    sub rsp, 32
    mov rbx, rcx
    mov r12, r8
    mov r13, r9
    mov r14, [rbp + 48]
    test r12, r12
    jz .skip_prefix
    mov rcx, rbx
    call fast_memcpy
.skip_prefix:
    lea r10, [rbx + r12]
    lea r11, [r14 * 2 + 4]
    mov byte [r10 + 0], 0x04
    mov byte [r10 + 1], 0x04
    mov [r10 + 2], r11b
    mov eax, r11d
    shr eax, 8
    mov [r10 + 3], al
    lea rcx, [r10 + 4]
    mov rdx, r13
    lea r8, [r14 * 2]
    call fast_memcpy
    lea r10, [rbx + r12]
    lea r11, [r14 * 2 + 4]
    add r10, r11
    mov byte [r10 + 0], 0x7F
    mov byte [r10 + 1], 0xFF
    mov byte [r10 + 2], 0x04
    mov byte [r10 + 3], 0x00
    add rsp, 32
    pop r14
    pop r13
    pop r12
    pop rbx
    pop rbp
    ret

asm_format_boot_var_name:
    lea r8, [hex_upper_u16]
    mov word [rdx + 0], 'B'
    mov word [rdx + 2], 'o'
    mov word [rdx + 4], 'o'
    mov word [rdx + 6], 't'
    mov eax, ecx
    shr eax, 12
    and eax, 0xF
    mov ax, [r8 + rax * 2]
    mov [rdx + 8], ax
    mov eax, ecx
    shr eax, 8
    and eax, 0xF
    mov ax, [r8 + rax * 2]
    mov [rdx + 10], ax
    mov eax, ecx
    shr eax, 4
    and eax, 0xF
    mov ax, [r8 + rax * 2]
    mov [rdx + 12], ax
    mov eax, ecx
    and eax, 0xF
    mov ax, [r8 + rax * 2]
    mov [rdx + 14], ax
    mov word [rdx + 16], 0
    ret

asm_format_guid_ascii:
    cmp r8, 37
    jb .done
    lea r9, [hex_lower]
    mov eax, [rcx + 0]
    mov r10d, 7
.d1:
    mov r11d, eax
    and r11d, 0xF
    mov r11b, [r9 + r11]
    mov [rdx + r10], r11b
    shr eax, 4
    dec r10d
    jns .d1
    mov byte [rdx + 8], '-'
    movzx eax, word [rcx + 4]
    mov r10d, 3
.d2:
    mov r11d, eax
    and r11d, 0xF
    mov r11b, [r9 + r11]
    mov [rdx + 9 + r10], r11b
    shr eax, 4
    dec r10d
    jns .d2
    mov byte [rdx + 13], '-'
    movzx eax, word [rcx + 6]
    mov r10d, 3
.d3:
    mov r11d, eax
    and r11d, 0xF
    mov r11b, [r9 + r11]
    mov [rdx + 14 + r10], r11b
    shr eax, 4
    dec r10d
    jns .d3
    mov byte [rdx + 18], '-'
    movzx eax, byte [rcx + 8]
    mov r10d, eax
    shr r10d, 4
    mov r10b, [r9 + r10]
    mov [rdx + 19], r10b
    and eax, 0xF
    mov al, [r9 + rax]
    mov [rdx + 20], al
    movzx eax, byte [rcx + 9]
    mov r10d, eax
    shr r10d, 4
    mov r10b, [r9 + r10]
    mov [rdx + 21], r10b
    and eax, 0xF
    mov al, [r9 + rax]
    mov [rdx + 22], al
    mov byte [rdx + 23], '-'
    xor r10d, r10d
.d4:
    movzx eax, byte [rcx + 10 + r10]
    mov r11d, eax
    shr r11d, 4
    mov r11b, [r9 + r11]
    mov [rdx + 24 + r10 * 2], r11b
    and eax, 0xF
    mov al, [r9 + rax]
    mov [rdx + 24 + r10 * 2 + 1], al
    inc r10d
    cmp r10d, 6
    jb .d4
    mov byte [rdx + 36], 0
.done:
    ret

asm_format_i64_ascii:
    sub rsp, 40
    cmp r8, 2
    jb .done
    xor r9d, r9d
    mov rax, rcx
    test rax, rax
    jns .pos
    mov byte [rdx], '-'
    inc r9
    neg rax
.pos:
    xor r10d, r10d
    test rax, rax
    jnz .digits
    mov byte [rsp], '0'
    mov r10d, 1
    jmp .emit
.digits:
    mov r11d, 10
.dloop:
    push rdx
    xor edx, edx
    div r11
    add dl, '0'
    mov [rsp + 8 + r10], dl
    pop rdx
    inc r10d
    test rax, rax
    jnz .dloop
.emit:
    lea r11, [r8 - 1]
.eloop:
    test r10d, r10d
    jz .term
    cmp r9, r11
    jae .term
    dec r10d
    mov al, [rsp + r10]
    mov [rdx + r9], al
    inc r9
    jmp .eloop
.term:
    mov byte [rdx + r9], 0
.done:
    add rsp, 40
    ret

asm_parse_i64_ascii:
    xor eax, eax
    test rcx, rcx
    jz .fail
    cmp byte [rcx], 0
    je .fail
    xor r8d, r8d
    cmp byte [rcx], '-'
    jne .chk_digit
    mov r8d, 1
    inc rcx
.chk_digit:
    movzx r9d, byte [rcx]
    cmp r9d, '0'
    jb .fail
    cmp r9d, '9'
    ja .fail
    xor rax, rax
.loop:
    movzx r9d, byte [rcx]
    cmp r9d, '0'
    jb .finish
    cmp r9d, '9'
    ja .finish
    imul rax, 10
    sub r9d, '0'
    add rax, r9
    inc rcx
    jmp .loop
.finish:
    test r8d, r8d
    jz .store
    neg rax
.store:
    test rdx, rdx
    jz .ok
    mov [rdx], rax
.ok:
    mov eax, 1
    ret
.fail:
    xor eax, eax
    ret

asm_wildcard_match_ci:
    test rcx, rcx
    jz .false
    test rdx, rdx
    jz .false
.loop:
    movzx r8d, byte [rcx]
    test r8d, r8d
    jz .end_pat
    cmp r8d, '*'
    je .star
    movzx r9d, byte [rdx]
    test r9d, r9d
    jz .false
    cmp r8d, '?'
    je .adv
    cmp r8d, 'A'
    jb .c2
    cmp r8d, 'Z'
    ja .c2
    add r8d, 32
.c2:
    cmp r9d, 'A'
    jb .cmp_ch
    cmp r9d, 'Z'
    ja .cmp_ch
    add r9d, 32
.cmp_ch:
    cmp r8d, r9d
    jne .false
.adv:
    inc rcx
    inc rdx
    jmp .loop
.star:
    inc rcx
    cmp byte [rcx], '*'
    je .star
    cmp byte [rcx], 0
    je .true
.star_try:
    sub rsp, 56
    mov [rsp + 32], rcx
    mov [rsp + 40], rdx
    call asm_wildcard_match_ci
    test eax, eax
    jnz .star_ok
    mov rcx, [rsp + 32]
    mov rdx, [rsp + 40]
    add rsp, 56
    cmp byte [rdx], 0
    je .false
    inc rdx
    jmp .star_try
.star_ok:
    add rsp, 56
.true:
    mov eax, 1
    ret
.end_pat:
    cmp byte [rdx], 0
    sete al
    movzx eax, al
    ret
.false:
    xor eax, eax
    ret

asm_slugify_ascii:
    test rdx, rdx
    jz .done
    test r8, r8
    jz .done
    xor r9d, r9d
    mov r10d, 1
    lea r11, [r8 - 1]
    test rcx, rcx
    jz .term
.loop:
    cmp r9, r11
    jae .term
    movzx eax, byte [rcx]
    test eax, eax
    jz .term
    cmp eax, 'A'
    jb .chk_alnum
    cmp eax, 'Z'
    ja .chk_alnum
    add eax, 32
.chk_alnum:
    cmp eax, 'a'
    jb .chk_digit
    cmp eax, 'z'
    jbe .emit_ch
.chk_digit:
    cmp eax, '0'
    jb .chk_sym
    cmp eax, '9'
    jbe .emit_ch
.chk_sym:
    cmp eax, '.'
    je .emit_ch
    cmp eax, '_'
    je .emit_ch
    test r10d, r10d
    jnz .next
    mov byte [rdx + r9], '-'
    inc r9
    mov r10d, 1
    jmp .next
.emit_ch:
    mov [rdx + r9], al
    inc r9
    xor r10d, r10d
.next:
    inc rcx
    jmp .loop
.term:
    test r9, r9
    jz .zero
    cmp byte [rdx + r9 - 1], '-'
    jne .zero
    dec r9
    jmp .term
.zero:
    mov byte [rdx + r9], 0
.done:
    ret
