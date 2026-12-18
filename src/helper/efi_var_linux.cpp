#include "efi_var_platform.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <linux/fs.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

constexpr const char* EFIVARS_DIR = "/sys/firmware/efi/efivars";
constexpr const char* EFI_GLOBAL_GUID_STR = "8be4df61-93ca-11d2-aa0d-00e098032b8c";
constexpr uint32_t DEFAULT_EFI_ATTRS = 0x00000007U;

std::string format_boot_var_file(uint16_t id) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%s/Boot%04X-%s", EFIVARS_DIR, static_cast<unsigned>(id), EFI_GLOBAL_GUID_STR);
    return buf;
}

std::string format_global_var_file(const char* name) {
    return std::string(EFIVARS_DIR) + "/" + name + "-" + EFI_GLOBAL_GUID_STR;
}

bool clear_immutable(const std::string& path) {
    int fd = open(path.c_str(), O_RDONLY);
    if (fd < 0) return false;
    int flags = 0;
    if (ioctl(fd, FS_IOC_GETFLAGS, &flags) == 0 && (flags & FS_IMMUTABLE_FL) != 0) {
        flags &= ~FS_IMMUTABLE_FL;
        ioctl(fd, FS_IOC_SETFLAGS, &flags);
    }
    close(fd);
    return true;
}

bool read_efivar(const std::string& path, std::vector<uint8_t>& out) {
    out.clear();
    int fd = open(path.c_str(), O_RDONLY);
    if (fd < 0) return false;
    uint8_t buf[65536];
    ssize_t n = read(fd, buf, sizeof(buf));
    close(fd);
    if (n <= 4) return false;
    out.assign(buf + 4, buf + n);
    return true;
}

bool write_efivar(const std::string& path, const void* data, size_t size, std::string& err) {
    if (!data || size == 0) {
        clear_immutable(path);
        if (unlink(path.c_str()) != 0 && errno != ENOENT) {
            err = "Failed to delete EFI variable (root privileges required).";
            return false;
        }
        return true;
    }

    clear_immutable(path);
    int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        err = "Failed to open efivarfs for writing (root/sudo required).";
        return false;
    }
    std::vector<uint8_t> payload(4 + size);
    std::memcpy(payload.data(), &DEFAULT_EFI_ATTRS, 4);
    std::memcpy(payload.data() + 4, data, size);
    ssize_t w = write(fd, payload.data(), payload.size());
    close(fd);
    if (w != static_cast<ssize_t>(payload.size())) {
        err = "Failed to write EFI variable.";
        return false;
    }
    return true;
}

std::string utf16le_to_ascii(const uint8_t* p, size_t chars) {
    std::string out;
    for (size_t i = 0; i < chars; ++i) {
        uint16_t v = static_cast<uint16_t>(p[i * 2]) | (static_cast<uint16_t>(p[i * 2 + 1]) << 8);
        if (v == 0) break;
        out.push_back(v < 128 ? static_cast<char>(v) : '?');
    }
    return out;
}

