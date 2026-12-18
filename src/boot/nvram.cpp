#include "nvram.hpp"

namespace {

constexpr UINT32 NV_ATTR = EFI_VARIABLE_NON_VOLATILE | EFI_VARIABLE_BOOTSERVICE_ACCESS | EFI_VARIABLE_RUNTIME_ACCESS;
constexpr UINT32 VOLATILE_ATTR = EFI_VARIABLE_BOOTSERVICE_ACCESS | EFI_VARIABLE_RUNTIME_ACCESS;

}

bool NvramManager::get_raw(const CHAR16* name, const EFI_GUID& guid, UniqueBuffer& out, UINT32* attrs_out) {
    out.reset();
    if (!name) return false;
    UINTN size = 0;
    UINT32 attrs = 0;
    EFI_STATUS st = asm_efi_get_variable(name, &guid, &attrs, &size, nullptr);
    if (st != EFI_BUFFER_TOO_SMALL || size == 0) return false;
    if (!out.alloc(size)) return false;
    st = asm_efi_get_variable(name, &guid, &attrs, &size, out.data());
    if (efi_is_error(st)) {
        out.reset();
        return false;
    }
    if (attrs_out) *attrs_out = attrs;
    return true;
}

bool NvramManager::set_raw(const CHAR16* name, const EFI_GUID& guid, const void* data, UINTN size, UINT32 attrs) {
    if (!name) return false;
    EFI_STATUS st = asm_efi_set_variable(name, &guid, attrs, size, data);
    return !efi_is_error(st);
}

bool NvramManager::delete_var(const CHAR16* name, const EFI_GUID& guid) {
    return set_raw(name, guid, nullptr, 0, NV_ATTR);
}

bool NvramManager::get_utf16(const CHAR16* name, const EFI_GUID& guid, CHAR16* out, UINTN max_chars) {
    if (!out || max_chars == 0) return false;
    out[0] = 0;
    UniqueBuffer buf;
    if (!get_raw(name, guid, buf)) return false;
    UINTN chars = buf.size() / sizeof(CHAR16);
    if (chars == 0) return false;
    const auto* src = reinterpret_cast<const CHAR16*>(buf.data());
    UINTN copy_chars = (chars < max_chars - 1) ? chars : (max_chars - 1);
    UINTN i = 0;
    for (; i < copy_chars && src[i] != 0; ++i) {
        out[i] = src[i];
    }
    out[i] = 0;
    return i > 0;
}

bool NvramManager::set_utf16(const CHAR16* name, const EFI_GUID& guid, const CHAR16* str, bool persistent) {
    if (!str) return delete_var(name, guid);
    UINTN len = asm_utf16_len(str);
    return set_raw(name, guid, str, (len + 1) * sizeof(CHAR16), persistent ? NV_ATTR : VOLATILE_ATTR);
}

bool NvramManager::get_ascii_from_utf16(const CHAR16* name, const EFI_GUID& guid, char* out, UINTN max_chars) {
    if (!out || max_chars == 0) return false;
    out[0] = 0;
    CHAR16 tmp[256];
    if (!get_utf16(name, guid, tmp, 256)) return false;
    asm_utf16_to_ascii(tmp, out, max_chars);
    return out[0] != 0;
}

bool NvramManager::set_utf16_from_ascii(const CHAR16* name, const EFI_GUID& guid, const char* str, bool persistent) {
    if (!str) return delete_var(name, guid);
    CHAR16 tmp[256];
    asm_ascii_to_utf16(str, tmp, 256);
    return set_utf16(name, guid, tmp, persistent);
}

bool NvramManager::get_u32(const CHAR16* name, const EFI_GUID& guid, UINT32& out) {
    UniqueBuffer buf;
    if (!get_raw(name, guid, buf) || buf.size() < sizeof(UINT32)) return false;
    out = asm_read_le32(buf.data());
    return true;
}

bool NvramManager::set_u32(const CHAR16* name, const EFI_GUID& guid, UINT32 val, bool persistent) {
    return set_raw(name, guid, &val, sizeof(UINT32), persistent ? NV_ATTR : VOLATILE_ATTR);
}

bool NvramManager::get_u64(const CHAR16* name, const EFI_GUID& guid, UINT64& out) {
    UniqueBuffer buf;
    if (!get_raw(name, guid, buf) || buf.size() < sizeof(UINT64)) return false;
    out = asm_read_le64(buf.data());
    return true;
}

bool NvramManager::set_u64(const CHAR16* name, const EFI_GUID& guid, UINT64 val, bool persistent) {
    return set_raw(name, guid, &val, sizeof(UINT64), persistent ? NV_ATTR : VOLATILE_ATTR);
}

bool NvramManager::is_secure_boot_enabled() {
    UniqueBuffer buf;
    if (!get_raw(u"SecureBoot", EFI_GLOBAL_VARIABLE_GUID, buf) || buf.size() < 1) return false;
    return buf.data()[0] == 1;
}

