#include "fs_drivers.hpp"

namespace {

#pragma pack(push, 1)
struct GptHeader {
    UINT64 Signature;
    UINT32 Revision;
    UINT32 HeaderSize;
    UINT32 HeaderCrc32;
    UINT32 Reserved;
    UINT64 MyLba;
    UINT64 AlternateLba;
    UINT64 FirstUsableLba;
    UINT64 LastUsableLba;
    EFI_GUID DiskGuid;
    UINT64 PartitionEntryLba;
    UINT32 NumberOfPartitionEntries;
    UINT32 SizeOfPartitionEntry;
    UINT32 PartitionEntryArrayCrc32;
};

struct GptPartitionEntry {
    EFI_GUID TypeGuid;
    EFI_GUID UniqueGuid;
    UINT64 StartingLba;
    UINT64 EndingLba;
    UINT64 Attributes;
    CHAR16 Name[36];
};
#pragma pack(pop)

MediaKind classify_device_path(const EFI_DEVICE_PATH_PROTOCOL* dp) {
    if (!dp) return MediaKind::Unknown;
    const UINT8* p = reinterpret_cast<const UINT8*>(dp);
    UINTN pos = 0;
    MediaKind kind = MediaKind::Internal;
    while (pos < 4096) {
        auto* node = reinterpret_cast<const EFI_DEVICE_PATH_PROTOCOL*>(p + pos);
        UINT16 len = static_cast<UINT16>(node->Length[0]) | (static_cast<UINT16>(node->Length[1]) << 8);
        if (len < 4) break;
        if (node->Type == MESSAGING_DEVICE_PATH) {
            if (node->SubType == MSG_USB_DP || node->SubType == MSG_USB_CLASS_DP) {
                kind = MediaKind::ExternalUsb;
            }
        } else if (node->Type == MEDIA_DEVICE_PATH && node->SubType == MEDIA_CDROM_DP) {
            return MediaKind::Optical;
        }
        if (node->Type == END_DEVICE_PATH_TYPE && node->SubType == END_ENTIRE_DEVICE_PATH_SUBTYPE) break;
        pos += len;
    }
    return kind;
}

bool extract_hd_node(const EFI_DEVICE_PATH_PROTOCOL* dp, HARDDRIVE_DEVICE_PATH& out_hd) {
    if (!dp) return false;
    const UINT8* p = reinterpret_cast<const UINT8*>(dp);
    UINTN pos = 0;
    while (pos < 4096) {
        auto* node = reinterpret_cast<const EFI_DEVICE_PATH_PROTOCOL*>(p + pos);
        UINT16 len = static_cast<UINT16>(node->Length[0]) | (static_cast<UINT16>(node->Length[1]) << 8);
        if (len < 4) break;
        if (node->Type == MEDIA_DEVICE_PATH && node->SubType == MEDIA_HARDDRIVE_DP && len >= sizeof(HARDDRIVE_DEVICE_PATH)) {
            fast_memcpy(&out_hd, node, sizeof(HARDDRIVE_DEVICE_PATH));
            return true;
        }
        if (node->Type == END_DEVICE_PATH_TYPE && node->SubType == END_ENTIRE_DEVICE_PATH_SUBTYPE) break;
        pos += len;
    }
    return false;
}

void clean_utf16_label(CHAR16* s, UINTN max_chars) {
    if (!s || max_chars == 0) return;
    s[max_chars - 1] = 0;
    UINTN len = asm_utf16_len(s);
    while (len > 0 && (s[len - 1] == u' ' || s[len - 1] == 0)) {
        s[--len] = 0;
    }
}

void join_efi_path(const CHAR16* base, const CHAR16* name, CHAR16* out, UINTN max_chars) {
    UINTN i = 0;
    if (base && *base) {
        for (UINTN k = 0; base[k] != 0 && i + 2 < max_chars; ++k) {
            out[i++] = (base[k] == u'/') ? u'\\' : base[k];
        }
    }
    if (i == 0 || out[i - 1] != u'\\') {
        if (i + 2 < max_chars) out[i++] = u'\\';
    }
    if (name) {
        for (UINTN k = 0; name[k] != 0 && i + 1 < max_chars; ++k) {
            out[i++] = name[k];
        }
    }
    out[i] = 0;
}

bool split_next_segment(const CHAR16*& cursor, CHAR16* seg, UINTN max_chars) {
    while (*cursor == u'\\' || *cursor == u'/') ++cursor;
    if (*cursor == 0) return false;
    UINTN i = 0;
    while (*cursor != 0 && *cursor != u'\\' && *cursor != u'/') {
        if (i + 1 < max_chars) seg[i++] = *cursor;
        ++cursor;
    }
    seg[i] = 0;
    return i > 0;
}

bool fat_decode_short_name(const UINT8* raw11, CHAR16* out) {
    UINTN pos = 0;
    UINTN base_end = 8;
    while (base_end > 0 && raw11[base_end - 1] == ' ') --base_end;
    for (UINTN i = 0; i < base_end; ++i) {
        UINT8 c = raw11[i];
        if (i == 0 && c == 0x05) c = 0xE5;
        out[pos++] = static_cast<CHAR16>(c);
    }
    UINTN ext_end = 11;
    while (ext_end > 8 && raw11[ext_end - 1] == ' ') --ext_end;
    if (ext_end > 8) {
        out[pos++] = u'.';
        for (UINTN i = 8; i < ext_end; ++i) {
            out[pos++] = static_cast<CHAR16>(raw11[i]);
        }
    }
    out[pos] = 0;
    return pos > 0;
}

UINT8 fat_short_checksum(const UINT8* raw11) {
    UINT8 sum = 0;
    for (UINTN i = 0; i < 11; ++i) {
        sum = static_cast<UINT8>(((sum & 1) ? 0x80 : 0) + (sum >> 1) + raw11[i]);
    }
    return sum;
}

void try_load_driver_file(EFI_HANDLE dev_handle, const CHAR16* dir_path) {
    auto* bs = asm_get_boot_services();
    if (!bs || !bs->HandleProtocol || !bs->LoadImage || !bs->StartImage) return;
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL* fs = nullptr;
    if (efi_is_error(efi_call3(bs->HandleProtocol, efi_ptr(dev_handle), efi_ptr(&EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID), efi_ptr(&fs))) || !fs) return;
    EFI_FILE_PROTOCOL* root = nullptr;
    if (efi_is_error(efi_call2(fs->OpenVolume, efi_ptr(fs), efi_ptr(&root))) || !root) return;
    EFI_FILE_PROTOCOL* dir = nullptr;
    if (efi_is_error(efi_call5(root->Open, efi_ptr(root), efi_ptr(&dir), efi_ptr(dir_path), EFI_FILE_MODE_READ, 0)) || !dir) {
        efi_call1(root->Close, efi_ptr(root));
        return;
    }

    UniqueBuffer info_buf(1024);
    while (info_buf.valid()) {
        UINTN sz = info_buf.size();
        EFI_STATUS st = efi_call3(dir->Read, efi_ptr(dir), efi_ptr(&sz), efi_ptr(info_buf.data()));
        if (st == EFI_BUFFER_TOO_SMALL) {
            if (!info_buf.alloc(sz)) break;
            st = efi_call3(dir->Read, efi_ptr(dir), efi_ptr(&sz), efi_ptr(info_buf.data()));
        }
        if (efi_is_error(st) || sz == 0) break;
        auto* fi = reinterpret_cast<const EFI_FILE_INFO*>(info_buf.data());
        if ((fi->Attribute & EFI_FILE_DIRECTORY) != 0) continue;
        UINTN nlen = asm_utf16_len(fi->FileName);
        if (nlen < 5) continue;
        if (asm_utf16_icmp(fi->FileName + nlen - 4, u".efi") != 0) continue;

        CHAR16 full_path[512];
        join_efi_path(dir_path, fi->FileName, full_path, 512);
        EFI_FILE_PROTOCOL* f = nullptr;
        if (efi_is_error(efi_call5(root->Open, efi_ptr(root), efi_ptr(&f), efi_ptr(full_path), EFI_FILE_MODE_READ, 0)) || !f) continue;

        UINT64 file_size = fi->FileSize;
        if (file_size >= 256 && file_size <= 8ULL * 1024ULL * 1024ULL) {
            UniqueBuffer bin(static_cast<UINTN>(file_size));
            if (bin.valid()) {
                UINTN rsz = static_cast<UINTN>(file_size);
                if (!efi_is_error(efi_call3(f->Read, efi_ptr(f), efi_ptr(&rsz), efi_ptr(bin.data()))) &&
                    asm_validate_pe_efi_x64(bin.data(), rsz)) {
                    EFI_HANDLE drv_img = nullptr;
                    EFI_STATUS lst = efi_call6(bs->LoadImage, 0, efi_ptr(asm_get_image_handle()), 0, efi_ptr(bin.data()), rsz, efi_ptr(&drv_img));
                    if (!efi_is_error(lst) && drv_img) {
                        efi_call3(bs->StartImage, efi_ptr(drv_img), 0, 0);
                    }
                }
            }
        }
        efi_call1(f->Close, efi_ptr(f));
    }

    efi_call1(dir->Close, efi_ptr(dir));
    efi_call1(root->Close, efi_ptr(root));
}

}

