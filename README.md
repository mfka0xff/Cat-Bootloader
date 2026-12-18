
# CatBoot

CatBoot is a freestanding x86-64 UEFI bootloader (`catbootx64.efi`) and cross-platform NVRAM management shell (`catboot-helper`), written in NASM x86-64 Assembly and freestanding C++20 with zero external runtime or OS dependencies.

## Features and Advantages Over Other Bootloaders

| Capability | CatBoot | systemd-boot | rEFInd | GRUB 2 |
| --- | --- | --- | --- | --- |
| Binary Footprint | ~109 KB single EFI binary | ~100 KB | ~300+ KB + external assets | Multi-MB staged modules |
| Core Implementation | Freestanding C++20 + x86-64 Assembly (SSE2/SSE4.2/RDTSC) | C + gnu-efi / meson | C + gnu-efi / EDK2 | C + custom module loader |
| Cross-Disk OS Discovery | Full rEFInd-style hybrid scan across all volumes | Single ESP only | Full multi-volume scan | `os-prober` (userspace script) |
| Built-in Filesystems | UEFI SimpleFS + read-only FAT12/16/32, Ext2/3/4, ISO9660 | UEFI SimpleFS (FAT) only | UEFI SimpleFS + external `.efi` drivers | Built-in modules |
| External Driver Loading | `\EFI\CatBoot\drivers_x64\*.efi` + `ConnectController` | No | Yes | Own module format |
| BLS / systemd-boot `.conf` | Native `\loader\loader.conf` and `\loader\entries\*.conf` | Native | Partial | Partial (`blscfg`) |
| Direct Linux EFI Stub & UKI | Auto-pairs `vmlinuz`/`bzImage`, `initrd`, microcode, `refind_linux.conf`, `/etc/os-release` | UKI / BLS only | Yes | Requires `grub.cfg` |
| GOP Rendering Pipeline | RAM backbuffer + SSE2 dirty-rect blit (zero flicker, no full-screen wipe) | UEFI ConOut / GOP text | Full graphical icon compositor | Video mode / framebuffer |
| Bootloader Interface Variables | `LoaderInfo`, `LoaderEntrySelected`, `LoaderEntryDefault`, `LoaderEntryOneShot`, `LoaderConfigTimeout`, `LoaderTimeInitUSec`, `LoaderTimeMenuUSec` | Native | Partial | No |
| Cross-OS Installer / NVRAM Tool | Native `catboot-helper` interactive shell for Windows and Linux | Linux only (`bootctl`) | `refind-install` scripts | `grub-install` (Linux) |
| Toolchain Portability | Identical `Clang/LLVM + NASM + CMake + Ninja` build on Windows and Linux | Linux / Meson | Linux / EDK2 | Linux autotools |

<img width="1024" height="713" alt="catboot" src="https://github.com/user-attachments/assets/3b713919-f626-41a4-aef3-376e4efcfd85" />

### Key Technical Highlights

- **Zero Flicker Double-Buffered GOP UI**: All text, framed menu layout, cat logo, and shortcut hints render into cached system RAM and flush only changed regions via SSE2 64-byte bursts (`asm_gop_present_rect`).
- **Universal Motherboard NVRAM Support**: Two-stage `GetVariable` sizing, standard `EFI_LOAD_OPTION` construction (`HARDDRIVE_DEVICE_PATH` + `FILEPATH_DEVICE_PATH`), `OsIndications` (`Reboot Into Firmware Interface`), and resilient `ResetSystem` cold/warm fallback.
- **Zero Configuration Required**: Automatically discovers Windows (`bootmgfw.efi`), macOS (`boot.efi`), Linux distributions (`shimx64.efi`, `grubx64.efi`, `systemd-bootx64.efi`), BLS entries, Unified Kernel Images, EFI stub kernels, and UEFI Shells across all attached drives.
- **Complete On-Screen Controls**: Displays the active entry's boot target and all keyboard shortcuts (`Up`/`Down`/`j`/`k`, `Enter`, `1-9`, `l`/`w`/`a`/`s`, `d`, `e`, `t`/`T`/`+`/`-`, `f`, `Shift+B`, `Shift+O`, `r`, `p`, `h`/`?`/`F1`) at the bottom of the menu.

## Project Structure

```text
cat-bootloader/
├── CMakeLists.txt
├── LICENSE
├── README.md
├── .gitignore
└── src/
    ├── asm/
    │   ├── cpu_probe.asm
    │   ├── disk_hash.asm
    │   ├── efi_entry.asm
    │   ├── efi_wrappers.asm
    │   ├── font_data.asm
    │   ├── fs_accel.asm
    │   ├── fs_parse.asm
    │   ├── gop_blit.asm
    │   ├── mem_ops.asm
    │   ├── nvram_dp.asm
    │   └── str_ops.asm
    ├── boot/
    │   ├── asm_bridge.hpp
    │   ├── boot_exec.cpp
    │   ├── boot_exec.hpp
    │   ├── console_gop.cpp
    │   ├── console_gop.hpp
    │   ├── cpu.hpp
    │   ├── efi_protocols.hpp
    │   ├── efi_types.hpp
    │   ├── fs_drivers.cpp
    │   ├── fs_drivers.hpp
    │   ├── main.cpp
    │   ├── memory.cpp
    │   ├── memory.hpp
    │   ├── nvram.cpp
    │   ├── nvram.hpp
    │   ├── scanner.cpp
    │   └── scanner.hpp
    └── helper/
        ├── cli_shell.cpp
        ├── cli_shell.hpp
        ├── efi_var_linux.cpp
        ├── efi_var_platform.hpp
        ├── efi_var_win.cpp
        └── helper_main.cpp
```

## Build Instructions

### Prerequisites (Windows & Linux)

- **Clang/LLVM** (`clang++`, `lld-link`)
- **NASM** (`nasm` 2.15+)
- **CMake** (3.20+) and **Ninja**
- Windows additionally requires Windows SDK / Visual Studio build environment (`vcvars64.bat`) for `catboot-helper.exe`.

### Build on Windows

Run from a Visual Studio x64 Developer Command Prompt (or initialize `vcvars64.bat`):

```powershell
cmake -B build -G Ninja -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

### Build on Linux

```bash
cmake -B build -G Ninja -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

Build outputs:
- `build/catbootx64.efi`
- `build/catboot-helper.exe` (Windows) / `build/catboot-helper` (Linux)

## Installation Usage

Run `catboot-helper` as **Administrator** (Windows) or **root** (`sudo` on Linux):

```text
status
scan
list
install --first
```

For a safe single-reboot test without modifying default boot order:

```text
install
list
bootnext <BootXXXX>
```

To remove CatBoot from NVRAM and delete its ESP directory:

```text
uninstall --remove-files
```

## License

This project is licensed under the GNU General Public License v3.0. Copyright (C) 2026 mfka0xff. See [LICENSE](LICENSE) for details.
