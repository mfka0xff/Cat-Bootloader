#include "console_gop.hpp"
#include "nvram.hpp"

namespace {

void append_str(char* dst, const char* src, UINTN max_chars) {
    UINTN len = asm_ascii_len(dst);
    UINTN i = 0;
    while (src && src[i] != 0 && len + 1 < max_chars) {
        dst[len++] = src[i++];
    }
    dst[len] = 0;
}

void copy_str(char* dst, const char* src, UINTN max_chars) {
    if (!dst || max_chars == 0) return;
    UINTN i = 0;
    while (src && src[i] != 0 && i + 1 < max_chars) {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = 0;
}

}

bool GopConsole::init() {
    auto* bs = asm_get_boot_services();
    auto* st = asm_get_system_table();
    if (!bs || !st) return false;

    if (st->ConOut && st->ConOut->EnableCursor) {
        efi_call2(st->ConOut->EnableCursor, efi_ptr(st->ConOut), EFI_FALSE);
    }

    if (bs->LocateProtocol) {
        efi_call3(bs->LocateProtocol, efi_ptr(&EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID), 0, efi_ptr(&gop_));
        if (st->ConsoleInHandle && bs->HandleProtocol) {
            efi_call3(bs->HandleProtocol, efi_ptr(st->ConsoleInHandle), efi_ptr(&EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL_GUID), efi_ptr(&input_ex_));
        }
        if (!input_ex_) {
            efi_call3(bs->LocateProtocol, efi_ptr(&EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL_GUID), 0, efi_ptr(&input_ex_));
        }
    }

    if (gop_ && gop_->Mode && gop_->Mode->Info) {
        UINT32 best_mode = gop_->Mode->Mode;
        UINT64 best_area = 0;
        if (gop_->QueryMode && gop_->SetMode) {
            for (UINT32 m = 0; m < gop_->Mode->MaxMode; ++m) {
                EFI_GRAPHICS_OUTPUT_MODE_INFORMATION* info = nullptr;
                UINTN isz = 0;
                if (efi_is_error(efi_call4(gop_->QueryMode, efi_ptr(gop_), m, efi_ptr(&isz), efi_ptr(&info))) || !info) continue;
                if (info->PixelFormat == PixelBltOnly || info->PixelFormat >= PixelFormatMax) {
                    efi_free(info);
                    continue;
                }
                UINT64 area = static_cast<UINT64>(info->HorizontalResolution) * info->VerticalResolution;
                if (area > best_area) {
                    best_area = area;
                    best_mode = m;
                }
                efi_free(info);
            }
            if (best_mode != gop_->Mode->Mode) {
                efi_call2(gop_->SetMode, efi_ptr(gop_), best_mode);
            }
        }

        auto* info = gop_->Mode->Info;
        if (gop_->Mode->FrameBufferBase != 0 && info->PixelFormat != PixelBltOnly && info->PixelFormat < PixelFormatMax) {
            fb_ = reinterpret_cast<UINT32*>(static_cast<UINTN>(gop_->Mode->FrameBufferBase));
            width_ = info->HorizontalResolution;
            height_ = info->VerticalResolution;
            ppsl_ = info->PixelsPerScanLine;
            pixel_fmt_ = static_cast<UINT32>(info->PixelFormat);
            r_mask_ = info->PixelInformation.RedMask;
            g_mask_ = info->PixelInformation.GreenMask;
            b_mask_ = info->PixelInformation.BlueMask;

            black_px_ = asm_gop_pack_pixel(0x00, 0x00, 0x00, pixel_fmt_, r_mask_, g_mask_, b_mask_);
            gray_px_ = asm_gop_pack_pixel(0xAA, 0xAA, 0xAA, pixel_fmt_, r_mask_, g_mask_, b_mask_);
            white_px_ = asm_gop_pack_pixel(0xFF, 0xFF, 0xFF, pixel_fmt_, r_mask_, g_mask_, b_mask_);
            border_px_ = asm_gop_pack_pixel(0x66, 0x66, 0x66, pixel_fmt_, r_mask_, g_mask_, b_mask_);

            UINTN bb_bytes = static_cast<UINTN>(width_) * height_ * sizeof(UINT32);
            backbuf_.alloc(bb_bytes);

            scale_ = (width_ >= 2880 && height_ >= 1620) ? 2 : 1;
            recalc_grid();
            clear_screen();
            present_all();
            return true;
        }
    }

    fb_ = nullptr;
    backbuf_.reset();
    cols_ = 80;
    rows_ = 25;
    if (st->ConOut && st->ConOut->ClearScreen) {
        efi_call1(st->ConOut->ClearScreen, efi_ptr(st->ConOut));
    }
    return true;
}

void GopConsole::recalc_grid() {
    UINT32 cw = 8 * scale_;
    UINT32 ch = 16 * scale_;
    cols_ = width_ / cw;
    rows_ = height_ / ch;
    if (cols_ == 0) cols_ = 80;
    if (rows_ == 0) rows_ = 25;
}

void GopConsole::cycle_scale() {
    if (!fb_) return;
    scale_ = (scale_ == 1) ? 2 : 1;
    recalc_grid();
    clear_screen();
}

void GopConsole::present_all() {
    if (!fb_ || !backbuf_.valid()) return;
    asm_gop_present_rect(fb_, ppsl_, reinterpret_cast<const UINT32*>(backbuf_.data()), width_, 0, 0, width_, height_);
}

void GopConsole::present_rect(UINT32 x, UINT32 y, UINT32 w, UINT32 h) {
    if (!fb_ || !backbuf_.valid()) return;
    if (x >= width_ || y >= height_) return;
    if (x + w > width_) w = width_ - x;
    if (y + h > height_) h = height_ - y;
    asm_gop_present_rect(fb_, ppsl_, reinterpret_cast<const UINT32*>(backbuf_.data()), width_, x, y, w, h);
}

void GopConsole::clear_screen() {
    UINT32* dst = draw_target();
    if (dst) {
        asm_gop_fill_rect(dst, draw_ppsl(), 0, 0, width_, height_, black_px_);
        return;
    }
    auto* st = asm_get_system_table();
    if (st && st->ConOut && st->ConOut->ClearScreen) {
        efi_call1(st->ConOut->ClearScreen, efi_ptr(st->ConOut));
    }
}

void GopConsole::draw_char(UINT32 col, UINT32 row, char ch, UINT32 fg, UINT32 bg) {
    if (col >= cols_ || row >= rows_) return;
    UINT32* dst = draw_target();
    if (!dst) return;
    const UINT8* glyph = asm_font_get_glyph(static_cast<UINT8>(ch));
    UINT32 cw = 8 * scale_;
    UINT32 chh = 16 * scale_;
    UINT32 x = col * cw;
    UINT32 y = row * chh;
    if (x + cw > width_ || y + chh > height_) return;
    if (scale_ == 2) {
        asm_gop_blit_glyph_2x(dst, draw_ppsl(), x, y, glyph, fg, bg);
    } else {
        asm_gop_blit_glyph_1x(dst, draw_ppsl(), x, y, glyph, fg, bg);
    }
}

void GopConsole::clear_row(UINT32 row) {
    if (row >= rows_) return;
    UINT32* dst = draw_target();
    if (dst) {
        UINT32 chh = 16 * scale_;
        UINT32 y = row * chh;
        if (y + chh <= height_) {
            asm_gop_fill_rect(dst, draw_ppsl(), 0, y, width_, chh, black_px_);
        }
        return;
    }
    auto* st = asm_get_system_table();
    if (st && st->ConOut && st->ConOut->SetCursorPosition && st->ConOut->OutputString) {
        efi_call3(st->ConOut->SetCursorPosition, efi_ptr(st->ConOut), 0, row);
        CHAR16 blank[80];
        for (UINTN i = 0; i < 79; ++i) blank[i] = u' ';
        blank[79] = 0;
        efi_call2(st->ConOut->OutputString, efi_ptr(st->ConOut), efi_ptr(blank));
    }
}

void GopConsole::draw_text(UINT32 col, UINT32 row, const char* text, bool inverted) {
    if (!text || row >= rows_) return;
    UINT32* dst = draw_target();
    if (dst) {
        UINT32 fg = inverted ? black_px_ : gray_px_;
        UINT32 bg = inverted ? white_px_ : black_px_;
        UINT32 cw = 8 * scale_;
        UINT32 chh = 16 * scale_;
        UINT32 x = col * cw;
        UINT32 y = row * chh;
        if (y + chh > height_) return;
        UINTN len = asm_ascii_len(text);
        UINT32 max_chars = (col < cols_) ? (cols_ - col) : 0;
        if (len <= max_chars) {
            if (scale_ == 2) asm_gop_draw_string_2x(dst, draw_ppsl(), x, y, text, fg, bg);
            else asm_gop_draw_string_1x(dst, draw_ppsl(), x, y, text, fg, bg);
        } else {
            for (UINTN i = 0; i < len && col + i < cols_; ++i) {
                draw_char(col + static_cast<UINT32>(i), row, text[i], fg, bg);
            }
        }
        return;
    }
    auto* st = asm_get_system_table();
    if (st && st->ConOut) {
        if (st->ConOut->SetAttribute) {
            efi_call2(st->ConOut->SetAttribute, efi_ptr(st->ConOut), inverted ? 0x70 : 0x07);
        }
        if (st->ConOut->SetCursorPosition) {
            efi_call3(st->ConOut->SetCursorPosition, efi_ptr(st->ConOut), col, row);
        }
        if (st->ConOut->OutputString) {
            CHAR16 u16[256];
            asm_ascii_to_utf16(text, u16, 256);
            efi_call2(st->ConOut->OutputString, efi_ptr(st->ConOut), efi_ptr(u16));
        }
    }
}

void GopConsole::draw_centered_row(UINT32 row, const char* text, bool inverted) {
    if (row >= rows_) return;
    clear_row(row);
    if (!text || !*text) return;
    UINTN len = asm_ascii_len(text);
    UINT32 max_len = (cols_ > 4) ? (cols_ - 4) : cols_;
    char clipped[256];
    UINTN show_len = (len > max_len) ? max_len : len;
    if (show_len >= sizeof(clipped)) show_len = sizeof(clipped) - 1;
    fast_memcpy(clipped, text, show_len);
    clipped[show_len] = 0;
    UINT32 start_col = (cols_ > show_len) ? ((cols_ - static_cast<UINT32>(show_len)) / 2) : 0;
    draw_text(start_col, row, clipped, inverted);
}

bool GopConsole::poll_key(EFI_KEY_DATA& out_key) {
    out_key = EFI_KEY_DATA{};
    if (input_ex_ && input_ex_->ReadKeyStrokeEx) {
        EFI_STATUS st = efi_call2(input_ex_->ReadKeyStrokeEx, efi_ptr(input_ex_), efi_ptr(&out_key));
        if (!efi_is_error(st)) return true;
    }
    auto* st = asm_get_system_table();
    if (st && st->ConIn && st->ConIn->ReadKeyStroke) {
        EFI_INPUT_KEY k{};
        EFI_STATUS res = efi_call2(st->ConIn->ReadKeyStroke, efi_ptr(st->ConIn), efi_ptr(&k));
        if (!efi_is_error(res)) {
            out_key.Key = k;
            return true;
        }
    }
    return false;
}

bool GopConsole::any_key_pressed() {
    EFI_KEY_DATA k{};
    return poll_key(k);
}

void GopConsole::draw_header() {
    UINT32* dst = draw_target();
    if (dst) {
        UINT32 logo_scale = (scale_ == 2) ? 3 : 2;
        UINT32 lw = 32 * logo_scale;
        UINT32 lh = 22 * logo_scale;
        UINT32 lx = (width_ > lw) ? ((width_ - lw) / 2) : 0;
        UINT32 ly = (height_ >= 700) ? (24 * scale_) : (12 * scale_);
        if (ly + lh + 24 * scale_ < height_) {
            asm_gop_blit_mono_bitmap(dst, draw_ppsl(), lx, ly, asm_cat_logo_32x22, 32, 22, logo_scale, white_px_, black_px_);
        }
        bool title_2x = (scale_ == 2) || (width_ >= 1280);
        UINT32 title_scale = title_2x ? 2 : 1;
        UINT32 title_y = ly + lh + 10 * scale_;
        const char* title = "Cat Bootloader";
        UINTN tlen = asm_ascii_len(title);
        UINT32 cw = 8 * title_scale;
        UINT32 tw = static_cast<UINT32>(tlen) * cw;
        UINT32 tx = (width_ > tw) ? ((width_ - tw) / 2) : 0;
        if (title_y + 16 * title_scale < height_) {
            if (title_2x) asm_gop_draw_string_2x(dst, draw_ppsl(), tx, title_y, title, white_px_, black_px_);
            else asm_gop_draw_string_1x(dst, draw_ppsl(), tx, title_y, title, white_px_, black_px_);
        }
        return;
    }

    draw_centered_row(1, "/\\_/\\  ( o.o )", false);
    draw_centered_row(2, "Cat Bootloader", false);
}

void GopConsole::format_entry_action(const BootEntry& entry, char* out, UINTN max_chars) const {
    copy_str(out, "Selected: ", max_chars);
    if (entry.kind == EntryKind::FwSetup) {
        append_str(out, "Reboot directly into motherboard UEFI/BIOS Setup", max_chars);
        return;
    }
    if (entry.kind == EntryKind::Reboot) {
        append_str(out, "Restart computer (Cold Reset)", max_chars);
        return;
    }
    if (entry.kind == EntryKind::Shutdown) {
        append_str(out, "Power off system (ACPI Shutdown)", max_chars);
        return;
    }
    if (entry.kind == EntryKind::Windows) {
        append_str(out, "Boot Windows -> ", max_chars);
    } else if (entry.kind == EntryKind::MacOs) {
        append_str(out, "Boot macOS -> ", max_chars);
    } else if (entry.kind == EntryKind::Shell) {
        append_str(out, "Launch UEFI Shell -> ", max_chars);
    } else if (entry.is_efi_stub) {
        append_str(out, "Boot Linux EFI Stub -> ", max_chars);
    } else {
        append_str(out, "Chainload EFI -> ", max_chars);
    }
    CHAR8 path_a[160];
    asm_utf16_to_ascii(entry.loader_path, path_a, sizeof(path_a));
    append_str(out, path_a, max_chars);
}

void GopConsole::draw_footer_hints(const BootEntry& selected_entry) {
    if (rows_ < 8) return;
    char action_line[192];
    format_entry_action(selected_entry, action_line, sizeof(action_line));
    draw_centered_row(rows_ - 5, action_line, false);
    draw_centered_row(rows_ - 3, "[Up/Down/j/k] Move  [Enter] Boot  [1-9] Quick Boot  [l/w/a/s] Linux/Win/macOS/Shell", false);
    draw_centered_row(rows_ - 2, "[d] Set Default  [e] Edit Cmdline  [t/-/T/+] Timeout -/+  [f] Firmware Setup  [r] Scale", false);
    draw_centered_row(rows_ - 1, "[Shift+B] Reboot  [Shift+O] Shutdown  [p] System Info  [h/?/F1] Full Help", false);
}

void GopConsole::compute_menu_layout(
    const PodVector<BootEntry>& entries,
    UINTN scroll_top,
    UINT32& out_top_row,
    UINTN& out_visible,
    UINTN& out_box_cols
) const {
    UINT32 header_rows = (scale_ == 1 && width_ >= 1280) ? 8 : ((rows_ >= 24) ? 6 : 4);
    UINT32 footer_rows = (rows_ >= 14) ? 7 : 4;
    UINT32 max_visible = (rows_ > header_rows + footer_rows) ? (rows_ - header_rows - footer_rows) : 1;
    if (max_visible > 12) max_visible = 12;

    UINTN n = entries.size();
    out_visible = (n < max_visible) ? n : max_visible;
    UINT32 avail_rows = (rows_ > header_rows + footer_rows) ? (rows_ - header_rows - footer_rows) : 1;
    out_top_row = header_rows + ((avail_rows > out_visible) ? ((avail_rows - static_cast<UINT32>(out_visible)) / 2) : 0);

    UINTN longest = 20;
    for (UINTN i = 0; i < out_visible; ++i) {
        UINTN l = asm_ascii_len(entries[scroll_top + i].title);
        if (l > longest) longest = l;
    }
    UINTN max_box = (cols_ > 10) ? (cols_ - 10) : cols_;
    if (max_box > 46) max_box = 46;
    if (longest + 2 > max_box) longest = (max_box > 2) ? (max_box - 2) : max_box;
    out_box_cols = longest + 2;
}

void GopConsole::draw_entry_row(
    const PodVector<BootEntry>& entries,
    UINTN idx,
    UINT32 screen_row,
    UINTN box_cols,
    bool selected
) {
    char line[256];
    UINTN inner = (box_cols > 2) ? (box_cols - 2) : box_cols;
    UINTN tlen = asm_ascii_len(entries[idx].title);
    if (tlen > inner) tlen = inner;
    if (tlen + 2 >= sizeof(line)) tlen = sizeof(line) - 3;

    line[0] = ' ';
    fast_memcpy(line + 1, entries[idx].title, tlen);
    UINTN p = 1 + tlen;
    while (p < inner + 1 && p + 2 < sizeof(line)) line[p++] = ' ';
    line[p++] = ' ';
    line[p] = 0;

    UINT32 start_col = (cols_ > box_cols) ? ((cols_ - static_cast<UINT32>(box_cols)) / 2) : 0;
    draw_text(start_col, screen_row, line, selected);
}

void GopConsole::render_menu(const PodVector<BootEntry>& entries, UINTN selected, UINTN scroll_top, const char* status_line) {
    clear_screen();
    draw_header();

    UINT32 top_row = 0;
    UINTN visible = 0;
    UINTN box_cols = 0;
    compute_menu_layout(entries, scroll_top, top_row, visible, box_cols);

    for (UINTN i = 0; i < visible; ++i) {
        UINTN idx = scroll_top + i;
        draw_entry_row(entries, idx, top_row + static_cast<UINT32>(i), box_cols, idx == selected);
    }

    UINT32* dst = draw_target();
    if (dst && visible > 0) {
        UINT32 cw = 8 * scale_;
        UINT32 ch = 16 * scale_;
        UINT32 start_col = (cols_ > box_cols) ? ((cols_ - static_cast<UINT32>(box_cols)) / 2) : 0;
        UINT32 pad_x = 12 * scale_;
        UINT32 pad_y = 8 * scale_;
        UINT32 bx = start_col * cw;
        UINT32 by = top_row * ch;
        UINT32 bw = static_cast<UINT32>(box_cols) * cw;
        UINT32 bh = static_cast<UINT32>(visible) * ch;
        UINT32 rx = (bx > pad_x) ? (bx - pad_x) : 0;
        UINT32 ry = (by > pad_y) ? (by - pad_y) : 0;
        UINT32 rw = bw + pad_x * 2;
        UINT32 rh = bh + pad_y * 2;
        if (rx + rw <= width_ && ry + rh <= height_) {
            asm_gop_draw_box_border(dst, draw_ppsl(), rx, ry, rw, rh, scale_, border_px_);
        }
    }

    if (status_line && status_line[0] != 0) {
        UINT32 status_row = (rows_ >= 8) ? (rows_ - 6) : ((rows_ >= 3) ? (rows_ - 2) : (rows_ - 1));
        draw_centered_row(status_row, status_line, false);
    }
    if (!entries.empty() && selected < entries.size()) {
        draw_footer_hints(entries[selected]);
    }

    present_all();
}

bool GopConsole::run_cmdline_editor(BootEntry& entry) {
    char buf[1024];
    copy_str(buf, entry.options, sizeof(buf));
    UINTN len = asm_ascii_len(buf);
    UINTN cursor = len;

    auto redraw = [&]() {
        UINT32 row = (rows_ >= 3) ? (rows_ - 2) : (rows_ - 1);
        clear_row(row);
        UINT32 avail = (cols_ > 4) ? (cols_ - 4) : cols_;
        UINTN view_start = 0;
        if (cursor + 2 >= avail) view_start = cursor + 2 - avail;
        char line[256];
        line[0] = '>';
        line[1] = ' ';
        UINTN p = 2;
        for (UINTN i = view_start; i < len && p + 1 < sizeof(line) && p < avail; ++i) {
            line[p++] = buf[i];
        }
        line[p] = 0;
        draw_text(1, row, line, false);
        UINT32 cur_col = 1 + 2 + static_cast<UINT32>(cursor - view_start);
        char cur_ch[2] = {(cursor < len) ? buf[cursor] : ' ', 0};
        draw_text(cur_col, row, cur_ch, true);
        UINT32 chh = 16 * scale_;
        present_rect(0, row * chh, width_, chh);
    };

    redraw();
    while (true) {
        EFI_KEY_DATA kd{};
        if (!poll_key(kd)) {
            efi_stall(2000);
            continue;
        }
        UINT16 sc = kd.Key.ScanCode;
        CHAR16 ch = kd.Key.UnicodeChar;
        bool ctrl = (kd.KeyState.KeyShiftState & EFI_SHIFT_STATE_VALID) != 0 &&
                    ((kd.KeyState.KeyShiftState & (EFI_LEFT_CONTROL_PRESSED | EFI_RIGHT_CONTROL_PRESSED)) != 0);

        if (sc == 0x17 || ch == 0x1B) {
            return false;
        }
        if (ch == u'\r' || ch == u'\n') {
            copy_str(entry.options, buf, sizeof(entry.options));
            return true;
        }
        if (sc == 0x04 && cursor > 0) {
            --cursor;
        } else if (sc == 0x03 && cursor < len) {
            ++cursor;
        } else if (sc == 0x05) {
            cursor = 0;
        } else if (sc == 0x06) {
            cursor = len;
        } else if (sc == 0x08 && cursor < len) {
            fast_memmove(buf + cursor, buf + cursor + 1, len - cursor);
            --len;
        } else if (ch == 0x08 && cursor > 0) {
            fast_memmove(buf + cursor - 1, buf + cursor, len - cursor + 1);
            --cursor;
            --len;
        } else if (ctrl && (ch == 0x0B || ch == u'k' || ch == u'K')) {
            buf[cursor] = 0;
            len = cursor;
        } else if (ctrl && (ch == 0x17 || ch == u'w' || ch == u'W')) {
            while (cursor > 0 && buf[cursor - 1] == ' ') {
                fast_memmove(buf + cursor - 1, buf + cursor, len - cursor + 1);
                --cursor;
                --len;
            }
            while (cursor > 0 && buf[cursor - 1] != ' ') {
                fast_memmove(buf + cursor - 1, buf + cursor, len - cursor + 1);
                --cursor;
                --len;
            }
        } else if (ch >= 0x20 && ch <= 0x7E && len + 1 < sizeof(buf)) {
            fast_memmove(buf + cursor + 1, buf + cursor, len - cursor + 1);
            buf[cursor++] = static_cast<char>(ch);
            ++len;
        }
        redraw();
    }
}

void GopConsole::show_help() {
    clear_screen();
    static const char* const lines[] = {
        "CatBoot Keyboard Shortcuts",
        "",
        "Up / Down / j / k   Move selection",
        "Enter               Boot selected entry",
        "1..9                Boot entry by index",
        "l / w / a / s       Boot Linux / Windows / macOS / EFI Shell",
        "d                   Set selected entry as default",
        "e                   Edit kernel / loader options",
        "t / T / + / -       Decrease / increase timeout",
        "f                   Reboot into firmware setup",
        "Shift+B / Shift+O   Reboot / Shutdown",
        "r / R               Toggle display scale",
        "p                   Print system diagnostics",
        "h / ? / F1          Show this help",
        "",
        "Press any key to return"
    };
    UINT32 count = sizeof(lines) / sizeof(lines[0]);
    UINT32 start = (rows_ > count) ? ((rows_ - count) / 2) : 0;
    for (UINT32 i = 0; i < count && start + i < rows_; ++i) {
        draw_centered_row(start + i, lines[i], i == 0);
    }
    present_all();
    EFI_KEY_DATA kd{};
    while (!poll_key(kd)) {
        efi_stall(2000);
    }
}

void GopConsole::show_status(const PodVector<BootEntry>& entries, UINTN selected, const CpuTimer& timer, bool secure_boot) {
    clear_screen();
    char line1[128] = "CPU: ";
    append_str(line1, timer.features().brand[0] ? timer.features().brand : timer.features().vendor, sizeof(line1));

    char line2[128] = "SIMD: SSE2=";
    append_str(line2, timer.features().has_sse2 ? "1" : "0", sizeof(line2));
    append_str(line2, " SSE4.2=", sizeof(line2));
    append_str(line2, timer.features().has_sse42 ? "1" : "0", sizeof(line2));
    append_str(line2, " AVX2=", sizeof(line2));
    append_str(line2, timer.features().has_avx2 ? "1" : "0", sizeof(line2));
    append_str(line2, " ERMS=", sizeof(line2));
    append_str(line2, timer.features().has_erms ? "1" : "0", sizeof(line2));

    char line3[128] = "GOP: ";
    char num[32];
    asm_format_i64_ascii(width_, num, sizeof(num));
    append_str(line3, num, sizeof(line3));
    append_str(line3, "x", sizeof(line3));
    asm_format_i64_ascii(height_, num, sizeof(num));
    append_str(line3, num, sizeof(line3));
    append_str(line3, " scale=", sizeof(line3));
    asm_format_i64_ascii(scale_, num, sizeof(num));
    append_str(line3, num, sizeof(line3));
    append_str(line3, "x SecureBoot=", sizeof(line3));
    append_str(line3, secure_boot ? "ON" : "OFF", sizeof(line3));

    char line4[128] = "Entries: ";
    asm_format_i64_ascii(static_cast<INT64>(entries.size()), num, sizeof(num));
    append_str(line4, num, sizeof(num));
    append_str(line4, " | Selected: ", sizeof(line4));
    if (selected < entries.size()) append_str(line4, entries[selected].id, sizeof(line4));

    char line5[128] = "Loader Path: ";
    if (selected < entries.size()) {
        CHAR8 pa[96];
        asm_utf16_to_ascii(entries[selected].loader_path, pa, sizeof(pa));
        append_str(line5, pa, sizeof(pa));
    }

    char line6[128] = "Init Time: ";
    asm_format_i64_ascii(static_cast<INT64>(timer.elapsed_us() / 1000), num, sizeof(num));
    append_str(line6, num, sizeof(line6));
    append_str(line6, " ms", sizeof(line6));

    const char* rows_txt[] = {
        "CatBoot System Diagnostics",
        "",
        line1,
        line2,
        line3,
        line4,
        line5,
        line6,
        "",
        "Press any key to return"
    };
    UINT32 count = sizeof(rows_txt) / sizeof(rows_txt[0]);
    UINT32 start = (rows_ > count) ? ((rows_ - count) / 2) : 0;
    for (UINT32 i = 0; i < count && start + i < rows_; ++i) {
        draw_centered_row(start + i, rows_txt[i], i == 0);
    }
    present_all();
    EFI_KEY_DATA kd{};
    while (!poll_key(kd)) {
        efi_stall(2000);
    }
}

MenuAction GopConsole::run_menu(
    PodVector<BootEntry>& entries,
    ScannerConfig& config,
    const CpuTimer& timer,
    bool secure_boot,
    UINTN& selected_index
) {
    if (entries.empty()) return MenuAction::None;
    if (selected_index >= entries.size()) selected_index = 0;

    INT32 timeout_rem = config.timeout_sec;
    bool counting = (timeout_rem > 0);
    UINT64 last_sec_us = timer.now_us();

    UINT32 top_row = 0;
    UINTN visible = 0;
    UINTN box_cols = 0;
    UINTN scroll_top = 0;

    auto adjust_scroll = [&]() -> bool {
        UINTN old_scroll = scroll_top;
        compute_menu_layout(entries, scroll_top, top_row, visible, box_cols);
        if (visible == 0) visible = 1;
        if (selected_index < scroll_top) scroll_top = selected_index;
        if (selected_index >= scroll_top + visible) {
            scroll_top = selected_index - visible + 1;
        }
        return scroll_top != old_scroll;
    };

    char status_line[128]{};
    auto update_countdown_msg = [&]() {
        if (counting) {
            copy_str(status_line, "Boot in ", sizeof(status_line));
            char num[16];
            asm_format_i64_ascii(timeout_rem, num, sizeof(num));
            append_str(status_line, num, sizeof(status_line));
            append_str(status_line, " s.", sizeof(status_line));
        } else {
            status_line[0] = 0;
        }
    };

    adjust_scroll();
    update_countdown_msg();
    render_menu(entries, selected_index, scroll_top, status_line);

    auto update_selection_fast = [&](UINTN old_idx, UINTN new_idx) {
        if (adjust_scroll()) {
            render_menu(entries, new_idx, scroll_top, status_line);
            return;
        }
        compute_menu_layout(entries, scroll_top, top_row, visible, box_cols);
        UINT32 cw = 8 * scale_;
        UINT32 ch = 16 * scale_;
        UINT32 start_col = (cols_ > box_cols) ? ((cols_ - static_cast<UINT32>(box_cols)) / 2) : 0;
        UINT32 rx = start_col * cw;
        UINT32 rw = static_cast<UINT32>(box_cols) * cw;

        if (old_idx >= scroll_top && old_idx < scroll_top + visible) {
            UINT32 r = top_row + static_cast<UINT32>(old_idx - scroll_top);
            draw_entry_row(entries, old_idx, r, box_cols, false);
            present_rect(rx, r * ch, rw, ch);
        }
        if (new_idx >= scroll_top && new_idx < scroll_top + visible) {
            UINT32 r = top_row + static_cast<UINT32>(new_idx - scroll_top);
            draw_entry_row(entries, new_idx, r, box_cols, true);
            present_rect(rx, r * ch, rw, ch);
        }
        if (rows_ >= 8 && new_idx < entries.size()) {
            char action_line[192];
            format_entry_action(entries[new_idx], action_line, sizeof(action_line));
            UINT32 action_row = rows_ - 5;
            draw_centered_row(action_row, action_line, false);
            present_rect(0, action_row * ch, width_, ch);
        }
    };

    UINT32 status_row = (rows_ >= 8) ? (rows_ - 6) : ((rows_ >= 3) ? (rows_ - 2) : (rows_ - 1));

    while (true) {
        if (counting) {
            UINT64 now = timer.now_us();
            if (now - last_sec_us >= 1000000ULL) {
                last_sec_us += 1000000ULL;
                --timeout_rem;
                if (timeout_rem <= 0) {
                    const auto& sel = entries[selected_index];
                    if (sel.kind == EntryKind::FwSetup) return MenuAction::FwSetup;
                    if (sel.kind == EntryKind::Reboot) return MenuAction::Reboot;
                    if (sel.kind == EntryKind::Shutdown) return MenuAction::Shutdown;
                    return MenuAction::BootSelected;
                }
                update_countdown_msg();
                draw_centered_row(status_row, status_line, false);
                UINT32 ch = 16 * scale_;
                present_rect(0, status_row * ch, width_, ch);
            }
        }

        EFI_KEY_DATA kd{};
        if (!poll_key(kd)) {
            efi_stall(1000);
            continue;
        }

        if (counting) {
            counting = false;
            status_line[0] = 0;
            clear_row(status_row);
            UINT32 ch = 16 * scale_;
            present_rect(0, status_row * ch, width_, ch);
        }

        UINT16 sc = kd.Key.ScanCode;
        CHAR16 ch = kd.Key.UnicodeChar;
        bool shift = (kd.KeyState.KeyShiftState & EFI_SHIFT_STATE_VALID) != 0 &&
                     ((kd.KeyState.KeyShiftState & (EFI_LEFT_SHIFT_PRESSED | EFI_RIGHT_SHIFT_PRESSED)) != 0);

        if (sc == 0x01 || ch == u'k' || ch == u'K') {
            UINTN old_idx = selected_index;
            if (selected_index > 0) --selected_index;
            else selected_index = entries.size() - 1;
            update_selection_fast(old_idx, selected_index);
        } else if (sc == 0x02 || ch == u'j' || ch == u'J') {
            UINTN old_idx = selected_index;
            if (selected_index + 1 < entries.size()) ++selected_index;
            else selected_index = 0;
            update_selection_fast(old_idx, selected_index);
        } else if (ch == u'\r' || ch == u'\n') {
            const auto& sel = entries[selected_index];
            if (sel.kind == EntryKind::FwSetup) return MenuAction::FwSetup;
            if (sel.kind == EntryKind::Reboot) return MenuAction::Reboot;
            if (sel.kind == EntryKind::Shutdown) return MenuAction::Shutdown;
            return MenuAction::BootSelected;
        } else if (ch >= u'1' && ch <= u'9') {
            UINTN target = static_cast<UINTN>(ch - u'1');
            if (target < entries.size()) {
                selected_index = target;
                const auto& sel = entries[selected_index];
                if (sel.kind == EntryKind::FwSetup) return MenuAction::FwSetup;
                if (sel.kind == EntryKind::Reboot) return MenuAction::Reboot;
                if (sel.kind == EntryKind::Shutdown) return MenuAction::Shutdown;
                return MenuAction::BootSelected;
            }
        } else if (ch == u'l' || ch == u'w' || ch == u'a' || ch == u's') {
            EntryKind target_kind = EntryKind::Linux;
            if (ch == u'w') target_kind = EntryKind::Windows;
            else if (ch == u'a') target_kind = EntryKind::MacOs;
            else if (ch == u's') target_kind = EntryKind::Shell;
            for (UINTN i = 0; i < entries.size(); ++i) {
                if (entries[i].kind == target_kind) {
                    selected_index = i;
                    return MenuAction::BootSelected;
                }
            }
        } else if (ch == u'd' || ch == u'D') {
            NvramManager::write_default_entry(entries[selected_index].id);
            copy_str(status_line, "Default set: ", sizeof(status_line));
            append_str(status_line, entries[selected_index].title, sizeof(status_line));
            draw_centered_row(status_row, status_line, false);
            UINT32 chh = 16 * scale_;
            present_rect(0, status_row * chh, width_, chh);
        } else if (ch == u't' || ch == u'-' || ch == u'T' || ch == u'+') {
            if (ch == u't' || ch == u'-') {
                if (config.timeout_sec > 0) --config.timeout_sec;
            } else {
                if (config.timeout_sec < 0) config.timeout_sec = 0;
                if (config.timeout_sec < 300) ++config.timeout_sec;
            }
            NvramManager::write_timeout_seconds(config.timeout_sec);
            copy_str(status_line, "Timeout: ", sizeof(status_line));
            char num[16];
            asm_format_i64_ascii(config.timeout_sec, num, sizeof(num));
            append_str(status_line, num, sizeof(status_line));
            append_str(status_line, " s.", sizeof(status_line));
            draw_centered_row(status_row, status_line, false);
            UINT32 chh = 16 * scale_;
            present_rect(0, status_row * chh, width_, chh);
        } else if (ch == u'e' || ch == u'E') {
            if (config.editor_enabled) {
                if (run_cmdline_editor(entries[selected_index])) {
                    return MenuAction::BootSelected;
                }
                render_menu(entries, selected_index, scroll_top, "");
            }
        } else if (ch == u'f' || ch == u'F') {
            if (NvramManager::supports_firmware_setup()) return MenuAction::FwSetup;
        } else if (ch == u'B' || (shift && ch == u'b')) {
            return MenuAction::Reboot;
        } else if (ch == u'O' || (shift && ch == u'o')) {
            return MenuAction::Shutdown;
        } else if (ch == u'r' || ch == u'R') {
            cycle_scale();
            adjust_scroll();
            render_menu(entries, selected_index, scroll_top, "");
        } else if (ch == u'p' || ch == u'P') {
            show_status(entries, selected_index, timer, secure_boot);
            render_menu(entries, selected_index, scroll_top, "");
        } else if (ch == u'h' || ch == u'?' || sc == 0x0B) {
            show_help();
            render_menu(entries, selected_index, scroll_top, "");
        }
    }
}
