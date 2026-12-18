#pragma once

#include "scanner.hpp"

class BootExecutor {
public:
    static EFI_STATUS execute(const BootEntry& entry, CHAR8* err_msg, UINTN err_max);
};
