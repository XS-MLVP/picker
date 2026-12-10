#include "ninja.hpp"
#include "picker.hpp"
#include "codegen/lib.hpp"
#include "parser/verilator_trace.hpp"
#include <fnmatch.h>
#include <fstream>
#include <sstream>

namespace picker::build {
namespace {

    std::string variable(const std::string &key, const std::string &v)
    {
        return key + " = " + v + "\n";
    }
    void append(Words &to, const Words &from)
    {
        to.insert(to.end(), from.begin(), from.end());
    }
    std::string paths(const Words &files)
    {
        std::string result;
        for (const auto &f : files) result += " " + path_token(f);
        return result;
    }

    // Picker -C historically accepts both compiler and linker switches. Keep the
    // relative order of libraries and stateful linker flags such as --as-needed.
    void export_flags(std::ostream &out, const std::string &cflags)
    {
        const auto flags                   = split_flags(cflags);
        const std::set<std::string> paired = {
            "-I",      "-D",         "-U",       "-include", "-isystem",       "-isysroot",
            "-iquote", "-idirafter", "-imacros", "-Xclang",  "-Xpreprocessor", "-Xassembler",
            "-x",      "-B",         "--sysroot"};
        const std::set<std::string> link_pair = {"-L",           "-l",         "-Xlinker",
                                                 "-lto_library", "-framework", "-weak_framework"};
        const std::regex library(R"(.*\.(a|o|dylib|so(\.\d+)*)$)");
        Words compile, link, dependencies;
        bool needs_order = false;
        for (size_t i = 0; i < flags.size(); ++i) {
            const auto &arg = flags[i];
            if (paired.count(arg) || link_pair.count(arg)) {
                if (i + 1 == flags.size()) throw std::invalid_argument("Missing operand for " + arg);
                const auto &operand = flags[++i];
                append(paired.count(arg) ? compile : link, {arg, operand});
                if (link_pair.count(arg) && arg != "-L") needs_order = true;
                if ((arg == "-Xlinker" || arg == "-lto_library") && std::regex_match(operand, library))
                    dependencies.push_back(operand);
            } else if (std::regex_match(arg, library)) {
                link.push_back(arg);
                dependencies.push_back(arg);
                needs_order = true;
            } else if (arg.starts_with("-Wl,") || arg.starts_with("-L") || arg.starts_with("-l")) {
                link.push_back(arg);
                needs_order |= arg.starts_with("-l") || arg.find(",-l") != arg.npos || arg.find(".so") != arg.npos
                               || arg.find(".a,") != arg.npos;
            } else {
                compile.push_back(arg);
                if (arg.starts_with("-fsanitize") || arg.starts_with("-flto") || arg.starts_with("-fuse-ld")
                    || arg.starts_with("-pthread") || arg.starts_with("--sysroot="))
                    link.push_back(arg);
            }
        }
        out << variable("export_cxxflags", arguments(compile))
            << variable(needs_order ? "export_ldlibs" : "link_prefix", arguments(link));
        out << "build user-link-inputs: phony dut_base.hpp" << paths(dependencies) << '\n';
    }

    struct Layout {
        std::string top, sim, lang, prefix, header, dpi, rtl, platform;
        bool native, vendor;
        explicit Layout(const Options &o) :
            top(o.at("top")),
            sim(o.at("sim")),
            lang(o.at("lang")),
            prefix("V" + top),
            platform(o.at("platform")),
            native(o.enabled("native")),
            vendor(sim == "vcs" || sim == "uvs")
        {
            if (sim == "verilator") {
                auto base = "build/DPI" + top + '/' + prefix;
                header    = base + "___024root.h";
                dpi       = base + "__Dpi.h";
                rtl       = base + ".mk";
            } else if (sim == "gsim")
                header = rtl = "build/_SRC/" + top + ".h";
            else {
                rtl = "build/libDPI" + top + ".so";
                dpi = sim == "vcs" ? "build/vc_hdrs.h" : "build/uvs_dpi.hpp";
            }
        }
    };