bool VolumeFs::mount(VolumeInfo& vol) {
    unmount();
    vol_ = vol;

    if (vol_.simple_fs && vol_.simple_fs->OpenVolume) {
        EFI_STATUS st = efi_call2(vol_.simple_fs->OpenVolume, efi_ptr(vol_.simple_fs), efi_ptr(&uefi_root_));
        if (!efi_is_error(st) && uefi_root_) {
            vol_.fs_type = FsType::UefiSimpleFs;
            UniqueBuffer fs_info(512);
            if (fs_info.valid() && uefi_root_->GetInfo) {
                UINTN sz = fs_info.size();
                if (!efi_is_error(efi_call4(uefi_root_->GetInfo, efi_ptr(uefi_root_), efi_ptr(&EFI_FILE_SYSTEM_INFO_GUID), efi_ptr(&sz), efi_ptr(fs_info.data())))) {
                    auto* info = reinterpret_cast<const EFI_FILE_SYSTEM_INFO*>(fs_info.data());
                    if (vol_.label[0] == 0 && info->VolumeLabel[0] != 0) {
                        UINTN len = asm_utf16_len(info->VolumeLabel);
                        if (len > 63) len = 63;
                        fast_memcpy(vol_.label, info->VolumeLabel, len * sizeof(CHAR16));
                        vol_.label[len] = 0;
                        clean_utf16_label(vol_.label, 64);
                    }
                }
            }
            vol = vol_;
            return true;
        }
    }

    if (probe_fat()) {
        vol = vol_;
        return true;
    }
    if (probe_ext()) {
        vol = vol_;
        return true;
    }
    if (probe_iso()) {
        vol = vol_;
        return true;
    }
    return false;
}

void VolumeFs::unmount() {
    if (uefi_root_ && uefi_root_->Close) {
        efi_call1(uefi_root_->Close, efi_ptr(uefi_root_));
    }
    uefi_root_ = nullptr;
    fat_.fat_cache.reset();
    vol_.fs_type = FsType::Unknown;
}

bool VolumeFs::read_bytes_raw(UINT64 offset, UINTN size, void* out) const {
    if (size == 0) return true;
    if (!vol_.block_io || !vol_.block_io->Media || !vol_.block_io->Media->MediaPresent) return false;
    UINT64 base_offset = vol_.is_raw_partition ? (vol_.part_start_lba * vol_.block_size) : 0ULL;
    UINT64 abs_offset = base_offset + offset;

    if (vol_.disk_io && vol_.disk_io->ReadDisk && !vol_.is_raw_partition) {
        EFI_STATUS st = efi_call5(vol_.disk_io->ReadDisk, efi_ptr(vol_.disk_io), vol_.media_id, abs_offset, size, efi_ptr(out));
        if (!efi_is_error(st)) return true;
    }

    UINT32 bsz = vol_.block_io->Media->BlockSize;
    if (bsz < 512) bsz = 512;
    UINT64 start_lba = abs_offset / bsz;
    UINT64 end_byte = abs_offset + size;
    UINT64 end_lba = (end_byte + bsz - 1) / bsz;
    UINTN blocks = static_cast<UINTN>(end_lba - start_lba);
    if (blocks == 0 || blocks > 131072) return false;

    UniqueBuffer bounce(blocks * bsz);
    if (!bounce.valid()) return false;
    EFI_STATUS st = efi_call5(vol_.block_io->ReadBlocks, efi_ptr(vol_.block_io), vol_.media_id, start_lba, blocks * bsz, efi_ptr(bounce.data()));
    if (efi_is_error(st)) return false;

    UINTN lead = static_cast<UINTN>(abs_offset - start_lba * bsz);
    fast_memcpy(out, bounce.data() + lead, size);
    return true;
}

bool VolumeFs::probe_fat() {
    UINT8 sec[512];
    if (!read_bytes_raw(0, 512, sec)) return false;
    if (sec[510] != 0x55 || sec[511] != 0xAA) return false;
    UINT16 bps = asm_read_le16(sec + 11);
    UINT8 spc = sec[13];
    if (bps != 512 && bps != 1024 && bps != 2048 && bps != 4096) return false;
    if (spc == 0 || (spc & (spc - 1)) != 0) return false;

    UINT16 rsvd = asm_read_le16(sec + 14);
    UINT8 nfats = sec[16];
    UINT16 root_cnt = asm_read_le16(sec + 17);
    UINT16 tot16 = asm_read_le16(sec + 19);
    UINT16 fsz16 = asm_read_le16(sec + 22);
    UINT32 tot32 = asm_read_le32(sec + 32);
    UINT32 fsz32 = asm_read_le32(sec + 36);

    UINT32 total_sec = (tot16 != 0) ? tot16 : tot32;
    UINT32 fat_sec = (fsz16 != 0) ? fsz16 : fsz32;
    if (rsvd == 0 || nfats == 0 || fat_sec == 0 || total_sec == 0) return false;

    UINT32 root_dir_sec = ((static_cast<UINT32>(root_cnt) * 32U) + (bps - 1U)) / bps;
    UINT32 first_data = rsvd + static_cast<UINT32>(nfats) * fat_sec + root_dir_sec;
    if (total_sec <= first_data) return false;

    UINT32 data_sec = total_sec - first_data;
    UINT32 clusters = data_sec / spc;
    if (clusters == 0) return false;

    fat_.bytes_per_sector = bps;
    fat_.sectors_per_cluster = spc;
    fat_.reserved_sectors = rsvd;
    fat_.num_fats = nfats;
    fat_.root_entry_count = root_cnt;
    fat_.total_sectors = total_sec;
    fat_.fat_size_sectors = fat_sec;
    fat_.root_dir_sectors = root_dir_sec;
    fat_.first_data_sector = first_data;
    fat_.total_clusters = clusters;

    if (clusters < 4085) {
        fat_.fat_bits = 12;
        vol_.fs_type = FsType::Fat12;
    } else if (clusters < 65525) {
        fat_.fat_bits = 16;
        vol_.fs_type = FsType::Fat16;
    } else {
        fat_.fat_bits = 32;
        vol_.fs_type = FsType::Fat32;
    }

    if (fat_.fat_bits == 32) {
        fat_.root_cluster = asm_read_le32(sec + 44);
        if (fat_.root_cluster < 2) fat_.root_cluster = 2;
        if (vol_.label[0] == 0 && sec[66] == 0x29) {
            CHAR8 ascii[12];
            fast_memcpy(ascii, sec + 71, 11);
            ascii[11] = 0;
            asm_ascii_to_utf16(ascii, vol_.label, 64);
            clean_utf16_label(vol_.label, 64);
        }
    } else {
        fat_.root_cluster = 0;
        if (vol_.label[0] == 0 && sec[38] == 0x29) {
            CHAR8 ascii[12];
            fast_memcpy(ascii, sec + 43, 11);
            ascii[11] = 0;
            asm_ascii_to_utf16(ascii, vol_.label, 64);
            clean_utf16_label(vol_.label, 64);
        }
    }

    UINTN fat_bytes = static_cast<UINTN>(fat_sec) * bps;
    if (fat_bytes <= 16ULL * 1024ULL * 1024ULL) {
        if (fat_.fat_cache.alloc(fat_bytes)) {
            if (!read_bytes_raw(static_cast<UINT64>(rsvd) * bps, fat_bytes, fat_.fat_cache.data())) {
                fat_.fat_cache.reset();
            }
        }
    }
    return true;
}

