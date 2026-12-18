#pragma once

#include "memory.hpp"

enum class MediaKind : UINT8 {
    Unknown = 0,
    Internal = 1,
    ExternalUsb = 2,
    Optical = 3
};

enum class FsType : UINT8 {
    Unknown = 0,
    UefiSimpleFs = 1,
    Fat12 = 2,
    Fat16 = 3,
    Fat32 = 4,
    Ext234 = 5,
    Iso9660 = 6
};

struct VolumeInfo {
    EFI_HANDLE handle = nullptr;
    EFI_BLOCK_IO_PROTOCOL* block_io = nullptr;
    EFI_DISK_IO_PROTOCOL* disk_io = nullptr;
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL* simple_fs = nullptr;
    EFI_DEVICE_PATH_PROTOCOL* device_path = nullptr;
    UINT64 part_start_lba = 0;
    UINT64 part_size_lba = 0;
    UINT32 block_size = 512;
    UINT32 media_id = 0;
    UINT32 part_number = 0;
    EFI_GUID part_type_guid{};
    EFI_GUID part_unique_guid{};
    MediaKind media_kind = MediaKind::Unknown;
    FsType fs_type = FsType::Unknown;
    bool is_esp = false;
    bool is_raw_partition = false;
    CHAR16 label[64]{};
};

struct DirEntry {
    CHAR16 name[256]{};
    UINT64 size = 0;
    bool is_dir = false;
};

class VolumeFs {
public:
    VolumeFs() = default;
    ~VolumeFs() { unmount(); }

    VolumeFs(const VolumeFs&) = delete;
    VolumeFs& operator=(const VolumeFs&) = delete;

    bool mount(VolumeInfo& vol);
    void unmount();

    bool read_bytes_raw(UINT64 offset, UINTN size, void* out) const;
    bool exists(const CHAR16* path) const;
    bool list_dir(const CHAR16* path, PodVector<DirEntry>& out) const;
    bool read_file(const CHAR16* path, UniqueBuffer& out, UINTN max_bytes = 64ULL * 1024ULL * 1024ULL) const;

    const VolumeInfo& info() const { return vol_; }
    FsType fs_type() const { return vol_.fs_type; }

private:
    struct FatState {
        UINT16 bytes_per_sector = 0;
        UINT8 sectors_per_cluster = 0;
        UINT16 reserved_sectors = 0;
        UINT8 num_fats = 0;
        UINT16 root_entry_count = 0;
        UINT32 total_sectors = 0;
        UINT32 fat_size_sectors = 0;
        UINT32 root_cluster = 0;
        UINT32 root_dir_sectors = 0;
        UINT32 first_data_sector = 0;
        UINT32 total_clusters = 0;
        UINT8 fat_bits = 0;
        UniqueBuffer fat_cache;
    };

    struct ExtState {
        UINT32 block_size = 0;
        UINT32 blocks_per_group = 0;
        UINT32 inodes_per_group = 0;
        UINT32 total_inodes = 0;
        UINT16 inode_size = 128;
        UINT16 desc_size = 32;
        UINT32 incompat_flags = 0;
        UINT32 group_count = 0;
        UINT64 bgdt_offset = 0;
    };

    struct IsoState {
        UINT32 block_size = 2048;
        UINT32 root_extent = 0;
        UINT32 root_size = 0;
    };

    VolumeInfo vol_{};
    EFI_FILE_PROTOCOL* uefi_root_ = nullptr;
    FatState fat_{};
    ExtState ext_{};
    IsoState iso_{};

    bool probe_fat();
    bool probe_ext();
    bool probe_iso();

    bool uefi_list_dir(const CHAR16* path, PodVector<DirEntry>& out) const;
    bool uefi_read_file(const CHAR16* path, UniqueBuffer& out, UINTN max_bytes) const;
    bool uefi_exists(const CHAR16* path) const;

    UINT64 fat_cluster_to_offset(UINT32 cluster) const;
    UINT32 fat_next_cluster(UINT32 cluster) const;
    bool fat_read_cluster(UINT32 cluster, void* out) const;
    bool fat_list_dir_cluster(UINT32 start_cluster, bool is_root_fixed, PodVector<DirEntry>& out) const;
    bool fat_resolve_path(const CHAR16* path, UINT32& out_cluster, UINT64& out_size, bool& out_is_dir, bool& out_is_root_fixed) const;

    bool ext_read_block(UINT64 block, void* out) const;
    bool ext_read_inode(UINT32 ino, UINT8* inode_buf, UINTN buf_size) const;
    UINT64 ext_inode_map_block(const UINT8* inode_buf, UINT32 logical_block) const;
    UINT64 ext_extent_lookup(const UINT8* header, UINT32 logical_block) const;
    bool ext_read_inode_data(const UINT8* inode_buf, UniqueBuffer& out, UINTN max_bytes) const;
    bool ext_list_inode_dir(const UINT8* inode_buf, PodVector<DirEntry>& out) const;
    bool ext_resolve_path(const CHAR16* path, UINT32& out_ino, UINT8* inode_buf, UINTN depth = 0) const;

    bool iso_list_dir_extent(UINT32 extent, UINT32 size, PodVector<DirEntry>& out) const;
    bool iso_resolve_path(const CHAR16* path, UINT32& out_extent, UINT32& out_size, bool& out_is_dir) const;
};

class DiskEnumerator {
public:
    static void load_external_drivers(EFI_HANDLE boot_device_handle);
    static void enumerate_volumes(PodVector<VolumeInfo>& out_volumes);
};
