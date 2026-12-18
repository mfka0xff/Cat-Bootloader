default rel
bits 64

extern asm_get_boot_services
extern asm_get_runtime_services

global asm_efi_alloc_pool
global asm_efi_free_pool
global asm_efi_stall
global asm_efi_set_watchdog
global asm_efi_handle_protocol
global asm_efi_locate_protocol
global asm_efi_locate_handle_buffer
global asm_efi_connect_controller
global asm_efi_get_variable
global asm_efi_set_variable
global asm_efi_reset_system

section .text

asm_efi_alloc_pool:
    push rbp
    mov rbp, rsp
    sub rsp, 32
    push rcx
    push rdx
    push r8
    call asm_get_boot_services
    pop r8
    pop rdx
    pop rcx
    test rax, rax
    jz .err
    mov rax, [rax + 64]
    test rax, rax
    jz .err
    call rax
    add rsp, 32
    pop rbp
    ret
.err:
    mov rax, 0x8000000000000003
    add rsp, 32
    pop rbp
    ret

asm_efi_free_pool:
    push rbp
    mov rbp, rsp
    sub rsp, 32
    push rcx
    call asm_get_boot_services
    pop rcx
    test rax, rax
    jz .err
    mov rax, [rax + 72]
    test rax, rax
    jz .err
    call rax
    add rsp, 32
    pop rbp
    ret
.err:
    mov rax, 0x8000000000000003
    add rsp, 32
    pop rbp
    ret

asm_efi_stall:
    push rbp
    mov rbp, rsp
    sub rsp, 32
    push rcx
    call asm_get_boot_services
    pop rcx
    test rax, rax
    jz .err
    mov rax, [rax + 248]
    test rax, rax
    jz .err
    call rax
    add rsp, 32
    pop rbp
    ret
.err:
    mov rax, 0x8000000000000003
    add rsp, 32
    pop rbp
    ret

asm_efi_set_watchdog:
    push rbp
    mov rbp, rsp
    sub rsp, 32
    push rcx
    push rdx
    push r8
    push r9
    call asm_get_boot_services
    pop r9
    pop r8
    pop rdx
    pop rcx
    test rax, rax
    jz .err
    mov rax, [rax + 256]
    test rax, rax
    jz .err
    call rax
    add rsp, 32
    pop rbp
    ret
.err:
    mov rax, 0x8000000000000003
    add rsp, 32
    pop rbp
    ret

asm_efi_handle_protocol:
    push rbp
    mov rbp, rsp
    sub rsp, 32
    push rcx
    push rdx
    push r8
    call asm_get_boot_services
    pop r8
    pop rdx
    pop rcx
    test rax, rax
    jz .err
    mov rax, [rax + 152]
    test rax, rax
    jz .err
    call rax
    add rsp, 32
    pop rbp
    ret
.err:
    mov rax, 0x8000000000000003
    add rsp, 32
    pop rbp
    ret

asm_efi_locate_protocol:
    push rbp
    mov rbp, rsp
    sub rsp, 32
    push rcx
    push rdx
    push r8
    call asm_get_boot_services
    pop r8
    pop rdx
    pop rcx
    test rax, rax
    jz .err
    mov rax, [rax + 320]
    test rax, rax
    jz .err
    call rax
    add rsp, 32
    pop rbp
    ret
.err:
    mov rax, 0x8000000000000003
    add rsp, 32
    pop rbp
    ret

asm_efi_locate_handle_buffer:
    push rbp
    mov rbp, rsp
    sub rsp, 48
    push rcx
    push rdx
    push r8
    push r9
    call asm_get_boot_services
    pop r9
    pop r8
    pop rdx
    pop rcx
    test rax, rax
    jz .err
    mov rax, [rax + 312]
    test rax, rax
    jz .err
    mov r10, [rbp + 48]
    mov [rsp + 32], r10
    call rax
    add rsp, 48
    pop rbp
    ret
.err:
    mov rax, 0x8000000000000003
    add rsp, 48
    pop rbp
    ret

asm_efi_connect_controller:
    push rbp
    mov rbp, rsp
    sub rsp, 32
    push rcx
    push rdx
    push r8
    push r9
    call asm_get_boot_services
    pop r9
    pop r8
    pop rdx
    pop rcx
    test rax, rax
    jz .err
    mov rax, [rax + 264]
    test rax, rax
    jz .err
    call rax
    add rsp, 32
    pop rbp
    ret
.err:
    mov rax, 0x8000000000000003
    add rsp, 32
    pop rbp
    ret

asm_efi_get_variable:
    push rbp
    mov rbp, rsp
    sub rsp, 48
    push rcx
    push rdx
    push r8
    push r9
    call asm_get_runtime_services
    pop r9
    pop r8
    pop rdx
    pop rcx
    test rax, rax
    jz .err
    mov rax, [rax + 72]
    test rax, rax
    jz .err
    mov r10, [rbp + 48]
    mov [rsp + 32], r10
    call rax
    add rsp, 48
    pop rbp
    ret
.err:
    mov rax, 0x8000000000000003
    add rsp, 48
    pop rbp
    ret

asm_efi_set_variable:
    push rbp
    mov rbp, rsp
    sub rsp, 48
    push rcx
    push rdx
    push r8
    push r9
    call asm_get_runtime_services
    pop r9
    pop r8
    pop rdx
    pop rcx
    test rax, rax
    jz .err
    mov rax, [rax + 88]
    test rax, rax
    jz .err
    mov r10, [rbp + 48]
    mov [rsp + 32], r10
    call rax
    add rsp, 48
    pop rbp
    ret
.err:
    mov rax, 0x8000000000000003
    add rsp, 48
    pop rbp
    ret

asm_efi_reset_system:
    push rbp
    mov rbp, rsp
    sub rsp, 32
    push rcx
    push rdx
    push r8
    push r9
    call asm_get_runtime_services
    pop r9
    pop r8
    pop rdx
    pop rcx
    test rax, rax
    jz .err
    mov rax, [rax + 104]
    test rax, rax
    jz .err
    call rax
    add rsp, 32
    pop rbp
    ret
.err:
    mov rax, 0x8000000000000003
    add rsp, 32
    pop rbp
    ret