bool VolumeFs::probe_ext() {
    UINT8 sb[1024];
    if (!read_bytes_raw(1024, 1024, sb)) return false;
    UINT32 bsz = asm_ext4_check_magic(sb);
    if (bsz == 0) return false;

    ext_.block_size = bsz;
    ext_.total_inodes = asm_read_le32(sb + 0x00);
    ext_.blocks_per_group = asm_read_le32(sb + 0x20);
    ext_.inodes_per_group = asm_read_le32(sb + 0x28);
    if (ext_.blocks_per_group == 0 || ext_.inodes_per_group == 0) return false;

    UINT32 rev = asm_read_le32(sb + 0x4C);
    ext_.inode_size = (rev >= 1) ? asm_read_le16(sb + 0x58) : 128;
    if (ext_.inode_size < 128) ext_.inode_size = 128;

    ext_.incompat_flags = asm_read_le32(sb + 0x60);
    ext_.desc_size = 32;
    if ((ext_.incompat_flags & 0x0080U) != 0) {
        UINT16 dsz = asm_read_le16(sb + 0xFE);
        if (dsz >= 32) ext_.desc_size = dsz;
    }

    UINT32 first_data_block = asm_read_le32(sb + 0x14);
    ext_.bgdt_offset = static_cast<UINT64>(first_data_block + 1) * ext_.block_size;
    ext_.group_count = (ext_.total_inodes + ext_.inodes_per_group - 1) / ext_.inodes_per_group;

    if (vol_.label[0] == 0 && sb[0x78] != 0) {
        CHAR8 lbl[17];
        fast_memcpy(lbl, sb + 0x78, 16);
        lbl[16] = 0;
        asm_ascii_to_utf16(lbl, vol_.label, 64);
        clean_utf16_label(vol_.label, 64);
    }

    vol_.fs_type = FsType::Ext234;
    return true;
}

bool VolumeFs::probe_iso() {
    UINT8 pvd[2048];
    if (!read_bytes_raw(16ULL * 2048ULL, 2048, pvd)) return false;
    if (!asm_iso9660_check_pvd(pvd)) return false;
    iso_.block_size = asm_read_le16(pvd + 128);
    if (iso_.block_size == 0) iso_.block_size = 2048;
    iso_.root_extent = asm_read_le32(pvd + 156 + 2);
    iso_.root_size = asm_read_le32(pvd + 156 + 10);
    if (vol_.label[0] == 0) {
        CHAR8 lbl[33];
        fast_memcpy(lbl, pvd + 40, 32);
        lbl[32] = 0;
        asm_ascii_to_utf16(lbl, vol_.label, 64);
        clean_utf16_label(vol_.label, 64);
    }
    vol_.fs_type = FsType::Iso9660;
    return true;
}

bool VolumeFs::exists(const CHAR16* path) const {
    if (!path) return false;
    if (vol_.fs_type == FsType::UefiSimpleFs) return uefi_exists(path);
    if (vol_.fs_type == FsType::Fat12 || vol_.fs_type == FsType::Fat16 || vol_.fs_type == FsType::Fat32) {
        UINT32 cl = 0;
        UINT64 sz = 0;
        bool is_dir = false;
        bool is_root = false;
        return fat_resolve_path(path, cl, sz, is_dir, is_root);
    }
    if (vol_.fs_type == FsType::Ext234) {
        UINT32 ino = 0;
        UINT8 inode_buf[256];
        return ext_resolve_path(path, ino, inode_buf, 0);
    }
    if (vol_.fs_type == FsType::Iso9660) {
        UINT32 ext = 0, sz = 0;
        bool is_dir = false;
        return iso_resolve_path(path, ext, sz, is_dir);
    }
    return false;
}

bool VolumeFs::list_dir(const CHAR16* path, PodVector<DirEntry>& out) const {
    out.clear();
    if (!path) return false;
    if (vol_.fs_type == FsType::UefiSimpleFs) return uefi_list_dir(path, out);
    if (vol_.fs_type == FsType::Fat12 || vol_.fs_type == FsType::Fat16 || vol_.fs_type == FsType::Fat32) {
        UINT32 cl = 0;
        UINT64 sz = 0;
        bool is_dir = false;
        bool is_root = false;
        if (!fat_resolve_path(path, cl, sz, is_dir, is_root) || !is_dir) return false;
        return fat_list_dir_cluster(cl, is_root, out);
    }
    if (vol_.fs_type == FsType::Ext234) {
        UINT32 ino = 0;
        UINT8 inode_buf[256];
        if (!ext_resolve_path(path, ino, inode_buf, 0)) return false;
        UINT16 mode = asm_read_le16(inode_buf);
        if ((mode & 0xF000U) != 0x4000U) return false;
        return ext_list_inode_dir(inode_buf, out);
    }
    if (vol_.fs_type == FsType::Iso9660) {
        UINT32 ext = 0, sz = 0;
        bool is_dir = false;
        if (!iso_resolve_path(path, ext, sz, is_dir) || !is_dir) return false;
        return iso_list_dir_extent(ext, sz, out);
    }
    return false;
}

bool VolumeFs::read_file(const CHAR16* path, UniqueBuffer& out, UINTN max_bytes) const {
    out.reset();
    if (!path) return false;
    if (vol_.fs_type == FsType::UefiSimpleFs) return uefi_read_file(path, out, max_bytes);
    if (vol_.fs_type == FsType::Fat12 || vol_.fs_type == FsType::Fat16 || vol_.fs_type == FsType::Fat32) {
        UINT32 cl = 0;
        UINT64 sz = 0;
        bool is_dir = false;
        bool is_root = false;
        if (!fat_resolve_path(path, cl, sz, is_dir, is_root) || is_dir) return false;
        if (sz > max_bytes) return false;
        if (sz == 0) return out.alloc(0);
        if (!out.alloc(static_cast<UINTN>(sz))) return false;
        UINTN cbytes = static_cast<UINTN>(fat_.bytes_per_sector) * fat_.sectors_per_cluster;
        UniqueBuffer cbuf(cbytes);
        if (!cbuf.valid()) return false;
        UINTN rem = static_cast<UINTN>(sz);
        UINTN off = 0;
        UINT32 cur = cl;
        UINT32 eof_mark = (fat_.fat_bits == 12) ? 0x0FF8U : ((fat_.fat_bits == 16) ? 0xFFF8U : 0x0FFFFFF8U);
        UINT32 guard = 0;
        while (rem > 0 && cur >= 2 && cur < eof_mark && guard++ < 262144) {
            if (!fat_read_cluster(cur, cbuf.data())) return false;
            UINTN take = (rem < cbytes) ? rem : cbytes;
            fast_memcpy(out.data() + off, cbuf.data(), take);
            off += take;
            rem -= take;
            cur = fat_next_cluster(cur);
        }
        return rem == 0;
    }
    if (vol_.fs_type == FsType::Ext234) {
        UINT32 ino = 0;
        UINT8 inode_buf[256];
        if (!ext_resolve_path(path, ino, inode_buf, 0)) return false;
        UINT16 mode = asm_read_le16(inode_buf);
        if ((mode & 0xF000U) != 0x8000U) return false;
        return ext_read_inode_data(inode_buf, out, max_bytes);
    }
    if (vol_.fs_type == FsType::Iso9660) {
        UINT32 ext = 0, sz = 0;
        bool is_dir = false;
        if (!iso_resolve_path(path, ext, sz, is_dir) || is_dir) return false;
        if (sz > max_bytes) return false;
        if (!out.alloc(sz)) return false;
        return read_bytes_raw(static_cast<UINT64>(ext) * iso_.block_size, sz, out.data());
    }
    return false;
}

