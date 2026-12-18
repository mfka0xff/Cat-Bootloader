#pragma once

#include <stddef.h>
#include <stdint.h>

using UINT8 = uint8_t;
using UINT16 = uint16_t;
using UINT32 = uint32_t;
using UINT64 = uint64_t;
using INT8 = int8_t;
using INT16 = int16_t;
using INT32 = int32_t;
using INT64 = int64_t;
using UINTN = uint64_t;
using INTN = int64_t;
using BOOLEAN = uint8_t;
using CHAR8 = char;
using CHAR16 = char16_t;
using EFI_STATUS = UINTN;
using EFI_HANDLE = void*;
using EFI_EVENT = void*;
using EFI_LBA = UINT64;
using EFI_TPL = UINTN;
using EFI_PHYSICAL_ADDRESS = UINT64;
using EFI_VIRTUAL_ADDRESS = UINT64;

inline constexpr BOOLEAN EFI_TRUE = 1;
inline constexpr BOOLEAN EFI_FALSE = 0;

inline constexpr EFI_STATUS EFI_SUCCESS = 0;
inline constexpr EFI_STATUS EFI_ERROR_BIT = 1ULL << 63;

constexpr EFI_STATUS efi_err(UINTN code) { return EFI_ERROR_BIT | code; }
constexpr bool efi_is_error(EFI_STATUS st) { return (st & EFI_ERROR_BIT) != 0; }

inline constexpr EFI_STATUS EFI_LOAD_ERROR = efi_err(1);
inline constexpr EFI_STATUS EFI_INVALID_PARAMETER = efi_err(2);
inline constexpr EFI_STATUS EFI_UNSUPPORTED = efi_err(3);
inline constexpr EFI_STATUS EFI_BAD_BUFFER_SIZE = efi_err(4);
inline constexpr EFI_STATUS EFI_BUFFER_TOO_SMALL = efi_err(5);
inline constexpr EFI_STATUS EFI_NOT_READY = efi_err(6);
inline constexpr EFI_STATUS EFI_DEVICE_ERROR = efi_err(7);
inline constexpr EFI_STATUS EFI_WRITE_PROTECTED = efi_err(8);
inline constexpr EFI_STATUS EFI_OUT_OF_RESOURCES = efi_err(9);
inline constexpr EFI_STATUS EFI_VOLUME_CORRUPTED = efi_err(10);
inline constexpr EFI_STATUS EFI_NOT_FOUND = efi_err(14);
inline constexpr EFI_STATUS EFI_ACCESS_DENIED = efi_err(15);
inline constexpr EFI_STATUS EFI_TIMEOUT = efi_err(18);
inline constexpr EFI_STATUS EFI_ABORTED = efi_err(21);
inline constexpr EFI_STATUS EFI_SECURITY_VIOLATION = efi_err(26);

struct alignas(8) EFI_GUID {
    UINT32 Data1;
    UINT16 Data2;
    UINT16 Data3;
    UINT8 Data4[8];
};

struct EFI_TABLE_HEADER {
    UINT64 Signature;
    UINT32 Revision;
    UINT32 HeaderSize;
    UINT32 CRC32;
    UINT32 Reserved;
};

struct EFI_TIME {
    UINT16 Year;
    UINT8 Month;
    UINT8 Day;
    UINT8 Hour;
    UINT8 Minute;
    UINT8 Second;
    UINT8 Pad1;
    UINT32 Nanosecond;
    INT16 TimeZone;
    UINT8 Daylight;
    UINT8 Pad2;
};

enum EFI_ALLOCATE_TYPE : UINT32 {
    AllocateAnyPages = 0,
    AllocateMaxAddress = 1,
    AllocateAddress = 2,
    MaxAllocateType = 3
};

enum EFI_MEMORY_TYPE : UINT32 {
    EfiReservedMemoryType = 0,
    EfiLoaderCode = 1,
    EfiLoaderData = 2,
    EfiBootServicesCode = 3,
    EfiBootServicesData = 4,
    EfiRuntimeServicesCode = 5,
    EfiRuntimeServicesData = 6,
    EfiConventionalMemory = 7,
    EfiUnusableMemory = 8,
    EfiACPIReclaimMemory = 9,
    EfiACPIMemoryNVS = 10,
    EfiMemoryMappedIO = 11,
    EfiMemoryMappedIOPortSpace = 12,
    EfiPalCode = 13,
    EfiPersistentMemory = 14,
    EfiMaxMemoryType = 15
};

enum EFI_LOCATE_SEARCH_TYPE : UINT32 {
    AllHandles = 0,
    ByRegisterNotify = 1,
    ByProtocol = 2
};

enum EFI_RESET_TYPE : UINT32 {
    EfiResetCold = 0,
    EfiResetWarm = 1,
    EfiResetShutdown = 2,
    EfiResetPlatformSpecific = 3
};

inline constexpr UINT32 EFI_VARIABLE_NON_VOLATILE = 0x00000001;
inline constexpr UINT32 EFI_VARIABLE_BOOTSERVICE_ACCESS = 0x00000002;
inline constexpr UINT32 EFI_VARIABLE_RUNTIME_ACCESS = 0x00000004;

inline constexpr UINT64 EFI_FILE_MODE_READ = 0x0000000000000001ULL;
inline constexpr UINT64 EFI_FILE_MODE_WRITE = 0x0000000000000002ULL;
inline constexpr UINT64 EFI_FILE_MODE_CREATE = 0x8000000000000000ULL;

