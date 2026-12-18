default rel
bits 64

extern asm_crc32_ieee
extern fast_memcpy

global asm_guid_equal
global asm_guid_is_zero
global asm_bswap16
global asm_bswap32
global asm_bswap64
global asm_read_le16
global asm_read_le32
global asm_read_le64
global asm_read_be32
global asm_validate_pe_efi_x64
global asm_validate_gpt_header

section .text

asm_guid_equal:
    movdqu xmm0, [rcx]
    movdqu xmm1, [rdx]
    pcmpeqb xmm0, xmm1
    pmovmskb eax, xmm0
    cmp eax, 0xFFFF
    sete al
    movzx eax, al
    ret

asm_guid_is_zero:
    movdqu xmm0, [rcx]
    pxor xmm1, xmm1
    pcmpeqb xmm0, xmm1
    pmovmskb eax, xmm0
    cmp eax, 0xFFFF
    sete al
    movzx eax, al
    ret

asm_bswap16:
    mov eax, ecx
    xchg al, ah
    movzx eax, ax
    ret

asm_bswap32:
    mov eax, ecx
    bswap eax
    ret

asm_bswap64:
    mov rax, rcx
    bswap rax
    ret

asm_read_le16:
    movzx eax, word [rcx]
    ret

asm_read_le32:
    mov eax, dword [rcx]
    ret

asm_read_le64:
    mov rax, qword [rcx]
    ret

asm_read_be32:
    mov eax, dword [rcx]
    bswap eax
    ret

asm_validate_pe_efi_x64:
    cmp rdx, 256
    jb .invalid
    movzx eax, word [rcx]
    cmp ax, 0x5A4D
    jne .invalid
    mov eax, dword [rcx + 60]
    cmp eax, 64
    jb .invalid
    mov r8d, eax
    add r8, 128
    cmp r8, rdx
    ja .invalid
    lea r9, [rcx + rax]
    cmp dword [r9], 0x00004550
    jne .invalid
    cmp word [r9 + 4], 0x8664
    jne .invalid
    cmp word [r9 + 24], 0x020B
    jne .invalid
    movzx eax, word [r9 + 92]
    cmp eax, 10
    je .valid
    cmp eax, 11
    je .valid
    cmp eax, 12
    je .valid
.invalid:
    xor eax, eax
    ret
.valid:
    mov eax, 1
    ret

asm_validate_gpt_header:
    push rbp
    mov rbp, rsp
    push rbx
    push r12
    sub rsp, 160
    mov rbx, rcx
    mov r12, rdx
    mov rax, 0x5452415020494645
    cmp [rbx], rax
    jne .fail
    mov eax, [rbx + 12]
    cmp eax, 92
    jb .fail
    cmp eax, 128
    ja .fail
    cmp [rbx + 24], r12
    jne .fail
    lea rcx, [rsp + 32]
    mov rdx, rbx
    mov r8d, eax
    call fast_memcpy
    mov r8d, [rbx + 12]
    mov dword [rsp + 32 + 16], 0
    xor ecx, ecx
    lea rdx, [rsp + 32]
    call asm_crc32_ieee
    cmp eax, [rbx + 16]
    jne .fail
    mov eax, 1
    jmp .out
.fail:
    xor eax, eax
.out:
    add rsp, 160
    pop r12
    pop rbx
    pop rbp
    ret
