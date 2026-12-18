#include "cli_shell.hpp"
#include "efi_var_platform.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <sstream>

namespace {

std::vector<std::string> tokenize(const std::string& line) {
    std::vector<std::string> out;
    std::string cur;
    bool in_quote = false;
    for (char c : line) {
        if (c == '"') {
            in_quote = !in_quote;
        } else if (!in_quote && std::isspace(static_cast<unsigned char>(c))) {
            if (!cur.empty()) {
                out.push_back(cur);
                cur.clear();
            }
        } else {
            cur.push_back(c);
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

bool parse_hex_id(const std::string& s, uint16_t& out) {
    std::string t = s;
    if (t.size() >= 4 && (t.compare(0, 4, "Boot") == 0 || t.compare(0, 4, "boot") == 0)) {
        t = t.substr(4);
    }
    if (t.empty() || t.size() > 4) return false;
    for (char c : t) {
        if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
    }
    out = static_cast<uint16_t>(std::strtoul(t.c_str(), nullptr, 16));
    return true;
}

std::string fmt_id(uint16_t id) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "Boot%04X", static_cast<unsigned>(id));
    return buf;
}

std::string path_to_u8(const std::filesystem::path& p) {
    auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

std::filesystem::path path_from_u8(const std::string& s) {
    return std::filesystem::path(std::u8string_view(reinterpret_cast<const char8_t*>(s.data()), s.size()));
}

}

CliShell::CliShell(std::string exe_dir) : exe_dir_(std::move(exe_dir)) {}

void CliShell::print_banner() const {
    std::cout <<
R"(  /\_/\
 ( o.o )  Cat-Bootloader Helper
  > ^ <   UEFI NVRAM & ESP Management Shell

Type 'help' to see available commands.
)";
}

void CliShell::print_help() const {
    std::cout <<
R"(Commands:
  help                               Show this command list
  status                             Show UEFI, Secure Boot, and CatBoot NVRAM status
  list                               List all UEFI NVRAM Boot#### entries and BootOrder
  scan                               Scan disks for GPT EFI System Partitions (ESP)
  install [--first] [--fallback] [--efi <path>] [--esp <index>]
                                     Copy catbootx64.efi to ESP and add NVRAM entry
  uninstall [--remove-files]         Remove CatBoot NVRAM entry (and optionally ESP files)
  order <id1,id2,...>                Set full NVRAM BootOrder (e.g. order 0002,0000,0001)
  promote <id>                       Move an existing Boot#### entry to first in BootOrder
  bootnext <id>                      Set one-shot BootNext for the next reboot
  delete <id>                        Delete a Boot#### entry from NVRAM
  clear                              Clear terminal screen
  exit                               Exit Cat-Bootloader Helper
)";
}

std::string CliShell::resolve_default_efi_path() const {
    std::filesystem::path p1 = path_from_u8(exe_dir_) / "catbootx64.efi";
    if (std::filesystem::exists(p1)) return path_to_u8(p1);
    std::filesystem::path p2 = std::filesystem::current_path() / "catbootx64.efi";
    if (std::filesystem::exists(p2)) return path_to_u8(p2);
    std::filesystem::path p3 = std::filesystem::current_path() / "build" / "catbootx64.efi";
    if (std::filesystem::exists(p3)) return path_to_u8(p3);
    return path_to_u8(p1);
}

int CliShell::cmd_status() const {
    SystemEfiStatus st;
    std::string err;
    if (!platform_read_status(st, err)) {
        std::cout << "[ERROR] " << err << "\n";
        return 1;
    }
    bool cat_found = false;
    for (const auto& e : st.entries) {
        if (e.is_catboot) cat_found = true;
    }
    std::cout << "UEFI Mode       : " << (st.is_uefi ? "Yes" : "No") << "\n";
    std::cout << "Admin / Root    : " << (st.has_privilege ? "Yes" : "No") << "\n";
    std::cout << "Secure Boot     : " << (st.secure_boot ? "Enabled" : "Disabled") << "\n";
    std::cout << "CatBoot NVRAM   : " << (cat_found ? "Registered" : "Not registered") << "\n";
    if (st.has_boot_current) std::cout << "BootCurrent     : " << fmt_id(st.boot_current) << "\n";
    if (st.has_boot_next) std::cout << "BootNext        : " << fmt_id(st.boot_next) << "\n";
    std::cout << "BootOrder       : ";
    for (size_t i = 0; i < st.boot_order.size(); ++i) {
        if (i > 0) std::cout << ", ";
        std::cout << fmt_id(st.boot_order[i]);
    }
    if (st.boot_order.empty()) std::cout << "(empty)";
    std::cout << "\n";
    return 0;
}

