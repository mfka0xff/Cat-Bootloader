#include "scanner.hpp"

namespace {

void ascii_copy(char* dst, const char* src, UINTN max_chars) {
    if (!dst || max_chars == 0) return;
    if (!src) {
        dst[0] = 0;
        return;
    }
    UINTN i = 0;
    for (; src[i] != 0 && i + 1 < max_chars; ++i) dst[i] = src[i];
    dst[i] = 0;
}

void ascii_append(char* dst, const char* src, UINTN max_chars) {
    if (!dst || !src || max_chars == 0) return;
    UINTN len = asm_ascii_len(dst);
    UINTN i = 0;
    while (src[i] != 0 && len + 1 < max_chars) {
        dst[len++] = src[i++];
    }
    dst[len] = 0;
}

void utf16_copy(CHAR16* dst, const CHAR16* src, UINTN max_chars) {
    if (!dst || max_chars == 0) return;
    if (!src) {
        dst[0] = 0;
        return;
    }
    UINTN i = 0;
    for (; src[i] != 0 && i + 1 < max_chars; ++i) dst[i] = src[i];
    dst[i] = 0;
}

void utf16_append(CHAR16* dst, const CHAR16* src, UINTN max_chars) {
    if (!dst || !src || max_chars == 0) return;
    UINTN len = asm_utf16_len(dst);
    UINTN i = 0;
    while (src[i] != 0 && len + 1 < max_chars) {
        dst[len++] = src[i++];
    }
    dst[len] = 0;
}

bool ascii_starts_with_ci(const char* s, const char* prefix) {
    UINTN plen = asm_ascii_len(prefix);
    return asm_ascii_nicmp(s, prefix, plen) == 0;
}

bool utf16_ends_with_ci(const CHAR16* s, const CHAR16* suffix) {
    UINTN slen = asm_utf16_len(s);
    UINTN tlen = asm_utf16_len(suffix);
    if (slen < tlen) return false;
    return asm_utf16_icmp(s + (slen - tlen), suffix) == 0;
}

void trim_ascii(char* s) {
    if (!s) return;
    UINTN start = 0;
    while (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' || s[start] == '\n') ++start;
    UINTN len = asm_ascii_len(s + start);
    if (start > 0) fast_memmove(s, s + start, len + 1);
    while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t' || s[len - 1] == '\r' || s[len - 1] == '\n')) {
        s[--len] = 0;
    }
}

void slugify(const char* src, char* out, UINTN max_chars) {
    if (!out || max_chars == 0) return;
    UINTN o = 0;
    bool prev_dash = true;
    for (UINTN i = 0; src && src[i] != 0 && o + 1 < max_chars; ++i) {
        char c = src[i];
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_') {
            out[o++] = c;
            prev_dash = false;
        } else if (!prev_dash) {
            out[o++] = '-';
            prev_dash = true;
        }
    }
    while (o > 0 && out[o - 1] == '-') --o;
    out[o] = 0;
}

void format_guid_str(const EFI_GUID& g, char* out, UINTN max_chars) {
    if (max_chars < 37) return;
    static constexpr char hex[] = "0123456789abcdef";
    auto put_hex = [&](UINT64 v, UINTN digits, UINTN& pos) {
        for (UINTN i = digits; i > 0; --i) {
            out[pos++] = hex[(v >> ((i - 1) * 4)) & 0xF];
        }
    };
    UINTN p = 0;
    put_hex(g.Data1, 8, p);
    out[p++] = '-';
    put_hex(g.Data2, 4, p);
    out[p++] = '-';
    put_hex(g.Data3, 4, p);
    out[p++] = '-';
    put_hex(g.Data4[0], 2, p);
    put_hex(g.Data4[1], 2, p);
    out[p++] = '-';
    for (UINTN i = 2; i < 8; ++i) put_hex(g.Data4[i], 2, p);
    out[p] = 0;
}

UINT64 compute_entry_hash(const VolumeInfo& vol, const CHAR16* path) {
    CHAR8 norm[512];
    asm_utf16_to_ascii(path, norm, sizeof(norm));
    asm_ascii_to_lower(norm);
    for (UINTN i = 0; norm[i] != 0; ++i) {
        if (norm[i] == '/') norm[i] = '\\';
    }
    UINT8 key[528];
    fast_memcpy(key, &vol.part_unique_guid, 16);
    UINTN nlen = asm_ascii_len(norm);
    fast_memcpy(key + 16, norm, nlen);
    return asm_fnv1a_64(key, 16 + nlen);
}

