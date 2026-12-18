#include "memory.hpp"

void* efi_alloc(UINTN size) {
    if (size == 0) size = 1;
    void* ptr = nullptr;
    EFI_STATUS st = asm_efi_alloc_pool(EfiLoaderData, size, &ptr);
    if (efi_is_error(st)) return nullptr;
    return ptr;
}

void* efi_alloc_zero(UINTN size) {
    void* ptr = efi_alloc(size);
    if (ptr && size > 0) {
        fast_memzero(ptr, size);
    }
    return ptr;
}

void efi_free(void* ptr) {
    if (!ptr) return;
    asm_efi_free_pool(ptr);
}

void* efi_realloc(void* ptr, UINTN old_size, UINTN new_size) {
    if (new_size == 0) {
        efi_free(ptr);
        return nullptr;
    }
    void* next = efi_alloc_zero(new_size);
    if (!next) return nullptr;
    if (ptr && old_size > 0) {
        UINTN copy_len = (old_size < new_size) ? old_size : new_size;
        fast_memcpy(next, ptr, copy_len);
        efi_free(ptr);
    }
    return next;
}

void* operator new(size_t size) {
    return efi_alloc_zero(size);
}

void* operator new[](size_t size) {
    return efi_alloc_zero(size);
}

void operator delete(void* ptr) noexcept {
    efi_free(ptr);
}

void operator delete[](void* ptr) noexcept {
    efi_free(ptr);
}

void operator delete(void* ptr, size_t) noexcept {
    efi_free(ptr);
}

void operator delete[](void* ptr, size_t) noexcept {
    efi_free(ptr);
}
