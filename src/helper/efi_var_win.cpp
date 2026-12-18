#include "efi_var_platform.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winioctl.h>
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace {

constexpr const wchar_t* EFI_GLOBAL_GUID_W = L"{8BE4DF61-93CA-11D2-AA0D-00E098032B8C}";
constexpr GUID GPT_ESP_WIN_GUID = {0xC12A7328, 0xF81F, 0x11D2, {0xBA, 0x4B, 0x00, 0xA0, 0xC9, 0x3E, 0xC9, 0x3B}};

std::string utf16_to_utf8(const wchar_t* ws, size_t max_chars = 1024) {
    if (!ws || !*ws) return {};
    size_t len = 0;
    while (len < max_chars && ws[len] != 0) ++len;
    if (len == 0) return {};
    int needed = WideCharToMultiByte(CP_UTF8, 0, ws, static_cast<int>(len), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws, static_cast<int>(len), out.data(), needed, nullptr, nullptr);
    return out;
}

std::wstring utf8_to_utf16(const std::string& s) {
    if (s.empty()) return {};
    UINT cp = CP_UTF8;
    int needed = MultiByteToWideChar(cp, MB_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (needed <= 0) {
        cp = CP_ACP;
        needed = MultiByteToWideChar(cp, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    }
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(cp, 0, s.data(), static_cast<int>(s.size()), out.data(), needed);
    return out;
}

std::wstring format_boot_name(uint16_t id) {
    wchar_t buf[16];
    std::swprintf(buf, 16, L"Boot%04X", static_cast<unsigned>(id));
    return buf;
}

bool read_efi_var(const wchar_t* name, std::vector<uint8_t>& out) {
    out.clear();
    std::vector<uint8_t> tmp(8192);
    DWORD sz = GetFirmwareEnvironmentVariableW(name, EFI_GLOBAL_GUID_W, tmp.data(), static_cast<DWORD>(tmp.size()));
    if (sz == 0) {
        if (GetLastError() == ERROR_INSUFFICIENT_BUFFER) {
            tmp.resize(65536);
            sz = GetFirmwareEnvironmentVariableW(name, EFI_GLOBAL_GUID_W, tmp.data(), static_cast<DWORD>(tmp.size()));
        }
        if (sz == 0) return false;
    }
    tmp.resize(sz);
    out = std::move(tmp);
    return true;
}

bool write_efi_var(const wchar_t* name, const void* data, DWORD size) {
    return SetFirmwareEnvironmentVariableW(name, EFI_GLOBAL_GUID_W, const_cast<void*>(data), size) != 0;
}

void parse_load_option(uint16_t id, const std::vector<uint8_t>& raw, BootEntryInfo& out) {
    out = BootEntryInfo{};
    out.id = id;
    if (raw.size() < 6) return;
    uint32_t attrs = 0;
    uint16_t fp_len = 0;
    std::memcpy(&attrs, raw.data(), 4);
    std::memcpy(&fp_len, raw.data() + 4, 2);
    out.active = (attrs & 1U) != 0;

    size_t desc_off = 6;
    size_t desc_chars = 0;
    while (desc_off + (desc_chars + 1) * 2 <= raw.size()) {
        wchar_t ch = 0;
        std::memcpy(&ch, raw.data() + desc_off + desc_chars * 2, 2);
        if (ch == 0) break;
        ++desc_chars;
    }
    if (desc_chars > 0) {
        std::wstring ws(desc_chars, L'\0');
        std::memcpy(ws.data(), raw.data() + desc_off, desc_chars * 2);
        out.label = utf16_to_utf8(ws.c_str(), desc_chars);
    }

    size_t dp_off = desc_off + (desc_chars + 1) * 2;
    size_t dp_end = std::min(raw.size(), dp_off + static_cast<size_t>(fp_len));
    while (dp_off + 4 <= dp_end) {
        uint8_t type = raw[dp_off];
        uint8_t subtype = raw[dp_off + 1];
        uint16_t len = static_cast<uint16_t>(raw[dp_off + 2]) | (static_cast<uint16_t>(raw[dp_off + 3]) << 8);
        if (len < 4 || dp_off + len > dp_end) break;
        if (type == 4 && subtype == 4 && len > 4) {
            size_t pchars = (len - 4) / 2;
            std::wstring pws(pchars, L'\0');
            std::memcpy(pws.data(), raw.data() + dp_off + 4, pchars * 2);
            while (!pws.empty() && pws.back() == L'\0') pws.pop_back();
            std::string path_u8 = utf16_to_utf8(pws.c_str(), pws.size());
            if (!out.path.empty()) out.path += " ";
            out.path += path_u8;
        }
        if (type == 0x7F && subtype == 0xFF) break;
        dp_off += len;
    }

    std::string low_label = out.label;
    std::string low_path = out.path;
    std::transform(low_label.begin(), low_label.end(), low_label.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::transform(low_path.begin(), low_path.end(), low_path.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    out.is_catboot = (low_label.find("cat boot") != std::string::npos || low_label.find("catboot") != std::string::npos || low_path.find("catbootx64.efi") != std::string::npos);
}

std::vector<uint8_t> build_load_option(const std::wstring& label, const EspVolumeInfo& esp, const std::wstring& efi_rel_path) {
    std::vector<uint8_t> dp;
    uint8_t hd[42]{};
    hd[0] = 0x04;
    hd[1] = 0x01;
    hd[2] = 42;
    hd[3] = 0;
    std::memcpy(hd + 4, &esp.part_number, 4);
    std::memcpy(hd + 8, &esp.start_lba, 8);
    std::memcpy(hd + 16, &esp.size_lba, 8);
    std::memcpy(hd + 24, esp.part_guid, 16);
    hd[40] = 0x02;
    hd[41] = 0x02;
    dp.insert(dp.end(), hd, hd + 42);

    uint16_t fp_len = static_cast<uint16_t>(4 + (efi_rel_path.size() + 1) * 2);
    dp.push_back(0x04);
    dp.push_back(0x04);
    dp.push_back(static_cast<uint8_t>(fp_len & 0xFF));
    dp.push_back(static_cast<uint8_t>((fp_len >> 8) & 0xFF));
    const auto* path_bytes = reinterpret_cast<const uint8_t*>(efi_rel_path.c_str());
    dp.insert(dp.end(), path_bytes, path_bytes + (efi_rel_path.size() + 1) * 2);

    dp.push_back(0x7F);
    dp.push_back(0xFF);
    dp.push_back(0x04);
    dp.push_back(0x00);

    std::vector<uint8_t> opt;
    uint32_t attrs = 1;
    uint16_t dp_len = static_cast<uint16_t>(dp.size());
    opt.insert(opt.end(), reinterpret_cast<uint8_t*>(&attrs), reinterpret_cast<uint8_t*>(&attrs) + 4);
    opt.insert(opt.end(), reinterpret_cast<uint8_t*>(&dp_len), reinterpret_cast<uint8_t*>(&dp_len) + 2);
    const auto* lbl_bytes = reinterpret_cast<const uint8_t*>(label.c_str());
    opt.insert(opt.end(), lbl_bytes, lbl_bytes + (label.size() + 1) * 2);
    opt.insert(opt.end(), dp.begin(), dp.end());
    return opt;
}

bool ensure_dir_recursive(const std::wstring& dir) {
    if (CreateDirectoryW(dir.c_str(), nullptr)) return true;
    DWORD err = GetLastError();
    return err == ERROR_ALREADY_EXISTS;
}

}

bool platform_init_privilege(std::string& err) {
    FIRMWARE_TYPE ft = FirmwareTypeUnknown;
    if (GetFirmwareType(&ft) && ft != FirmwareTypeUefi) {
        err = "System is not booted in UEFI mode.";
        return false;
    }

    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) {
        err = "OpenProcessToken failed.";
        return false;
    }
    LUID luid{};
    if (!LookupPrivilegeValueW(nullptr, L"SeSystemEnvironmentPrivilege", &luid)) {
        CloseHandle(token);
        err = "LookupPrivilegeValue failed.";
        return false;
    }
    TOKEN_PRIVILEGES tp{};
    tp.PrivilegeCount = 1;
    tp.Privileges[0].Luid = luid;
    tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    BOOL ok = AdjustTokenPrivileges(token, FALSE, &tp, sizeof(tp), nullptr, nullptr);
    DWORD last_err = GetLastError();
    CloseHandle(token);
    if (!ok || last_err == ERROR_NOT_ALL_ASSIGNED) {
        err = "Administrator privileges required (SeSystemEnvironmentPrivilege denied).";
        return false;
    }
    return true;
}

bool platform_read_status(SystemEfiStatus& out, std::string& err) {
    out = SystemEfiStatus{};
    FIRMWARE_TYPE ft = FirmwareTypeUnknown;
    out.is_uefi = GetFirmwareType(&ft) && (ft == FirmwareTypeUefi);
    if (!out.is_uefi) {
        err = "System firmware is not UEFI.";
        return false;
    }

    std::string priv_err;
    out.has_privilege = platform_init_privilege(priv_err);
    if (!out.has_privilege) {
        err = priv_err;
        return false;
    }

    std::vector<uint8_t> sb;
    if (read_efi_var(L"SecureBoot", sb) && !sb.empty()) {
        out.secure_boot = (sb[0] == 1);
    }

    std::vector<uint8_t> bc;
    if (read_efi_var(L"BootCurrent", bc) && bc.size() >= 2) {
        out.has_boot_current = true;
        std::memcpy(&out.boot_current, bc.data(), 2);
    }

    std::vector<uint8_t> bn;
    if (read_efi_var(L"BootNext", bn) && bn.size() >= 2) {
        out.has_boot_next = true;
        std::memcpy(&out.boot_next, bn.data(), 2);
    }

    std::vector<uint8_t> bo;
    if (read_efi_var(L"BootOrder", bo)) {
        size_t cnt = bo.size() / 2;
        for (size_t i = 0; i < cnt; ++i) {
            uint16_t id = 0;
            std::memcpy(&id, bo.data() + i * 2, 2);
            out.boot_order.push_back(id);
        }
    }

    for (uint16_t id : out.boot_order) {
        std::vector<uint8_t> opt;
        if (read_efi_var(format_boot_name(id).c_str(), opt)) {
            BootEntryInfo info;
            parse_load_option(id, opt, info);
            out.entries.push_back(std::move(info));
        }
    }

    for (uint32_t cand = 0; cand <= 0x0040; ++cand) {
        uint16_t id = static_cast<uint16_t>(cand);
        if (std::find(out.boot_order.begin(), out.boot_order.end(), id) != out.boot_order.end()) continue;
        std::vector<uint8_t> opt;
        if (read_efi_var(format_boot_name(id).c_str(), opt)) {
            BootEntryInfo info;
            parse_load_option(id, opt, info);
            out.entries.push_back(std::move(info));
        }
    }

    return true;
}

bool platform_find_esps(std::vector<EspVolumeInfo>& out, std::string& err) {
    out.clear();
    wchar_t vol_name[MAX_PATH]{};
    HANDLE hfind = FindFirstVolumeW(vol_name, MAX_PATH);
    if (hfind == INVALID_HANDLE_VALUE) {
        err = "FindFirstVolumeW failed.";
        return false;
    }

    do {
        std::wstring vpath(vol_name);
        std::wstring dev_path = vpath;
        if (!dev_path.empty() && dev_path.back() == L'\\') dev_path.pop_back();

        HANDLE hvol = CreateFileW(dev_path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (hvol == INVALID_HANDLE_VALUE) continue;

        PARTITION_INFORMATION_EX pinfo{};
        DWORD bytes = 0;
        BOOL ok = DeviceIoControl(hvol, IOCTL_DISK_GET_PARTITION_INFO_EX, nullptr, 0, &pinfo, sizeof(pinfo), &bytes, nullptr);
        CloseHandle(hvol);

        if (ok && pinfo.PartitionStyle == PARTITION_STYLE_GPT &&
            std::memcmp(&pinfo.Gpt.PartitionType, &GPT_ESP_WIN_GUID, sizeof(GUID)) == 0) {
            EspVolumeInfo info{};
            info.mount_path = utf16_to_utf8(vpath.c_str());
            info.part_number = pinfo.PartitionNumber;
            info.start_lba = static_cast<uint64_t>(pinfo.StartingOffset.QuadPart) / 512ULL;
            info.size_lba = static_cast<uint64_t>(pinfo.PartitionLength.QuadPart) / 512ULL;
            std::memcpy(info.part_guid, &pinfo.Gpt.PartitionId, 16);

            wchar_t mount_names[1024]{};
            DWORD mlen = 0;
            std::string label_desc = info.mount_path;
            if (GetVolumePathNamesForVolumeNameW(vpath.c_str(), mount_names, 1024, &mlen) && mount_names[0] != 0) {
                label_desc = utf16_to_utf8(mount_names);
            }
            info.device_desc = "GPT Partition #" + std::to_string(info.part_number) + " (" + label_desc + ")";
            out.push_back(std::move(info));
        }
    } while (FindNextVolumeW(hfind, vol_name, MAX_PATH));

    FindVolumeClose(hfind);
    if (out.empty()) {
        err = "No GPT EFI System Partition found (Administrator rights may be required).";
        return false;
    }
    return true;
}

bool platform_install_catboot(
    const std::string& efi_src_path,
    const EspVolumeInfo& esp,
    bool put_first,
    bool also_fallback,
    std::string& out_msg,
    std::string& err
) {
    if (!platform_init_privilege(err)) return false;

    std::wstring src_w = utf8_to_utf16(efi_src_path);
    if (GetFileAttributesW(src_w.c_str()) == INVALID_FILE_ATTRIBUTES) {
        err = "Source EFI binary not found: " + efi_src_path;
        return false;
    }

    std::wstring esp_root = utf8_to_utf16(esp.mount_path);
    if (esp_root.empty()) {
        err = "Invalid ESP mount path.";
        return false;
    }
    if (esp_root.back() != L'\\') esp_root.push_back(L'\\');

    std::wstring efi_dir = esp_root + L"EFI";
    std::wstring cat_dir = efi_dir + L"\\CatBoot";
    std::wstring dst_efi = cat_dir + L"\\catbootx64.efi";

    if (!ensure_dir_recursive(efi_dir) || !ensure_dir_recursive(cat_dir)) {
        err = "Failed to create \\EFI\\CatBoot directory on ESP (Administrator rights required).";
        return false;
    }
    if (!CopyFileW(src_w.c_str(), dst_efi.c_str(), FALSE)) {
        err = "Failed to copy catbootx64.efi to ESP (error " + std::to_string(GetLastError()) + ").";
        return false;
    }

    if (also_fallback) {
        std::wstring boot_dir = efi_dir + L"\\BOOT";
        if (ensure_dir_recursive(boot_dir)) {
            std::wstring fb_efi = boot_dir + L"\\BOOTX64.EFI";
            CopyFileW(src_w.c_str(), fb_efi.c_str(), FALSE);
        }
    }

    SystemEfiStatus st;
    std::string st_err;
    platform_read_status(st, st_err);

    uint16_t target_id = 0xFFFF;
    for (const auto& e : st.entries) {
        if (e.is_catboot) {
            target_id = e.id;
            break;
        }
    }
    if (target_id == 0xFFFF) {
        for (uint32_t cand = 0; cand < 0x1000; ++cand) {
            std::vector<uint8_t> probe;
            if (!read_efi_var(format_boot_name(static_cast<uint16_t>(cand)).c_str(), probe)) {
                target_id = static_cast<uint16_t>(cand);
                break;
            }
        }
    }
    if (target_id == 0xFFFF) {
        err = "No free Boot#### NVRAM slot available.";
        return false;
    }

    auto opt = build_load_option(L"Cat Bootloader", esp, L"\\EFI\\CatBoot\\catbootx64.efi");
    if (!write_efi_var(format_boot_name(target_id).c_str(), opt.data(), static_cast<DWORD>(opt.size()))) {
        err = "SetFirmwareEnvironmentVariableW failed for Boot#### (error " + std::to_string(GetLastError()) + ").";
        return false;
    }

    std::vector<uint16_t> new_order;
    if (put_first) new_order.push_back(target_id);
    for (uint16_t id : st.boot_order) {
        if (id != target_id) new_order.push_back(id);
    }
    if (!put_first) new_order.push_back(target_id);

    if (!platform_set_boot_order(new_order, err)) return false;

    char hex[16];
    std::snprintf(hex, sizeof(hex), "Boot%04X", static_cast<unsigned>(target_id));
    out_msg = std::string("Installed CatBoot to ESP and registered NVRAM entry ") + hex + " (Cat Bootloader).";
    return true;
}

bool platform_uninstall_catboot(
    bool remove_files,
    const std::vector<EspVolumeInfo>& esps,
    std::string& out_msg,
    std::string& err
) {
    SystemEfiStatus st;
    if (!platform_read_status(st, err)) return false;

    std::vector<uint16_t> removed;
    for (const auto& e : st.entries) {
        if (e.is_catboot) {
            if (write_efi_var(format_boot_name(e.id).c_str(), nullptr, 0)) {
                removed.push_back(e.id);
            }
        }
    }

    std::vector<uint16_t> new_order;
    for (uint16_t id : st.boot_order) {
        if (std::find(removed.begin(), removed.end(), id) == removed.end()) {
            new_order.push_back(id);
        }
    }
    if (new_order.size() != st.boot_order.size()) {
        if (!platform_set_boot_order(new_order, err)) return false;
    }

    if (remove_files) {
        for (const auto& esp : esps) {
            std::wstring esp_root = utf8_to_utf16(esp.mount_path);
            if (esp_root.empty()) continue;
            if (esp_root.back() != L'\\') esp_root.push_back(L'\\');
            DeleteFileW((esp_root + L"EFI\\CatBoot\\catbootx64.efi").c_str());
            RemoveDirectoryW((esp_root + L"EFI\\CatBoot").c_str());
        }
    }

    out_msg = "Removed " + std::to_string(removed.size()) + " CatBoot NVRAM entry(ies).";
    return true;
}

bool platform_set_boot_order(const std::vector<uint16_t>& order, std::string& err) {
    if (!platform_init_privilege(err)) return false;
    if (order.empty()) {
        if (!write_efi_var(L"BootOrder", nullptr, 0)) {
            err = "Failed to clear BootOrder.";
            return false;
        }
        return true;
    }
    if (!write_efi_var(L"BootOrder", order.data(), static_cast<DWORD>(order.size() * sizeof(uint16_t)))) {
        err = "Failed to update BootOrder (error " + std::to_string(GetLastError()) + ").";
        return false;
    }
    return true;
}

bool platform_set_boot_next(uint16_t id, std::string& err) {
    if (!platform_init_privilege(err)) return false;
    if (!write_efi_var(L"BootNext", &id, sizeof(id))) {
        err = "Failed to set BootNext.";
        return false;
    }
    return true;
}

bool platform_delete_boot_entry(uint16_t id, std::string& err) {
    SystemEfiStatus st;
    if (!platform_read_status(st, err)) return false;
    if (!write_efi_var(format_boot_name(id).c_str(), nullptr, 0)) {
        err = "Failed to delete Boot#### variable.";
        return false;
    }
    std::vector<uint16_t> next;
    for (uint16_t x : st.boot_order) {
        if (x != id) next.push_back(x);
    }
    if (next.size() != st.boot_order.size()) {
        return platform_set_boot_order(next, err);
    }
    return true;
}
