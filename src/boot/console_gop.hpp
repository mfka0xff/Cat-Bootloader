#pragma once

#include "scanner.hpp"
#include "cpu.hpp"

enum class MenuAction : UINT8 {
    None = 0,
    BootSelected = 1,
    FwSetup = 2,
    Reboot = 3,
    Shutdown = 4
};

class GopConsole {
public:
    bool init();
    void clear_screen();

    UINT32 cols() const { return cols_; }
    UINT32 rows() const { return rows_; }
    UINT32 width() const { return width_; }
    UINT32 height() const { return height_; }
    UINT32 scale() const { return scale_; }
    bool has_gop() const { return fb_ != nullptr; }

    void cycle_scale();
    void draw_text(UINT32 col, UINT32 row, const char* text, bool inverted);
    void draw_centered_row(UINT32 row, const char* text, bool inverted);
    void clear_row(UINT32 row);
    void present_all();
    void present_rect(UINT32 x, UINT32 y, UINT32 w, UINT32 h);

    bool poll_key(EFI_KEY_DATA& out_key);
    bool any_key_pressed();

    MenuAction run_menu(
        PodVector<BootEntry>& entries,
        ScannerConfig& config,
        const CpuTimer& timer,
        bool secure_boot,
        UINTN& selected_index
    );

private:
    EFI_GRAPHICS_OUTPUT_PROTOCOL* gop_ = nullptr;
    EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL* input_ex_ = nullptr;
    UINT32* fb_ = nullptr;
    UniqueBuffer backbuf_{};
    UINT32 width_ = 800;
    UINT32 height_ = 600;
    UINT32 ppsl_ = 800;
    UINT32 pixel_fmt_ = 1;
    UINT32 r_mask_ = 0;
    UINT32 g_mask_ = 0;
    UINT32 b_mask_ = 0;
    UINT32 scale_ = 1;
    UINT32 cols_ = 80;
    UINT32 rows_ = 25;
    UINT32 black_px_ = 0;
    UINT32 gray_px_ = 0;
    UINT32 white_px_ = 0;
    UINT32 border_px_ = 0;

    UINT32* draw_target() {
        return backbuf_.valid() ? reinterpret_cast<UINT32*>(backbuf_.data()) : fb_;
    }
    UINT32 draw_ppsl() const {
        return backbuf_.valid() ? width_ : ppsl_;
    }

    void recalc_grid();
    void draw_char(UINT32 col, UINT32 row, char ch, UINT32 fg, UINT32 bg);
    void draw_header();
    void draw_footer_hints(const BootEntry& selected_entry);
    void format_entry_action(const BootEntry& entry, char* out, UINTN max_chars) const;
    void compute_menu_layout(
        const PodVector<BootEntry>& entries,
        UINTN scroll_top,
        UINT32& out_top_row,
        UINTN& out_visible,
        UINTN& out_box_cols
    ) const;
    void draw_entry_row(
        const PodVector<BootEntry>& entries,
        UINTN idx,
        UINT32 screen_row,
        UINTN box_cols,
        bool selected
    );
    void render_menu(const PodVector<BootEntry>& entries, UINTN selected, UINTN scroll_top, const char* status_line);
    bool run_cmdline_editor(BootEntry& entry);
    void show_help();
    void show_status(const PodVector<BootEntry>& entries, UINTN selected, const CpuTimer& timer, bool secure_boot);
};
