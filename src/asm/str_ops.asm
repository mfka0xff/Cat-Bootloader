default rel
bits 64

global asm_ascii_len
global asm_ascii_cmp
global asm_ascii_icmp
global asm_ascii_ncmp
global asm_ascii_nicmp
global asm_ascii_find_char
global asm_ascii_to_lower
global asm_utf16_len
global asm_utf16_cmp
global asm_utf16_icmp
global asm_ascii_to_utf16
global asm_utf16_to_ascii
global asm_normalize_efi_path

section .text

asm_ascii_len:
    xor eax, eax
    test rcx, rcx
    jz .done
.loop:
    cmp byte [rcx + rax], 0
    je .done
    inc rax
    jmp .loop
.done:
    ret

asm_ascii_cmp:
.loop:
    movzx eax, byte [rcx]
    movzx r8d, byte [rdx]
    cmp eax, r8d
    jne .diff
    test eax, eax
    jz .equal
    inc rcx
    inc rdx
    jmp .loop
.diff:
    sub eax, r8d
    ret
.equal:
    xor eax, eax
    ret

asm_ascii_icmp:
.loop:
    movzx eax, byte [rcx]
    movzx r8d, byte [rdx]
    cmp eax, 'A'
    jb .chk_b
    cmp eax, 'Z'
    ja .chk_b
    add eax, 32
.chk_b:
    cmp r8d, 'A'
    jb .cmp_ab
    cmp r8d, 'Z'
    ja .cmp_ab
    add r8d, 32
.cmp_ab:
    cmp eax, r8d
    jne .diff
    test eax, eax
    jz .equal
    inc rcx
    inc rdx
    jmp .loop
.diff:
    sub eax, r8d
    ret
.equal:
    xor eax, eax
    ret

asm_ascii_ncmp:
    test r8, r8
    jz .equal
.loop:
    movzx eax, byte [rcx]
    movzx r9d, byte [rdx]
    cmp eax, r9d
    jne .diff
    test eax, eax
    jz .equal
    inc rcx
    inc rdx
    dec r8
    jnz .loop
.equal:
    xor eax, eax
    ret
.diff:
    sub eax, r9d
    ret

asm_ascii_nicmp:
    test r8, r8
    jz .equal
.loop:
    movzx eax, byte [rcx]
    movzx r9d, byte [rdx]
    cmp eax, 'A'
    jb .chk_b
    cmp eax, 'Z'
    ja .chk_b
    add eax, 32
.chk_b:
    cmp r9d, 'A'
    jb .cmp_ab
    cmp r9d, 'Z'
    ja .cmp_ab
    add r9d, 32
.cmp_ab:
    cmp eax, r9d
    jne .diff
    test eax, eax
    jz .equal
    inc rcx
    inc rdx
    dec r8
    jnz .loop
.equal:
    xor eax, eax
    ret
.diff:
    sub eax, r9d
    ret

asm_ascii_find_char:
    test rcx, rcx
    jz .not_found
    movzx edx, dl
.loop:
    movzx eax, byte [rcx]
    cmp eax, edx
    je .found
    test eax, eax
    jz .not_found
    inc rcx
    jmp .loop
.found:
    mov rax, rcx
    ret
.not_found:
    xor eax, eax
    ret

asm_ascii_to_lower:
    test rcx, rcx
    jz .done
.loop:
    mov al, [rcx]
    test al, al
    jz .done
    cmp al, 'A'
    jb .next
    cmp al, 'Z'
    ja .next
    add al, 32
    mov [rcx], al
.next:
    inc rcx
    jmp .loop
.done:
    ret

asm_utf16_len:
    xor eax, eax
    test rcx, rcx
    jz .done
.loop:
    cmp word [rcx + rax * 2], 0
    je .done
    inc rax
    jmp .loop
.done:
    ret

asm_utf16_cmp:
.loop:
    movzx eax, word [rcx]
    movzx r8d, word [rdx]
    cmp eax, r8d
    jne .diff
    test eax, eax
    jz .equal
    add rcx, 2
    add rdx, 2
    jmp .loop
.diff:
    sub eax, r8d
    ret
.equal:
    xor eax, eax
    ret

asm_utf16_icmp:
.loop:
    movzx eax, word [rcx]
    movzx r8d, word [rdx]
    cmp eax, 'A'
    jb .chk_b
    cmp eax, 'Z'
    ja .chk_b
    add eax, 32
.chk_b:
    cmp r8d, 'A'
    jb .cmp_ab
    cmp r8d, 'Z'
    ja .cmp_ab
    add r8d, 32
.cmp_ab:
    cmp eax, r8d
    jne .diff
    test eax, eax
    jz .equal
    add rcx, 2
    add rdx, 2
    jmp .loop
.diff:
    sub eax, r8d
    ret
.equal:
    xor eax, eax
    ret

asm_ascii_to_utf16:
    xor rax, rax
    test r8, r8
    jz .done
    dec r8
.loop:
    cmp rax, r8
    jae .term
    movzx r9d, byte [rcx + rax]
    test r9d, r9d
    jz .term
    mov [rdx + rax * 2], r9w
    inc rax
    jmp .loop
.term:
    mov word [rdx + rax * 2], 0
.done:
    ret

asm_utf16_to_ascii:
    xor rax, rax
    test r8, r8
    jz .done
    dec r8
.loop:
    cmp rax, r8
    jae .term
    movzx r9d, word [rcx + rax * 2]
    test r9d, r9d
    jz .term
    cmp r9d, 0x7F
    jbe .store
    mov r9d, '?'
.store:
    mov [rdx + rax], r9b
    inc rax
    jmp .loop
.term:
    mov byte [rdx + rax], 0
.done:
    ret

asm_normalize_efi_path:
    test rcx, rcx
    jz .done
.loop:
    mov ax, [rcx]
    test ax, ax
    jz .done
    cmp ax, '/'
    jne .next
    mov word [rcx], '\'
.next:
    add rcx, 2
    jmp .loop
.done:
    ret