bool check_pe_file_valid(const VolumeFs& fs, const CHAR16* path) {
    UniqueBuffer hdr;
    if (!fs.read_file(path, hdr, 8192)) {
        UniqueBuffer full;
        if (!fs.read_file(path, full, 32ULL * 1024ULL * 1024ULL)) return false;
        return asm_validate_pe_efi_x64(full.data(), full.size()) != 0;
    }
    return asm_validate_pe_efi_x64(hdr.data(), hdr.size()) != 0;
}

void parse_loader_conf(const VolumeFs& fs, const CHAR16* path, ScannerConfig& cfg) {
    UniqueBuffer buf;
    if (!fs.read_file(path, buf, 262144) || buf.size() == 0) return;
    const char* p = reinterpret_cast<const char*>(buf.data());
    UINTN n = buf.size();
    UINTN i = 0;
    while (i < n) {
        char line[512];
        UINTN k = 0;
        while (i < n && p[i] != '\n' && k + 1 < sizeof(line)) {
            if (p[i] != '\r') line[k++] = p[i];
            ++i;
        }
        if (i < n && p[i] == '\n') ++i;
        line[k] = 0;
        trim_ascii(line);
        if (line[0] == 0 || line[0] == '#') continue;

        UINTN sp = 0;
        while (line[sp] != 0 && line[sp] != ' ' && line[sp] != '\t') ++sp;
        if (line[sp] == 0) continue;
        line[sp] = 0;
        char* val = line + sp + 1;
        trim_ascii(val);

        if (asm_ascii_icmp(line, "default") == 0) {
            ascii_copy(cfg.default_pattern, val, sizeof(cfg.default_pattern));
        } else if (asm_ascii_icmp(line, "timeout") == 0) {
            if (asm_ascii_icmp(val, "menu-force") == 0 || asm_ascii_icmp(val, "menu-disabled") == 0) {
                cfg.timeout_sec = -1;
            } else {
                INT32 v = 0;
                bool neg = (*val == '-');
                const char* d = neg ? (val + 1) : val;
                if (*d >= '0' && *d <= '9') {
                    while (*d >= '0' && *d <= '9') {
                        v = v * 10 + (*d - '0');
                        ++d;
                    }
                    cfg.timeout_sec = neg ? -v : v;
                }
            }
        } else if (asm_ascii_icmp(line, "editor") == 0) {
            cfg.editor_enabled = (asm_ascii_icmp(val, "yes") == 0 || asm_ascii_icmp(val, "1") == 0 || asm_ascii_icmp(val, "true") == 0);
        } else if (asm_ascii_icmp(line, "auto-entries") == 0) {
            cfg.auto_entries = (asm_ascii_icmp(val, "yes") == 0 || asm_ascii_icmp(val, "1") == 0 || asm_ascii_icmp(val, "true") == 0);
        } else if (asm_ascii_icmp(line, "auto-firmware") == 0) {
            cfg.auto_firmware = (asm_ascii_icmp(val, "yes") == 0 || asm_ascii_icmp(val, "1") == 0 || asm_ascii_icmp(val, "true") == 0);
        }
    }
}

