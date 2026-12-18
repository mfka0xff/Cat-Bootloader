#pragma once

#include <string>
#include <vector>

class CliShell {
public:
    explicit CliShell(std::string exe_dir);
    void print_banner() const;
    void print_help() const;
    int run_interactive();
    int run_command(const std::vector<std::string>& args);

private:
    std::string exe_dir_;
    std::string resolve_default_efi_path() const;
    int cmd_status() const;
    int cmd_list() const;
    int cmd_scan() const;
    int cmd_install(const std::vector<std::string>& args) const;
    int cmd_uninstall(const std::vector<std::string>& args) const;
    int cmd_order(const std::vector<std::string>& args) const;
    int cmd_promote(const std::vector<std::string>& args) const;
    int cmd_bootnext(const std::vector<std::string>& args) const;
    int cmd_delete(const std::vector<std::string>& args) const;
};