int CliShell::cmd_list() const {
    SystemEfiStatus st;
    std::string err;
    if (!platform_read_status(st, err)) {
        std::cout << "[ERROR] " << err << "\n";
        return 1;
    }
    if (st.entries.empty()) {
        std::cout << "No Boot#### entries found.\n";
        return 0;
    }
    for (const auto& e : st.entries) {
        std::cout << fmt_id(e.id);
        if (st.has_boot_current && st.boot_current == e.id) std::cout << "*";
        else std::cout << " ";
        std::cout << " [" << (e.active ? "Active" : "Inactive") << "] "
                  << e.label;
        if (!e.path.empty()) std::cout << " -> " << e.path;
        if (e.is_catboot) std::cout << "  <CatBoot>";
        std::cout << "\n";
    }
    return 0;
}

int CliShell::cmd_scan() const {
    std::vector<EspVolumeInfo> esps;
    std::string err;
    if (!platform_find_esps(esps, err)) {
        std::cout << "[ERROR] " << err << "\n";
        return 1;
    }
    for (size_t i = 0; i < esps.size(); ++i) {
        std::cout << "[" << i << "] " << esps[i].device_desc
                  << " | start_lba=" << esps[i].start_lba
                  << " | size_lba=" << esps[i].size_lba << "\n";
    }
    return 0;
}

int CliShell::cmd_install(const std::vector<std::string>& args) const {
    bool put_first = false;
    bool fallback = false;
    std::string efi_path = resolve_default_efi_path();
    size_t esp_idx = 0;

    for (size_t i = 1; i < args.size(); ++i) {
        if (args[i] == "--first") put_first = true;
        else if (args[i] == "--fallback") fallback = true;
        else if (args[i] == "--efi" && i + 1 < args.size()) efi_path = args[++i];
        else if (args[i] == "--esp" && i + 1 < args.size()) esp_idx = static_cast<size_t>(std::strtoul(args[++i].c_str(), nullptr, 10));
    }

    std::vector<EspVolumeInfo> esps;
    std::string err;
    if (!platform_find_esps(esps, err)) {
        std::cout << "[ERROR] " << err << "\n";
        return 1;
    }
    if (esp_idx >= esps.size()) {
        std::cout << "[ERROR] Invalid ESP index " << esp_idx << ".\n";
        return 1;
    }

    std::string msg;
    if (!platform_install_catboot(efi_path, esps[esp_idx], put_first, fallback, msg, err)) {
        std::cout << "[ERROR] " << err << "\n";
        return 1;
    }
    std::cout << "[OK] " << msg << "\n";
    return 0;
}

int CliShell::cmd_uninstall(const std::vector<std::string>& args) const {
    bool remove_files = false;
    for (size_t i = 1; i < args.size(); ++i) {
        if (args[i] == "--remove-files") remove_files = true;
    }
    std::vector<EspVolumeInfo> esps;
    std::string err;
    if (remove_files) {
        platform_find_esps(esps, err);
    }
    std::string msg;
    if (!platform_uninstall_catboot(remove_files, esps, msg, err)) {
        std::cout << "[ERROR] " << err << "\n";
        return 1;
    }
    std::cout << "[OK] " << msg << "\n";
    return 0;
}