bool VolumeFs::uefi_exists(const CHAR16* path) const {
    if (!uefi_root_ || !uefi_root_->Open) return false;
    CHAR16 norm[512];
    UINTN i = 0;
    for (; path[i] != 0 && i < 511; ++i) norm[i] = path[i];
    norm[i] = 0;
    asm_normalize_efi_path(norm);
    EFI_FILE_PROTOCOL* f = nullptr;
    if (efi_is_error(efi_call5(uefi_root_->Open, efi_ptr(uefi_root_), efi_ptr(&f), efi_ptr(norm), EFI_FILE_MODE_READ, 0)) || !f) {
        return false;
    }
    efi_call1(f->Close, efi_ptr(f));
    return true;
}

bool VolumeFs::uefi_list_dir(const CHAR16* path, PodVector<DirEntry>& out) const {
    if (!uefi_root_ || !uefi_root_->Open) return false;
    CHAR16 norm[512];
    UINTN i = 0;
    for (; path[i] != 0 && i < 511; ++i) norm[i] = path[i];
    norm[i] = 0;
    asm_normalize_efi_path(norm);
    if (norm[0] == 0) {
        norm[0] = u'\\';
        norm[1] = 0;
    }
    EFI_FILE_PROTOCOL* dir = nullptr;
    if (efi_is_error(efi_call5(uefi_root_->Open, efi_ptr(uefi_root_), efi_ptr(&dir), efi_ptr(norm), EFI_FILE_MODE_READ, 0)) || !dir) {
        return false;
    }
    UniqueBuffer info_buf(1024);
    while (info_buf.valid()) {
        UINTN sz = info_buf.size();
        EFI_STATUS st = efi_call3(dir->Read, efi_ptr(dir), efi_ptr(&sz), efi_ptr(info_buf.data()));
        if (st == EFI_BUFFER_TOO_SMALL) {
            if (!info_buf.alloc(sz)) break;
            st = efi_call3(dir->Read, efi_ptr(dir), efi_ptr(&sz), efi_ptr(info_buf.data()));
        }
        if (efi_is_error(st) || sz == 0) break;
        auto* fi = reinterpret_cast<const EFI_FILE_INFO*>(info_buf.data());
        if (asm_utf16_cmp(fi->FileName, u".") == 0 || asm_utf16_cmp(fi->FileName, u"..") == 0) continue;
        DirEntry e{};
        UINTN nlen = asm_utf16_len(fi->FileName);
        if (nlen > 255) nlen = 255;
        fast_memcpy(e.name, fi->FileName, nlen * sizeof(CHAR16));
        e.name[nlen] = 0;
        e.size = fi->FileSize;
        e.is_dir = (fi->Attribute & EFI_FILE_DIRECTORY) != 0;
        out.push_back(e);
    }
    efi_call1(dir->Close, efi_ptr(dir));
    return true;
}

bool VolumeFs::uefi_read_file(const CHAR16* path, UniqueBuffer& out, UINTN max_bytes) const {
    if (!uefi_root_ || !uefi_root_->Open) return false;
    CHAR16 norm[512];
    UINTN i = 0;
    for (; path[i] != 0 && i < 511; ++i) norm[i] = path[i];
    norm[i] = 0;
    asm_normalize_efi_path(norm);
    EFI_FILE_PROTOCOL* f = nullptr;
    if (efi_is_error(efi_call5(uefi_root_->Open, efi_ptr(uefi_root_), efi_ptr(&f), efi_ptr(norm), EFI_FILE_MODE_READ, 0)) || !f) {
        return false;
    }
    UniqueBuffer info_buf(512);
    UINTN isz = info_buf.size();
    EFI_STATUS st = efi_call4(f->GetInfo, efi_ptr(f), efi_ptr(&EFI_FILE_INFO_GUID), efi_ptr(&isz), efi_ptr(info_buf.data()));
    if (st == EFI_BUFFER_TOO_SMALL && info_buf.alloc(isz)) {
        st = efi_call4(f->GetInfo, efi_ptr(f), efi_ptr(&EFI_FILE_INFO_GUID), efi_ptr(&isz), efi_ptr(info_buf.data()));
    }
    if (efi_is_error(st)) {
        efi_call1(f->Close, efi_ptr(f));
        return false;
    }
    auto* fi = reinterpret_cast<const EFI_FILE_INFO*>(info_buf.data());
    if ((fi->Attribute & EFI_FILE_DIRECTORY) != 0 || fi->FileSize > max_bytes) {
        efi_call1(f->Close, efi_ptr(f));
        return false;
    }
    UINTN fsz = static_cast<UINTN>(fi->FileSize);
    if (!out.alloc(fsz)) {
        efi_call1(f->Close, efi_ptr(f));
        return false;
    }
    UINTN rsz = fsz;
    st = (fsz > 0) ? efi_call3(f->Read, efi_ptr(f), efi_ptr(&rsz), efi_ptr(out.data())) : EFI_SUCCESS;
    efi_call1(f->Close, efi_ptr(f));
    return !efi_is_error(st) && rsz == fsz;
}

UINT64 VolumeFs::fat_cluster_to_offset(UINT32 cluster) const {
    UINT64 sector = static_cast<UINT64>(fat_.first_data_sector) + static_cast<UINT64>(cluster - 2) * fat_.sectors_per_cluster;
    return sector * fat_.bytes_per_sector;
}

UINT32 VolumeFs::fat_next_cluster(UINT32 cluster) const {
    if (fat_.fat_cache.valid()) {
        UINT64 max_idx = fat_.fat_cache.size();
        if (fat_.fat_bits == 32 && static_cast<UINT64>(cluster) * 4 + 4 <= max_idx) {
            return asm_fat_cluster_next(fat_.fat_cache.data(), cluster, 32);
        }
        if (fat_.fat_bits == 16 && static_cast<UINT64>(cluster) * 2 + 2 <= max_idx) {
            return asm_fat_cluster_next(fat_.fat_cache.data(), cluster, 16);
        }
        if (fat_.fat_bits == 12 && static_cast<UINT64>(cluster) + (cluster >> 1) + 2 <= max_idx) {
            return asm_fat_cluster_next(fat_.fat_cache.data(), cluster, 12);
        }
    }
    UINT64 fat_base = static_cast<UINT64>(fat_.reserved_sectors) * fat_.bytes_per_sector;
    UINT8 raw[4]{};
    if (fat_.fat_bits == 32) {
        if (!read_bytes_raw(fat_base + static_cast<UINT64>(cluster) * 4, 4, raw)) return 0x0FFFFFFF;
        return asm_read_le32(raw) & 0x0FFFFFFF;
    }
    if (fat_.fat_bits == 16) {
        if (!read_bytes_raw(fat_base + static_cast<UINT64>(cluster) * 2, 2, raw)) return 0xFFFF;
        return asm_read_le16(raw);
    }
    UINT64 byte_off = cluster + (cluster >> 1);
    if (!read_bytes_raw(fat_base + byte_off, 2, raw)) return 0x0FFF;
    UINT16 v = asm_read_le16(raw);
    return (cluster & 1) ? ((v >> 4) & 0x0FFF) : (v & 0x0FFF);
}

