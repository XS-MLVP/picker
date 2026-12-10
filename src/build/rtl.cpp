#include "ninja.hpp"
#include <algorithm>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>

namespace picker::build {

// V<top>.mk and V<top>_classes.mk are Verilator's own build inputs on both
// 5.020 and current releases. Read their literal assignments, never evaluate Make.
static std::map<std::string, std::string> assignments(const fs::path &file)
{
    std::ifstream in(file);
    if (!in) throw std::runtime_error("Missing Verilator output: " + file.string());
    std::map<std::string, std::string> vars;
    std::string line, record;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\\') {
            record += line.substr(0, line.size() - 1) + ' ';
            continue;
        }
        record += line;
        auto eq   = record.find('=');
        auto name = record.substr(0, record.find_first_of(" \t=+"));
        if (eq != record.npos && !name.empty() && name[0] != '#') {
            auto first = record.find_first_not_of(" \t", eq + 1);
            vars[name] = first == record.npos ? "" : record.substr(first);
        }
        record.clear();
    }
    return vars;
}

static Words sorted_files(const fs::path &dir)
{
    Words files;
    for (const auto &entry : fs::directory_iterator(dir))
        if (entry.is_regular_file()) files.push_back(entry.path().string());
    std::sort(files.begin(), files.end());
    return files;
}

RtlInputs rtl_inputs(const Options &o)
{
    RtlInputs data;
    const auto &sim = o.at("sim"), &top = o.at("top");
    if (sim == "verilator") {
        const fs::path dir = o.get("model_dir", "build/DPI" + top);
        const auto prefix  = "V" + top;
        const auto mk      = assignments(dir / (prefix + ".mk"));
        const auto classes = assignments(dir / (prefix + "_classes.mk"));
        const auto &root   = mk.at("VERILATOR_ROOT");
        data.includes      = {root + "/include", root + "/include/vltstd", dir.string()};
        for (auto key : {"VM_COVERAGE", "VM_SC", "VM_TIMING", "VM_TRACE", "VM_TRACE_FST", "VM_TRACE_VCD",
                         "VM_TRACE_SAIF", "VM_VPI"}) {
            auto it = classes.find(key);
            if (it != classes.end()) data.defines.push_back(std::string(key) + '=' + it->second);
        }
        for (auto group : {"VM_GLOBAL_FAST", "VM_GLOBAL_SLOW"})
            for (const auto &unit : split_flags(classes.at(group)))
                data.runtime_objects.push_back((dir / (unit + ".o")).string());
        data.libraries = split_flags(mk.at("VM_USER_LDLIBS"));
        data.libraries.push_back("-pthread");
#ifdef __linux__
        data.libraries.push_back("-latomic");
#endif
        if (classes.at("VM_TRACE_FST") == "1"
            && read(root + "/include/verilated.mk").find("-llz4") != std::string::npos)
            data.libraries.push_back("-llz4");
    } else if (sim == "gsim") {
        data.includes = {"build/_SRC"};
        for (const auto &f : sorted_files("build/_SRC")) {
            auto ext = fs::path(f).extension();
            if (ext == ".cpp") data.sources.push_back(f);
            if (ext == ".h" || ext == ".hpp") data.headers.push_back(f);
        }
    } else {
        auto home     = env(sim == "vcs" ? "VCS_HOME" : "UVS_HOME", o.get("vendor_home"));
        data.includes = {home + "/include", "build"};
        if (sim == "vcs") {
            data.vendor_lib = home + "/linux64/lib";
            data.includes.push_back(data.vendor_lib);
        }
    }
    return data;
}

void check_verilator(const Options &o)
{
    if (fs::current_path().string().find_first_of(" \t\r\n") != std::string::npos)
        throw std::runtime_error("Verilator project and build paths must not contain whitespace");
    auto version = output({o.at("tool"), "--version"});
    std::smatch m;
    const int minor = o.enabled("aggregates") ? 48 : 20;
    if (!std::regex_search(version, m, std::regex(R"(Verilator\s+(\d+)\.(\d+))"))
        || std::pair(std::stoi(m[1]), std::stoi(m[2])) < std::pair(5, minor))
        throw std::runtime_error("Exported ports require Verilator 5.0" + std::to_string(minor) + " or newer (found "
                                 + version + ")");
    write_changed("build/verilator.version", version + '\n');
}