int CliShell::cmd_order(const std::vector<std::string>& args) const {
    if (args.size() < 2) {
        std::cout << "Usage: order <id1,id2,...>\n";
        return 1;
    }
    std::vector<uint16_t> order;
    std::stringstream ss(args[1]);
    std::string item;
    while (std::getline(ss, item, ',')) {
        uint16_t id = 0;
        if (!parse_hex_id(item, id)) {
            std::cout << "[ERROR] Invalid boot ID: " << item << "\n";
            return 1;
        }
        order.push_back(id);
    }
    std::string err;
    if (!platform_set_boot_order(order, err)) {
        std::cout << "[ERROR] " << err << "\n";
        return 1;
    }
    std::cout << "[OK] BootOrder updated.\n";
    return 0;
}

int CliShell::cmd_promote(const std::vector<std::string>& args) const {
    if (args.size() < 2) {
        std::cout << "Usage: promote <id>\n";
        return 1;
    }
    uint16_t id = 0;
    if (!parse_hex_id(args[1], id)) {
        std::cout << "[ERROR] Invalid boot ID.\n";
        return 1;
    }
    SystemEfiStatus st;
    std::string err;
    if (!platform_read_status(st, err)) {
        std::cout << "[ERROR] " << err << "\n";
        return 1;
    }
    std::vector<uint16_t> next;
    next.push_back(id);
    for (uint16_t x : st.boot_order) {
        if (x != id) next.push_back(x);
    }
    if (!platform_set_boot_order(next, err)) {
        std::cout << "[ERROR] " << err << "\n";
        return 1;
    }
    std::cout << "[OK] Promoted " << fmt_id(id) << " to first in BootOrder.\n";
    return 0;
}

int CliShell::cmd_bootnext(const std::vector<std::string>& args) const {
    if (args.size() < 2) {
        std::cout << "Usage: bootnext <id>\n";
        return 1;
    }
    uint16_t id = 0;
    if (!parse_hex_id(args[1], id)) {
        std::cout << "[ERROR] Invalid boot ID.\n";
        return 1;
    }
    std::string err;
    if (!platform_set_boot_next(id, err)) {
        std::cout << "[ERROR] " << err << "\n";
        return 1;
    }
    std::cout << "[OK] BootNext set to " << fmt_id(id) << ".\n";
    return 0;
}

int CliShell::cmd_delete(const std::vector<std::string>& args) const {
    if (args.size() < 2) {
        std::cout << "Usage: delete <id>\n";
        return 1;
    }
    uint16_t id = 0;
    if (!parse_hex_id(args[1], id)) {
        std::cout << "[ERROR] Invalid boot ID.\n";
        return 1;
    }
    std::string err;
    if (!platform_delete_boot_entry(id, err)) {
        std::cout << "[ERROR] " << err << "\n";
        return 1;
    }
    std::cout << "[OK] Deleted " << fmt_id(id) << ".\n";
    return 0;
}

int CliShell::run_command(const std::vector<std::string>& args) {
    if (args.empty()) return 0;
    const std::string& cmd = args[0];
    if (cmd == "help" || cmd == "?") {
        print_help();
        return 0;
    }
    if (cmd == "status") return cmd_status();
    if (cmd == "list") return cmd_list();
    if (cmd == "scan") return cmd_scan();
    if (cmd == "install") return cmd_install(args);
    if (cmd == "uninstall") return cmd_uninstall(args);
    if (cmd == "order") return cmd_order(args);
    if (cmd == "promote") return cmd_promote(args);
    if (cmd == "bootnext") return cmd_bootnext(args);
    if (cmd == "delete") return cmd_delete(args);
    if (cmd == "clear") {
#ifdef _WIN32
        std::system("cls");
#else
        std::cout << "\033[2J\033[H" << std::flush;
#endif
        return 0;
    }
    if (cmd == "exit" || cmd == "quit") return -1;
    std::cout << "Unknown command: " << cmd << ". Type 'help'.\n";
    return 1;
}

int CliShell::run_interactive() {
    print_banner();
    std::string line;
    while (true) {
        std::cout << "catboot> " << std::flush;
        if (!std::getline(std::cin, line)) break;
        auto args = tokenize(line);
        if (args.empty()) continue;
        int rc = run_command(args);
        if (rc == -1) break;
    }
    return 0;
}
