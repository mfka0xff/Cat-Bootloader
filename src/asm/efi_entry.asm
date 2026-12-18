default rel
bits 64

extern catboot_main

global efi_main
global __chkstk
global _fltused
global efi_call0
global efi_call1
global efi_call2
global efi_call3
global efi_call4
global efi_call5
global efi_call6
global efi_call7
global asm_get_image_handle
global asm_get_system_table
global asm_get_boot_services
global asm_get_runtime_services

section .bss
align 8
g_image_handle:     resq 1
g_system_table:     resq 1
g_boot_services:    resq 1
g_runtime_services: resq 1

section .data
align 4
_fltused: dd 0

section .text

efi_main:
    push rbp
    mov rbp, rsp
    sub rsp, 32
    mov [g_image_handle], rcx
    mov [g_system_table], rdx
    test rdx, rdx
    jz .no_sys_table
    mov rax, [rdx + 88]
    mov [g_runtime_services], rax
    mov rax, [rdx + 96]
    mov [g_boot_services], rax
.no_sys_table:
    call catboot_main
    add rsp, 32
    pop rbp
    ret

__chkstk:
    ret

asm_get_image_handle:
    mov rax, [g_image_handle]
    ret

asm_get_system_table:
    mov rax, [g_system_table]
    ret

asm_get_boot_services:
    mov rax, [g_boot_services]
    ret

asm_get_runtime_services:
    mov rax, [g_runtime_services]
    ret

efi_call0:
    sub rsp, 40
    call rcx
    add rsp, 40
    ret

efi_call1:
    sub rsp, 40
    mov rax, rcx
    mov rcx, rdx
    call rax
    add rsp, 40
    ret

efi_call2:
    sub rsp, 40
    mov rax, rcx
    mov rcx, rdx
    mov rdx, r8
    call rax
    add rsp, 40
    ret

efi_call3:
    sub rsp, 40
    mov rax, rcx
    mov rcx, rdx
    mov rdx, r8
    mov r8, r9
    call rax
    add rsp, 40
    ret

efi_call4:
    sub rsp, 40
    mov rax, rcx
    mov rcx, rdx
    mov rdx, r8
    mov r8, r9
    mov r9, [rsp + 80]
    call rax
    add rsp, 40
    ret

efi_call5:
    push rbp
    mov rbp, rsp
    sub rsp, 48
    mov rax, rcx
    mov rcx, rdx
    mov rdx, r8
    mov r8, r9
    mov r9, [rbp + 48]
    mov r10, [rbp + 56]
    mov [rsp + 32], r10
    call rax
    add rsp, 48
    pop rbp
    ret

efi_call6:
    push rbp
    mov rbp, rsp
    sub rsp, 48
    mov rax, rcx
    mov rcx, rdx
    mov rdx, r8
    mov r8, r9
    mov r9, [rbp + 48]
    mov r10, [rbp + 56]
    mov [rsp + 32], r10
    mov r10, [rbp + 64]
    mov [rsp + 40], r10
    call rax
    add rsp, 48
    pop rbp
    ret

efi_call7:
    push rbp
    mov rbp, rsp
    sub rsp, 64
    mov rax, rcx
    mov rcx, rdx
    mov rdx, r8
    mov r8, r9
    mov r9, [rbp + 48]
    mov r10, [rbp + 56]
    mov [rsp + 32], r10
    mov r10, [rbp + 64]
    mov [rsp + 40], r10
    mov r10, [rbp + 72]
    mov [rsp + 48], r10
    call rax
    add rsp, 64
    pop rbp
    ret