bool parse_bls_entry(const VolumeFs& fs, const VolumeInfo& vol, const CHAR16* conf_name, const CHAR16* conf_path, BootEntry& out) {
    UniqueBuffer buf;
    if (!fs.read_file(conf_path, buf, 262144) || buf.size() == 0) return false;
    out = BootEntry{};
    out.volume = vol;
    out.from_bls = true;
    out.kind = EntryKind::Linux;
    out.priority = 20;

    CHAR8 fname_ascii[128];
    asm_utf16_to_ascii(conf_name, fname_ascii, sizeof(fname_ascii));
    UINTN flen = asm_ascii_len(fname_ascii);
    if (flen > 5 && asm_ascii_icmp(fname_ascii + flen - 5, ".conf") == 0) {
        fname_ascii[flen - 5] = 0;
    }
    ascii_copy(out.id, fname_ascii, sizeof(out.id));

    CHAR8 title_raw[128]{};
    CHAR8 ver_raw[64]{};
    CHAR8 sort_raw[64]{};
    CHAR8 linux_raw[256]{};
    CHAR8 efi_raw[256]{};
    CHAR8 opts_raw[768]{};
    CHAR8 initrds[4][256]{};
    UINT8 initrd_n = 0;

    const char* p = reinterpret_cast<const char*>(buf.data());
    UINTN n = buf.size();
    UINTN i = 0;
    while (i < n) {
        char line[768];
        UINTN k = 0;
        while (i < n && p[i] != '\n' && k + 1 < sizeof(line)) {
            if (p[i] != '\r') line[k++] = p[i];
            ++i;
        }
        if (i < n && p[i] == '\n') ++i;
        line[k] = 0;
        trim_ascii(line);
        if (line[0] == 0 || line[0] == '#') continue;

        UINTN sp = 0;
        while (line[sp] != 0 && line[sp] != ' ' && line[sp] != '\t') ++sp;
        if (line[sp] == 0) continue;
        line[sp] = 0;
        char* val = line + sp + 1;
        trim_ascii(val);

        if (asm_ascii_icmp(line, "title") == 0) {
            ascii_copy(title_raw, val, sizeof(title_raw));
        } else if (asm_ascii_icmp(line, "version") == 0) {
            ascii_copy(ver_raw, val, sizeof(ver_raw));
        } else if (asm_ascii_icmp(line, "sort-key") == 0) {
            ascii_copy(sort_raw, val, sizeof(sort_raw));
        } else if (asm_ascii_icmp(line, "linux") == 0) {
            ascii_copy(linux_raw, val, sizeof(linux_raw));
        } else if (asm_ascii_icmp(line, "efi") == 0) {
            ascii_copy(efi_raw, val, sizeof(efi_raw));
        } else if (asm_ascii_icmp(line, "initrd") == 0) {
            if (initrd_n < 4) ascii_copy(initrds[initrd_n++], val, 256);
        } else if (asm_ascii_icmp(line, "options") == 0) {
            if (opts_raw[0] != 0) ascii_append(opts_raw, " ", sizeof(opts_raw));
            ascii_append(opts_raw, val, sizeof(opts_raw));
        }
    }

    const char* target = (linux_raw[0] != 0) ? linux_raw : efi_raw;
    if (target[0] == 0) return false;
    out.is_efi_stub = (linux_raw[0] != 0);

    asm_ascii_to_utf16(target, out.loader_path, 512);
    asm_normalize_efi_path(out.loader_path);
    if (out.loader_path[0] != u'\\') {
        CHAR16 prefixed[512];
        prefixed[0] = u'\\';
        utf16_copy(prefixed + 1, out.loader_path, 511);
        utf16_copy(out.loader_path, prefixed, 512);
    }

    if (!fs.exists(out.loader_path)) return false;

    if (title_raw[0] != 0) {
        ascii_copy(out.title, title_raw, sizeof(out.title));
        if (ver_raw[0] != 0) {
            ascii_append(out.title, " (", sizeof(out.title));
            ascii_append(out.title, ver_raw, sizeof(out.title));
            ascii_append(out.title, ")", sizeof(out.title));
        }
    } else {
        ascii_copy(out.title, out.id, sizeof(out.title));
    }

    ascii_copy(out.version, ver_raw, sizeof(out.version));
    ascii_copy(out.sort_key, (sort_raw[0] != 0) ? sort_raw : out.title, sizeof(out.sort_key));

    for (UINT8 r = 0; r < initrd_n; ++r) {
        asm_ascii_to_utf16(initrds[r], out.initrd_paths[r], 256);
        asm_normalize_efi_path(out.initrd_paths[r]);
        if (out.initrd_paths[r][0] != u'\\') {
            CHAR16 pref[256];
            pref[0] = u'\\';
            utf16_copy(pref + 1, out.initrd_paths[r], 255);
            utf16_copy(out.initrd_paths[r], pref, 256);
        }
        ++out.initrd_count;
    }

    out.options[0] = 0;
    for (UINT8 r = 0; r < out.initrd_count; ++r) {
        CHAR8 ir_ascii[256];
        asm_utf16_to_ascii(out.initrd_paths[r], ir_ascii, sizeof(ir_ascii));
        if (out.options[0] != 0) ascii_append(out.options, " ", sizeof(out.options));
        ascii_append(out.options, "initrd=", sizeof(out.options));
        ascii_append(out.options, ir_ascii, sizeof(out.options));
    }
    if (opts_raw[0] != 0) {
        if (out.options[0] != 0) ascii_append(out.options, " ", sizeof(out.options));
        ascii_append(out.options, opts_raw, sizeof(out.options));
    }

    out.dedup_hash = compute_entry_hash(vol, out.loader_path);
    return true;
}