bool VolumeFs::fat_read_cluster(UINT32 cluster, void* out) const {
    UINTN bytes = static_cast<UINTN>(fat_.bytes_per_sector) * fat_.sectors_per_cluster;
    return read_bytes_raw(fat_cluster_to_offset(cluster), bytes, out);
}

bool VolumeFs::fat_list_dir_cluster(UINT32 start_cluster, bool is_root_fixed, PodVector<DirEntry>& out) const {
    UINTN chunk_bytes = is_root_fixed ? (static_cast<UINTN>(fat_.root_dir_sectors) * fat_.bytes_per_sector)
                                      : (static_cast<UINTN>(fat_.bytes_per_sector) * fat_.sectors_per_cluster);
    if (chunk_bytes == 0) return false;
    UniqueBuffer buf(chunk_bytes);
    if (!buf.valid()) return false;

    CHAR16 lfn_buf[260]{};
    UINT8 lfn_cksum = 0;
    bool lfn_active = false;
    UINT32 cur = start_cluster;
    UINT32 eof_mark = (fat_.fat_bits == 12) ? 0x0FF8U : ((fat_.fat_bits == 16) ? 0xFFF8U : 0x0FFFFFF8U);
    UINT32 guard = 0;

    while (guard++ < 4096) {
        if (is_root_fixed) {
            UINT64 root_off = static_cast<UINT64>(fat_.reserved_sectors + static_cast<UINT32>(fat_.num_fats) * fat_.fat_size_sectors) * fat_.bytes_per_sector;
            if (!read_bytes_raw(root_off, chunk_bytes, buf.data())) return false;
        } else {
            if (cur < 2 || cur >= eof_mark) break;
            if (!fat_read_cluster(cur, buf.data())) return false;
        }

        UINTN entries = chunk_bytes / 32;
        for (UINTN i = 0; i < entries; ++i) {
            const UINT8* de = buf.data() + i * 32;
            if (de[0] == 0x00) return true;
            if (de[0] == 0xE5) {
                lfn_active = false;
                continue;
            }
            UINT8 attr = de[11];
            if (attr == 0x0F) {
                UINT8 ord = de[0];
                UINT8 seq = ord & 0x1F;
                if (seq >= 1 && seq <= 20) {
                    if (ord & 0x40) {
                        fast_memzero(lfn_buf, sizeof(lfn_buf));
                        lfn_cksum = de[13];
                        lfn_active = true;
                    } else if (!lfn_active || de[13] != lfn_cksum) {
                        lfn_active = false;
                    }
                    if (lfn_active) {
                        CHAR16 part[14];
                        asm_fat_lfn_extract(de, part);
                        UINTN base_idx = static_cast<UINTN>(seq - 1) * 13;
                        for (UINTN k = 0; k < 13 && base_idx + k < 255; ++k) {
                            lfn_buf[base_idx + k] = (part[k] == 0xFFFF) ? 0 : part[k];
                        }
                    }
                }
                continue;
            }
            if ((attr & 0x08) != 0) {
                lfn_active = false;
                continue;
            }

            DirEntry item{};
            if (lfn_active && fat_short_checksum(de) == lfn_cksum && lfn_buf[0] != 0) {
                UINTN n = asm_utf16_len(lfn_buf);
                if (n > 255) n = 255;
                fast_memcpy(item.name, lfn_buf, n * sizeof(CHAR16));
                item.name[n] = 0;
            } else {
                fat_decode_short_name(de, item.name);
            }
            lfn_active = false;

            if (asm_utf16_cmp(item.name, u".") == 0 || asm_utf16_cmp(item.name, u"..") == 0) continue;
            item.is_dir = (attr & 0x10) != 0;
            item.size = item.is_dir ? 0 : asm_read_le32(de + 28);
            out.push_back(item);
        }

        if (is_root_fixed) break;
        cur = fat_next_cluster(cur);
    }
    return true;
}

bool VolumeFs::fat_resolve_path(const CHAR16* path, UINT32& out_cluster, UINT64& out_size, bool& out_is_dir, bool& out_is_root_fixed) const {
    bool root_fixed = (fat_.fat_bits != 32);
    UINT32 cur_cl = root_fixed ? 0 : fat_.root_cluster;
    UINT64 cur_sz = 0;
    bool cur_dir = true;

    const CHAR16* cursor = path;
    CHAR16 seg[256];
    while (split_next_segment(cursor, seg, 256)) {
        if (!cur_dir) return false;
        PodVector<DirEntry> entries;
        if (!fat_list_dir_cluster(cur_cl, root_fixed, entries)) return false;

        UINTN chunk_bytes = root_fixed ? (static_cast<UINTN>(fat_.root_dir_sectors) * fat_.bytes_per_sector)
                                       : (static_cast<UINTN>(fat_.bytes_per_sector) * fat_.sectors_per_cluster);
        UniqueBuffer buf(chunk_bytes);
        if (!buf.valid()) return false;

        CHAR16 lfn_buf[260]{};
        UINT8 lfn_cksum = 0;
        bool lfn_active = false;
        UINT32 cl = cur_cl;
        UINT32 eof_mark = (fat_.fat_bits == 12) ? 0x0FF8U : ((fat_.fat_bits == 16) ? 0xFFF8U : 0x0FFFFFF8U);
        bool found = false;
        UINT32 guard = 0;

        while (guard++ < 4096 && !found) {
            if (root_fixed) {
                UINT64 root_off = static_cast<UINT64>(fat_.reserved_sectors + static_cast<UINT32>(fat_.num_fats) * fat_.fat_size_sectors) * fat_.bytes_per_sector;
                if (!read_bytes_raw(root_off, chunk_bytes, buf.data())) return false;
            } else {
                if (cl < 2 || cl >= eof_mark) break;
                if (!fat_read_cluster(cl, buf.data())) return false;
            }
            UINTN count = chunk_bytes / 32;
            for (UINTN i = 0; i < count; ++i) {
                const UINT8* de = buf.data() + i * 32;
                if (de[0] == 0x00) break;
                if (de[0] == 0xE5) {
                    lfn_active = false;
                    continue;
                }
                UINT8 attr = de[11];
                if (attr == 0x0F) {
                    UINT8 ord = de[0];
                    UINT8 seq = ord & 0x1F;
                    if (seq >= 1 && seq <= 20) {
                        if (ord & 0x40) {
                            fast_memzero(lfn_buf, sizeof(lfn_buf));
                            lfn_cksum = de[13];
                            lfn_active = true;
                        } else if (!lfn_active || de[13] != lfn_cksum) {
                            lfn_active = false;
                        }
                        if (lfn_active) {
                            CHAR16 part[14];
                            asm_fat_lfn_extract(de, part);
                            UINTN base_idx = static_cast<UINTN>(seq - 1) * 13;
                            for (UINTN k = 0; k < 13 && base_idx + k < 255; ++k) {
                                lfn_buf[base_idx + k] = (part[k] == 0xFFFF) ? 0 : part[k];
                            }
                        }
                    }
                    continue;
                }
                if ((attr & 0x08) != 0) {
                    lfn_active = false;
                    continue;
                }
                CHAR16 short_name[16];
                fat_decode_short_name(de, short_name);
                bool match = (asm_utf16_icmp(short_name, seg) == 0);
                if (!match && lfn_active && fat_short_checksum(de) == lfn_cksum && lfn_buf[0] != 0) {
                    match = (asm_utf16_icmp(lfn_buf, seg) == 0);
                }
                lfn_active = false;
                if (match) {
                    UINT32 hi = (fat_.fat_bits == 32) ? asm_read_le16(de + 20) : 0;
                    UINT32 lo = asm_read_le16(de + 26);
                    cur_cl = (hi << 16) | lo;
                    cur_sz = asm_read_le32(de + 28);
                    cur_dir = (attr & 0x10) != 0;
                    root_fixed = false;
                    found = true;
                    break;
                }
            }
            if (root_fixed) break;
            cl = fat_next_cluster(cl);
        }
        if (!found) return false;
    }

    out_cluster = cur_cl;
    out_size = cur_sz;
    out_is_dir = cur_dir;
    out_is_root_fixed = root_fixed;
    return true;
}