bool NvramManager::supports_firmware_setup() {
    UINT64 sup = 0;
    if (!get_u64(u"OsIndicationsSupported", EFI_GLOBAL_VARIABLE_GUID, sup)) return false;
    return (sup & 1ULL) != 0;
}

void NvramManager::reboot_to_firmware_setup() {
    UINT64 cur = 0;
    get_u64(u"OsIndications", EFI_GLOBAL_VARIABLE_GUID, cur);
    cur |= 1ULL;
    set_u64(u"OsIndications", EFI_GLOBAL_VARIABLE_GUID, cur, true);
    system_reset(EfiResetCold);
}

void NvramManager::system_reset(EFI_RESET_TYPE type) {
    asm_efi_reset_system(type, EFI_SUCCESS, 0, nullptr);
    if (type == EfiResetCold) {
        asm_efi_reset_system(EfiResetWarm, EFI_SUCCESS, 0, nullptr);
    }
}

void NvramManager::publish_loader_info(UINT64 init_usec) {
    set_utf16(u"LoaderInfo", LOADER_GUID, u"CatBoot 1.0", false);
    set_utf16(u"CatBootVersion", CATBOOT_VENDOR_GUID, u"CatBoot 1.0.0", false);
    char num[32];
    asm_format_i64_ascii(static_cast<INT64>(init_usec), num, sizeof(num));
    set_utf16_from_ascii(u"LoaderTimeInitUSec", LOADER_GUID, num, false);
    UINT64 features = 0x1F;
    set_u64(u"LoaderFeatures", LOADER_GUID, features, false);
}

void NvramManager::publish_selected_entry(const char* entry_id) {
    if (!entry_id || !*entry_id) return;
    set_utf16_from_ascii(u"LoaderEntrySelected", LOADER_GUID, entry_id, false);
    set_utf16_from_ascii(u"CatBootLastEntry", CATBOOT_VENDOR_GUID, entry_id, true);
}

void NvramManager::publish_menu_time(UINT64 menu_usec) {
    char num[32];
    asm_format_i64_ascii(static_cast<INT64>(menu_usec), num, sizeof(num));
    set_utf16_from_ascii(u"LoaderTimeMenuUSec", LOADER_GUID, num, false);
}

bool NvramManager::read_default_entry(char* out, UINTN max_chars) {
    if (get_ascii_from_utf16(u"LoaderEntryDefault", LOADER_GUID, out, max_chars)) return true;
    return get_ascii_from_utf16(u"CatBootDefaultEntry", CATBOOT_VENDOR_GUID, out, max_chars);
}

bool NvramManager::write_default_entry(const char* entry_id) {
    bool ok1 = set_utf16_from_ascii(u"LoaderEntryDefault", LOADER_GUID, entry_id, true);
    bool ok2 = set_utf16_from_ascii(u"CatBootDefaultEntry", CATBOOT_VENDOR_GUID, entry_id, true);
    return ok1 || ok2;
}

bool NvramManager::read_oneshot_entry(char* out, UINTN max_chars) {
    bool ok = get_ascii_from_utf16(u"LoaderEntryOneShot", LOADER_GUID, out, max_chars);
    if (ok) {
        delete_var(u"LoaderEntryOneShot", LOADER_GUID);
    }
    return ok;
}

bool NvramManager::read_timeout_seconds(INT32& out_seconds) {
    char buf[32];
    if (get_ascii_from_utf16(u"LoaderConfigTimeout", LOADER_GUID, buf, sizeof(buf))) {
        INT64 v = 0;
        if (asm_parse_i64_ascii(buf, &v)) {
            out_seconds = static_cast<INT32>(v);
            return true;
        }
    }
    if (get_ascii_from_utf16(u"CatBootTimeout", CATBOOT_VENDOR_GUID, buf, sizeof(buf))) {
        INT64 v = 0;
        if (asm_parse_i64_ascii(buf, &v)) {
            out_seconds = static_cast<INT32>(v);
            return true;
        }
    }
    return false;
}

bool NvramManager::write_timeout_seconds(INT32 seconds) {
    char buf[32];
    asm_format_i64_ascii(seconds, buf, sizeof(buf));
    bool ok1 = set_utf16_from_ascii(u"LoaderConfigTimeout", LOADER_GUID, buf, true);
    bool ok2 = set_utf16_from_ascii(u"CatBootTimeout", CATBOOT_VENDOR_GUID, buf, true);
    return ok1 || ok2;
}