void detect_distro_label(const char* dir_ascii, char* out_title, UINTN max_chars, EntryKind& out_kind, UINT32& out_prio) {
    struct MapItem {
        const char* dir;
        const char* label;
        EntryKind kind;
        UINT32 prio;
    };
    static constexpr MapItem table[] = {
        {"microsoft", "Windows Boot Manager", EntryKind::Windows, 10},
        {"apple", "macOS", EntryKind::MacOs, 15},
        {"ubuntu", "Ubuntu", EntryKind::Linux, 25},
        {"fedora", "Fedora Linux", EntryKind::Linux, 25},
        {"debian", "Debian GNU/Linux", EntryKind::Linux, 25},
        {"arch", "Arch Linux", EntryKind::Linux, 25},
        {"opensuse", "openSUSE", EntryKind::Linux, 25},
        {"opensuse-tumbleweed", "openSUSE Tumbleweed", EntryKind::Linux, 25},
        {"opensuse-leap", "openSUSE Leap", EntryKind::Linux, 25},
        {"gentoo", "Gentoo Linux", EntryKind::Linux, 25},
        {"nixos", "NixOS", EntryKind::Linux, 25},
        {"void", "Void Linux", EntryKind::Linux, 25},
        {"manjaro", "Manjaro Linux", EntryKind::Linux, 25},
        {"pop", "Pop!_OS", EntryKind::Linux, 25},
        {"endeavouros", "EndeavourOS", EntryKind::Linux, 25},
        {"cachyos", "CachyOS", EntryKind::Linux, 25},
        {"garuda", "Garuda Linux", EntryKind::Linux, 25},
        {"linuxmint", "Linux Mint", EntryKind::Linux, 25},
        {"kali", "Kali Linux", EntryKind::Linux, 25},
        {"rocky", "Rocky Linux", EntryKind::Linux, 25},
        {"almalinux", "AlmaLinux", EntryKind::Linux, 25},
        {"alpine", "Alpine Linux", EntryKind::Linux, 25},
        {"artix", "Artix Linux", EntryKind::Linux, 25},
        {"systemd", "systemd-boot", EntryKind::Linux, 35},
        {"limine", "Limine Bootloader", EntryKind::EfiOther, 35},
        {"grub", "GRUB Bootloader", EntryKind::Linux, 35},
        {"refind", "rEFInd Boot Manager", EntryKind::EfiOther, 40},
        {"oc", "OpenCore", EntryKind::MacOs, 30},
        {"opencore", "OpenCore", EntryKind::MacOs, 30},
        {"clover", "Clover", EntryKind::MacOs, 32},
        {"tools", "UEFI Tools", EntryKind::EfiOther, 60}
    };
    for (const auto& m : table) {
        if (asm_ascii_icmp(dir_ascii, m.dir) == 0) {
            ascii_copy(out_title, m.label, max_chars);
            out_kind = m.kind;
            out_prio = m.prio;
            return;
        }
    }
    ascii_copy(out_title, dir_ascii, max_chars);
    if (out_title[0] >= 'a' && out_title[0] <= 'z') {
        out_title[0] = static_cast<char>(out_title[0] - 32);
    }
    out_kind = EntryKind::EfiOther;
    out_prio = 45;
}

void read_linux_os_release(const VolumeFs& fs, char* pretty_name, UINTN max_chars) {
    pretty_name[0] = 0;
    UniqueBuffer buf;
    if (!fs.read_file(u"\\etc\\os-release", buf, 65536) || buf.size() == 0) return;
    const char* p = reinterpret_cast<const char*>(buf.data());
    UINTN n = buf.size();
    UINTN i = 0;
    while (i < n) {
        char line[256];
        UINTN k = 0;
        while (i < n && p[i] != '\n' && k + 1 < sizeof(line)) {
            if (p[i] != '\r') line[k++] = p[i];
            ++i;
        }
        if (i < n && p[i] == '\n') ++i;
        line[k] = 0;
        if (ascii_starts_with_ci(line, "PRETTY_NAME=")) {
            const char* v = line + 12;
            if (*v == '"') ++v;
            ascii_copy(pretty_name, v, max_chars);
            UINTN len = asm_ascii_len(pretty_name);
            if (len > 0 && pretty_name[len - 1] == '"') pretty_name[len - 1] = 0;
            return;
        }
    }
}

void read_refind_linux_conf(const VolumeFs& fs, const CHAR16* dir_path, char* out_opts, UINTN max_chars) {
    out_opts[0] = 0;
    CHAR16 conf_path[512];
    utf16_copy(conf_path, dir_path, 512);
    if (conf_path[asm_utf16_len(conf_path) - 1] != u'\\') utf16_append(conf_path, u"\\", 512);
    utf16_append(conf_path, u"refind_linux.conf", 512);
    UniqueBuffer buf;
    if (!fs.read_file(conf_path, buf, 65536) || buf.size() == 0) return;
    const char* p = reinterpret_cast<const char*>(buf.data());
    UINTN n = buf.size();
    UINTN i = 0;
    while (i < n) {
        char line[512];
        UINTN k = 0;
        while (i < n && p[i] != '\n' && k + 1 < sizeof(line)) {
            if (p[i] != '\r') line[k++] = p[i];
            ++i;
        }
        if (i < n && p[i] == '\n') ++i;
        line[k] = 0;
        trim_ascii(line);
        if (line[0] == 0 || line[0] == '#') continue;
        const char* q1 = asm_ascii_find_char(line, '"');
        if (!q1) continue;
        const char* q2 = asm_ascii_find_char(q1 + 1, '"');
        if (!q2) continue;
        const char* q3 = asm_ascii_find_char(q2 + 1, '"');
        if (!q3) continue;
        const char* q4 = asm_ascii_find_char(q3 + 1, '"');
        if (!q4) continue;
        UINTN olen = static_cast<UINTN>(q4 - (q3 + 1));
        if (olen >= max_chars) olen = max_chars - 1;
        fast_memcpy(out_opts, q3 + 1, olen);
        out_opts[olen] = 0;
        return;
    }
}

