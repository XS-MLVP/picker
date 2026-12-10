#include "ninja.hpp"
#include "codegen/mem_direct.hpp"
#include "config_database.hpp"
#include "parser/native_layout.hpp"
#include "parser/parser_map.hpp"
#include "parser/verilator_trace.hpp"
#include <fstream>
#include <regex>
#include <sstream>

namespace picker::build {

static size_t render_offsets(export_opts &opts, const fs::path &db, bool standalone)
{
    const auto &header = opts.file.at(0);
    auto declarations  = parser::GetReadVarDeclarations(opts.sim)(header);
    auto vars          = parser::GetProcessDeclarations(opts.sim)(declarations);
    if (vars.empty())
        throw std::runtime_error("No addressable variables were parsed from " + header + " ("
                                 + std::to_string(declarations.size()) + " declarations)");
    auto files = parser::verilator::findTraceFiles(header);
    parser::trace_parse_result trace;
    if (!files.empty()) {
        trace = parser::verilator::processTraceFiles(header, files, vars);
        if (trace.signals.empty())
            throw std::runtime_error("Trace files were found, but no usable signal mappings could be built for "
                                     + header + " (declarations=" + std::to_string(trace.decl_count)
                                     + ", values=" + std::to_string(trace.value_count)
                                     + ", matched slots=" + std::to_string(trace.matched_slot_count) + ")");
    }
    auto types = nlohmann::json::object();
    if (fs::exists(db)) {
        config::db::Database input(db.string());
        auto layouts =
            nlohmann::json{{"version", 1}, {"types", nlohmann::json::object()}, {"signals", nlohmann::json::object()}};
        input.each('t', [&](const auto &id, const auto &v) { layouts["types"][id] = config::decode(v); });
        input.each('c', [&](const auto &name, const auto &v) { layouts["signals"][name] = config::decode(v); });
        if (opts.sim == "verilator") types = parser::bind_native_layouts(header, layouts, vars, trace.signals);
        config::db::Writer updated(input.model());
        updated.copy(input, "mct");
        for (const auto &sig : trace.signals) {
            auto node = nlohmann::json{{"kind", sig.kind},
                                       {"type", sig.type},
                                       {"rtl_width", sig.width},
                                       {"source", sig.root_name},
                                       {"expr", sig.source_expr},
                                       {"value", sig.source_expr},
                                       {"deps", nlohmann::json::array()}};
            for (const auto &dep : sig.deps) node["deps"].push_back(dep.name);
            updated.add('q', sig.name, config::encode(node));
        }
        updated.write(db.string());
    }
    return codegen::render_md_addr_generator(vars, opts, types, standalone);
}

size_t generate_offsets(export_opts opts, const fs::path &db, bool standalone)
{
    if (standalone) return render_offsets(opts, db, true);
    // Generate in a private directory. Keep the timestamps of identical shards so
    // Ninja can reuse their objects, even when the signal database needs refreshing.
    std::string tmp = "build/probe.XXXXXX";
    if (!mkdtemp(tmp.data())) throw std::runtime_error("Cannot create probe staging directory");
    struct Temp {
        fs::path dir;
        ~Temp()
        {
            std::error_code ec;
            fs::remove_all(dir, ec);
        }
    } work{tmp};
    const fs::path dest(opts.target_dir);
    opts.target_dir = (work.dir / "src").string();
    const auto seed = work.dir / "input.xscfg";
    fs::copy_file("rules/ports.seed", seed);
    size_t count = render_offsets(opts, seed, false);
    write_changed(db, read(seed));
    for (const auto &f : fs::directory_iterator(opts.target_dir))
        write_changed(dest / f.path().filename(), read(f.path()));
    const std::regex shard(R"(offsets_(\d+)\.(cpp|o))");
    for (const auto &f : fs::directory_iterator(dest)) {
        auto name = f.path().filename().string();
        std::smatch m;
        if (std::regex_match(name, m, shard) && std::stoull(m[1]) >= count) fs::remove(f.path());
    }
    return count;
}

void append_probe(std::ostream &out, const fs::path &dir, const fs::path &header, const Words &sources,
                  const std::string &rule, const std::string &link_deps, const Options &o)
{
    std::string standard = "-std=c++17", extra, dependency;
    if (!header.empty()) {
        auto compiler = o.positional;
        if (compiler.empty()) compiler = {"c++"};
        compiler.push_back("--version");
        bool clang = lower_case(output(compiler)).find("clang") != std::string::npos;
        std::ifstream in(header);
        std::string line;
        while (std::getline(in, line))
            if (line.find("verilated_timing.h") != line.npos) {
                standard = "-std=c++20";
                if (!clang) extra = "-fcoroutines";
                break;
            }
        size_t jobs       = std::stoul(o.get("jobs", "0"));
        jobs              = std::min<size_t>(jobs ? jobs : cpu_count(), cpu_count());
        const auto count  = sources.size();
        const auto prefix = (dir / "gen_addr_pch.hpp").lexically_normal();
        const auto pch    = prefix.string() + (clang ? ".pch" : ".gch");
        bool heavy        = !clang && count >= 3 && count * fs::file_size(header) >= (6ULL << 30);
        bool waves        = clang ? count > 3 * jobs : count >= 3 && count > jobs;
        auto mode         = o.get("pch", "auto");
        if (mode == "1" || (mode == "auto" && (fs::exists(pch) || heavy || waves))) {
            write_changed(prefix, "#include \"gen_addr.hpp\"\n");
            out << "build " << path_token(pch) << ": cxx " << path_token(prefix) << " | "
                << path_token((dir / "gen_addr.hpp").lexically_normal()) << "\n  standard = " << standard
                << "\n  extra = " << extra << " -x c++-header\n";
            extra += clang ? " -include-pch " + arguments({pch}) :
                             " -include " + arguments({prefix.string()}) + " -fpch-deps";
            dependency = " | " + path_token(pch);
        }
    }
    std::string objects;
    for (const auto &name : sources) {
        auto src = (dir / name).lexically_normal();
        auto obj = fs::path(src).replace_extension(".o");
        out << "build " << path_token(obj) << ": cxx " << path_token(src) << dependency << "\n  standard = " << standard
            << '\n';
        if (!extra.empty()) out << "  extra = " << extra << '\n';
        objects += " " + path_token(obj);
    }
    out << "build " << path_token((dir / "export.bin").lexically_normal()) << ": " << rule << objects << " | "
        << link_deps << '\n';
}

void export_probe(const export_opts &opts, size_t shards)
{
    const fs::path dir(opts.target_dir);
    fs::copy_file(fs::path(opts.source_dir) / "probe.ninja", dir / "probe.ninja");
    const auto &top   = opts.source_module_name_list.front();
    auto sdk          = get_xcomm_location();
    auto picker       = picker_executable();
    const auto header = fs::absolute(opts.file.front()).lexically_normal();
    std::ostringstream settings;
    settings << "# Standalone offset probe\nninja_required_version = 1.10\ntop = " << value(top)
             << "\nsim = " << value(opts.sim) << "\nshards = " << shards << "\npicker = " << arguments({picker})
             << "\npicker_file = " << value(picker) << "\nsdk_include = " << arguments({sdk + "/include"})
             << "\nsdk_lib = " << arguments({sdk + "/lib"}) << "\nroot_header = " << value(header.string())
             << "\nheader_arg = " << arguments({header.string()}) << "\ninclude probe.ninja\n";
    manifest(settings.str(), "build export.bin: phony\ndefault export.bin\n", dir);
}

void probe_inputs(const Options &o)
{
    std::ostringstream out;
    const bool verilator = o.at("sim") == "verilator";
    fs::path header      = o.at("header");
    const auto &top      = o.at("top");
    Words inc            = {"-I" + header.parent_path().string()}, libs, watched;
    if (verilator) {
        const auto dir = header.parent_path();
        if (fs::exists(dir / ("V" + top + ".mk"))) {
            auto model         = o;
            model["model_dir"] = dir.string();
            auto data          = rtl_inputs(model);
            inc.clear();
            for (const auto &path : data.includes) inc.push_back("-I" + path);
            for (const auto &macro : data.defines) inc.push_back("-D" + macro);
            libs    = data.libraries;
            watched = {(dir / ("V" + top + ".mk")).string(), (dir / ("V" + top + "_classes.mk")).string()};
        } else {
            auto root = output({"verilator", "--getenv", "VERILATOR_ROOT"});
            inc.push_back("-I" + root + "/include");
            inc.push_back("-I" + root + "/include/vltstd");
        }
    }
    out << "model_includes = " << arguments(inc) << '\n';
    std::string lib =
        verilator ? "../build/libDPI" + top + ".a" : "../build/libUT" + top + "." + get_shared_lib_suffix();
    const bool mac = get_shared_lib_suffix() == "dylib";
    out << "probe_lib = ";
    if (verilator)
        out << (mac ? "-Wl,-force_load," + lib : "-Wl,--whole-archive " + lib + " -Wl,--no-whole-archive");
    else
        out << lib << (mac ? " -Wl,-rpath,@loader_path/../build" : " -Wl,-rpath,'$$ORIGIN/../build'");
    out << ' ' << arguments(libs) << '\n';
    Words sources = {"gen_addr.cpp"};
    for (size_t i = 0; i < std::stoul(o.at("shards")); ++i) sources.push_back("offsets_" + std::to_string(i) + ".cpp");
    append_probe(out, ".", verilator ? header : fs::path{}, sources, "link", path_token(lib), o);
    out << "default export.bin\n";
    std::ofstream(".configured").close();
    dependencies(".probe.d", "build.ninja", watched);
    manifest(settings_prefix(), out.str());
}
} // namespace picker::build
