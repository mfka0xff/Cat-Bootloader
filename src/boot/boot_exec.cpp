#include "boot_exec.hpp"
#include "nvram.hpp"

namespace {

EFI_DEVICE_PATH_PROTOCOL* build_file_device_path(const EFI_DEVICE_PATH_PROTOCOL* dev_dp, const CHAR16* file_path) {
    UINTN base_len = asm_dp_byte_len(dev_dp);
    UINTN prefix_len = (base_len >= 4) ? (base_len - 4) : 0;
    UINTN path_chars = asm_utf16_len(file_path) + 1;
    UINTN total = prefix_len + 4 + path_chars * sizeof(CHAR16) + 4;

    auto* out = static_cast<UINT8*>(efi_alloc_zero(total));
    if (!out) return nullptr;

    asm_dp_build_file_dp(out, dev_dp, prefix_len, file_path, path_chars);
    return reinterpret_cast<EFI_DEVICE_PATH_PROTOCOL*>(out);
}

void set_err(CHAR8* out, UINTN max_chars, const char* msg) {
    if (!out || max_chars == 0) return;
    UINTN i = 0;
    while (msg && msg[i] != 0 && i + 1 < max_chars) {
        out[i] = msg[i];
        ++i;
    }
    out[i] = 0;
}

}

EFI_STATUS BootExecutor::execute(const BootEntry& entry, CHAR8* err_msg, UINTN err_max) {
    set_err(err_msg, err_max, "");

    if (entry.kind == EntryKind::FwSetup) {
        NvramManager::reboot_to_firmware_setup();
        set_err(err_msg, err_max, "Firmware setup reset failed");
        return EFI_UNSUPPORTED;
    }
    if (entry.kind == EntryKind::Reboot) {
        NvramManager::system_reset(EfiResetCold);
        set_err(err_msg, err_max, "System reboot failed");
        return EFI_UNSUPPORTED;
    }
    if (entry.kind == EntryKind::Shutdown) {
        NvramManager::system_reset(EfiResetShutdown);
        set_err(err_msg, err_max, "System shutdown failed");
        return EFI_UNSUPPORTED;
    }

    auto* bs = asm_get_boot_services();
    EFI_HANDLE self_img = asm_get_image_handle();
    if (!bs || !bs->LoadImage || !bs->StartImage) {
        set_err(err_msg, err_max, "BootServices unavailable");
        return EFI_UNSUPPORTED;
    }

    NvramManager::publish_selected_entry(entry.id);

    EFI_DEVICE_PATH_PROTOCOL* target_dp = nullptr;
    if (entry.volume.device_path) {
        target_dp = build_file_device_path(entry.volume.device_path, entry.loader_path);
    }

    EFI_HANDLE child_img = nullptr;
    EFI_STATUS st = EFI_NOT_FOUND;

    if (target_dp && !entry.volume.is_raw_partition && entry.volume.fs_type == FsType::UefiSimpleFs) {
        st = efi_call6(bs->LoadImage, EFI_FALSE, efi_ptr(self_img), efi_ptr(target_dp), 0, 0, efi_ptr(&child_img));
    }

    UniqueBuffer image_buf;
    if (efi_is_error(st) || !child_img) {
        VolumeInfo vol_copy = entry.volume;
        VolumeFs fs;
        if (fs.mount(vol_copy) && fs.read_file(entry.loader_path, image_buf, 128ULL * 1024ULL * 1024ULL)) {
            if (asm_validate_pe_efi_x64(image_buf.data(), image_buf.size())) {
                st = efi_call6(
                    bs->LoadImage,
                    EFI_FALSE,
                    efi_ptr(self_img),
                    efi_ptr(target_dp),
                    efi_ptr(image_buf.data()),
                    image_buf.size(),
                    efi_ptr(&child_img)
                );
            } else {
                st = EFI_LOAD_ERROR;
            }
        }
    }

    if (target_dp) efi_free(target_dp);

    if (efi_is_error(st) || !child_img) {
        if (st == EFI_SECURITY_VIOLATION || st == EFI_ACCESS_DENIED) {
            set_err(err_msg, err_max, "Secure Boot rejected image");
        } else if (st == EFI_NOT_FOUND) {
            set_err(err_msg, err_max, "Boot file not found");
        } else {
            set_err(err_msg, err_max, "LoadImage failed");
        }
        return st;
    }

    UniqueBuffer opts_utf16;
    if (entry.options[0] != 0 && bs->HandleProtocol) {
        EFI_LOADED_IMAGE_PROTOCOL* child_li = nullptr;
        if (!efi_is_error(efi_call3(bs->HandleProtocol, efi_ptr(child_img), efi_ptr(&EFI_LOADED_IMAGE_PROTOCOL_GUID), efi_ptr(&child_li))) && child_li) {
            UINTN olen = asm_ascii_len(entry.options);
            if (opts_utf16.alloc((olen + 1) * sizeof(CHAR16))) {
                asm_ascii_to_utf16(entry.options, reinterpret_cast<CHAR16*>(opts_utf16.data()), olen + 1);
                child_li->LoadOptions = opts_utf16.data();
                child_li->LoadOptionsSize = static_cast<UINT32>((olen + 1) * sizeof(CHAR16));
            }
        }
    }

    if (bs->SetWatchdogTimer) {
        efi_call4(bs->SetWatchdogTimer, 0, 0, 0, 0);
    }

    UINTN exit_data_sz = 0;
    CHAR16* exit_data = nullptr;
    st = efi_call3(bs->StartImage, efi_ptr(child_img), efi_ptr(&exit_data_sz), efi_ptr(&exit_data));

    if (exit_data) efi_free(exit_data);
    if (bs->UnloadImage) efi_call1(bs->UnloadImage, efi_ptr(child_img));
    if (bs->SetWatchdogTimer) {
        efi_call4(bs->SetWatchdogTimer, 300, 0, 0, 0);
    }

    if (efi_is_error(st)) {
        set_err(err_msg, err_max, "StartImage returned error");
    }
    return st;
}