// Verilator already reports the RTL inputs and the exact generated files.
// Track missing byproducts as well as edited RTL includes, including on retry.
void rtl_deps(const Options &o)
{
    const auto &sim = o.at("sim"), &top = o.at("top"), &target = o.at("target");
    Words deps;
    if (sim == "verilator") {
        const auto dir = fs::path("build/DPI" + top);
        const auto ver = dir / ("V" + top + "__ver.d");
        auto text      = read(ver);
        auto sep       = text.find(" :");
        if (sep == text.npos) throw std::runtime_error("Invalid Verilator dependencies: " + ver.string());
        deps           = split_flags(text.substr(sep + 2));
        auto generated = split_flags(text.substr(0, sep));
        std::set<fs::path> current;
        for (const auto &f : generated) {
            auto p = fs::absolute(f).lexically_normal();
            current.insert(p);
            auto local = p.lexically_relative(fs::current_path());
            if (local != target && local != o.at("root") && local != o.at("dpi")) deps.push_back(local.string());
        }
        // A disabled trace option can leave trace sources from the previous translation.
        for (const auto &f : sorted_files(dir)) {
            const auto p = fs::path(f);
            if (p.filename().string().starts_with("V" + top + "__Trace") && p.extension() == ".cpp"
                && !current.count(fs::absolute(p)))
                fs::remove(p);
        }
    } else if (sim == "gsim") {
        for (const auto &file : sorted_files("build/_SRC"))
            if (file != target) deps.push_back(file);
    } else {
        std::set<fs::path> dirs;
        std::istringstream input(read("filelist.f"));
        std::string line;
        auto entries = o.positional;
        while (std::getline(input, line)) entries.push_back(line);
        for (auto line : entries) {
            if (line.empty()) continue;
            if (line.front() == '"' && line.back() == '"') line = line.substr(1, line.size() - 2);
            if (fs::is_regular_file(line)) {
                deps.push_back(line);
                dirs.insert(fs::path(line).parent_path());
            } else if (line.starts_with("+incdir+")) {
                std::istringstream inc(line.substr(8));
                while (std::getline(inc, line, '+')) dirs.insert(line);
            } else if (line.starts_with("-I"))
                dirs.insert(line.substr(2));
        }
        for (const auto &dir : dirs)
            if (fs::is_directory(dir)) {
                for (const auto &f : sorted_files(dir))
                    if (f.ends_with(".vh") || f.ends_with(".svh")) deps.push_back(f);
            }
        const fs::path sidecar = target + (sim == "vcs" ? ".daidir" : ".db");
        if (fs::is_directory(sidecar))
            for (const auto &f : fs::recursive_directory_iterator(sidecar))
                if (f.is_regular_file()) deps.push_back(f.path().string());
    }
    dependencies("build/rtl.d", target, deps);
}

void archive_deps(const Options &o)
{
    fs::path dir = "build/DPI" + o.at("top");
    Words deps;
    for (const auto &f : sorted_files(dir)) {
        if (!f.ends_with(".d") || f.ends_with("__ver.d")) continue;
        std::string text = read(f);
        size_t pos       = 0;
        while ((pos = text.find("\\\n", pos)) != text.npos) text.replace(pos, 2, " ");
        auto colon = text.find(':');
        if (colon == text.npos) continue;
        for (const auto &name : split_flags(text.substr(colon + 1, text.find('\n') - colon - 1))) {
            auto p = (dir / name).lexically_normal();
            if (fs::is_regular_file(p)) deps.push_back(p.string());
        }
    }
    dependencies("build/archive.d", o.at("target"), deps);
}
} // namespace picker::build