bool NvramManager::has_boot_entry(const CHAR16* label) {
    UniqueBuffer order_buf;
    if (!get_raw(u"BootOrder", EFI_GLOBAL_VARIABLE_GUID, order_buf)) return false;
    UINTN count = order_buf.size() / sizeof(UINT16);
    const auto* order = reinterpret_cast<const UINT16*>(order_buf.data());
    CHAR16 var_name[16];
    for (UINTN i = 0; i < count; ++i) {
        asm_format_boot_var_name(order[i], var_name);
        UniqueBuffer opt_buf;
        if (!get_raw(var_name, EFI_GLOBAL_VARIABLE_GUID, opt_buf)) continue;
        if (opt_buf.size() <= sizeof(EFI_LOAD_OPTION) + 2) continue;
        const auto* desc = reinterpret_cast<const CHAR16*>(opt_buf.data() + sizeof(EFI_LOAD_OPTION));
        UINTN max_desc = (opt_buf.size() - sizeof(EFI_LOAD_OPTION)) / sizeof(CHAR16);
        bool terminated = false;
        for (UINTN k = 0; k < max_desc; ++k) {
            if (desc[k] == 0) {
                terminated = true;
                break;
            }
        }
        if (terminated && asm_utf16_icmp(desc, label) == 0) {
            return true;
        }
    }
    return false;
}

bool NvramManager::register_self_boot_entry(const CHAR16* label, const CHAR16* loader_path, bool put_first) {
    if (!label || !loader_path) return false;
    auto* bs = asm_get_boot_services();
    EFI_HANDLE img = asm_get_image_handle();
    if (!bs || !bs->HandleProtocol || !img) return false;

    EFI_LOADED_IMAGE_PROTOCOL* loaded = nullptr;
    EFI_STATUS st = asm_efi_handle_protocol(img, &EFI_LOADED_IMAGE_PROTOCOL_GUID, reinterpret_cast<void**>(&loaded));
    if (efi_is_error(st) || !loaded || !loaded->DeviceHandle) return false;

    EFI_DEVICE_PATH_PROTOCOL* dev_dp = nullptr;
    st = asm_efi_handle_protocol(loaded->DeviceHandle, &EFI_DEVICE_PATH_PROTOCOL_GUID, reinterpret_cast<void**>(&dev_dp));
    if (efi_is_error(st) || !dev_dp) return false;

    const auto* hd_node = static_cast<const HARDDRIVE_DEVICE_PATH*>(asm_dp_find_node(dev_dp, MEDIA_DEVICE_PATH, MEDIA_HARDDRIVE_DP));
    UINTN dev_dp_bytes = asm_dp_byte_len(dev_dp);
    UINTN path_chars = asm_utf16_len(loader_path) + 1;
    UINTN fp_node_len = 4 + path_chars * sizeof(CHAR16);
    UINTN end_node_len = 4;
    UINTN prefix_len = hd_node ? sizeof(HARDDRIVE_DEVICE_PATH) : ((dev_dp_bytes >= 4) ? (dev_dp_bytes - 4) : 0);
    UINTN dp_list_len = prefix_len + fp_node_len + end_node_len;

    UINTN desc_bytes = (asm_utf16_len(label) + 1) * sizeof(CHAR16);
    UINTN total_size = sizeof(EFI_LOAD_OPTION) + desc_bytes + dp_list_len;

    UniqueBuffer opt_buf(total_size);
    if (!opt_buf.valid()) return false;

    UINT8* p = opt_buf.data();
    auto* opt = reinterpret_cast<EFI_LOAD_OPTION*>(p);
    opt->Attributes = LOAD_OPTION_ACTIVE;
    opt->FilePathListLength = static_cast<UINT16>(dp_list_len);
    fast_memcpy(p + sizeof(EFI_LOAD_OPTION), label, desc_bytes);
    asm_dp_build_file_dp(
        p + sizeof(EFI_LOAD_OPTION) + desc_bytes,
        hd_node ? static_cast<const void*>(hd_node) : static_cast<const void*>(dev_dp),
        prefix_len,
        loader_path,
        path_chars
    );

    UINT16 free_id = 0xFFFF;
    CHAR16 var_name[16];
    for (UINT32 cand = 0; cand < 0x1000; ++cand) {
        asm_format_boot_var_name(static_cast<UINT16>(cand), var_name);
        UniqueBuffer probe;
        if (!get_raw(var_name, EFI_GLOBAL_VARIABLE_GUID, probe)) {
            free_id = static_cast<UINT16>(cand);
            break;
        }
    }
    if (free_id == 0xFFFF) return false;

    asm_format_boot_var_name(free_id, var_name);
    if (!set_raw(var_name, EFI_GLOBAL_VARIABLE_GUID, opt_buf.data(), total_size, NV_ATTR)) {
        return false;
    }

    UniqueBuffer order_buf;
    get_raw(u"BootOrder", EFI_GLOBAL_VARIABLE_GUID, order_buf);
    UINTN old_count = order_buf.size() / sizeof(UINT16);
    PodVector<UINT16> new_order;
    if (put_first) new_order.push_back(free_id);
    const auto* old_ids = reinterpret_cast<const UINT16*>(order_buf.data());
    for (UINTN i = 0; i < old_count; ++i) {
        if (old_ids[i] != free_id) new_order.push_back(old_ids[i]);
    }
    if (!put_first) new_order.push_back(free_id);

    return set_raw(u"BootOrder", EFI_GLOBAL_VARIABLE_GUID, new_order.data(), new_order.size() * sizeof(UINT16), NV_ATTR);
}
