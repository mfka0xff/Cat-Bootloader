#pragma once

#include "efi_protocols.hpp"

struct CpuFeatures {
    UINT8 has_sse2;
    UINT8 has_sse42;
    UINT8 has_avx2;
    UINT8 has_erms;
    UINT8 has_rdrand;
    UINT8 has_invariant_tsc;
    UINT8 pad[2];
    UINT64 reserved_pad[3];
    CHAR8 vendor[16];
    CHAR8 brand[52];
};

struct FatBpbParsed {
    UINT32 total_sectors;
    UINT32 fat_size_sectors;
    UINT32 root_cluster;
    UINT32 root_dir_sectors;
    UINT32 first_data_sector;
    UINT32 total_clusters;
    UINT16 bytes_per_sector;
    UINT16 reserved_sectors;
    UINT16 root_entry_count;
    UINT8 sectors_per_cluster;
    UINT8 num_fats;
    UINT8 fat_bits;
    UINT8 pad[7];
};

struct ExtSbParsed {
    UINT32 block_size;
    UINT32 blocks_per_group;
    UINT32 inodes_per_group;
    UINT32 total_inodes;
    UINT32 incompat_flags;
    UINT32 group_count;
    UINT16 inode_size;
    UINT16 desc_size;
    UINT32 first_data_block;
};