void add_entry_unique(PodVector<BootEntry>& list, const BootEntry& e) {
    for (UINTN i = 0; i < list.size(); ++i) {
        if (list[i].dedup_hash == e.dedup_hash && asm_utf16_icmp(list[i].loader_path, e.loader_path) == 0) {
            return;
        }
    }
    list.push_back(e);
}

bool is_self_path(const VolumeInfo& vol, const CHAR16* path, EFI_HANDLE self_dev, const CHAR16* self_path) {
    if (vol.handle && self_dev && vol.handle == self_dev && self_path) {
        if (asm_utf16_icmp(path, self_path) == 0) return true;
    }
    if (utf16_ends_with_ci(path, u"\\catbootx64.efi")) return true;
    return false;
}

void scan_efi_directory(
    const VolumeFs& fs,
    const VolumeInfo& vol,
    const CHAR16* dir_name,
    bool secure_boot,
    EFI_HANDLE self_dev,
    const CHAR16* self_path,
    PodVector<BootEntry>& entries
) {
    CHAR8 dir_ascii[128];
    asm_utf16_to_ascii(dir_name, dir_ascii, sizeof(dir_ascii));
    if (asm_ascii_icmp(dir_ascii, "catboot") == 0) return;

    CHAR16 full_dir[512];
    utf16_copy(full_dir, u"\\EFI\\", 512);
    utf16_append(full_dir, dir_name, 512);

    if (asm_ascii_icmp(dir_ascii, "Microsoft") == 0) {
        CHAR16 win_path[512];
        utf16_copy(win_path, u"\\EFI\\Microsoft\\Boot\\bootmgfw.efi", 512);
        if (fs.exists(win_path) && check_pe_file_valid(fs, win_path)) {
            BootEntry e{};
            e.volume = vol;
            e.kind = EntryKind::Windows;
            e.priority = 10;
            ascii_copy(e.id, "windows-bootmgfw", sizeof(e.id));
            ascii_copy(e.title, "Windows Boot Manager", sizeof(e.title));
            ascii_copy(e.sort_key, "01-windows", sizeof(e.sort_key));
            utf16_copy(e.loader_path, win_path, 512);
            e.dedup_hash = compute_entry_hash(vol, win_path);
            add_entry_unique(entries, e);
        }
        return;
    }

    if (asm_ascii_icmp(dir_ascii, "Linux") == 0) {
        PodVector<DirEntry> ukis;
        if (fs.list_dir(full_dir, ukis)) {
            for (UINTN i = 0; i < ukis.size(); ++i) {
                if (ukis[i].is_dir || !utf16_ends_with_ci(ukis[i].name, u".efi")) continue;
                CHAR16 p[512];
                utf16_copy(p, full_dir, 512);
                utf16_append(p, u"\\", 512);
                utf16_append(p, ukis[i].name, 512);
                if (!check_pe_file_valid(fs, p)) continue;
                BootEntry e{};
                e.volume = vol;
                e.kind = EntryKind::Linux;
                e.priority = 18;
                CHAR8 na[128];
                asm_utf16_to_ascii(ukis[i].name, na, sizeof(na));
                UINTN nl = asm_ascii_len(na);
                if (nl > 4) na[nl - 4] = 0;
                slugify(na, e.id, sizeof(e.id));
                ascii_copy(e.title, na, sizeof(e.title));
                ascii_copy(e.sort_key, na, sizeof(e.sort_key));
                utf16_copy(e.loader_path, p, 512);
                e.dedup_hash = compute_entry_hash(vol, p);
                add_entry_unique(entries, e);
            }
        }
        return;
    }

    PodVector<DirEntry> files;
    if (!fs.list_dir(full_dir, files)) return;

    bool has_shim = false;
    for (UINTN i = 0; i < files.size(); ++i) {
        if (files[i].is_dir) continue;
        CHAR8 fa[128];
        asm_utf16_to_ascii(files[i].name, fa, sizeof(fa));
        if (asm_ascii_icmp(fa, "shimx64.efi") == 0) {
            has_shim = true;
            break;
        }
    }

    for (UINTN i = 0; i < files.size(); ++i) {
        if (files[i].is_dir) continue;
        if (!utf16_ends_with_ci(files[i].name, u".efi")) continue;
        CHAR8 fa[128];
        asm_utf16_to_ascii(files[i].name, fa, sizeof(fa));
        if (asm_ascii_icmp(fa, "mmx64.efi") == 0 || asm_ascii_icmp(fa, "MokManager.efi") == 0 || asm_ascii_icmp(fa, "fbx64.efi") == 0) continue;
        if (secure_boot && has_shim && asm_ascii_icmp(fa, "grubx64.efi") == 0) continue;

        CHAR16 full_path[512];
        utf16_copy(full_path, full_dir, 512);
        utf16_append(full_path, u"\\", 512);
        utf16_append(full_path, files[i].name, 512);

        if (is_self_path(vol, full_path, self_dev, self_path)) continue;
        if (!check_pe_file_valid(fs, full_path)) continue;

        BootEntry e{};
        e.volume = vol;
        char distro[128];
        EntryKind kind = EntryKind::EfiOther;
        UINT32 prio = 40;
        detect_distro_label(dir_ascii, distro, sizeof(distro), kind, prio);

        if (asm_ascii_icmp(dir_ascii, "BOOT") == 0) {
            ascii_copy(e.title, "UEFI Fallback", sizeof(e.title));
            if (vol.label[0] != 0) {
                char lbl[64];
                asm_utf16_to_ascii(vol.label, lbl, sizeof(lbl));
                ascii_append(e.title, " (", sizeof(e.title));
                ascii_append(e.title, lbl, sizeof(e.title));
                ascii_append(e.title, ")", sizeof(e.title));
            }
            prio = 70;
        } else if (asm_ascii_icmp(fa, "shellx64.efi") == 0 || asm_ascii_icmp(fa, "shell.efi") == 0) {
            ascii_copy(e.title, "EFI Shell", sizeof(e.title));
            kind = EntryKind::Shell;
            prio = 75;
        } else {
            ascii_copy(e.title, distro, sizeof(e.title));
            if (asm_ascii_icmp(fa, "systemd-bootx64.efi") == 0 && asm_ascii_icmp(dir_ascii, "systemd") != 0) {
                ascii_append(e.title, " (systemd-boot)", sizeof(e.title));
            } else if (asm_ascii_icmp(fa, "grubx64.efi") == 0 && asm_ascii_icmp(dir_ascii, "grub") != 0) {
                ascii_append(e.title, " (GRUB)", sizeof(e.title));
            } else if (asm_ascii_icmp(fa, "shimx64.efi") == 0) {
                ascii_append(e.title, " (Shim)", sizeof(e.title));
            }
        }

        char id_src[256];
        ascii_copy(id_src, dir_ascii, sizeof(id_src));
        ascii_append(id_src, "-", sizeof(id_src));
        ascii_append(id_src, fa, sizeof(id_src));
        slugify(id_src, e.id, sizeof(e.id));
        ascii_copy(e.sort_key, e.title, sizeof(e.sort_key));
        e.kind = kind;
        e.priority = prio;
        utf16_copy(e.loader_path, full_path, 512);
        e.dedup_hash = compute_entry_hash(vol, full_path);
        add_entry_unique(entries, e);
    }
}