    void toolchain(std::ostream &out, const Layout &l, const Options &o)
    {
        std::string program = o.get("simulator", l.sim);
        if (program == "gsim") program = env("GSIM_EXECUTABLE", program);
        auto tool = executable(program);
        if (tool.empty()) throw std::runtime_error(program + " not found on PATH");
        out << variable(l.sim, arguments({tool.string()})) << variable("simulator_file", value(tool.string()))
            << variable("sim_path", arguments({tool.parent_path().string()}) + ":\"$$PATH\"");
        Words switches, defines, sim_env;
        if (l.sim == "verilator") {
            if (o.get("trace") == "fst" || o.get("trace") == "vcd") {
                switches.push_back(o.at("trace") == "fst" ? "--trace-fst" : "--trace");
                defines.push_back("-DVL_TRACE");
            }
            if (o.enabled("vpi")) {
                append(switches, {"--vpi", "--public-flat-rw"});
                defines.push_back("-DVL_VPI");
            }
            if (o.enabled("checkpoints")) {
                switches.push_back("--savable");
                defines.push_back("-DVL_SAVEABLE");
            }
            if (o.enabled("coverage")) {
                switches.push_back("--coverage");
                defines.push_back("-DVL_COVERAGE");
            }
            if (!env("VERILATOR_ROOT").empty()) sim_env.push_back("VERILATOR_ROOT=" + env("VERILATOR_ROOT"));
        } else if (l.vendor) {
            for (auto name : (l.sim == "vcs" ? Words{"VCS_HOME", "VERDI_HOME"} : Words{"UVS_HOME", "UVD_HOME"})) {
                auto dir = o.get(name, env(name.c_str()));
                if (dir.empty()) throw std::runtime_error(name + " is required");
                sim_env.push_back(name + '=' + dir);
                out << variable(name, arguments({dir}));
            }
            if (o.enabled("vpi"))
                switches = l.sim == "vcs" ? Words{"+vpi", "-debug_access+all"} : Words{"-debug", "cbk"};
            if (l.sim == "vcs" && o.enabled("coverage")) defines.push_back("-DVCS_COVERAGE");
        }
        out << variable("sim_env", arguments(sim_env)) << variable("feature_flags", arguments(switches))
            << variable("feature_defines", arguments(defines));
        if (o.enabled("jni")) {
            fs::path home = env("JAVA_HOME");
            auto javac    = executable("javac");
            if (home.empty() && !javac.empty()) home = fs::canonical(javac).parent_path().parent_path();
            if (!home.empty())
                out << variable(
                    "jni_includes",
                    arguments({"-I" + (home / "include").string(),
                               "-I" + (home / "include" / (l.platform == "darwin" ? "darwin" : "linux")).string()}));
        }
    }

    void binding_targets(std::ostream &out, const Layout &l, const Options &o)
    {
        out << "build $native_dir/$dut_library: copy build/$dut_library\n";
        if (l.vendor) out << "build $native_dir/libDPI$top.so: copy build/libDPI$top.so\n";
        out << "build binding-libs: phony $native_dir/$dut_library" << (l.vendor ? " $native_dir/libDPI$top.so" : "")
            << '\n';
        if (!o.get("dpi_dir").empty()) {
            if (l.sim != "gsim") {
                out << "build $dpi_dir/UT_${top}_dpi.hpp: copy " << path_token(l.dpi) << '\n';
                out << "build binding-dpi-headers: phony $dpi_dir/UT_${top}_dpi.hpp\n";
            } else
                out << "build binding-dpi-headers: phony dut_base.hpp"
                    << (o.enabled("model_headers") ? " runtime-files" : "") << '\n';
        }
        if (o.enabled("jni")) {
            auto jar = fs::path(o.at("sdk_root")) / o.at("sdk");
            out << "build binding-sdk: phony " << path_token(jar);
            if (o.enabled("copy_sdk")) out << " $package_dir/" << path_token(jar.filename());
            out << '\n';
            if (o.enabled("copy_sdk"))
                out << "build $package_dir/" << path_token(jar.filename()) << ": copy " << path_token(jar) << '\n';
        }
    }

