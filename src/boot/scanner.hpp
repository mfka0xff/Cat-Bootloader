#pragma once

#include "fs_drivers.hpp"

enum class EntryKind : UINT8 {
    Linux = 0,
    Windows = 1,
    MacOs = 2,
    Shell = 3,
    EfiOther = 4,
    FwSetup = 5,
    Reboot = 6,
    Shutdown = 7
};

struct BootEntry {
    CHAR8 id[128]{};
    CHAR8 title[128]{};
    CHAR8 sort_key[64]{};
    CHAR8 version[64]{};
    CHAR16 loader_path[512]{};
    CHAR16 initrd_paths[4][256]{};
    UINT8 initrd_count = 0;
    CHAR8 options[1024]{};
    VolumeInfo volume{};
    EntryKind kind = EntryKind::EfiOther;
    UINT64 dedup_hash = 0;
    UINT32 priority = 100;
    bool from_bls = false;
    bool is_efi_stub = false;
};

struct ScannerConfig {
    INT32 timeout_sec = 5;
    CHAR8 default_pattern[128]{};
    bool editor_enabled = true;
    bool auto_entries = true;
    bool auto_firmware = true;
    bool auto_reboot = true;
    bool auto_shutdown = true;
};

class OsScanner {
public:
    static void scan_all(
        EFI_HANDLE self_device_handle,
        const CHAR16* self_path,
        bool secure_boot,
        bool fw_setup_supported,
        ScannerConfig& out_config,
        PodVector<BootEntry>& out_entries
    );
};