extern "C" {
    EFI_HANDLE asm_get_image_handle();
    EFI_SYSTEM_TABLE* asm_get_system_table();
    EFI_BOOT_SERVICES* asm_get_boot_services();
    EFI_RUNTIME_SERVICES* asm_get_runtime_services();

    UINTN efi_call0(void* fn);
    UINTN efi_call1(void* fn, UINTN a1);
    UINTN efi_call2(void* fn, UINTN a1, UINTN a2);
    UINTN efi_call3(void* fn, UINTN a1, UINTN a2, UINTN a3);
    UINTN efi_call4(void* fn, UINTN a1, UINTN a2, UINTN a3, UINTN a4);
    UINTN efi_call5(void* fn, UINTN a1, UINTN a2, UINTN a3, UINTN a4, UINTN a5);
    UINTN efi_call6(void* fn, UINTN a1, UINTN a2, UINTN a3, UINTN a4, UINTN a5, UINTN a6);
    UINTN efi_call7(void* fn, UINTN a1, UINTN a2, UINTN a3, UINTN a4, UINTN a5, UINTN a6, UINTN a7);

    void asm_detect_cpu_features(CpuFeatures* out);
    UINT64 asm_rdtsc();
    UINT64 asm_rdtscp(UINT32* aux);
    void asm_cpu_pause();
    void asm_cpu_halt();
    UINT32 asm_crc32c_hw(UINT32 seed, const void* data, UINT64 len);
    UINT32 asm_crc32_ieee(UINT32 seed, const void* data, UINT64 len);
    UINT32 asm_rdrand64(UINT64* out);

    void* fast_memcpy(void* dst, const void* src, UINT64 len);
    void* fast_memmove(void* dst, const void* src, UINT64 len);
    void* fast_memset(void* dst, int val, UINT64 len);
    int fast_memcmp(const void* a, const void* b, UINT64 len);
    void fast_memzero(void* dst, UINT64 len);

    UINT64 asm_ascii_len(const char* s);
    int asm_ascii_cmp(const char* a, const char* b);
    int asm_ascii_icmp(const char* a, const char* b);
    int asm_ascii_ncmp(const char* a, const char* b, UINT64 n);
    int asm_ascii_nicmp(const char* a, const char* b, UINT64 n);
    const char* asm_ascii_find_char(const char* s, char ch);
    void asm_ascii_to_lower(char* s);
    UINT64 asm_utf16_len(const CHAR16* s);
    int asm_utf16_cmp(const CHAR16* a, const CHAR16* b);
    int asm_utf16_icmp(const CHAR16* a, const CHAR16* b);
    UINT64 asm_ascii_to_utf16(const char* src, CHAR16* dst, UINT64 max_chars);
    UINT64 asm_utf16_to_ascii(const CHAR16* src, char* dst, UINT64 max_chars);
    void asm_normalize_efi_path(CHAR16* path);

    UINT32 asm_gop_pack_pixel(UINT8 r, UINT8 g, UINT8 b, UINT32 fmt, UINT32 r_mask, UINT32 g_mask, UINT32 b_mask);
    void asm_gop_fill_rect(UINT32* fb, UINT32 ppsl, UINT32 x, UINT32 y, UINT32 w, UINT32 h, UINT32 pixel);
    void asm_gop_blit_glyph_1x(UINT32* fb, UINT32 ppsl, UINT32 x, UINT32 y, const UINT8* glyph16, UINT32 fg_pixel, UINT32 bg_pixel);
    void asm_gop_blit_glyph_2x(UINT32* fb, UINT32 ppsl, UINT32 x, UINT32 y, const UINT8* glyph16, UINT32 fg_pixel, UINT32 bg_pixel);
    void asm_gop_copy_rows(UINT32* fb, UINT32 ppsl, UINT32 dst_y, UINT32 src_y, UINT32 w, UINT32 h);

    UINT32 asm_guid_equal(const void* a, const void* b);
    UINT32 asm_guid_is_zero(const void* a);
    UINT16 asm_bswap16(UINT16 v);
    UINT32 asm_bswap32(UINT32 v);
    UINT64 asm_bswap64(UINT64 v);
    UINT16 asm_read_le16(const void* p);
    UINT32 asm_read_le32(const void* p);
    UINT64 asm_read_le64(const void* p);
    UINT32 asm_read_be32(const void* p);
    UINT32 asm_validate_pe_efi_x64(const void* data, UINT64 size);
    UINT32 asm_validate_gpt_header(const void* hdr, UINT64 lba_self);

    UINT32 asm_fat_cluster_next(const UINT8* fat_table, UINT32 cluster, UINT32 fat_type);
    UINT32 asm_fat_lfn_extract(const UINT8* dir_entry, CHAR16* out13);
    UINT32 asm_ext4_check_magic(const void* superblock);
    UINT32 asm_iso9660_check_pvd(const void* sector);
    UINT64 asm_fnv1a_64(const void* data, UINT64 len);

    extern const UINT8 asm_cat_logo_32x22[];
    const UINT8* asm_font_get_glyph(UINT8 ch);
    void asm_gop_draw_string_1x(UINT32* fb, UINT32 ppsl, UINT32 x, UINT32 y, const char* s, UINT32 fg_pixel, UINT32 bg_pixel);
    void asm_gop_draw_string_2x(UINT32* fb, UINT32 ppsl, UINT32 x, UINT32 y, const char* s, UINT32 fg_pixel, UINT32 bg_pixel);
    void asm_gop_present_rect(UINT32* fb, UINT32 fb_ppsl, const UINT32* backbuf, UINT32 bb_ppsl, UINT32 x, UINT32 y, UINT32 w, UINT32 h);
    void asm_gop_blit_mono_bitmap(UINT32* fb, UINT32 ppsl, UINT32 x, UINT32 y, const UINT8* bmp, UINT32 w, UINT32 h, UINT32 scale, UINT32 fg_pixel, UINT32 bg_pixel);
    void asm_gop_draw_box_border(UINT32* fb, UINT32 ppsl, UINT32 x, UINT32 y, UINT32 w, UINT32 h, UINT32 thickness, UINT32 pixel);

    UINT64 asm_dp_byte_len(const void* dp);
    const void* asm_dp_find_node(const void* dp, UINT8 type, UINT8 subtype);
    void asm_dp_build_file_dp(void* out_buf, const void* base_dp, UINT64 prefix_len, const CHAR16* file_path, UINT64 path_chars);
    void asm_format_boot_var_name(UINT16 id, CHAR16* out8);
    void asm_format_guid_ascii(const EFI_GUID* g, char* out37);
    void asm_format_i64_ascii(INT64 val, char* out, UINT64 max_chars);
    UINT32 asm_parse_i64_ascii(const char* s, INT64* out);
    UINT32 asm_wildcard_match_ci(const char* pat, const char* str);
    void asm_slugify_ascii(const char* src, char* out, UINT64 max_chars);

    UINT32 asm_fat_parse_bpb(const UINT8* sec512, FatBpbParsed* out);
    UINT32 asm_fat_decode_short_name(const UINT8* raw11, CHAR16* out);
    UINT8 asm_fat_short_checksum(const UINT8* raw11);
    UINT32 asm_ext_parse_superblock(const UINT8* sb1024, ExtSbParsed* out);
    UINT64 asm_ext_extent_leaf_lookup(const UINT8* header, UINT32 logical_block);

    EFI_STATUS asm_efi_alloc_pool(UINT64 mem_type, UINT64 size, void** out);
    EFI_STATUS asm_efi_free_pool(void* ptr);
    EFI_STATUS asm_efi_stall(UINT64 us);
    EFI_STATUS asm_efi_set_watchdog(UINT64 timeout, UINT64 code, UINT64 data_sz, void* data);
    EFI_STATUS asm_efi_handle_protocol(EFI_HANDLE handle, const void* guid, void** iface);
    EFI_STATUS asm_efi_locate_protocol(const void* guid, void* reg, void** iface);
    EFI_STATUS asm_efi_locate_handle_buffer(UINT32 type, const void* proto, void* key, UINT64* count, void*** buf);
    EFI_STATUS asm_efi_connect_controller(EFI_HANDLE ctrl, EFI_HANDLE* drv, void* rem_dp, UINT8 recursive);
    EFI_STATUS asm_efi_get_variable(const CHAR16* name, const void* guid, UINT32* attrs, UINT64* sz, void* data);
    EFI_STATUS asm_efi_set_variable(const CHAR16* name, const void* guid, UINT32 attrs, UINT64 sz, const void* data);
    EFI_STATUS asm_efi_reset_system(UINT32 type, EFI_STATUS status, UINT64 data_sz, const void* data);
}

template <typename T>
inline UINTN efi_ptr(T p) {
    return reinterpret_cast<UINTN>(p);
}

inline EFI_STATUS efi_stall(UINTN microseconds) {
    return asm_efi_stall(microseconds);
}