inline constexpr UINT64 EFI_FILE_READ_ONLY = 0x01;
inline constexpr UINT64 EFI_FILE_HIDDEN = 0x02;
inline constexpr UINT64 EFI_FILE_SYSTEM = 0x04;
inline constexpr UINT64 EFI_FILE_DIRECTORY = 0x10;

inline constexpr UINT32 EFI_OPEN_PROTOCOL_BY_HANDLE_PROTOCOL = 0x00000001;
inline constexpr UINT32 EFI_OPEN_PROTOCOL_GET_PROTOCOL = 0x00000002;

inline constexpr EFI_GUID EFI_GLOBAL_VARIABLE_GUID = {
    0x8BE4DF61, 0x93CA, 0x11D2, {0xAA, 0x0D, 0x00, 0xE0, 0x98, 0x03, 0x2B, 0x8C}
};

inline constexpr EFI_GUID LOADER_GUID = {
    0x4A67B082, 0x0A4C, 0x41CF, {0xB6, 0xC7, 0x44, 0x0B, 0x29, 0xBB, 0x8C, 0x4F}
};

inline constexpr EFI_GUID CATBOOT_VENDOR_GUID = {
    0xC47B0070, 0x514D, 0x49AA, {0x9C, 0x22, 0x7A, 0x1E, 0x8F, 0x43, 0x01, 0x01}
};

inline constexpr EFI_GUID EFI_LOADED_IMAGE_PROTOCOL_GUID = {
    0x5B1B31A1, 0x9562, 0x11D2, {0x8E, 0x3F, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B}
};

inline constexpr EFI_GUID EFI_DEVICE_PATH_PROTOCOL_GUID = {
    0x09576E91, 0x6D3F, 0x11D2, {0x8E, 0x39, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B}
};

inline constexpr EFI_GUID EFI_DEVICE_PATH_TO_TEXT_PROTOCOL_GUID = {
    0x8B843E20, 0x8132, 0x4852, {0x90, 0xCC, 0x55, 0x1A, 0x4E, 0x4A, 0x7F, 0x1C}
};

inline constexpr EFI_GUID EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID = {
    0x9042A9DE, 0x23DC, 0x4A38, {0x96, 0xFB, 0x7A, 0xDE, 0xD0, 0x80, 0x51, 0x6A}
};

inline constexpr EFI_GUID EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL_GUID = {
    0xDD9E7534, 0x7762, 0x4698, {0x8C, 0x14, 0xF5, 0x85, 0x17, 0xA6, 0x25, 0xAA}
};

inline constexpr EFI_GUID EFI_BLOCK_IO_PROTOCOL_GUID = {
    0x964E5B21, 0x6459, 0x11D2, {0x8E, 0x39, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B}
};

inline constexpr EFI_GUID EFI_DISK_IO_PROTOCOL_GUID = {
    0xCE345171, 0xBA0B, 0x11D2, {0x8E, 0x4F, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B}
};

inline constexpr EFI_GUID EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID = {
    0x964E5B22, 0x6459, 0x11D2, {0x8E, 0x39, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B}
};

inline constexpr EFI_GUID EFI_FILE_INFO_GUID = {
    0x09576E92, 0x6D3F, 0x11D2, {0x8E, 0x39, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B}
};

inline constexpr EFI_GUID EFI_FILE_SYSTEM_INFO_GUID = {
    0x09576E93, 0x6D3F, 0x11D2, {0x8E, 0x39, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B}
};

inline constexpr EFI_GUID GPT_ESP_GUID = {
    0xC12A7328, 0xF81F, 0x11D2, {0xBA, 0x4B, 0x00, 0xA0, 0xC9, 0x3E, 0xC9, 0x3B}
};

inline constexpr EFI_GUID GPT_MS_BASIC_DATA_GUID = {
    0xEBD0A0A2, 0xB9E5, 0x4433, {0x87, 0xC0, 0x68, 0xB6, 0xB7, 0x26, 0x99, 0xC7}
};

inline constexpr EFI_GUID GPT_LINUX_FS_GUID = {
    0x0FC63DAF, 0x8483, 0x4772, {0x8E, 0x79, 0x3D, 0x69, 0xD8, 0x47, 0x7D, 0xE4}
};

inline constexpr EFI_GUID GPT_LINUX_XBOOTLDR_GUID = {
    0xBC13C2FF, 0x59E6, 0x4262, {0xA3, 0x52, 0xB2, 0x75, 0xFD, 0x6F, 0x71, 0x72}
};

inline constexpr EFI_GUID GPT_LINUX_SWAP_GUID = {
    0x0657FD6D, 0xA4AB, 0x43C4, {0x84, 0xE5, 0x09, 0x33, 0xC8, 0x4B, 0x4F, 0x4F}
};

inline constexpr EFI_GUID GPT_APPLE_HFS_GUID = {
    0x48465300, 0x0000, 0x11AA, {0xAA, 0x11, 0x00, 0x30, 0x65, 0x43, 0xEC, 0xAC}
};

inline constexpr EFI_GUID GPT_APPLE_APFS_GUID = {
    0x7C3457EF, 0x0000, 0x11AA, {0xAA, 0x11, 0x00, 0x30, 0x65, 0x43, 0xEC, 0xAC}
};
