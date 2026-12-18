#pragma once

#include "asm_bridge.hpp"

class CpuTimer {
public:
    void init() {
        asm_detect_cpu_features(&features_);
        UINT64 t0 = asm_rdtsc();
        efi_stall(10000);
        UINT64 t1 = asm_rdtsc();
        UINT64 diff = (t1 > t0) ? (t1 - t0) : 10000000ULL;
        ticks_per_us_ = diff / 10000ULL;
        if (ticks_per_us_ == 0) ticks_per_us_ = 2000;
        boot_tsc_ = t0;
    }

    UINT64 elapsed_us() const {
        UINT64 now = asm_rdtsc();
        return (now > boot_tsc_) ? ((now - boot_tsc_) / ticks_per_us_) : 0;
    }

    UINT64 now_us() const {
        return asm_rdtsc() / ticks_per_us_;
    }

    const CpuFeatures& features() const { return features_; }

private:
    CpuFeatures features_{};
    UINT64 ticks_per_us_ = 2000;
    UINT64 boot_tsc_ = 0;
};
