#include "ninja.hpp"
#include "picker.hpp"
#include "codegen/pack_path_guard.hpp"
#include <fstream>
#include <sstream>

namespace picker::build {

static std::string uvm_graph(const fs::path &dir, const std::string &rtl, const Words &transactions)
{
    std::ostringstream out;
    out << "include uvm.ninja\nbuild $builddir/vlogan.stamp: vlogan $uvm/src/uvm_pkg.sv $uvmc/src/connect/sv/uvmc_pkg.sv ";
    if (!rtl.empty()) out << path_token(rtl) << ' ';
    out << (fs::is_regular_file(dir / "example-uvm.sv") ? "example-uvm.sv" : "example.sv")
        << " | $pkg/xagent.sv $pkg/utils_pkg.sv";
    for (const auto &file : transactions) out << ' ' << path_token(file);
    out << " || $builddir/syscan.stamp\n";
    return out.str();
}

void export_uvm(const fs::path &dir, const std::string &pkg, const std::string &rtl, const Words &transactions)
{
    auto picker = picker_executable();
    std::ostringstream settings;
    settings << "ninja_required_version = 1.10\npkg = " << pkg
             << "\nbuilddir = $pkg/build\npicker = " << arguments({picker}) << "\npicker_file = " << value(picker)
             << "\nsdk_root = " << arguments({get_xcomm_location()}) << "\nrtl_arg = " << arguments({rtl})
             << "\ntransactions = " << arguments(transactions) << '\n';
    fs::remove(dir / pkg / "build/configured");
    manifest(settings.str(), uvm_graph(dir, rtl, transactions) + "build sdk-files: phony\n", dir);
}

void uvm_inputs(const Options &o)
{
    const fs::path pkg = o.at("pkg");
    if (!codegen::is_valid_package_name(pkg.string()) || fs::is_symlink(pkg))
        throw std::runtime_error("Invalid UVM package directory");
    auto required = [](const char *key) {
        auto v = env(key);
        if (v.empty()) throw std::runtime_error(std::string(key) + " is required to build the UVM example");
        return fs::absolute(v);
    };
    const fs::path sdk     = o.at("sdk");
    const fs::path include = env("XSP_COMM_INCLUDE", (sdk / "include").string());
    const auto python      = fs::path(env("XSP_PYTHON", (sdk / "python").string())) / "xspcomm";
    if (!fs::is_directory(python)) throw std::runtime_error("Python SDK directory not found: " + python.string());
    const std::map<std::string, fs::path> dirs = {
        {"vcs", required("VCS_HOME")},
        {"uvm", required("UVM_HOME")},
        {"uvmc", required("UVMC_HOME")},
        {"pli", required("VERDI_HOME") / "share/PLI/VCS/LINUX64"},
        {"tlm", env("XSP_COMM_TLM", (include.parent_path() / "share/xspcomm/tlm").string())}};
    std::ostringstream out;
    for (const auto &[name, path] : dirs) {
        out << name << " = " << value(path.string()) << '\n' << name << "_arg = " << arguments({path.string()}) << '\n';
    }
    out << "sdk_include = " << arguments({include.string()}) << '\n' << uvm_graph(".", o.at("rtl"), o.positional);
    Words watched;
    auto files = sdk_files(python, pkg / "xspcomm", out, watched);
    out << "build sdk-files: phony";
    for (const auto &file : files) out << ' ' << path_token(file);
    out << '\n';
    dependencies(pkg / "build/sdk.d", "build.ninja", watched);
    std::ofstream(pkg / "build/configured").close();
    manifest(settings_prefix(), out.str());
}
} // namespace picker::build
