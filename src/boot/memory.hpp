#pragma once

#include "asm_bridge.hpp"

void* efi_alloc(UINTN size);
void* efi_alloc_zero(UINTN size);
void efi_free(void* ptr);
void* efi_realloc(void* ptr, UINTN old_size, UINTN new_size);

class UniqueBuffer {
public:
    UniqueBuffer() = default;
    explicit UniqueBuffer(UINTN size) { alloc(size); }
    ~UniqueBuffer() { reset(); }

    UniqueBuffer(const UniqueBuffer&) = delete;
    UniqueBuffer& operator=(const UniqueBuffer&) = delete;

    UniqueBuffer(UniqueBuffer&& other) noexcept
        : data_(other.data_), size_(other.size_) {
        other.data_ = nullptr;
        other.size_ = 0;
    }

    UniqueBuffer& operator=(UniqueBuffer&& other) noexcept {
        if (this != &other) {
            reset();
            data_ = other.data_;
            size_ = other.size_;
            other.data_ = nullptr;
            other.size_ = 0;
        }
        return *this;
    }

    bool alloc(UINTN size) {
        reset();
        if (size == 0) return true;
        data_ = static_cast<UINT8*>(efi_alloc_zero(size));
        if (!data_) return false;
        size_ = size;
        return true;
    }

    void reset() {
        if (data_) {
            efi_free(data_);
            data_ = nullptr;
        }
        size_ = 0;
    }

    UINT8* release() {
        UINT8* p = data_;
        data_ = nullptr;
        size_ = 0;
        return p;
    }

    UINT8* data() { return data_; }
    const UINT8* data() const { return data_; }
    UINTN size() const { return size_; }
    bool valid() const { return data_ != nullptr; }

private:
    UINT8* data_ = nullptr;
    UINTN size_ = 0;
};

template <typename T>
class PodVector {
public:
    PodVector() = default;
    ~PodVector() { clear_and_free(); }

    PodVector(const PodVector&) = delete;
    PodVector& operator=(const PodVector&) = delete;

    PodVector(PodVector&& other) noexcept
        : items_(other.items_), count_(other.count_), cap_(other.cap_) {
        other.items_ = nullptr;
        other.count_ = 0;
        other.cap_ = 0;
    }

    PodVector& operator=(PodVector&& other) noexcept {
        if (this != &other) {
            clear_and_free();
            items_ = other.items_;
            count_ = other.count_;
            cap_ = other.cap_;
            other.items_ = nullptr;
            other.count_ = 0;
            other.cap_ = 0;
        }
        return *this;
    }

    bool reserve(UINTN new_cap) {
        if (new_cap <= cap_) return true;
        UINTN old_bytes = cap_ * sizeof(T);
        UINTN new_bytes = new_cap * sizeof(T);
        T* next = static_cast<T*>(efi_realloc(items_, old_bytes, new_bytes));
        if (!next) return false;
        items_ = next;
        cap_ = new_cap;
        return true;
    }

    bool push_back(const T& val) {
        if (count_ == cap_) {
            UINTN next_cap = (cap_ == 0) ? 16 : (cap_ * 2);
            if (!reserve(next_cap)) return false;
        }
        fast_memcpy(&items_[count_], &val, sizeof(T));
        ++count_;
        return true;
    }

    void clear() { count_ = 0; }

    void clear_and_free() {
        if (items_) {
            efi_free(items_);
            items_ = nullptr;
        }
        count_ = 0;
        cap_ = 0;
    }

    void erase_at(UINTN idx) {
        if (idx >= count_) return;
        for (UINTN i = idx + 1; i < count_; ++i) {
            fast_memcpy(&items_[i - 1], &items_[i], sizeof(T));
        }
        --count_;
    }

    UINTN size() const { return count_; }
    bool empty() const { return count_ == 0; }
    T* data() { return items_; }
    const T* data() const { return items_; }
    T& operator[](UINTN i) { return items_[i]; }
    const T& operator[](UINTN i) const { return items_[i]; }
    T* begin() { return items_; }
    T* end() { return items_ + count_; }
    const T* begin() const { return items_; }
    const T* end() const { return items_ + count_; }

private:
    T* items_ = nullptr;
    UINTN count_ = 0;
    UINTN cap_ = 0;
};