bool VolumeFs::ext_read_block(UINT64 block, void* out) const {
    if (block == 0) {
        fast_memzero(out, ext_.block_size);
        return true;
    }
    return read_bytes_raw(block * ext_.block_size, ext_.block_size, out);
}

bool VolumeFs::ext_read_inode(UINT32 ino, UINT8* inode_buf, UINTN buf_size) const {
    if (ino == 0 || ino > ext_.total_inodes || buf_size < 128) return false;
    UINT32 bg = (ino - 1) / ext_.inodes_per_group;
    UINT32 idx = (ino - 1) % ext_.inodes_per_group;
    if (bg >= ext_.group_count) return false;

    UINT8 desc[64]{};
    UINTN dsz = (ext_.desc_size > 64) ? 64 : ext_.desc_size;
    if (!read_bytes_raw(ext_.bgdt_offset + static_cast<UINT64>(bg) * ext_.desc_size, dsz, desc)) return false;

    UINT64 inode_table = asm_read_le32(desc + 8);
    if (ext_.desc_size >= 64) {
        inode_table |= (static_cast<UINT64>(asm_read_le32(desc + 40)) << 32);
    }
    UINT64 off = inode_table * ext_.block_size + static_cast<UINT64>(idx) * ext_.inode_size;
    UINTN rsz = (buf_size < ext_.inode_size) ? buf_size : ext_.inode_size;
    return read_bytes_raw(off, rsz, inode_buf);
}

UINT64 VolumeFs::ext_extent_lookup(const UINT8* header, UINT32 logical_block) const {
    if (asm_read_le16(header) != 0xF30A) return 0;
    UINT16 entries = asm_read_le16(header + 2);
    UINT16 depth = asm_read_le16(header + 6);
    const UINT8* ent = header + 12;

    if (depth == 0) {
        for (UINT16 i = 0; i < entries; ++i) {
            const UINT8* e = ent + i * 12;
            UINT32 ee_block = asm_read_le32(e);
            UINT16 ee_len = asm_read_le16(e + 4);
            if (ee_len > 32768) ee_len = static_cast<UINT16>(ee_len - 32768);
            if (logical_block >= ee_block && logical_block < ee_block + ee_len) {
                UINT64 pblock = asm_read_le32(e + 8) | (static_cast<UINT64>(asm_read_le16(e + 6)) << 32);
                return pblock + (logical_block - ee_block);
            }
        }
        return 0;
    }

    const UINT8* chosen = nullptr;
    for (UINT16 i = 0; i < entries; ++i) {
        const UINT8* idx = ent + i * 12;
        UINT32 ei_block = asm_read_le32(idx);
        if (ei_block <= logical_block) {
            chosen = idx;
        } else {
            break;
        }
    }
    if (!chosen) return 0;
    UINT64 leaf_blk = asm_read_le32(chosen + 4) | (static_cast<UINT64>(asm_read_le16(chosen + 8)) << 32);
    UniqueBuffer blk(ext_.block_size);
    if (!blk.valid() || !ext_read_block(leaf_blk, blk.data())) return 0;
    return ext_extent_lookup(blk.data(), logical_block);
}

UINT64 VolumeFs::ext_inode_map_block(const UINT8* inode_buf, UINT32 logical_block) const {
    UINT32 flags = asm_read_le32(inode_buf + 0x20);
    if ((flags & 0x80000U) != 0) {
        return ext_extent_lookup(inode_buf + 0x28, logical_block);
    }

    const UINT8* iblk = inode_buf + 0x28;
    if (logical_block < 12) {
        return asm_read_le32(iblk + logical_block * 4);
    }
    UINT32 ptrs_per_block = ext_.block_size / 4;
    UINT32 rem = logical_block - 12;
    UniqueBuffer buf(ext_.block_size);
    if (!buf.valid()) return 0;

    if (rem < ptrs_per_block) {
        UINT32 ind = asm_read_le32(iblk + 12 * 4);
        if (ind == 0 || !ext_read_block(ind, buf.data())) return 0;
        return asm_read_le32(buf.data() + rem * 4);
    }
    rem -= ptrs_per_block;
    if (rem < ptrs_per_block * ptrs_per_block) {
        UINT32 dind = asm_read_le32(iblk + 13 * 4);
        if (dind == 0 || !ext_read_block(dind, buf.data())) return 0;
        UINT32 ind = asm_read_le32(buf.data() + (rem / ptrs_per_block) * 4);
        if (ind == 0 || !ext_read_block(ind, buf.data())) return 0;
        return asm_read_le32(buf.data() + (rem % ptrs_per_block) * 4);
    }
    return 0;
}

bool VolumeFs::ext_read_inode_data(const UINT8* inode_buf, UniqueBuffer& out, UINTN max_bytes) const {
    UINT64 sz = asm_read_le32(inode_buf + 0x04);
    UINT16 mode = asm_read_le16(inode_buf);
    if ((mode & 0xF000U) == 0x8000U) {
        sz |= (static_cast<UINT64>(asm_read_le32(inode_buf + 0x6C)) << 32);
    }
    if (sz > max_bytes) return false;
    if (sz == 0) return out.alloc(0);
    if (!out.alloc(static_cast<UINTN>(sz))) return false;

    if ((mode & 0xF000U) == 0xA000U && sz < 60 && asm_read_le32(inode_buf + 0x1C) == 0) {
        fast_memcpy(out.data(), inode_buf + 0x28, static_cast<UINTN>(sz));
        return true;
    }

    UniqueBuffer blk(ext_.block_size);
    if (!blk.valid()) return false;
    UINTN rem = static_cast<UINTN>(sz);
    UINTN off = 0;
    UINT32 lb = 0;
    while (rem > 0) {
        UINT64 pb = ext_inode_map_block(inode_buf, lb++);
        if (!ext_read_block(pb, blk.data())) return false;
        UINTN take = (rem < ext_.block_size) ? rem : ext_.block_size;
        fast_memcpy(out.data() + off, blk.data(), take);
        off += take;
        rem -= take;
    }
    return true;
}

bool VolumeFs::ext_list_inode_dir(const UINT8* inode_buf, PodVector<DirEntry>& out) const {
    UniqueBuffer dir_data;
    if (!ext_read_inode_data(inode_buf, dir_data, 8ULL * 1024ULL * 1024ULL)) return false;
    UINTN off = 0;
    while (off + 8 <= dir_data.size()) {
        const UINT8* de = dir_data.data() + off;
        UINT32 ino = asm_read_le32(de);
        UINT16 rec_len = asm_read_le16(de + 4);
        UINT8 name_len = de[6];
        UINT8 ftype = de[7];
        if (rec_len < 8 || off + rec_len > dir_data.size()) break;
        if (ino != 0 && name_len > 0 && 8 + name_len <= rec_len) {
            CHAR8 ascii[256];
            UINTN copy_len = name_len;
            fast_memcpy(ascii, de + 8, copy_len);
            ascii[copy_len] = 0;
            if (asm_ascii_cmp(ascii, ".") != 0 && asm_ascii_cmp(ascii, "..") != 0) {
                DirEntry item{};
                asm_ascii_to_utf16(ascii, item.name, 256);
                item.is_dir = (ftype == 2);
                if (ftype == 0) {
                    UINT8 child_inode[256];
                    if (ext_read_inode(ino, child_inode, sizeof(child_inode))) {
                        UINT16 cmode = asm_read_le16(child_inode);
                        item.is_dir = (cmode & 0xF000U) == 0x4000U;
                        item.size = asm_read_le32(child_inode + 4);
                    }
                } else if (!item.is_dir) {
                    UINT8 child_inode[256];
                    if (ext_read_inode(ino, child_inode, sizeof(child_inode))) {
                        item.size = asm_read_le32(child_inode + 4) | (static_cast<UINT64>(asm_read_le32(child_inode + 0x6C)) << 32);
                    }
                }
                out.push_back(item);
            }
        }
        off += rec_len;
    }
    return true;
}

