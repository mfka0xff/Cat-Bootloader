#pragma once

#include "memory.hpp"

class NvramManager {
public:
    static bool get_raw(const CHAR16* name, const EFI_GUID& guid, UniqueBuffer& out, UINT32* attrs_out = nullptr);
    static bool set_raw(const CHAR16* name, const EFI_GUID& guid, const void* data, UINTN size, UINT32 attrs);
    static bool delete_var(const CHAR16* name, const EFI_GUID& guid);

    static bool get_utf16(const CHAR16* name, const EFI_GUID& guid, CHAR16* out, UINTN max_chars);
    static bool set_utf16(const CHAR16* name, const EFI_GUID& guid, const CHAR16* str, bool persistent);

    static bool get_ascii_from_utf16(const CHAR16* name, const EFI_GUID& guid, char* out, UINTN max_chars);
    static bool set_utf16_from_ascii(const CHAR16* name, const EFI_GUID& guid, const char* str, bool persistent);

    static bool get_u32(const CHAR16* name, const EFI_GUID& guid, UINT32& out);
    static bool set_u32(const CHAR16* name, const EFI_GUID& guid, UINT32 val, bool persistent);

    static bool get_u64(const CHAR16* name, const EFI_GUID& guid, UINT64& out);
    static bool set_u64(const CHAR16* name, const EFI_GUID& guid, UINT64 val, bool persistent);

    static bool is_secure_boot_enabled();
    static bool supports_firmware_setup();
    static void reboot_to_firmware_setup();
    static void system_reset(EFI_RESET_TYPE type);

    static void publish_loader_info(UINT64 init_usec);
    static void publish_selected_entry(const char* entry_id);
    static void publish_menu_time(UINT64 menu_usec);

    static bool read_default_entry(char* out, UINTN max_chars);
    static bool write_default_entry(const char* entry_id);
    static bool read_oneshot_entry(char* out, UINTN max_chars);
    static bool read_timeout_seconds(INT32& out_seconds);
    static bool write_timeout_seconds(INT32 seconds);

    static bool has_boot_entry(const CHAR16* label);
    static bool register_self_boot_entry(const CHAR16* label, const CHAR16* loader_path, bool put_first);
};