void scan_linux_kernels_in_dir(
    const VolumeFs& fs,
    const VolumeInfo& vol,
    const CHAR16* dir_path,
    const char* os_pretty,
    PodVector<BootEntry>& entries
) {
    PodVector<DirEntry> items;
    if (!fs.list_dir(dir_path, items)) return;

    char refind_opts[512]{};
    read_refind_linux_conf(fs, dir_path, refind_opts, sizeof(refind_opts));

    for (UINTN i = 0; i < items.size(); ++i) {
        if (items[i].is_dir) continue;
        CHAR8 fname[256];
        asm_utf16_to_ascii(items[i].name, fname, sizeof(fname));
        bool is_kern = ascii_starts_with_ci(fname, "vmlinuz") ||
                       ascii_starts_with_ci(fname, "bzImage") ||
                       ascii_starts_with_ci(fname, "kernel-");
        if (!is_kern) continue;

        CHAR16 kpath[512];
        utf16_copy(kpath, dir_path, 512);
        if (kpath[asm_utf16_len(kpath) - 1] != u'\\') utf16_append(kpath, u"\\", 512);
        utf16_append(kpath, items[i].name, 512);
        if (!check_pe_file_valid(fs, kpath)) continue;

        const char* ver_suffix = "";
        if (ascii_starts_with_ci(fname, "vmlinuz-")) ver_suffix = fname + 8;
        else if (ascii_starts_with_ci(fname, "kernel-")) ver_suffix = fname + 7;

        BootEntry e{};
        e.volume = vol;
        e.kind = EntryKind::Linux;
        e.priority = 30;
        e.is_efi_stub = true;

        char id_raw[256];
        ascii_copy(id_raw, "linux-", sizeof(id_raw));
        ascii_append(id_raw, fname, sizeof(id_raw));
        slugify(id_raw, e.id, sizeof(e.id));

        if (os_pretty && os_pretty[0] != 0) {
            ascii_copy(e.title, os_pretty, sizeof(e.title));
        } else {
            ascii_copy(e.title, "Linux", sizeof(e.title));
        }
        if (ver_suffix[0] != 0) {
            ascii_append(e.title, " (", sizeof(e.title));
            ascii_append(e.title, ver_suffix, sizeof(e.title));
            ascii_append(e.title, ")", sizeof(e.title));
            ascii_copy(e.version, ver_suffix, sizeof(e.version));
        }
        ascii_copy(e.sort_key, e.title, sizeof(e.sort_key));
        utf16_copy(e.loader_path, kpath, 512);

        for (UINTN j = 0; j < items.size(); ++j) {
            if (items[j].is_dir) continue;
            CHAR8 iname[256];
            asm_utf16_to_ascii(items[j].name, iname, sizeof(iname));
            bool is_ucode = (asm_ascii_icmp(iname, "intel-ucode.img") == 0 || asm_ascii_icmp(iname, "amd-ucode.img") == 0);
            bool is_ir = ascii_starts_with_ci(iname, "initrd") || ascii_starts_with_ci(iname, "initramfs");
            if (!is_ucode && !is_ir) continue;
            if (is_ir && ver_suffix[0] != 0 && !asm_ascii_find_char(iname, '.')) continue;
            if (is_ir && ver_suffix[0] != 0) {
                bool match = false;
                UINTN vn = asm_ascii_len(ver_suffix);
                UINTN in = asm_ascii_len(iname);
                for (UINTN s = 0; s + vn <= in; ++s) {
                    if (asm_ascii_nicmp(iname + s, ver_suffix, vn) == 0) {
                        match = true;
                        break;
                    }
                }
                if (!match) continue;
            }
            if (e.initrd_count < 4) {
                CHAR16 ipath[256];
                utf16_copy(ipath, dir_path, 256);
                if (ipath[asm_utf16_len(ipath) - 1] != u'\\') utf16_append(ipath, u"\\", 256);
                utf16_append(ipath, items[j].name, 256);
                utf16_copy(e.initrd_paths[e.initrd_count++], ipath, 256);
            }
        }

        e.options[0] = 0;
        for (UINT8 r = 0; r < e.initrd_count; ++r) {
            CHAR8 ira[256];
            asm_utf16_to_ascii(e.initrd_paths[r], ira, sizeof(ira));
            if (e.options[0] != 0) ascii_append(e.options, " ", sizeof(e.options));
            ascii_append(e.options, "initrd=", sizeof(e.options));
            ascii_append(e.options, ira, sizeof(e.options));
        }
        if (refind_opts[0] != 0) {
            if (e.options[0] != 0) ascii_append(e.options, " ", sizeof(e.options));
            ascii_append(e.options, refind_opts, sizeof(e.options));
        } else if (!asm_guid_is_zero(&vol.part_unique_guid)) {
            char partuuid[40];
            format_guid_str(vol.part_unique_guid, partuuid, sizeof(partuuid));
            if (e.options[0] != 0) ascii_append(e.options, " ", sizeof(e.options));
            ascii_append(e.options, "root=PARTUUID=", sizeof(e.options));
            ascii_append(e.options, partuuid, sizeof(e.options));
            ascii_append(e.options, " rw quiet", sizeof(e.options));
        }

        e.dedup_hash = compute_entry_hash(vol, kpath);
        add_entry_unique(entries, e);
    }
}

