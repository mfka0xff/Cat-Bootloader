cmake_minimum_required(VERSION 3.20)
project(CatBoot LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_program(CATBOOT_CLANGXX NAMES clang++ REQUIRED)
find_program(CATBOOT_LLD_LINK NAMES lld-link lld-link-20 lld-link-19 lld-link-18 REQUIRED)
find_program(CATBOOT_NASM NAMES nasm
    HINTS "$ENV{LOCALAPPDATA}/bin/NASM" "C:/Program Files/NASM" "C:/Program Files (x86)/NASM"
    REQUIRED)

set(EFI_ASM_SOURCES
    src/asm/efi_entry.asm
    src/asm/cpu_probe.asm
    src/asm/mem_ops.asm
    src/asm/str_ops.asm
    src/asm/gop_blit.asm
    src/asm/disk_hash.asm
    src/asm/fs_accel.asm
    src/asm/font_data.asm
    src/asm/nvram_dp.asm
    src/asm/fs_parse.asm
    src/asm/efi_wrappers.asm
)

set(EFI_CXX_SOURCES
    src/boot/memory.cpp
    src/boot/nvram.cpp
    src/boot/fs_drivers.cpp
    src/boot/scanner.cpp
    src/boot/console_gop.cpp
    src/boot/boot_exec.cpp
    src/boot/main.cpp
)

set(EFI_HEADERS
    src/boot/efi_types.hpp
    src/boot/efi_protocols.hpp
    src/boot/asm_bridge.hpp
    src/boot/memory.hpp
    src/boot/cpu.hpp
    src/boot/nvram.hpp
    src/boot/fs_drivers.hpp
    src/boot/scanner.hpp
    src/boot/console_gop.hpp
    src/boot/boot_exec.hpp
)

set(EFI_OBJ_DIR "${CMAKE_CURRENT_BINARY_DIR}/efi_objs")
file(MAKE_DIRECTORY "${EFI_OBJ_DIR}")

set(EFI_OBJECTS "")

foreach(ASM_SRC IN LISTS EFI_ASM_SOURCES)
    get_filename_component(ASM_NAME "${ASM_SRC}" NAME_WE)
    set(ASM_OBJ "${EFI_OBJ_DIR}/${ASM_NAME}.asm.obj")
    add_custom_command(
        OUTPUT "${ASM_OBJ}"
        COMMAND "${CATBOOT_NASM}" -f win64 -O2 -w+all -w-reloc-rel-dword -w+error -o "${ASM_OBJ}" "${CMAKE_CURRENT_SOURCE_DIR}/${ASM_SRC}"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${ASM_SRC}"
        COMMENT "Assembling ${ASM_SRC}"
        VERBATIM
    )
    list(APPEND EFI_OBJECTS "${ASM_OBJ}")
endforeach()

set(EFI_CXX_FLAGS
    --target=x86_64-unknown-windows
    -std=c++20
    -O2
    -ffreestanding
    -fno-exceptions
    -fno-rtti
    -fno-threadsafe-statics
    -fno-use-cxa-atexit
    -fno-stack-protector
    -fno-asynchronous-unwind-tables
    -mno-red-zone
    -mno-stack-arg-probe
    -fno-ident
    -Wall
    -Wextra
    -Werror
    -I "${CMAKE_CURRENT_SOURCE_DIR}/src/boot"
)

foreach(CXX_SRC IN LISTS EFI_CXX_SOURCES)
    get_filename_component(CXX_NAME "${CXX_SRC}" NAME_WE)
    set(CXX_OBJ "${EFI_OBJ_DIR}/${CXX_NAME}.cpp.obj")
    add_custom_command(
        OUTPUT "${CXX_OBJ}"
        COMMAND "${CATBOOT_CLANGXX}" ${EFI_CXX_FLAGS} -c "${CMAKE_CURRENT_SOURCE_DIR}/${CXX_SRC}" -o "${CXX_OBJ}"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${CXX_SRC}" ${EFI_HEADERS}
        COMMENT "Compiling ${CXX_SRC}"
        VERBATIM
    )
    list(APPEND EFI_OBJECTS "${CXX_OBJ}")
endforeach()

set(EFI_OUT "${CMAKE_CURRENT_BINARY_DIR}/catbootx64.efi")

add_custom_command(
    OUTPUT "${EFI_OUT}"
    COMMAND "${CATBOOT_LLD_LINK}"
        /subsystem:efi_application
        /entry:efi_main
        /nodefaultlib
        /machine:amd64
        /opt:ref
        /opt:icf
        /out:${EFI_OUT}
        ${EFI_OBJECTS}
    DEPENDS ${EFI_OBJECTS}
    COMMENT "Linking catbootx64.efi"
    VERBATIM
)

add_custom_target(catboot_efi ALL DEPENDS "${EFI_OUT}")

set(HELPER_SOURCES
    src/helper/helper_main.cpp
    src/helper/cli_shell.cpp
)

if(WIN32)
    list(APPEND HELPER_SOURCES src/helper/efi_var_win.cpp)
else()
    list(APPEND HELPER_SOURCES src/helper/efi_var_linux.cpp)
endif()

add_executable(catboot-helper ${HELPER_SOURCES})
target_include_directories(catboot-helper PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/helper")
target_compile_features(catboot-helper PRIVATE cxx_std_20)

if(MSVC)
    target_compile_options(catboot-helper PRIVATE /W4 /WX /EHsc)
    target_link_libraries(catboot-helper PRIVATE advapi32 setupapi user32 shell32)
elseif(WIN32)
    target_compile_options(catboot-helper PRIVATE -Wall -Wextra -Werror)
    target_link_libraries(catboot-helper PRIVATE advapi32 setupapi user32 shell32)
else()
    target_compile_options(catboot-helper PRIVATE -Wall -Wextra -Werror)
endif()
