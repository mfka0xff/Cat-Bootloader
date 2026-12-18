default rel
bits 64

extern asm_ext4_check_magic

global asm_fat_parse_bpb
global asm_fat_decode_short_name
global asm_fat_short_checksum
global asm_ext_parse_superblock
global asm_ext_extent_leaf_lookup

section .text

asm_fat_parse_bpb:
    push rbx
    push r12
    push r13
    cmp word [rcx + 510], 0xAA55
    jne .fail
    movzx eax, word [rcx + 11]
    cmp eax, 512
    je .bps_ok
    cmp eax, 1024
    je .bps_ok
    cmp eax, 2048
    je .bps_ok
    cmp eax, 4096
    jne .fail
.bps_ok:
    movzx r8d, byte [rcx + 13]
    test r8d, r8d
    jz .fail
    lea r9d, [r8d - 1]
    test r8d, r9d
    jnz .fail

    movzx r9d, word [rcx + 14]
    test r9d, r9d
    jz .fail
    movzx r10d, byte [rcx + 16]
    test r10d, r10d
    jz .fail

    movzx r11d, word [rcx + 19]
    test r11d, r11d
    jnz .got_tot
    mov r11d, [rcx + 32]
.got_tot:
    test r11d, r11d
    jz .fail

    movzx ebx, word [rcx + 22]
    test ebx, ebx
    jnz .got_fsz
    mov ebx, [rcx + 36]
.got_fsz:
    test ebx, ebx
    jz .fail

    mov [rdx + 24], ax
    mov [rdx + 30], r8b
    mov [rdx + 26], r9w
    mov [rdx + 31], r10b
    mov [rdx + 0], r11d
    mov [rdx + 4], ebx

    movzx r12d, word [rcx + 17]
    mov [rdx + 28], r12w
    imul r12d, r12d, 32
    lea r13d, [eax - 1]
    add r12d, r13d
    push rdx
    mov eax, r12d
    xor edx, edx
    mov r13d, [rcx + 11]
    and r13d, 0xFFFF
    div r13d
    mov r12d, eax
    pop rdx
    mov [rdx + 12], r12d

    mov eax, r10d
    imul eax, ebx
    add eax, r9d
    add eax, r12d
    cmp r11d, eax
    jbe .fail
    mov [rdx + 16], eax

    mov r13d, r11d
    sub r13d, eax
    push rdx
    mov eax, r13d
    xor edx, edx
    div r8d
    pop rdx
    test eax, eax
    jz .fail
    mov [rdx + 20], eax

    cmp eax, 4085
    jb .is_12
    cmp eax, 65525
    jb .is_16
    mov byte [rdx + 32], 32
    mov eax, [rcx + 44]
    cmp eax, 2
    jae .store_rc
    mov eax, 2
.store_rc:
    mov [rdx + 8], eax
    mov eax, 1
    jmp .out
.is_12:
    mov byte [rdx + 32], 12
    mov dword [rdx + 8], 0
    mov eax, 1
    jmp .out
.is_16:
    mov byte [rdx + 32], 16
    mov dword [rdx + 8], 0
    mov eax, 1
    jmp .out
.fail:
    xor eax, eax
.out:
    pop r13
    pop r12
    pop rbx
    ret

asm_fat_decode_short_name:
    xor r8d, r8d
    mov r9d, 8
.trim_base:
    test r9d, r9d
    jz .copy_base
    cmp byte [rcx + r9 - 1], ' '
    jne .copy_base
    dec r9d
    jmp .trim_base
.copy_base:
    xor r10d, r10d
.base_loop:
    cmp r10d, r9d
    jae .chk_ext
    movzx eax, byte [rcx + r10]
    test r10d, r10d
    jnz .not_e5
    cmp eax, 0x05
    jne .not_e5
    mov eax, 0xE5
.not_e5:
    mov [rdx + r8 * 2], ax
    inc r8d
    inc r10d
    jmp .base_loop
.chk_ext:
    mov r9d, 11
.trim_ext:
    cmp r9d, 8
    jbe .done_str
    cmp byte [rcx + r9 - 1], ' '
    jne .emit_dot
    dec r9d
    jmp .trim_ext
.emit_dot:
    mov word [rdx + r8 * 2], '.'
    inc r8d
    mov r10d, 8
.ext_loop:
    cmp r10d, r9d
    jae .done_str
    movzx eax, byte [rcx + r10]
    mov [rdx + r8 * 2], ax
    inc r8d
    inc r10d
    jmp .ext_loop
.done_str:
    mov word [rdx + r8 * 2], 0
    mov eax, r8d
    ret

asm_fat_short_checksum:
    xor eax, eax
    xor r8d, r8d
.loop:
    mov r9d, eax
    ror r9b, 1
    add r9b, [rcx + r8]
    mov eax, r9d
    inc r8d
    cmp r8d, 11
    jb .loop
    movzx eax, al
    ret

asm_ext_parse_superblock:
    push rbx
    push r12
    mov rbx, rcx
    mov r12, rdx
    call asm_ext4_check_magic
    test eax, eax
    jz .fail
    mov [r12 + 0], eax

    mov r8d, [rbx + 0x20]
    test r8d, r8d
    jz .fail
    mov r9d, [rbx + 0x28]
    test r9d, r9d
    jz .fail
    mov r10d, [rbx + 0x00]

    mov [r12 + 4], r8d
    mov [r12 + 8], r9d
    mov [r12 + 12], r10d

    mov eax, [rbx + 0x4C]
    mov cx, 128
    cmp eax, 1
    jb .inode_ok
    mov cx, [rbx + 0x58]
    cmp cx, 128
    jae .inode_ok
    mov cx, 128
.inode_ok:
    mov [r12 + 24], cx

    mov eax, [rbx + 0x60]
    mov [r12 + 16], eax
    mov cx, 32
    test eax, 0x80
    jz .desc_ok
    mov dx, [rbx + 0xFE]
    cmp dx, 32
    jb .desc_ok
    mov cx, dx
.desc_ok:
    mov [r12 + 26], cx
    mov eax, [rbx + 0x14]
    mov [r12 + 28], eax

    mov eax, r10d
    add eax, r9d
    dec eax
    xor edx, edx
    div r9d
    mov [r12 + 20], eax
    mov eax, 1
    jmp .out
.fail:
    xor eax, eax
.out:
    pop r12
    pop rbx
    ret

asm_ext_extent_leaf_lookup:
    cmp word [rcx], 0xF30A
    jne .not_found
    cmp word [rcx + 6], 0
    jne .not_found
    movzx r8d, word [rcx + 2]
    lea r9, [rcx + 12]
    xor r10d, r10d
.loop:
    cmp r10d, r8d
    jae .not_found
    mov eax, [r9]
    movzx r11d, word [r9 + 4]
    cmp r11d, 32768
    jbe .len_ok
    sub r11d, 32768
.len_ok:
    cmp edx, eax
    jb .next
    add r11d, eax
    cmp edx, r11d
    jae .next
    mov eax, [r9 + 8]
    movzx r8d, word [r9 + 6]
    shl r8, 32
    or rax, r8
    sub edx, [r9]
    add rax, rdx
    ret
.next:
    add r9, 12
    inc r10d
    jmp .loop
.not_found:
    xor eax, eax
    ret
