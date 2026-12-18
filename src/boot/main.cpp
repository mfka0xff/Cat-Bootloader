#include "console_gop.hpp"
#include "boot_exec.hpp"
#include "nvram.hpp"

namespace {

UINTN find_matching_entry(const PodVector<BootEntry>& entries, const char* pattern) {
    if (!pattern || !*pattern) return static_cast<UINTN>(-1);
    for (UINTN i = 0; i < entries.size(); ++i) {
        if (asm_ascii_icmp(entries[i].id, pattern) == 0) return i;
    }
    for (UINTN i = 0; i < entries.size(); ++i) {
        if (asm_wildcard_match_ci(pattern, entries[i].id) || asm_wildcard_match_ci(pattern, entries[i].title)) {
            return i;
        }
    }
    return static_cast<UINTN>(-1);
}

void extract_self_info(EFI_HANDLE& out_dev, CHAR16* out_path, UINTN max_chars) {
    out_dev = nullptr;
    if (out_path && max_chars > 0) out_path[0] = 0;
    auto* bs = asm_get_boot_services();
    EFI_HANDLE self = asm_get_image_handle();
    if (!bs || !bs->HandleProtocol || !self) return;

    EFI_LOADED_IMAGE_PROTOCOL* li = nullptr;
    if (efi_is_error(efi_call3(bs->HandleProtocol, efi_ptr(self), efi_ptr(&EFI_LOADED_IMAGE_PROTOCOL_GUID), efi_ptr(&li))) || !li) {
        return;
    }
    out_dev = li->DeviceHandle;
    if (li->FilePath && out_path) {
        const auto* n = static_cast<const EFI_DEVICE_PATH_PROTOCOL*>(asm_dp_find_node(li->FilePath, MEDIA_DEVICE_PATH, MEDIA_FILEPATH_DP));
        if (n) {
            UINT16 len = static_cast<UINT16>(n->Length[0]) | (static_cast<UINT16>(n->Length[1]) << 8);
            if (len > 4) {
                const auto* fp = reinterpret_cast<const CHAR16*>(reinterpret_cast<const UINT8*>(n) + 4);
                UINTN chars = (len - 4) / sizeof(CHAR16);
                UINTN cpy = (chars < max_chars - 1) ? chars : (max_chars - 1);
                for (UINTN i = 0; i < cpy && fp[i] != 0; ++i) {
                    out_path[i] = fp[i];
                    out_path[i + 1] = 0;
                }
                asm_normalize_efi_path(out_path);
            }
        }
    }
}

}

extern "C" EFI_STATUS catboot_main() {
    asm_efi_set_watchdog(0, 0, 0, nullptr);

    CpuTimer timer;
    timer.init();

    EFI_HANDLE self_dev = nullptr;
    CHAR16 self_path[512]{};
    extract_self_info(self_dev, self_path, 512);

    DiskEnumerator::load_external_drivers(self_dev);

    bool secure_boot = NvramManager::is_secure_boot_enabled();
    bool fw_setup = NvramManager::supports_firmware_setup();

    GopConsole console;
    console.init();

    bool force_menu = console.any_key_pressed();

    ScannerConfig cfg;
    PodVector<BootEntry> entries;
    OsScanner::scan_all(self_dev, self_path, secure_boot, fw_setup, cfg, entries);

    INT32 nv_timeout = 0;
    if (NvramManager::read_timeout_seconds(nv_timeout)) {
        cfg.timeout_sec = nv_timeout;
    }

    if (force_menu && cfg.timeout_sec == 0) {
        cfg.timeout_sec = -1;
    }

    NvramManager::publish_loader_info(timer.elapsed_us());

    UINTN selected = 0;
    char oneshot[128]{};
    char def_entry[128]{};
    bool has_oneshot = NvramManager::read_oneshot_entry(oneshot, sizeof(oneshot));
    if (has_oneshot) {
        UINTN idx = find_matching_entry(entries, oneshot);
        if (idx != static_cast<UINTN>(-1)) {
            selected = idx;
            if (!force_menu) cfg.timeout_sec = 0;
        }
    } else if (NvramManager::read_default_entry(def_entry, sizeof(def_entry))) {
        UINTN idx = find_matching_entry(entries, def_entry);
        if (idx != static_cast<UINTN>(-1)) selected = idx;
    } else if (cfg.default_pattern[0] != 0) {
        UINTN idx = find_matching_entry(entries, cfg.default_pattern);
        if (idx != static_cast<UINTN>(-1)) selected = idx;
    }

    if (!force_menu && cfg.timeout_sec == 0 && !entries.empty()) {
        CHAR8 err[128]{};
        BootExecutor::execute(entries[selected], err, sizeof(err));
        cfg.timeout_sec = -1;
    }

    while (true) {
        if (entries.empty()) {
            console.clear_screen();
            console.draw_centered_row(console.rows() / 2, "No bootable operating systems found.", false);
            console.present_all();
            EFI_KEY_DATA kd{};
            while (!console.poll_key(kd)) efi_stall(2000);
            OsScanner::scan_all(self_dev, self_path, secure_boot, fw_setup, cfg, entries);
            continue;
        }

        UINT64 menu_start = timer.now_us();
        MenuAction act = console.run_menu(entries, cfg, timer, secure_boot, selected);
        NvramManager::publish_menu_time(timer.now_us() - menu_start);

        if (act == MenuAction::FwSetup) {
            BootEntry fw{};
            fw.kind = EntryKind::FwSetup;
            CHAR8 err[128]{};
            BootExecutor::execute(fw, err, sizeof(err));
        } else if (act == MenuAction::Reboot) {
            BootEntry rb{};
            rb.kind = EntryKind::Reboot;
            CHAR8 err[128]{};
            BootExecutor::execute(rb, err, sizeof(err));
        } else if (act == MenuAction::Shutdown) {
            BootEntry sd{};
            sd.kind = EntryKind::Shutdown;
            CHAR8 err[128]{};
            BootExecutor::execute(sd, err, sizeof(err));
        } else if (act == MenuAction::BootSelected) {
            CHAR8 err[128]{};
            EFI_STATUS bst = BootExecutor::execute(entries[selected], err, sizeof(err));
            console.init();
            if (efi_is_error(bst)) {
                console.clear_screen();
                console.draw_centered_row(console.rows() / 2, err[0] ? err : "Boot failed", true);
                console.draw_centered_row(console.rows() / 2 + 2, "Press any key to continue", false);
                console.present_all();
                EFI_KEY_DATA kd{};
                while (!console.poll_key(kd)) efi_stall(2000);
            }
            cfg.timeout_sec = -1;
        }
    }

    return EFI_SUCCESS;
}