void append_utf16le(std::vector<uint8_t>& out, const std::string& s) {
    for (char c : s) {
        out.push_back(static_cast<uint8_t>(c));
        out.push_back(0);
    }
    out.push_back(0);
    out.push_back(0);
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
        uint16_t ch = static_cast<uint16_t>(raw[desc_off + desc_chars * 2]) |
                      (static_cast<uint16_t>(raw[desc_off + desc_chars * 2 + 1]) << 8);
        if (ch == 0) break;
        ++desc_chars;
    }
    out.label = utf16le_to_ascii(raw.data() + desc_off, desc_chars);

    size_t dp_off = desc_off + (desc_chars + 1) * 2;
    size_t dp_end = std::min(raw.size(), dp_off + static_cast<size_t>(fp_len));
    while (dp_off + 4 <= dp_end) {
        uint8_t type = raw[dp_off];
        uint8_t subtype = raw[dp_off + 1];
        uint16_t len = static_cast<uint16_t>(raw[dp_off + 2]) | (static_cast<uint16_t>(raw[dp_off + 3]) << 8);
        if (len < 4 || dp_off + len > dp_end) break;
        if (type == 4 && subtype == 4 && len > 4) {
            std::string p = utf16le_to_ascii(raw.data() + dp_off + 4, (len - 4) / 2);
            if (!out.path.empty()) out.path += " ";
            out.path += p;
        }
        if (type == 0x7F && subtype == 0xFF) break;
        dp_off += len;
    }

    std::string low_l = out.label;
    std::string low_p = out.path;
    std::transform(low_l.begin(), low_l.end(), low_l.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::transform(low_p.begin(), low_p.end(), low_p.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    out.is_catboot = (low_l.find("cat boot") != std::string::npos || low_l.find("catboot") != std::string::npos || low_p.find("catbootx64.efi") != std::string::npos);
}

bool parse_guid_str(const std::string& s, uint8_t out[16]) {
    if (s.size() < 36) return false;
    auto hex_byte = [](char hi, char lo) -> int {
        auto h = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
            if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
            return -1;
        };
        int a = h(hi), b = h(lo);
        return (a < 0 || b < 0) ? -1 : ((a << 4) | b);
    };
    uint32_t d1 = 0;
    uint16_t d2 = 0, d3 = 0;
    for (int i = 0; i < 8; i += 2) {
        int b = hex_byte(s[i], s[i + 1]);
        if (b < 0) return false;
        d1 = (d1 << 8) | static_cast<uint32_t>(b);
    }
    for (int i = 9; i < 13; i += 2) {
        int b = hex_byte(s[i], s[i + 1]);
        if (b < 0) return false;
        d2 = static_cast<uint16_t>((d2 << 8) | b);
    }
    for (int i = 14; i < 18; i += 2) {
        int b = hex_byte(s[i], s[i + 1]);
        if (b < 0) return false;
        d3 = static_cast<uint16_t>((d3 << 8) | b);
    }
    std::memcpy(out, &d1, 4);
    std::memcpy(out + 4, &d2, 2);
    std::memcpy(out + 6, &d3, 2);
    int b0 = hex_byte(s[19], s[20]);
    int b1 = hex_byte(s[21], s[22]);
    if (b0 < 0 || b1 < 0) return false;
    out[8] = static_cast<uint8_t>(b0);
    out[9] = static_cast<uint8_t>(b1);
    for (int i = 0; i < 6; ++i) {
        int b = hex_byte(s[24 + i * 2], s[25 + i * 2]);
        if (b < 0) return false;
        out[10 + i] = static_cast<uint8_t>(b);
    }
    return true;
}

bool read_sysfs_line(const std::string& path, std::string& out) {
    FILE* f = std::fopen(path.c_str(), "r");
    if (!f) return false;
    char buf[512]{};
    bool ok = std::fgets(buf, sizeof(buf), f) != nullptr;
    std::fclose(f);
    if (!ok) return false;
    out = buf;
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    return true;
}

bool read_uevent_field(const std::string& uevent_path, const char* key, std::string& out) {
    FILE* f = std::fopen(uevent_path.c_str(), "r");
    if (!f) return false;
    char line[512];
    size_t klen = std::strlen(key);
    bool found = false;
    while (std::fgets(line, sizeof(line), f)) {
        if (std::strncmp(line, key, klen) == 0 && line[klen] == '=') {
            out = line + klen + 1;
            while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
            found = true;
            break;
        }
    }
    std::fclose(f);
    return found;
}

bool copy_file_binary(const std::string& src, const std::string& dst, std::string& err) {
    FILE* in = std::fopen(src.c_str(), "rb");
    if (!in) {
        err = "Failed to open source EFI file: " + src;
        return false;
    }
    FILE* out = std::fopen(dst.c_str(), "wb");
    if (!out) {
        std::fclose(in);
        err = "Failed to open destination file on ESP: " + dst;
        return false;
    }
    uint8_t buf[65536];
    size_t n = 0;
    while ((n = std::fread(buf, 1, sizeof(buf), in)) > 0) {
        if (std::fwrite(buf, 1, n, out) != n) {
            std::fclose(in);
            std::fclose(out);
            err = "Write failed on ESP.";
            return false;
        }
    }
    std::fclose(in);
    std::fclose(out);
    return true;
}

std::vector<uint8_t> build_load_option(const std::string& label, const EspVolumeInfo& esp, const std::string& efi_rel_path) {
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
    append_utf16le(dp, efi_rel_path);

    dp.push_back(0x7F);
    dp.push_back(0xFF);
    dp.push_back(0x04);
    dp.push_back(0x00);

    std::vector<uint8_t> opt;
    uint32_t attrs = 1;
    uint16_t dp_len = static_cast<uint16_t>(dp.size());
    opt.insert(opt.end(), reinterpret_cast<uint8_t*>(&attrs), reinterpret_cast<uint8_t*>(&attrs) + 4);
    opt.insert(opt.end(), reinterpret_cast<uint8_t*>(&dp_len), reinterpret_cast<uint8_t*>(&dp_len) + 2);
    append_utf16le(opt, label);
    opt.insert(opt.end(), dp.begin(), dp.end());
    return opt;
}

}

bool platform_init_privilege(std::string& err) {
    struct stat st{};
    if (stat(EFIVARS_DIR, &st) != 0) {
        err = "System is not booted in UEFI mode (/sys/firmware/efi/efivars missing).";
        return false;
    }
    if (geteuid() != 0) {
        err = "Root privileges required for NVRAM writes (run with sudo).";
        return false;
    }
    return true;
}