bool VolumeFs::ext_resolve_path(const CHAR16* path, UINT32& out_ino, UINT8* inode_buf, UINTN depth) const {
    if (depth > 8) return false;
    UINT32 cur_ino = 2;
    if (!ext_read_inode(cur_ino, inode_buf, 256)) return false;

    const CHAR16* cursor = path;
    CHAR16 seg[256];
    while (split_next_segment(cursor, seg, 256)) {
        UINT16 mode = asm_read_le16(inode_buf);
        if ((mode & 0xF000U) != 0x4000U) return false;

        UniqueBuffer dir_data;
        if (!ext_read_inode_data(inode_buf, dir_data, 8ULL * 1024ULL * 1024ULL)) return false;

        UINTN off = 0;
        UINT32 found_ino = 0;
        while (off + 8 <= dir_data.size()) {
            const UINT8* de = dir_data.data() + off;
            UINT32 ino = asm_read_le32(de);
            UINT16 rec_len = asm_read_le16(de + 4);
            UINT8 name_len = de[6];
            if (rec_len < 8 || off + rec_len > dir_data.size()) break;
            if (ino != 0 && name_len > 0 && 8 + name_len <= rec_len) {
                CHAR8 ascii[256];
                fast_memcpy(ascii, de + 8, name_len);
                ascii[name_len] = 0;
                CHAR16 u16[256];
                asm_ascii_to_utf16(ascii, u16, 256);
                if (asm_utf16_cmp(u16, seg) == 0) {
                    found_ino = ino;
                    break;
                }
            }
            off += rec_len;
        }
        if (found_ino == 0) return false;
        cur_ino = found_ino;
        if (!ext_read_inode(cur_ino, inode_buf, 256)) return false;

        UINT16 next_mode = asm_read_le16(inode_buf);
        if ((next_mode & 0xF000U) == 0xA000U) {
            UniqueBuffer link_buf;
            if (!ext_read_inode_data(inode_buf, link_buf, 4096)) return false;
            CHAR16 target[512];
            UINTN tlen = (link_buf.size() < 400) ? link_buf.size() : 400;
            CHAR8 tmp[401];
            fast_memcpy(tmp, link_buf.data(), tlen);
            tmp[tlen] = 0;
            asm_ascii_to_utf16(tmp, target, 512);
            if (*cursor != 0) {
                CHAR16 combined[512];
                join_efi_path(target, cursor, combined, 512);
                return ext_resolve_path(combined, out_ino, inode_buf, depth + 1);
            }
            return ext_resolve_path(target, out_ino, inode_buf, depth + 1);
        }
    }

    out_ino = cur_ino;
    return true;
}

bool VolumeFs::iso_list_dir_extent(UINT32 extent, UINT32 size, PodVector<DirEntry>& out) const {
    if (size == 0 || size > 4ULL * 1024ULL * 1024ULL) return false;
    UniqueBuffer buf(size);
    if (!buf.valid() || !read_bytes_raw(static_cast<UINT64>(extent) * iso_.block_size, size, buf.data())) return false;
    UINTN off = 0;
    while (off < size) {
        UINT8 rec_len = buf.data()[off];
        if (rec_len == 0) {
            UINTN next_sec = ((off / iso_.block_size) + 1) * iso_.block_size;
            if (next_sec <= off || next_sec >= size) break;
            off = next_sec;
            continue;
        }
        if (off + rec_len > size || rec_len < 34) break;
        const UINT8* dr = buf.data() + off;
        UINT8 id_len = dr[32];
        if (id_len > 0 && 33 + id_len <= rec_len) {
            if (!(id_len == 1 && (dr[33] == 0 || dr[33] == 1))) {
                CHAR8 ascii[256];
                UINTN copy_len = id_len;
                fast_memcpy(ascii, dr + 33, copy_len);
                ascii[copy_len] = 0;
                for (UINTN k = 0; k < copy_len; ++k) {
                    if (ascii[k] == ';') {
                        ascii[k] = 0;
                        break;
                    }
                }
                DirEntry e{};
                asm_ascii_to_utf16(ascii, e.name, 256);
                e.is_dir = (dr[25] & 0x02) != 0;
                e.size = asm_read_le32(dr + 10);
                out.push_back(e);
            }
        }
        off += rec_len;
    }
    return true;
}

bool VolumeFs::iso_resolve_path(const CHAR16* path, UINT32& out_extent, UINT32& out_size, bool& out_is_dir) const {
    UINT32 cur_ext = iso_.root_extent;
    UINT32 cur_sz = iso_.root_size;
    bool cur_dir = true;

    const CHAR16* cursor = path;
    CHAR16 seg[256];
    while (split_next_segment(cursor, seg, 256)) {
        if (!cur_dir) return false;
        UniqueBuffer buf(cur_sz);
        if (!buf.valid() || !read_bytes_raw(static_cast<UINT64>(cur_ext) * iso_.block_size, cur_sz, buf.data())) return false;
        UINTN off = 0;
        bool found = false;
        while (off < cur_sz) {
            UINT8 rec_len = buf.data()[off];
            if (rec_len == 0) {
                UINTN next_sec = ((off / iso_.block_size) + 1) * iso_.block_size;
                if (next_sec <= off || next_sec >= cur_sz) break;
                off = next_sec;
                continue;
            }
            if (off + rec_len > cur_sz || rec_len < 34) break;
            const UINT8* dr = buf.data() + off;
            UINT8 id_len = dr[32];
            if (id_len > 0 && 33 + id_len <= rec_len) {
                CHAR8 ascii[256];
                fast_memcpy(ascii, dr + 33, id_len);
                ascii[id_len] = 0;
                for (UINTN k = 0; k < id_len; ++k) {
                    if (ascii[k] == ';') {
                        ascii[k] = 0;
                        break;
                    }
                }
                CHAR16 u16[256];
                asm_ascii_to_utf16(ascii, u16, 256);
                if (asm_utf16_icmp(u16, seg) == 0) {
                    cur_ext = asm_read_le32(dr + 2);
                    cur_sz = asm_read_le32(dr + 10);
                    cur_dir = (dr[25] & 0x02) != 0;
                    found = true;
                    break;
                }
            }
            off += rec_len;
        }
        if (!found) return false;
    }

    out_extent = cur_ext;
    out_size = cur_sz;
    out_is_dir = cur_dir;
    return true;
}

void DiskEnumerator::load_external_drivers(EFI_HANDLE boot_device_handle) {
    auto* bs = asm_get_boot_services();
    if (!bs) return;

    if (boot_device_handle) {
        try_load_driver_file(boot_device_handle, u"\\EFI\\CatBoot\\drivers_x64");
        try_load_driver_file(boot_device_handle, u"\\EFI\\CatBoot\\drivers");
        try_load_driver_file(boot_device_handle, u"\\EFI\\refind\\drivers_x64");
    }

    if (bs->LocateHandleBuffer && bs->ConnectController) {
        UINTN count = 0;
        EFI_HANDLE* handles = nullptr;
        EFI_STATUS st = efi_call5(bs->LocateHandleBuffer, AllHandles, 0, 0, efi_ptr(&count), efi_ptr(&handles));
        if (!efi_is_error(st) && handles) {
            for (UINTN i = 0; i < count; ++i) {
                efi_call4(bs->ConnectController, efi_ptr(handles[i]), 0, 0, EFI_TRUE);
            }
            efi_free(handles);
        }
    }
}

