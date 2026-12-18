#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct BootEntryInfo {
    uint16_t id = 0;
    std::string label;
    std::string path;
    bool active = false;
    bool is_catboot = false;
};

struct EspVolumeInfo {
    std::string mount_path;
    std::string device_desc;
    uint32_t part_number = 0;
    uint64_t start_lba = 0;
    uint64_t size_lba = 0;
    uint8_t part_guid[16]{};
};

struct SystemEfiStatus {
    bool is_uefi = false;
    bool has_privilege = false;
    bool secure_boot = false;
    std::vector<uint16_t> boot_order;
    bool has_boot_current = false;
    uint16_t boot_current = 0;
    bool has_boot_next = false;
    uint16_t boot_next = 0;
    std::vector<BootEntryInfo> entries;
};

bool platform_init_privilege(std::string& err);
bool platform_read_status(SystemEfiStatus& out, std::string& err);
bool platform_find_esps(std::vector<EspVolumeInfo>& out, std::string& err);
bool platform_install_catboot(
    const std::string& efi_src_path,
    const EspVolumeInfo& esp,
    bool put_first,
    bool also_fallback,
    std::string& out_msg,
    std::string& err
);
bool platform_uninstall_catboot(
    bool remove_files,
    const std::vector<EspVolumeInfo>& esps,
    std::string& out_msg,
    std::string& err
);
bool platform_set_boot_order(const std::vector<uint16_t>& order, std::string& err);
bool platform_set_boot_next(uint16_t id, std::string& err);
bool platform_delete_boot_entry(uint16_t id, std::string& err);