bool platform_read_status(SystemEfiStatus& out, std::string& err) {
    out = SystemEfiStatus{};
    struct stat st{};
    out.is_uefi = (stat(EFIVARS_DIR, &st) == 0);
    if (!out.is_uefi) {
        err = "System firmware is not UEFI.";
        return false;
    }
    out.has_privilege = (geteuid() == 0);

    std::vector<uint8_t> sb;
    if (read_efivar(format_global_var_file("SecureBoot"), sb) && !sb.empty()) {
        out.secure_boot = (sb[0] == 1);
    }

    std::vector<uint8_t> bc;
    if (read_efivar(format_global_var_file("BootCurrent"), bc) && bc.size() >= 2) {
        out.has_boot_current = true;
        std::memcpy(&out.boot_current, bc.data(), 2);
    }

    std::vector<uint8_t> bn;
    if (read_efivar(format_global_var_file("BootNext"), bn) && bn.size() >= 2) {
        out.has_boot_next = true;
        std::memcpy(&out.boot_next, bn.data(), 2);
    }

    std::vector<uint8_t> bo;
    if (read_efivar(format_global_var_file("BootOrder"), bo)) {
        for (size_t i = 0; i + 2 <= bo.size(); i += 2) {
            uint16_t id = 0;
            std::memcpy(&id, bo.data() + i, 2);
            out.boot_order.push_back(id);
        }
    }

    DIR* dir = opendir(EFIVARS_DIR);
    if (dir) {
        struct dirent* ent = nullptr;
        std::string suffix = std::string("-") + EFI_GLOBAL_GUID_STR;
        while ((ent = readdir(dir)) != nullptr) {
            std::string name(ent->d_name);
            if (name.size() == 8 + suffix.size() && name.compare(0, 4, "Boot") == 0 && name.compare(8, suffix.size(), suffix) == 0) {
                bool hex_ok = true;
                for (int i = 4; i < 8; ++i) {
                    if (!std::isxdigit(static_cast<unsigned char>(name[i]))) hex_ok = false;
                }
                if (!hex_ok) continue;
                uint16_t id = static_cast<uint16_t>(std::strtoul(name.substr(4, 4).c_str(), nullptr, 16));
                std::vector<uint8_t> opt;
                if (read_efivar(std::string(EFIVARS_DIR) + "/" + name, opt)) {
                    BootEntryInfo info;
                    parse_load_option(id, opt, info);
                    out.entries.push_back(std::move(info));
                }
            }
        }
        closedir(dir);
    }

    std::sort(out.entries.begin(), out.entries.end(), [&](const BootEntryInfo& a, const BootEntryInfo& b) {
        auto ia = std::find(out.boot_order.begin(), out.boot_order.end(), a.id);
        auto ib = std::find(out.boot_order.begin(), out.boot_order.end(), b.id);
        size_t pa = (ia == out.boot_order.end()) ? 999999 : static_cast<size_t>(ia - out.boot_order.begin());
        size_t pb = (ib == out.boot_order.end()) ? 999999 : static_cast<size_t>(ib - out.boot_order.begin());
        if (pa != pb) return pa < pb;
        return a.id < b.id;
    });

    return true;
}