void sort_entries(PodVector<BootEntry>& entries) {
    UINTN n = entries.size();
    for (UINTN i = 1; i < n; ++i) {
        BootEntry key = entries[i];
        UINTN j = i;
        while (j > 0) {
            bool swap_needed = false;
            if (entries[j - 1].priority > key.priority) {
                swap_needed = true;
            } else if (entries[j - 1].priority == key.priority) {
                if (asm_ascii_icmp(entries[j - 1].sort_key, key.sort_key) > 0) {
                    swap_needed = true;
                }
            }
            if (!swap_needed) break;
            entries[j] = entries[j - 1];
            --j;
        }
        entries[j] = key;
    }
}

}

void OsScanner::scan_all(
    EFI_HANDLE self_device_handle,
    const CHAR16* self_path,
    bool secure_boot,
    bool fw_setup_supported,
    ScannerConfig& out_config,
    PodVector<BootEntry>& out_entries
) {
    out_entries.clear();
    out_config = ScannerConfig{};

    PodVector<VolumeInfo> volumes;
    DiskEnumerator::enumerate_volumes(volumes);

    for (UINTN v = 0; v < volumes.size(); ++v) {
        VolumeFs fs;
        if (!fs.mount(volumes[v])) continue;
        if (fs.exists(u"\\loader\\loader.conf")) {
            parse_loader_conf(fs, u"\\loader\\loader.conf", out_config);
        }
        if (fs.exists(u"\\EFI\\CatBoot\\catboot.conf")) {
            parse_loader_conf(fs, u"\\EFI\\CatBoot\\catboot.conf", out_config);
        }
    }

    for (UINTN v = 0; v < volumes.size(); ++v) {
        VolumeFs fs;
        if (!fs.mount(volumes[v])) continue;

        PodVector<DirEntry> bls_files;
        if (fs.list_dir(u"\\loader\\entries", bls_files)) {
            for (UINTN i = 0; i < bls_files.size(); ++i) {
                if (bls_files[i].is_dir || !utf16_ends_with_ci(bls_files[i].name, u".conf")) continue;
                CHAR16 cpath[512];
                utf16_copy(cpath, u"\\loader\\entries\\", 512);
                utf16_append(cpath, bls_files[i].name, 512);
                BootEntry e{};
                if (parse_bls_entry(fs, volumes[v], bls_files[i].name, cpath, e)) {
                    add_entry_unique(out_entries, e);
                }
            }
        }

        PodVector<DirEntry> efi_dirs;
        if (fs.list_dir(u"\\EFI", efi_dirs)) {
            for (UINTN i = 0; i < efi_dirs.size(); ++i) {
                if (!efi_dirs[i].is_dir) continue;
                scan_efi_directory(fs, volumes[v], efi_dirs[i].name, secure_boot, self_device_handle, self_path, out_entries);
            }
        }

        if (fs.exists(u"\\System\\Library\\CoreServices\\boot.efi") &&
            check_pe_file_valid(fs, u"\\System\\Library\\CoreServices\\boot.efi")) {
            BootEntry e{};
            e.volume = volumes[v];
            e.kind = EntryKind::MacOs;
            e.priority = 15;
            ascii_copy(e.id, "macos-boot", sizeof(e.id));
            ascii_copy(e.title, "macOS", sizeof(e.title));
            ascii_copy(e.sort_key, "02-macos", sizeof(e.sort_key));
            utf16_copy(e.loader_path, u"\\System\\Library\\CoreServices\\boot.efi", 512);
            e.dedup_hash = compute_entry_hash(volumes[v], e.loader_path);
            add_entry_unique(out_entries, e);
        }

        if (fs.exists(u"\\shellx64.efi") && check_pe_file_valid(fs, u"\\shellx64.efi")) {
            BootEntry e{};
            e.volume = volumes[v];
            e.kind = EntryKind::Shell;
            e.priority = 75;
            ascii_copy(e.id, "efi-shell", sizeof(e.id));
            ascii_copy(e.title, "EFI Shell", sizeof(e.title));
            ascii_copy(e.sort_key, "zz-shell", sizeof(e.sort_key));
            utf16_copy(e.loader_path, u"\\shellx64.efi", 512);
            e.dedup_hash = compute_entry_hash(volumes[v], e.loader_path);
            add_entry_unique(out_entries, e);
        }

        char os_pretty[128]{};
        read_linux_os_release(fs, os_pretty, sizeof(os_pretty));
        scan_linux_kernels_in_dir(fs, volumes[v], u"\\", os_pretty, out_entries);
        scan_linux_kernels_in_dir(fs, volumes[v], u"\\boot", os_pretty, out_entries);
        scan_linux_kernels_in_dir(fs, volumes[v], u"\\efi", os_pretty, out_entries);
    }

    sort_entries(out_entries);

    if (out_config.auto_firmware && fw_setup_supported) {
        BootEntry fw{};
        fw.kind = EntryKind::FwSetup;
        fw.priority = 900;
        ascii_copy(fw.id, "reboot-to-firmware", sizeof(fw.id));
        ascii_copy(fw.title, "Reboot Into Firmware Interface", sizeof(fw.title));
        out_entries.push_back(fw);
    }

    if (out_config.auto_reboot) {
        BootEntry rb{};
        rb.kind = EntryKind::Reboot;
        rb.priority = 910;
        ascii_copy(rb.id, "reboot", sizeof(rb.id));
        ascii_copy(rb.title, "Reboot", sizeof(rb.title));
        out_entries.push_back(rb);
    }

    if (out_config.auto_shutdown) {
        BootEntry sd{};
        sd.kind = EntryKind::Shutdown;
        sd.priority = 920;
        ascii_copy(sd.id, "shutdown", sizeof(sd.id));
        ascii_copy(sd.title, "Shutdown", sizeof(sd.title));
        out_entries.push_back(sd);
    }

    volumes.clear_and_free();
}