    // `bootstrap` describes a queryable export without locating the simulator.
    // Ninja first resolves the toolchain, then translates RTL and discovers its actual outputs.
    void graph(Options o, const std::string &settings, const std::string &phase, const fs::path &directory = ".")
    {
        Layout l(o);
        bool ready = phase == "ready", bootstrap = phase == "bootstrap";
        // Previously exported Ninja projects keep their original port database here.
        const std::string ports =
            fs::is_regular_file(directory / "rules/ports.seed") ? "rules/ports.seed" : "build/ports.bin";
        std::ostringstream out;
        Words dirs, delivered, generated;
        out << variable("rtl", value(l.rtl)) << variable("root_header", value(l.header))
            << variable("dpi_header", value(l.dpi));
        if (bootstrap)
            out << "simulator_file = $picker_file\n";
        else
            toolchain(out, l, o);
        RtlInputs data;
        if (ready) data = rtl_inputs(o);
        Words inc, defs;
        for (const auto &dir : data.includes) inc.push_back("-I" + dir);
        for (const auto &d : data.defines) defs.push_back("-D" + d);
        if (!bootstrap && l.platform == "darwin" && o.positional == Words{"c++"} && !executable("brew").empty()) {
            fs::path llvm;
            try {
                llvm = output({"brew", "--prefix", "llvm"});
            } catch (const std::runtime_error &) { /* Homebrew LLVM is optional. */
            }
            if (!llvm.empty() && fs::is_regular_file(llvm / "bin/clang++")) {
                o.positional = {(llvm / "bin/clang++").string()};
                out << variable("cxx", arguments(o.positional));
                inc.insert(inc.begin(), "-I" + (llvm / "include/c++/v1").string());
                out << variable("platform_ldflags",
                                arguments({"-L" + (llvm / "lib/c++").string(), "-L" + (llvm / "lib").string()}));
            }
        }
        if (l.platform == "darwin" && l.sim == "verilator")
            out << "mac_sim_ldflags = -Wl,-U,__Z15vl_time_stamp64v,-U,__Z13sc_time_stampv\n";
        if (l.platform == "darwin")
            out << "origin = @loader_path\nload_model_archive = -Wl,-force_load,$model_archive\n"
                   "shared_flags = -dynamiclib -Wl,-undefined,dynamic_lookup\nsoname_flag = -Wl,-install_name,@rpath/\n";
        else
            out << "origin = '$$ORIGIN'\nload_model_archive = -Wl,--whole-archive $model_archive -Wl,--no-whole-archive\n"
                   "shared_flags = -shared\nsoname_flag = -Wl,-soname,\n";
        if (l.sim == "gsim") defs.push_back("-DNO_SV_VPI");
        out << variable("model_includes", arguments(inc)) << variable("model_defines", arguments(defs))
            << variable("runtime_objects", arguments(data.runtime_objects))
            << variable("coverage_enabled", o.enabled("coverage") ? "1" : "0")
            << variable("coverage_target",
                        o.enabled("coverage") && l.sim == "verilator" ? "verilator-coverage" : "no-coverage")
            << variable("sim_libs", arguments(data.libraries)) << variable("vcs_lib", arguments({data.vendor_lib}));
        out << "include dut.ninja\n";
        binding_targets(out, l, o);
        if (l.native)
            out << "include rules/offsets.ninja\n";
        else
            out << "build $signal_database: copy " << ports << '\n';
        if (ready) {
            auto copy = [&](const fs::path &src, const fs::path &dst) {
                out << "build " << path_token(dst) << ": copy " << path_token(src) << '\n';
                delivered.push_back(dst.string());
            };
            fs::path pkg = o.at("pkg"), stage = o.at("stage");
            if (pkg != ".")
                for (const auto &header : split_flags(o.get("headers"))) copy(header, pkg / header);
            if (o.enabled("copy_sdk")) {
                if (!o.get("sdk_copy").empty())
                    append(delivered,
                           sdk_files(fs::path(o.at("sdk_root")) / o.at("sdk"), pkg / o.at("sdk_copy"), out, dirs));
                if (!o.get("sdk_libs").empty()) {
                    fs::path lib = o.at("sdk_lib");
                    dirs.push_back(lib.string());
                    std::set<fs::path> libraries;
                    for (const auto &f : fs::directory_iterator(lib))
                        if (f.is_regular_file()
                            && fnmatch(o.at("sdk_libs").c_str(), f.path().filename().c_str(), 0) == 0)
                            libraries.insert(f.path());
                    for (const auto &file : libraries) copy(file, pkg / file.filename());
                }
            }
            if (l.vendor) {
                auto side = "libDPI" + l.top + (l.sim == "vcs" ? ".so.daidir" : ".so.db");
                append(delivered, sdk_files(fs::path("build") / side, stage / side, out, dirs));
            }
            if (l.sim == "vcs" && o.enabled("coverage")) {
                delivered.push_back("coverage/coverage");
                auto side = l.top + ".vdb";
                append(delivered, sdk_files(fs::path("build") / side, fs::path(o.at("cov_dir")) / side, out, dirs));
            }
            if (l.sim == "gsim") {
                Words objects;
                for (const auto &src : data.sources) {
                    auto obj = (fs::path("build/obj") / fs::path(src).filename()).replace_extension(".o");
                    out << "build " << path_token(obj) << ": cxx " << path_token(src)
                        << " || $rtl\n  opt = $opt_fast\n";
                    objects.push_back(obj.string());
                }
                out << "build $model_archive: archive" << paths(objects) << '\n';
                if (o.enabled("model_headers"))
                    for (const auto &h : data.headers) copy(h, pkg / fs::path(h).filename());
            }
            if (l.native) {
                export_opts probe{};
                probe.file                    = {l.header};
                probe.source_module_name_list = {l.top};
                probe.source_dir              = o.at("templates");
                probe.sim                     = l.sim;
                probe.target_dir              = "mem_direct";
                const auto seed               = fs::path("build/address-input.seed");
                auto count                    = generate_offsets(probe, seed, ports);
                Words sources                 = {"gen_addr.cpp"};
                for (size_t i = 0; i < count; ++i) sources.push_back("offsets_" + std::to_string(i) + ".cpp");
                generated = {"build/address-input.seed", "mem_direct/gen_addr.hpp"};
                for (const auto &s : sources) generated.push_back("mem_direct/" + s);
                append_probe(out, "mem_direct", l.sim == "verilator" ? l.header : "", sources, "link_probes",
                             l.sim == "verilator" ? "$model_archive link-inputs" : "build/$dut_library link-inputs", o);
                append(dirs, parser::verilator::findTraceFiles(l.header));
                for (auto n : {"gen_addr.cpp", "gen_addr.hpp"})
                    dirs.push_back((fs::path(probe.source_dir) / n).string());
            }
            if (stage != "." && fs::is_regular_file(l.top + ".xscfg") && read(l.top + ".xscfg") == read(ports))
                fs::remove(l.top + ".xscfg");
        }
        out << "build runtime-files: phony dut_base.hpp" << paths(delivered) << '\n';
        Words libs;
        for (const auto &s : data.libraries)
            if (!s.starts_with('-') && fs::is_regular_file(s)) libs.push_back(s);
        out << "build link-inputs: phony user-link-inputs" << paths(libs) << '\n';
        if (l.sim == "vcs")
            out << "build vcs-link-inputs: phony"
                << (ready ? paths({data.vendor_lib + "/vcs_tls.o", data.vendor_lib + "/vcs_save_restore.o"}) : "")
                << '\n';
        out << "build build.ninja | build/configured" << paths(generated)
            << ": configure build/settings.stamp | $picker_file";
        if (!bootstrap) out << " $rtl " << ports << (l.native ? " $root_header" : "");
        out << "\n  phase = " << (bootstrap ? "tools" : "ready") << '\n';
        if (ready) {
            fs::create_directories("build");
            std::ofstream("build/configured").close();
        } else if (!bootstrap)
            fs::remove("build/configured");
        if (!bootstrap) dependencies("build/inputs.d", "build.ninja", dirs);
        manifest(settings, out.str(), directory);
    }
} // namespace

void export_dut(const export_opts &opts, const std::string &trace, bool aggregates)
{
    const auto sdk    = get_xcomm_location();
    const auto picker = picker_executable();
    Options o;
    const bool native = opts.rw_type == SignalAccessType::MEM_DIRECT;
    o["top"]          = opts.target_module_name;
    o["sim"]          = opts.sim;
    o["lang"]         = opts.language;
    o["native"]       = native ? "1" : "0";
    o["platform"]     = get_shared_lib_suffix() == "dylib" ? "darwin" : "elf";
    o["sdk_root"]     = sdk;
    o["copy_sdk"]     = opts.cp_lib ? "1" : "0";
    std::ostringstream prefix;
    prefix << "# Picker export settings. Edit config.ninja for local overrides.\nninja_required_version = 1.10\n";
    for (auto key : {"top", "sim", "lang", "native", "platform", "copy_sdk"}) prefix << variable(key, o[key]);
    Words port_args;
    for (const auto &module : opts.source_module_name_list) port_args.push_back("--module=" + module);
    for (const auto &param : opts.rtl_param) port_args.push_back("--param=" + param);
    for (const auto &define : opts.rtl_define) port_args.push_back("--define=" + define);
    for (const auto &flag : opts.sflag) port_args.push_back("--slang=" + flag);
    if (!opts.sflag.empty()) port_args.push_back("--cwd=" + fs::current_path().string());
    if (!opts.internal.empty()) port_args.push_back("--internal=" + fs::absolute(opts.internal).string());
    prefix << variable("model_id", value(opts.config_model_id)) << variable("port_args", arguments(port_args));
    prefix << variable("picker", arguments({picker})) << variable("picker_file", value(picker))
           << variable("address_templates", arguments({(fs::absolute(opts.source_dir) / "mem_direct").string()}))
           << variable("sdk_root", arguments({sdk})) << variable("sdk_lib", arguments({sdk + "/lib"}))
           << variable("sdk_include", arguments({sdk + "/include"})) << "dut_library = libUT${top}."
           << get_shared_lib_suffix() << '\n'
           << "model_archive = build/libDPI${top}.a\n"
           << variable("jni_suffix", o["platform"] == "darwin" ? "jnilib" : "so")
           << variable("jobs", std::to_string(opts.build_threads ? opts.build_threads : cpu_count()))
           << variable("package_dir", opts.verbose ? "UT_$top" : ".")
           << variable("release_target", opts.example ? "test" : "package") << variable("trace", trace)
           << variable("coverage", opts.coverage ? "1" : "0") << variable("vpi", opts.vpi ? "1" : "0")
           << variable("checkpoints", opts.checkpoints ? "1" : "0") << variable("aggregates", aggregates ? "1" : "0")
           << variable("export_simflags", arguments(split_flags(opts.vflag)));
    if (opts.sim == "vcs")
        prefix << variable("verdi_flags", opts.verdi_mode == "modern" ?
                                              "-debug_access+all" :
                                              "-P \"$$VERDI_HOME/share/PLI/VCS/LINUX64/novas.tab\" -P pli.tab");
    if ((opts.sim == "vcs" || opts.sim == "uvs") && !opts.cflag.empty())
        prefix << variable("vendor_cflags", arguments({opts.sim == "vcs" ? "-CFLAGS" : "-cflags", opts.cflag}));
    export_flags(prefix, opts.cflag);
    prefix << "include config.ninja\nrequested_cxx = $cxx\n";
    graph(o, prefix.str(), "bootstrap", opts.target_dir);
}

void dut_inputs(const Options &o)
{
    graph(o, settings_prefix(), o.at("phase"));
}

void read_ports(const Options &o)
{
    export_opts opts{};
    opts.target_module_name = o.at("top");
    opts.config_model_id    = o.at("model");
    opts.sim                = o.at("sim");
    opts.rw_type            = o.enabled("native") ? SignalAccessType::MEM_DIRECT : SignalAccessType::DPI;
    const auto output_file  = fs::absolute(o.at("out"));
    if (opts.sim == "gsim")
        opts.file = {fs::absolute(opts.target_module_name + ".fir").string()};
    else
        opts.filelists = {fs::absolute("filelist.f").string()};

    std::string cwd;
    CLI::App args;
    args.add_option("--module", opts.source_module_name_list);
    args.add_option("--param", opts.rtl_param);
    args.add_option("--define", opts.rtl_define);
    args.add_option("--slang", opts.sflag);
    args.add_option("--internal", opts.internal);
    args.add_option("--cwd", cwd);
    Words flags(o.positional.rbegin(), o.positional.rend());
    args.parse(flags);
    if (!cwd.empty() && fs::is_directory(cwd)) fs::current_path(cwd);
    codegen::rebuild_port_database(opts, output_file);
}
} // namespace picker::build