bool platform_find_esps(std::vector<EspVolumeInfo>& out, std::string& err) {
    out.clear();
    FILE* f = std::fopen("/proc/mounts", "r");
    if (!f) {
        err = "Failed to read /proc/mounts.";
        return false;
    }

    char dev[256], mnt[512], fstype[64], opts[512];
    int d1 = 0, d2 = 0;
    while (std::fscanf(f, "%255s %511s %63s %511s %d %d\n", dev, mnt, fstype, opts, &d1, &d2) == 6) {
        if (std::strcmp(fstype, "vfat") != 0 && std::strcmp(fstype, "fat") != 0) continue;
        std::string dev_s(dev);
        if (dev_s.compare(0, 5, "/dev/") != 0) continue;
        std::string bname = dev_s.substr(5);
        std::string sys_part = "/sys/class/block/" + bname;
        std::string uevent = sys_part + "/uevent";

        std::string ptype;
        read_uevent_field(uevent, "PARTNAME", ptype);
        std::string puuid;
        read_uevent_field(uevent, "PARTUUID", puuid);
        std::string pnum_s;
        read_sysfs_line(sys_part + "/partition", pnum_s);
        std::string start_s, size_s;
        read_sysfs_line(sys_part + "/start", start_s);
        read_sysfs_line(sys_part + "/size", size_s);

        std::string mnt_s(mnt);
        bool looks_esp = (mnt_s == "/boot/efi" || mnt_s == "/efi" || mnt_s == "/boot");
        if (!looks_esp) {
            struct stat st{};
            if (stat((mnt_s + "/EFI").c_str(), &st) == 0) looks_esp = true;
        }
        if (!looks_esp) continue;

        EspVolumeInfo info{};
        info.mount_path = mnt_s;
        info.part_number = pnum_s.empty() ? 1 : static_cast<uint32_t>(std::strtoul(pnum_s.c_str(), nullptr, 10));
        info.start_lba = start_s.empty() ? 0 : std::strtoull(start_s.c_str(), nullptr, 10);
        info.size_lba = size_s.empty() ? 0 : std::strtoull(size_s.c_str(), nullptr, 10);
        if (!puuid.empty()) parse_guid_str(puuid, info.part_guid);
        info.device_desc = dev_s + " -> " + mnt_s;
        out.push_back(std::move(info));
    }
    std::fclose(f);

    if (out.empty()) {
        err = "No mounted vfat EFI System Partition found (e.g. /boot/efi or /efi).";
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

    std::string efi_dir = esp.mount_path + "/EFI";
    std::string cat_dir = efi_dir + "/CatBoot";
    mkdir(efi_dir.c_str(), 0755);
    mkdir(cat_dir.c_str(), 0755);

    std::string dst_efi = cat_dir + "/catbootx64.efi";
    if (!copy_file_binary(efi_src_path, dst_efi, err)) return false;

    if (also_fallback) {
        std::string boot_dir = efi_dir + "/BOOT";
        mkdir(boot_dir.c_str(), 0755);
        std::string fb_err;
        copy_file_binary(efi_src_path, boot_dir + "/BOOTX64.EFI", fb_err);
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
            struct stat sb{};
            if (stat(format_boot_var_file(static_cast<uint16_t>(cand)).c_str(), &sb) != 0) {
                target_id = static_cast<uint16_t>(cand);
                break;
            }
        }
    }
    if (target_id == 0xFFFF) {
        err = "No free Boot#### NVRAM slot available.";
        return false;
    }

    auto opt = build_load_option("Cat Bootloader", esp, "\\EFI\\CatBoot\\catbootx64.efi");
    if (!write_efivar(format_boot_var_file(target_id), opt.data(), opt.size(), err)) return false;

    std::vector<uint16_t> new_order;
    if (put_first) new_order.push_back(target_id);
    for (uint16_t id : st.boot_order) {
        if (id != target_id) new_order.push_back(id);
    }
    if (!put_first) new_order.push_back(target_id);

    if (!platform_set_boot_order(new_order, err)) return false;

    char hex[16];
    std::snprintf(hex, sizeof(hex), "Boot%04X", static_cast<unsigned>(target_id));
    out_msg = std::string("Installed CatBoot to ") + dst_efi + " and registered NVRAM entry " + hex + " (Cat Bootloader).";
    return true;
}

bool platform_uninstall_catboot(
    bool remove_files,
    const std::vector<EspVolumeInfo>& esps,
    std::string& out_msg,
    std::string& err
) {
    if (!platform_init_privilege(err)) return false;
    SystemEfiStatus st;
    if (!platform_read_status(st, err)) return false;

    std::vector<uint16_t> removed;
    for (const auto& e : st.entries) {
        if (e.is_catboot) {
            std::string derr;
            if (write_efivar(format_boot_var_file(e.id), nullptr, 0, derr)) {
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
            unlink((esp.mount_path + "/EFI/CatBoot/catbootx64.efi").c_str());
            rmdir((esp.mount_path + "/EFI/CatBoot").c_str());
        }
    }

    out_msg = "Removed " + std::to_string(removed.size()) + " CatBoot NVRAM entry(ies).";
    return true;
}

bool platform_set_boot_order(const std::vector<uint16_t>& order, std::string& err) {
    if (!platform_init_privilege(err)) return false;
    return write_efivar(format_global_var_file("BootOrder"), order.data(), order.size() * sizeof(uint16_t), err);
}

bool platform_set_boot_next(uint16_t id, std::string& err) {
    if (!platform_init_privilege(err)) return false;
    return write_efivar(format_global_var_file("BootNext"), &id, sizeof(id), err);
}

bool platform_delete_boot_entry(uint16_t id, std::string& err) {
    if (!platform_init_privilege(err)) return false;
    SystemEfiStatus st;
    if (!platform_read_status(st, err)) return false;
    if (!write_efivar(format_boot_var_file(id), nullptr, 0, err)) return false;
    std::vector<uint16_t> next;
    for (uint16_t x : st.boot_order) {
        if (x != id) next.push_back(x);
    }
    if (next.size() != st.boot_order.size()) {
        return platform_set_boot_order(next, err);
    }
    return true;
}