void DiskEnumerator::enumerate_volumes(PodVector<VolumeInfo>& out_volumes) {
    out_volumes.clear();
    auto* bs = asm_get_boot_services();
    if (!bs || !bs->LocateHandleBuffer || !bs->HandleProtocol) return;

    UINTN blk_count = 0;
    EFI_HANDLE* blk_handles = nullptr;
    EFI_STATUS st = efi_call5(bs->LocateHandleBuffer, ByProtocol, efi_ptr(&EFI_BLOCK_IO_PROTOCOL_GUID), 0, efi_ptr(&blk_count), efi_ptr(&blk_handles));
    if (efi_is_error(st) || !blk_handles) return;

    struct DiskGptCache {
        EFI_BLOCK_IO_PROTOCOL* raw_blk = nullptr;
        PodVector<GptPartitionEntry> parts;
    };
    PodVector<DiskGptCache> raw_disks;

    for (UINTN i = 0; i < blk_count; ++i) {
        EFI_HANDLE h = blk_handles[i];
        EFI_BLOCK_IO_PROTOCOL* bio = nullptr;
        if (efi_is_error(efi_call3(bs->HandleProtocol, efi_ptr(h), efi_ptr(&EFI_BLOCK_IO_PROTOCOL_GUID), efi_ptr(&bio))) || !bio || !bio->Media) continue;
        if (!bio->Media->MediaPresent) continue;

        if (!bio->Media->LogicalPartition) {
            UINT32 bsz = bio->Media->BlockSize;
            if (bsz < 512) bsz = 512;
            UniqueBuffer hdr_buf(bsz);
            if (!hdr_buf.valid()) continue;
            if (efi_is_error(efi_call5(bio->ReadBlocks, efi_ptr(bio), bio->Media->MediaId, 1, bsz, efi_ptr(hdr_buf.data())))) continue;
            if (!asm_validate_gpt_header(hdr_buf.data(), 1)) continue;

            const auto* gpt = reinterpret_cast<const GptHeader*>(hdr_buf.data());
            if (gpt->NumberOfPartitionEntries == 0 || gpt->NumberOfPartitionEntries > 512 || gpt->SizeOfPartitionEntry < 128) continue;

            UINTN arr_bytes = static_cast<UINTN>(gpt->NumberOfPartitionEntries) * gpt->SizeOfPartitionEntry;
            UINTN arr_read = ((arr_bytes + bsz - 1) / bsz) * bsz;
            UniqueBuffer arr_buf(arr_read);
            if (!arr_buf.valid()) continue;
            if (efi_is_error(efi_call5(bio->ReadBlocks, efi_ptr(bio), bio->Media->MediaId, gpt->PartitionEntryLba, arr_read, efi_ptr(arr_buf.data())))) continue;
            if (asm_crc32_ieee(0, arr_buf.data(), arr_bytes) != gpt->PartitionEntryArrayCrc32) continue;

            DiskGptCache dc;
            dc.raw_blk = bio;
            for (UINT32 p = 0; p < gpt->NumberOfPartitionEntries; ++p) {
                const auto* pe = reinterpret_cast<const GptPartitionEntry*>(arr_buf.data() + static_cast<UINTN>(p) * gpt->SizeOfPartitionEntry);
                if (asm_guid_is_zero(&pe->TypeGuid)) continue;
                dc.parts.push_back(*pe);
            }
            raw_disks.push_back(static_cast<DiskGptCache&&>(dc));
        }
    }

    for (UINTN i = 0; i < blk_count; ++i) {
        EFI_HANDLE h = blk_handles[i];
        EFI_BLOCK_IO_PROTOCOL* bio = nullptr;
        if (efi_is_error(efi_call3(bs->HandleProtocol, efi_ptr(h), efi_ptr(&EFI_BLOCK_IO_PROTOCOL_GUID), efi_ptr(&bio))) || !bio || !bio->Media) continue;
        if (!bio->Media->MediaPresent) continue;

        EFI_SIMPLE_FILE_SYSTEM_PROTOCOL* sfs = nullptr;
        efi_call3(bs->HandleProtocol, efi_ptr(h), efi_ptr(&EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID), efi_ptr(&sfs));

        if (!bio->Media->LogicalPartition && !sfs) continue;

        VolumeInfo v{};
        v.handle = h;
        v.block_io = bio;
        v.simple_fs = sfs;
        v.block_size = bio->Media->BlockSize ? bio->Media->BlockSize : 512;
        v.media_id = bio->Media->MediaId;
        efi_call3(bs->HandleProtocol, efi_ptr(h), efi_ptr(&EFI_DISK_IO_PROTOCOL_GUID), efi_ptr(&v.disk_io));
        efi_call3(bs->HandleProtocol, efi_ptr(h), efi_ptr(&EFI_DEVICE_PATH_PROTOCOL_GUID), efi_ptr(&v.device_path));
        v.media_kind = classify_device_path(v.device_path);
        if (v.media_kind == MediaKind::Internal && bio->Media->RemovableMedia) {
            v.media_kind = MediaKind::ExternalUsb;
        }

        HARDDRIVE_DEVICE_PATH hd{};
        if (extract_hd_node(v.device_path, hd)) {
            v.part_number = hd.PartitionNumber;
            v.part_start_lba = hd.PartitionStart;
            v.part_size_lba = hd.PartitionSize;
            if (hd.SignatureType == 2) {
                fast_memcpy(&v.part_unique_guid, hd.Signature, 16);
                for (UINTN d = 0; d < raw_disks.size(); ++d) {
                    for (UINTN p = 0; p < raw_disks[d].parts.size(); ++p) {
                        const auto& pe = raw_disks[d].parts[p];
                        if (asm_guid_equal(&pe.UniqueGuid, &v.part_unique_guid)) {
                            v.part_type_guid = pe.TypeGuid;
                            v.is_esp = asm_guid_equal(&pe.TypeGuid, &GPT_ESP_GUID) != 0;
                            fast_memcpy(v.label, pe.Name, 36 * sizeof(CHAR16));
                            clean_utf16_label(v.label, 64);
                            break;
                        }
                    }
                }
            }
        }

        VolumeFs probe;
        if (probe.mount(v)) {
            out_volumes.push_back(v);
        }
    }

    for (UINTN d = 0; d < raw_disks.size(); ++d) {
        auto* raw_blk = raw_disks[d].raw_blk;
        for (UINTN p = 0; p < raw_disks[d].parts.size(); ++p) {
            const auto& pe = raw_disks[d].parts[p];
            bool already = false;
            for (UINTN k = 0; k < out_volumes.size(); ++k) {
                if (asm_guid_equal(&out_volumes[k].part_unique_guid, &pe.UniqueGuid)) {
                    already = true;
                    break;
                }
            }
            if (already) continue;
            VolumeInfo v{};
            v.block_io = raw_blk;
            v.block_size = raw_blk->Media->BlockSize ? raw_blk->Media->BlockSize : 512;
            v.media_id = raw_blk->Media->MediaId;
            v.part_number = static_cast<UINT32>(p + 1);
            v.part_start_lba = pe.StartingLba;
            v.part_size_lba = (pe.EndingLba >= pe.StartingLba) ? (pe.EndingLba - pe.StartingLba + 1) : 0;
            v.part_type_guid = pe.TypeGuid;
            v.part_unique_guid = pe.UniqueGuid;
            v.is_esp = asm_guid_equal(&pe.TypeGuid, &GPT_ESP_GUID) != 0;
            v.is_raw_partition = true;
            v.media_kind = raw_blk->Media->RemovableMedia ? MediaKind::ExternalUsb : MediaKind::Internal;
            fast_memcpy(v.label, pe.Name, 36 * sizeof(CHAR16));
            clean_utf16_label(v.label, 64);
            VolumeFs probe;
            if (probe.mount(v)) {
                out_volumes.push_back(v);
            }
        }
    }

    for (UINTN d = 0; d < raw_disks.size(); ++d) {
        raw_disks[d].parts.clear_and_free();
    }
    raw_disks.clear_and_free();
    efi_free(blk_handles);
}
