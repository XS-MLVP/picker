#pragma once

#include "type.hpp"
#include <filesystem>
#include <map>
#include <iosfwd>
#include <string>
#include <vector>

namespace picker::build {

namespace fs = std::filesystem;
using Words  = std::vector<std::string>;
struct Options : std::map<std::string, std::string> {
    std::string get(const std::string &key, const std::string &fallback = {}) const;
    bool enabled(const std::string &key) const;
    Words positional; // Arguments following --, kept as individual shell words.
};

// $ escaping in a Ninja value, a Ninja path token and a shell argument are distinct.
std::string value(const std::string &text);
std::string path_token(const fs::path &path);
std::string shell_arg(const std::string &word);
std::string arguments(const Words &words);
Words split_flags(const std::string &text);
std::string read(const fs::path &path);
bool write_changed(const fs::path &path, const std::string &text);
void dependencies(const fs::path &file, const fs::path &target, const Words &inputs);
std::string output(const Words &command);
std::string env(const char *name, const std::string &fallback = {});
std::string picker_executable();
unsigned cpu_count();
fs::path executable(const std::string &name);
Words sdk_files(const fs::path &root, const fs::path &dest, std::ostream &graph, Words &dirs);

// Keep the export-time settings at the head of the single generated manifest.
void manifest(const std::string &settings, const std::string &inputs, const fs::path &directory = ".");
std::string settings_prefix();
void export_dut(const export_opts &opts, const std::string &trace, bool aggregates);
void export_probe(const export_opts &opts, size_t shards);
void export_uvm(const fs::path &directory, const std::string &package, const std::string &rtl,
                const Words &transactions);
int inputs(const Words &args);
void dut_inputs(const Options &options);
void read_ports(const Options &options);
void probe_inputs(const Options &options);
void uvm_inputs(const Options &options);
void rtl_deps(const Options &options);
void archive_deps(const Options &options);
void check_verilator(const Options &options);
struct RtlInputs {
    Words includes, defines, libraries, runtime_objects, sources, headers;
    std::string vendor_lib;
};
RtlInputs rtl_inputs(const Options &opts);
void append_probe(std::ostream &graph, const fs::path &dir, const fs::path &header, const Words &sources,
                  const std::string &link_rule, const std::string &link_deps, const Options &opts);

// The same parser serves `picker export HEADER` and the exported DUT build.
size_t generate_offsets(export_opts opts, const fs::path &database, const fs::path &ports = {});
} // namespace picker::build
