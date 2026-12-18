default rel
bits 64

global asm_fat_cluster_next
global asm_fat_lfn_extract
global asm_ext4_check_magic
global asm_iso9660_check_pvd
global asm_fnv1a_64

section .text

asm_fat_cluster_next:
    cmp r8d, 32
    je .fat32
    cmp r8d, 16
    je .fat16
    mov eax, edx
    mov r9d, edx
    shr r9d, 1
    add eax, r9d
    movzx eax, word [rcx + rax]
    test edx, 1
    jz .even12
    shr eax, 4
    and eax, 0x0FFF
    ret
.even12:
    and eax, 0x0FFF
    ret
.fat16:
    movzx eax, word [rcx + rdx * 2]
    ret
.fat32:
    mov eax, dword [rcx + rdx * 4]
    and eax, 0x0FFFFFFF
    ret

asm_fat_lfn_extract:
    xor eax, eax
    mov r8d, [rcx + 1]
    mov [rdx + 0], r8w
    shr r8d, 16
    mov [rdx + 2], r8w
    mov r8d, [rcx + 5]
    mov [rdx + 4], r8w
    shr r8d, 16
    mov [rdx + 6], r8w
    mov r8w, [rcx + 9]
    mov [rdx + 8], r8w

    mov r8d, [rcx + 14]
    mov [rdx + 10], r8w
    shr r8d, 16
    mov [rdx + 12], r8w
    mov r8d, [rcx + 18]
    mov [rdx + 14], r8w
    shr r8d, 16
    mov [rdx + 16], r8w
    mov r8d, [rcx + 22]
    mov [rdx + 18], r8w
    shr r8d, 16
    mov [rdx + 20], r8w

    mov r8d, [rcx + 28]
    mov [rdx + 22], r8w
    shr r8d, 16
    mov [rdx + 24], r8w
    mov word [rdx + 26], 0
    mov eax, 13
    ret

asm_ext4_check_magic:
    movzx eax, word [rcx + 0x38]
    cmp eax, 0xEF53
    jne .bad
    mov ecx, [rcx + 0x18]
    cmp ecx, 6
    ja .bad
    mov eax, 1024
    shl eax, cl
    ret
.bad:
    xor eax, eax
    ret

asm_iso9660_check_pvd:
    cmp byte [rcx], 1
    jne .bad
    cmp dword [rcx + 1], 0x30304443
    jne .bad
    cmp byte [rcx + 5], 1
    jne .bad
    cmp byte [rcx + 6], 1
    jne .bad
    mov eax, 1
    ret
.bad:
    xor eax, eax
    ret

asm_fnv1a_64:
    mov rax, 0xCBF29CE484222325
    mov r8, 0x00000100000001B3
    test rdx, rdx
    jz .done
.loop:
    movzx r9d, byte [rcx]
    xor rax, r9
    imul rax, r8
    inc rcx
    dec rdx
    jnz .loop
.done:
    ret
