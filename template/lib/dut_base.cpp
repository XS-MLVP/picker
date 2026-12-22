#include "dut_base.hpp"
#include <dlfcn.h>
#include <unistd.h>
#include <string>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <vector>
#include <map>
#include <functional>
#include <filesystem>
#include <cerrno>
#include <random>
#if defined(USE_VCS)
#include <sys/wait.h>
#include <sys/file.h>
#include <fcntl.h>
#endif
#if defined(USE_VCS) || defined(__linux__)
#include <sys/personality.h>
#endif

#define likely(x) __builtin_expect(!!(x), 1)
#define unlikely(x) __builtin_expect(!!(x), 0)

int enable_xinfo = 0; // 0: disable, 1: enable, 2: debug

#if defined(USE_VCS) || defined(USE_UVS)

// argv[0] is the .so path; VCS options start at index 1.
static bool has_argv_option(int argc, char **argv, const char *opt)
{
    for (int i = 1; i < argc; ++i)
        if (argv[i] && std::strcmp(argv[i], opt) == 0) return true;
    return false;
}

// Return the absolute directory containing this .so; falls back to CWD.
static std::string vcs_so_dir()
{
    Dl_info info;
    if (dladdr(reinterpret_cast<void *>(&vcs_so_dir), &info) && info.dli_fname) {
        std::error_code ec;
        auto abs = std::filesystem::absolute(info.dli_fname, ec);
        if (!ec) return abs.parent_path().string();
    }
    std::error_code ec;
    auto cwd = std::filesystem::current_path(ec);
    return ec ? "." : cwd.string();
}

#endif

#if defined(USE_VCS)

static void append_argv_option(int &argc, char **argv, const std::string &val, int cap)
{
    if (argc >= cap) { XWarning("VCS argv overflow, option '%s' skipped", val.c_str()); return; }
    char *p = (char *)malloc(val.size() + 1);
    std::memcpy(p, val.c_str(), val.size() + 1);
    argv[argc++] = p;
}

static constexpr int vcs_coverage_metrics_mask = {{__COVERAGE_METRICS__}};

static std::string vcs_coverage_metric_string()
{
    static constexpr std::pair<int, const char *> kMetrics[] = {
        {1 << 0, "line"}, {1 << 1, "cond"}, {1 << 2, "fsm"},
        {1 << 3, "tgl"},  {1 << 4, "branch"}, {1 << 5, "assert"},
    };
    std::string s;
    for (auto [bit, name] : kMetrics)
        if (vcs_coverage_metrics_mask & bit) { if (!s.empty()) s += '+'; s += name; }
    return s;
}

// Sanitize user-provided name into a valid VCS testdata name.
// "foo.fsdb" -> "foo",  "./dir/" -> "{{__TOP_MODULE_NAME__}}"
static std::string vcs_coverage_test_name(const std::string &val)
{
    std::string name = std::filesystem::path(val).stem().string();
    if (name.empty() || name == ".") name = "{{__TOP_MODULE_NAME__}}";
    for (char &c : name)
        if (!std::isalnum((unsigned char)c) && c != '_' && c != '-') c = '_';
    return name;
}

#endif

DutBase::DutBase()
{
    cycle = 0;
    argc  = 0;
    argv  = nullptr;
}

#if defined(USE_VCS)

DutVcsBase::DutVcsBase()
{
    // XXFatal("VCS does not support no-args constructor");
    exit(-1);
}

DutVcsBase::DutVcsBase(int argc, char **argv)
{
    // save argc and argv for debug
    this->argc = argc;
    this->argv = argv;
    this->init(argc, argv);
};

void DutVcsBase::init(int argc, char **argv)
{
    // initialize VCS context
    VcsMain(argc, argv);

    // set VCS cycle to 0
    VcsInit();
    svSetScope(svGetScopeFromName(this->sv_scope.c_str()));

    // set cycle pointer to 0
    this->cycle               = 0;
    this->cycle_hl            = 0;
    this->vcs_clock_period[0] = {{__VCS_CLOCK_PERIOD_HIGH__}};
    this->vcs_clock_period[1] = {{__VCS_CLOCK_PERIOD_LOW__}};
    this->vcs_clock_period[2] = {{__VCS_CLOCK_PERIOD_LOW__}} + {{__VCS_CLOCK_PERIOD_HIGH__}};
{% if __COVERAGE__ == "ON" %}
    vcs_coverage_start_{{__LIB_DPI_FUNC_NAME_HASH__}}();
{% endif %}
}

DutVcsBase::~DutVcsBase() {};

int DutVcsBase::Step(uint64_t ncycle, bool dump)
{
    if (!dump) {
        // assert(ncycle == 0);
        VcsSimUntil(&cycle);
        return 0;
    }

    // set cycle pointer
    cycle_hl += ncycle;
    if (likely(ncycle == 1))
        cycle += vcs_clock_period[cycle_hl & 1];
    else
        cycle += (ncycle >> 1) * vcs_clock_period[2] + (ncycle & 1) * vcs_clock_period[cycle_hl & 1];

    // run simulation
    VcsSimUntil(&cycle);
    return 0;
};

int DutVcsBase::Finish()
{
{% if __COVERAGE__ == "ON" %}
    std::filesystem::path database = std::filesystem::path(vcs_so_dir()) / "{{__TOP_MODULE_NAME__}}.vdb";
    std::string runtime_name = "{{__TOP_MODULE_NAME__}}";
    for (int index = 1; index + 1 < this->argc; ++index) {
        if (std::strcmp(this->argv[index], "-cm_dir") == 0) database = this->argv[index + 1];
        if (std::strcmp(this->argv[index], "-cm_name") == 0) runtime_name = this->argv[index + 1];
    }
    struct DatabaseLock {
        int descriptor;
        ~DatabaseLock() { if (descriptor >= 0) { flock(descriptor, LOCK_UN); close(descriptor); } }
    } lock{open((database.string() + ".lock").c_str(), O_CREAT | O_RDWR, 0666)};
    if (lock.descriptor < 0 || flock(lock.descriptor, LOCK_EX) != 0) return -1;
{% endif %}
{% if __TRACE__ == "fsdb" %}
    vcs_fsdb_finish_waveform_{{__LIB_DPI_FUNC_NAME_HASH__}}();
{% endif %}
    std::fflush(nullptr);
    const pid_t child = fork();
    if (child < 0) {
        XWarning("fork failed while finalizing VCS simulation");
        return -1;
    }
    if (child == 0) {
{% if __COVERAGE__ == "ON" %}
        if (this->coverage_file_path.size() > 0)
            vcs_coverage_dump_{{__LIB_DPI_FUNC_NAME_HASH__}}(vcs_coverage_test_name(this->coverage_file_path).c_str());
        else
            vcs_coverage_dump_{{__LIB_DPI_FUNC_NAME_HASH__}}("{{__TOP_MODULE_NAME__}}");
        vcs_coverage_stop_{{__LIB_DPI_FUNC_NAME_HASH__}}();
{% endif %}
        finish_{{__LIB_DPI_FUNC_NAME_HASH__}}();
        _exit(0);
    }
    int status = 0;
    pid_t waited;
    do {
        waited = waitpid(child, &status, 0);
    } while (waited < 0 && errno == EINTR);
    if (waited < 0) {
        XWarning("waitpid failed while finalizing VCS simulation");
        return -1;
    }
    if (WIFEXITED(status)) {
{% if __COVERAGE__ == "ON" %}
        if (WEXITSTATUS(status) == 0 && !this->coverage_file_path.empty()) {
            const std::string test_name = vcs_coverage_test_name(this->coverage_file_path);
            if (test_name != runtime_name) {
                const auto testdata = database / "snps/coverage/db/testdata";
                std::error_code error;
                std::filesystem::remove_all(testdata / test_name, error);
                if (error) return -1;
                std::filesystem::rename(testdata / runtime_name, testdata / test_name, error);
                if (error) {
                    XWarning("failed to finalize VCS coverage testdata: %s", error.message().c_str());
                    return -1;
                }
            }
        }
{% endif %}
        return WEXITSTATUS(status);
    }
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    return -1;
};

void DutVcsBase::SetWaveform(const char *filename)
{
    if (filename == nullptr || !std::string(filename).ends_with(".fsdb")) {
        XFatal("VCS trace file must be .fsdb format");
    }
    vcs_fsdb_set_waveform_{{__LIB_DPI_FUNC_NAME_HASH__}}(filename);
};
void DutVcsBase::SetCoverage(const char *filename)
{
{% if __COVERAGE__ == "ON" %}
    if (filename == nullptr || std::strlen(filename) == 0) {
        XFatal("VCS coverage file path is empty");
    }
    this->coverage_file_path = filename;
{% else %}
    XFatal("VCS coverage is not enabled");
{% endif %}
};
void DutVcsBase::ResetCoverage()
{
{% if __COVERAGE__ == "ON" %}
    vcs_coverage_reset_{{__LIB_DPI_FUNC_NAME_HASH__}}();
{% else %}
    XFatal("VCS coverage is not enabled");
{% endif %}
};
void DutVcsBase::FlushWaveform()
{
    vcs_fsdb_flush_waveform_{{__LIB_DPI_FUNC_NAME_HASH__}}();
};
bool DutVcsBase::ResumeWaveformDump()
{
    vcs_fsdb_waveform_enable_{{__LIB_DPI_FUNC_NAME_HASH__}}(1);
    return true;
};
bool DutVcsBase::PauseWaveformDump()
{
    vcs_fsdb_waveform_enable_{{__LIB_DPI_FUNC_NAME_HASH__}}(0);
    return true;
};
void DutVcsBase::WaveformEnable(bool enable)
{
    vcs_fsdb_waveform_enable_{{__LIB_DPI_FUNC_NAME_HASH__}}(enable ? 1 : 0);
};
int DutVcsBase::CheckPoint(const char *filename)
{
    XFatal("VCS checkpoint is not supported");
};
int DutVcsBase::Restore(const char *filename)
{
    XFatal("VCS restore is not supported");
};
uint64_t DutVcsBase::NativeSignalAddr(const char *name){
    XFatal("VCS NativeSignalAddr is not supported");
    return 0;
};

#endif

#if defined(USE_UVS)

int disable_uvs_mem_direct = 0;

{% if __COVERAGE__ == "ON" %}
static std::string uvs_coverage_metric_string()
{
    static constexpr std::pair<int, const char *> kMetrics[] = {
        {1 << 0, "stmt"}, {1 << 1, "cond"}, {1 << 2, "fsm"}, {1 << 3, "tgl"}, {1 << 5, "assert"},
    };
    std::string s;
    for (auto [bit, name] : kMetrics)
        if ({{__COVERAGE_METRICS__}} & bit) { if (!s.empty()) s += ','; s += name; }
    return s;
}
{% endif %}

DutUvsBase::DutUvsBase()
{
    // XXFatal("UVS does not support no-args constructor");
    exit(-1);
}

DutUvsBase::DutUvsBase(int argc, char **argv)
{
    // save argc and argv for debug
    this->argc = argc;
    this->argv = argv;
    this->init(argc, argv);
};

void DutUvsBase::init(int argc, char **argv)
{
    // check whether the DISABLE_UVS_MEM_DIRECT is set
    const char *disable_mem_direct_env = std::getenv("DISABLE_UVS_MEM_DIRECT");
    if (disable_mem_direct_env) {
        disable_uvs_mem_direct = 1;
    }

{% if __COVERAGE__ == "ON" %}
    // UVS reads -covdir here, but SetCoverage is only called after construction.
    // UVS does not touch the directory until UvsFinish, so point it at a private
    // path and let Finish move the database to the requested location.
    this->coverage_args.assign(argv, argv + argc);
    const auto add_default = [&](const char *key, const std::string &value) {
        if (has_argv_option(argc, argv, key)) return false;
        this->coverage_args.insert(this->coverage_args.end(), {key, value});
        return true;
    };
    add_default("-cov", uvs_coverage_metric_string());
    add_default("-covtest", "{{__TOP_MODULE_NAME__}}");
    const std::string run_dir = (std::filesystem::temp_directory_path() /
        ("picker_uvs_cov_" + std::to_string(getpid()) + "_" + std::to_string(std::random_device{}()) + ".cdb")).string();
    if (add_default("-covdir", run_dir)) this->coverage_run_dir = run_dir;
    for (auto &arg : this->coverage_args) this->coverage_argv.push_back(arg.data());
    argc = this->coverage_argv.size();
    argv = this->coverage_argv.data();
{% endif %}

    // initialize context
    UvsMain(argc, argv);

    // set cycle to 0
    UvsInit();
    svSetScope(svGetScopeFromName(this->sv_scope.c_str()));

    // set cycle pointer to 0
    this->cycle               = 0;
    this->cycle_hl            = 0;
    this->uvs_clock_period[0] = {{__VCS_CLOCK_PERIOD_HIGH__}};
    this->uvs_clock_period[1] = {{__VCS_CLOCK_PERIOD_LOW__}};
    this->uvs_clock_period[2] = {{__VCS_CLOCK_PERIOD_LOW__}} + {{__VCS_CLOCK_PERIOD_HIGH__}};
}

DutUvsBase::~DutUvsBase() {};

int DutUvsBase::Step(uint64_t ncycle, bool dump)
{
    if (!dump) {
        // assert(ncycle == 0);
        UvsRunUntil(cycle);
        return 0;
    }

    // set cycle pointer
    cycle_hl += ncycle;
    if (likely(ncycle == 1))
        cycle += uvs_clock_period[cycle_hl & 1];
    else
        cycle += (ncycle >> 1) * uvs_clock_period[2] + (ncycle & 1) * uvs_clock_period[cycle_hl & 1];

    // run simulation
    UvsRunUntil(cycle);
    return 0;
};

int DutUvsBase::Finish()
{
    uvs_usdb_finish_waveform_{{__LIB_DPI_FUNC_NAME_HASH__}}();
    UvsFinish();
{% if __COVERAGE__ == "ON" %}
    if (this->coverage_run_dir.empty()) return 0;
    // UVS only reports a missing compile database with a log line and still returns.
    std::error_code ec;
    bool written = false;
    for (const auto &test : std::filesystem::directory_iterator(std::filesystem::path(this->coverage_run_dir) / "data", ec))
        written = written || std::filesystem::exists(test.path() / "design.info");
    if (!written) {
        XWarning("UVS wrote no coverage data: the DUT package must stay where it was exported");
        std::filesystem::remove_all(this->coverage_run_dir, ec);
        return -1;
    }
    const std::filesystem::path target = this->coverage_file_path.empty()
        ? std::filesystem::path(vcs_so_dir()) / "{{__TOP_MODULE_NAME__}}_run.cdb"
        : std::filesystem::path(this->coverage_file_path);
    std::filesystem::create_directories(target.parent_path(), ec);
    std::filesystem::copy(this->coverage_run_dir, target,
                          std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing, ec);
    if (ec) {
        XWarning("Failed to store UVS coverage data in %s: %s", target.c_str(), ec.message().c_str());
        return -1;
    }
    std::filesystem::remove_all(this->coverage_run_dir, ec);
{% endif %}
    return 0;
};

void DutUvsBase::SetWaveform(const char *filename)
{
    if (filename == nullptr || !std::string(filename).ends_with(".usdb")) {
        XFatal("UVS trace file must be .usdb format");
    }
    uvs_usdb_set_waveform_{{__LIB_DPI_FUNC_NAME_HASH__}}(filename);
};
void DutUvsBase::SetCoverage(const char *filename)
{
{% if __COVERAGE__ == "ON" %}
    if (filename == nullptr || std::strlen(filename) == 0) {
        XFatal("UVS coverage file path is empty");
    }
    this->coverage_file_path = std::filesystem::absolute(filename).string();
{% else %}
    XInfo("UVS coverage is not enabled");
{% endif %}
};
void DutUvsBase::ResetCoverage()
{
    XWarning("UVS cannot reset coverage at runtime, ResetCoverage is ignored");
};
void DutUvsBase::FlushWaveform()
{
    uvs_usdb_flush_waveform_{{__LIB_DPI_FUNC_NAME_HASH__}}();
};
bool DutUvsBase::ResumeWaveformDump()
{
    uvs_usdb_waveform_enable_{{__LIB_DPI_FUNC_NAME_HASH__}}(1);
    return true;
};
bool DutUvsBase::PauseWaveformDump()
{
    uvs_usdb_waveform_enable_{{__LIB_DPI_FUNC_NAME_HASH__}}(0);
    return true;
};
void DutUvsBase::WaveformEnable(bool enable)
{
    uvs_usdb_waveform_enable_{{__LIB_DPI_FUNC_NAME_HASH__}}(enable ? 1 : 0);
};
int DutUvsBase::CheckPoint(const char *filename)
{
    XFatal("UVS checkpoint is not supported");
};
int DutUvsBase::Restore(const char *filename)
{
    XFatal("UVS restore is not supported");
};
uint64_t DutUvsBase::NativeSignalAddr(const char *name){
    XFatal("UVS NativeSignalAddr is not supported");
    return 0;
};

#endif // USE_UVS

#if defined(USE_GSIM)
DutGSimBase::~DutGSimBase()
{
    this->Finish();
}

DutGSimBase::DutGSimBase()
{
    this->init(0, nullptr);
}

DutGSimBase::DutGSimBase(int argc, char **argv)
{
    this->init(argc, argv);
}

void DutGSimBase::init(int argc, char **argv)
{
    this->top = new S{{__TOP_MODULE_NAME__}}();
#ifdef GSIM_TRACE_FST
{% if __SIMULATOR__ == "gsim" and __TRACE__ == "fst" %}
    this->top->setWaveformPath("{{__WAVE_FILE_NAME__}}");
    this->top->enableWaveform();
{% endif %}
#endif
    // Init pin mem address
    {% if __SIMULATOR__ == "gsim" %}
    {% for pin in __MODULE_EXTERNAL_PINS__ %}
    this->pin_address_map["{{pin.name}}"] = (uint64_t)(&(this->vpin_{{pin.name}}));
    {% endfor %}
    {% endif %}
}

int DutGSimBase::Step(uint64_t cycle, bool dump)
{
    this->update_write();
    if(dump) {
        for (uint64_t i = 0; i < cycle; i++) {
            this->top->step();
#ifdef GSIM_TRACE_FST
            if (!this->top->waveformEnabled) continue;
            // Use model time so paused cycles remain gaps in the FST timeline.
            this->top->dump(this->top->get_cycles());
            if (!this->top->fstCtx) {
                XFatal("GSIM could not open FST waveform '%s'", this->top->fstPath.c_str());
            }
#endif
        }
    }
    this->update_read();
    return 0;
}

int DutGSimBase::Finish()
{
    if(this->top != nullptr) {
        delete this->top;
        this->top = nullptr;
    }
    return 0;
}

void DutGSimBase::SetWaveform(const char *filename)
{
#ifdef GSIM_TRACE_FST
    if (filename == nullptr || !std::string(filename).ends_with(".fst")) {
        XFatal("GSIM trace file must be .fst format");
    }
    if (this->top == nullptr) return;
    // Resetting the path would overwrite the active trace on the next dump.
    std::error_code error;
    if (this->top->fstPath != filename &&
        (!this->top->fstCtx || !std::filesystem::equivalent(this->top->fstPath, filename, error))) {
        this->top->setWaveformPath(filename);
    }
    this->top->enableWaveform();
#else
    XFatal("GSIM waveform support is not enabled; export with -w <file>.fst");
#endif
}

void DutGSimBase::FlushWaveform()
{
#ifdef GSIM_TRACE_FST
    if (this->top != nullptr) this->top->flushWaveform();
#endif
}

bool DutGSimBase::ResumeWaveformDump()
{
#ifdef GSIM_TRACE_FST
    if (this->top == nullptr) return false;
    this->top->enableWaveform();
    return true;
#else
    return false;
#endif
}

bool DutGSimBase::PauseWaveformDump()
{
#ifdef GSIM_TRACE_FST
    if (this->top == nullptr) return false;
    this->top->disableWaveform();
    return true;
#else
    return false;
#endif
}

void DutGSimBase::WaveformEnable(bool enable)
{
#ifdef GSIM_TRACE_FST
    if (this->top == nullptr) return;
    if (enable) this->top->enableWaveform();
    else this->top->disableWaveform();
#endif
}

void DutGSimBase::SetCoverage(const char *filename)
{
}
void DutGSimBase::ResetCoverage()
{
}

int DutGSimBase::CheckPoint(const char *filename)
{
    return 0;
}

int DutGSimBase::Restore(const char *filename)
{
    return 0;
}

uint64_t DutGSimBase::NativeSignalAddr(const char *name){
    if (this->pin_address_map.find(name) != this->pin_address_map.end()) {
        return this->pin_address_map[name];
    }
    XWarning("NativeSignalAddr: Pin %s not found", name);
    return 0;
}

void DutGSimBase::update_read()
{
    // update read pins
    {% if __SIMULATOR__ == "gsim" %}
    {% for pin in __MODULE_EXTERNAL_PINS__ %}{% if pin.type == "Out" or pin.type == "InOut" %}
    this->vpin_{{pin.name}} = this->top->get_{{pin.name}}();
    {% endif %}{% endfor %}
    {% endif %}
}

void DutGSimBase::update_write()
{
    // update write pins
    {% if __SIMULATOR__ == "gsim" %}
    {% for pin in __MODULE_EXTERNAL_PINS__ %}{% if pin.type == "In" or pin.type == "InOut" %}
    this->top->set_{{pin.name}}(this->vpin_{{pin.name}});
    {% endif %}{% endfor %}
    {% endif %}
}

DutGSimBase *dlcreates(int argc, char **argv)
{
    DutGSimBase *res = new DutGSimBase(argc, argv);
    return res;
}
typedef DutGSimBase *dlcreates_t(int argc, char **argv);

void dlstep(DutGSimBase *dut, uint64_t ncycle, bool dump)
{
    dut->Step(ncycle, dump);
}
typedef void step_t(DutGSimBase *, uint64_t, bool);
#endif


#if defined(USE_VERILATOR)
#include "verilated.h"
#include "V{{__TOP_MODULE_NAME__}}.h"
#include "V{{__TOP_MODULE_NAME__}}___024root.h"

#if defined(VL_TRACE)
#include "V{{__TOP_MODULE_NAME__}}__Syms.h"
#endif

#if defined(VL_VPI)
#include "verilated_vpi.h"
#endif

DutVerilatorBase::DutVerilatorBase()
{
    this->init(0, nullptr);
}

DutVerilatorBase::DutVerilatorBase(int argc, char **argv)
{
    // Warn("Shared DPI Library is required for Verilator");
    //  save argc and argv for debug
    this->argc = argc;
    this->argv = argv;
    this->init(argc, argv);
};

void DutVerilatorBase::init(int argc, char **argv)
{
    // save argc and argv for debug
    this->argc = argc;
    this->argv = argv;

    // create top module
    VerilatedContext *contextp = new VerilatedContext;
    contextp->randReset(2);
    contextp->debug(0);
    contextp->commandArgs(argc, argv);

#if defined(VL_TRACE)
    contextp->traceEverOn(true);
#endif

    // create top module
    this->top = new V{{__TOP_MODULE_NAME__}} {contextp};

    svSetScope(svGetScopeFromName(this->sv_scope.c_str()));

    // set cycle pointer to 0
    this->cycle = 0;

    // Init pin mem address
    {% if __SIMULATOR__ == "verilator" %}
    {% for pin in __MODULE_EXTERNAL_PINS__ %}
    this->pin_address_map["{{pin.name}}"] = (uint64_t)(&(((V{{__TOP_MODULE_NAME__}} *)this->top)->rootp->{{__TOP_MODULE_NAME__}}_top__DOT__{{pin.native_name}}));
    {% endfor %}
    {% if __RW_TYPE__ == "MEM_DIRECT" %}
    {% for pin in __ARRAY_PORTS__ %}
    this->pin_address_map["{{pin.name}}"] = (uint64_t)(&(((V{{__TOP_MODULE_NAME__}} *)this->top)->rootp->{{__TOP_MODULE_NAME__}}_top__DOT__{{pin.native_first}}));
    this->array_stride_map["{{pin.name}}"] = {
        {% for element in pin.native_strides %}
        sizeof(((V{{__TOP_MODULE_NAME__}} *)this->top)->rootp->{{__TOP_MODULE_NAME__}}_top__DOT__{{element}}),
        {% endfor %}
    };
    {% endfor %}
    {% endif %}
    {% endif %}
};

DutVerilatorBase::~DutVerilatorBase()
{
    // Finish Verilator context
    this->Finish();
};

int DutVerilatorBase::Step(uint64_t ncycle, bool dump)
{
#if defined(VL_VPI)
    VerilatedVpi::callValueCbs();
#endif
    V{{__TOP_MODULE_NAME__}} *topp = (V{{__TOP_MODULE_NAME__}} *)(top);
    VerilatedContext *contextp = topp->contextp();
    if (likely(dump)) {
        cycle += ncycle;
        for (uint64_t i = 0; i < ncycle; i++) {
            topp->eval();
#if defined(VL_VPI)
            VerilatedVpi::callValueCbs(); 
#endif
            contextp->timeInc(1);
        }
    } else {
        assert(ncycle == 1);
        topp->eval_step();
    }
#if defined(VL_VPI)
    VerilatedVpi::callValueCbs(); 
#endif
#if defined(VL_TRACE)
    if (unlikely(wave_pause_deferred)) {
        wave_pause_deferred = !this->PauseWaveformDump();
    }
#endif

    return 0;
};

int DutVerilatorBase::Finish()
{
    // Finish Verilator context
    if (this->top != nullptr) {
        VerilatedContext *contextp = ((V{{__TOP_MODULE_NAME__}} *)(this->top))->contextp();
#if defined(VL_COVERAGE)
        if (this->coverage_file_path.size() > 0)
            contextp->coveragep()->write(this->coverage_file_path.c_str());
        else
            contextp->coveragep()->write("V{{__TOP_MODULE_NAME__}}_coverage.dat");
#endif
        ((V{{__TOP_MODULE_NAME__}} *)(this->top))->final();
        delete (V{{__TOP_MODULE_NAME__}} *)(this->top);
        delete contextp;
        this->top = nullptr;
    }
    return 0;
};

void DutVerilatorBase::SetWaveform(const char *filename)
{
#if defined(VL_TRACE)
    ((V{{__TOP_MODULE_NAME__}} *)(this->top))->contextp()->dumpfile(filename);
    ((V{{__TOP_MODULE_NAME__}} *)(this->top))->rootp->vlSymsp->_traceDumpOpen();
#else
    std::cerr << "Verilator waveform is not enabled";
    exit(-1);
#endif
};

void DutVerilatorBase::FlushWaveform()
{
#if defined(VL_TRACE)
    V{{__TOP_MODULE_NAME__}} *topp = (V{{__TOP_MODULE_NAME__}} *)(this->top);
    if (topp->rootp->vlSymsp->__Vm_dumperp) {
        topp->rootp->vlSymsp->__Vm_dumperp->flush();
    }
#else
    std::cerr << "Verilator waveform is not enabled";
    exit(-1);
#endif
};

bool DutVerilatorBase::ResumeWaveformDump(){
#if defined(VL_TRACE)
    if(((V{{__TOP_MODULE_NAME__}} *)(this->top))->rootp->vlSymsp->__Vm_dumperp)return false;
    ((V{{__TOP_MODULE_NAME__}} *)(this->top))->rootp->vlSymsp->_traceDumpOpen();
#else
    std::cerr << "Verilator waveform is not enabled";
#endif
    return true;
};

bool DutVerilatorBase::PauseWaveformDump(){
#if defined(VL_TRACE)
    V{{__TOP_MODULE_NAME__}} *topp = (V{{__TOP_MODULE_NAME__}} *)(this->top);
    if (unlikely(!topp->rootp->vlSymsp->__Vm_dumperp)) {
        wave_pause_deferred = true;
        if (unlikely(!wave_pause_warned)) {
            XWarning("PauseWaveformDump before dumper exists; will pause when ready");
            wave_pause_warned = true;
        }
        return false;
    }
    topp->rootp->vlSymsp->__Vm_dumperp->flush();
    topp->rootp->vlSymsp->_traceDumpClose();
#else
    std::cerr << "Verilator waveform is not enabled";
#endif
    return true;
};

void DutVerilatorBase::WaveformEnable(bool enable=true)
{
#if defined(VL_TRACE)
    V{{__TOP_MODULE_NAME__}} *topp = (V{{__TOP_MODULE_NAME__}} *)(this->top);
    topp->rootp->vlSymsp->__Vm_dumping = enable;
#else
    std::cerr << "Verilator waveform is not enabled";
    exit(-1);
#endif
};
void DutVerilatorBase::SetCoverage(const char *filename)
{
#if defined(VL_COVERAGE)
    this->coverage_file_path = filename;
#else
    std::cerr << "Verilator coverage is not enabled";
    exit(-1);
#endif
};
void DutVerilatorBase::ResetCoverage()
{
    std::cerr << "Verilator coverage reset is not supported";
    exit(-1);
};

#if defined(VL_SAVEABLE)
#include "verilated_save.h"
int DutVerilatorBase::CheckPoint(const char *filename)
{
    VerilatedSave os;
    os.open(filename);
    os << this->cycle;
    os << *(V{{__TOP_MODULE_NAME__}} *)(top);
    return this->cycle;
};

int DutVerilatorBase::Restore(const char *filename)
{
    VerilatedRestore os;
    os.open(filename);
    os >> this->cycle;
    os >> *(V{{__TOP_MODULE_NAME__}} *)(top);
    return this->cycle;
};
#else
int DutVerilatorBase::CheckPoint(const char *filename)
{
    XFatal("Verilator checkpoint is not enabled");
};

int DutVerilatorBase::Restore(const char *filename)
{
    XFatal("Verilator restore is not enabled");
};
#endif

uint64_t DutVerilatorBase::NativeSignalAddr(const char *name){
    if(this->pin_address_map.find(name) != this->pin_address_map.end()){
        return this->pin_address_map[name];
    }
    XWarning("NativeSignalAddr: Pin %s not found", name);
    return 0;
};

void DutVerilatorBase::atClone()
{
    if (!this->top) {
        return;
    }
    V{{__TOP_MODULE_NAME__}} *topp = (V{{__TOP_MODULE_NAME__}} *)(this->top);
    topp->atClone();
}

DutVerilatorBase *dlcreates(int argc, char **argv)
{
    DutVerilatorBase *res = new DutVerilatorBase(argc, argv);
    return res;
};
typedef DutVerilatorBase *dlcreates_t(int argc, char **argv);

void dlstep(DutVerilatorBase *dut, uint64_t ncycle, bool dump)
{
    dut->Step(ncycle, dump);
};
typedef void step_t(DutVerilatorBase *, uint64_t, bool);

#endif

char *locateLibPath()
{
    Dl_info info;
    if (dladdr((char *)locateLibPath, &info) == 0) { XFatal("Failed to find the shared library path"); }

    std::string lib_path = info.dli_fname;
    XInfo("Shared DPI Library Path: %s", lib_path.c_str());

    // get PWD
    std::string pwd = std::filesystem::current_path();

    // get relative path
    std::string rel_path;
    if (lib_path.find(pwd) == std::string::npos) {
        rel_path = lib_path;
    } else {
        rel_path = lib_path.substr(pwd.length() + 1);
    }

    char *res = (char *)malloc(rel_path.size() + 128);
    strcpy(res, rel_path.c_str());
    return res;
}

inline void vcsLibPathConvert(char *path)
{
    // locate 'libUT' and replace it with 'libDPI' for VCS
    // move the other char to next position
    char *p  = path;
    int plib = 0, pend = strlen(path) + 1;
    plib = strstr(path, "libUT") - p;
    while (pend > plib) {
        p[pend + 1] = p[pend];
        pend--;
    }
    strncpy(p + plib, "libDPI", 6);
    XInfo("vcsLibPath %s", path);
}

int DutUnifiedBase::lib_count     = 0;
bool DutUnifiedBase::main_ns_flag = false;
#if defined(USE_GSIM) && defined(GSIM_TRACE_FST)
const char DutUnifiedBase::waveform_format[] = "fst";
#elif defined(USE_GSIM)
const char DutUnifiedBase::waveform_format[] = "";
#else
const char DutUnifiedBase::waveform_format[] = "{% if __TRACE__ == "OFF" %}{% else %}{{__TRACE__}}{% endif %}";
#endif
const int DutUnifiedBase::coverage_metrics = {{__COVERAGE_METRICS__}};

std::string DutUnifiedBase::GetCoveragePath()
{
    if (!this->dut) return this->coverage_database;
#if defined(USE_VCS)
    for (int index = 1; index + 1 < this->argc; ++index) {
        if (std::strcmp(this->argv[index], "-cm_dir") == 0)
            return this->coverage_database = std::filesystem::absolute(this->argv[index + 1]).string();
    }
#elif defined(USE_UVS)
    if (coverage_metrics != 0)
        return this->coverage_database =
                   (std::filesystem::path(vcs_so_dir()) / "{{__TOP_MODULE_NAME__}}.cdb").string();
#endif
    return "";
}

DutUnifiedBase::DutUnifiedBase()
{
    this->init(0, nullptr);
}

DutUnifiedBase::DutUnifiedBase(int argc, char **argv)
{
    this->init(argc, (const char **)argv);
}

DutUnifiedBase::DutUnifiedBase(char *filename)
{
    char *name = (char *)malloc(strlen(filename) + 1);
    strcpy(name, filename);
    char *argv[] = {name};
    this->init(1, (const char **)argv);
    free(name);
};

DutUnifiedBase::DutUnifiedBase(char *filename, int argc, char **argv)
{
    char *name = (char *)malloc(strlen(filename) + 1);
    strcpy(name, filename);
    argv[0] = name;
    this->init(argc, (const char **)argv);
    free(name);
};

DutUnifiedBase::DutUnifiedBase(std::initializer_list<const char *> args)
{
    int argc          = 0;
    const char **argv = (const char **)malloc(sizeof(char *) * args.size());
    for (auto arg : args) { argv[argc++] = arg; }
    this->init(argc, argv);
    free(argv);
};

DutUnifiedBase::DutUnifiedBase(std::vector<std::string> args)
{
    int argc          = 0;
    const char **argv = (const char **)malloc(sizeof(char *)  * args.size());
    for (auto arg : args) {
        argv[argc] = (char *)malloc(arg.size() + 1);
        strcpy((char *)argv[argc], arg.c_str());
        argc++;
    }
    this->init(argc, argv);
    for (int i = 0; i < argc; i++) {
        XInfo("Initial Args %d: %s", i, argv[i]);
        free((char *)argv[i]);
    }
    free(argv);
}

void DutUnifiedBase::init(int argc, const char **argv)
{
    this->waveform_paused = 0;
    // check whether the ENABLE_XINFO is set
    const char *enable_xinfo_env = std::getenv("ENABLE_XINFO");
    if (enable_xinfo_env) {
        auto value = std::string(enable_xinfo_env);
        if (value == "1") {
            enable_xinfo = 1;
        } else if (value == "2") {
            enable_xinfo = 2;
        }
    }
    // hold argc and argv for later use
    this->argc = argc;
    this->argv = (char **)malloc(sizeof(char *) * (argc + 128));
    memset(this->argv, -1, sizeof(char *) * (argc + 128));
    for (size_t i = 0; i < argc; i++) {
        auto tsize    = strlen(argv[i]) + 32;
        this->argv[i] = (char *)malloc(tsize);
        memset(this->argv[i], 0, tsize);
        strcpy(this->argv[i], argv[i]);
    }

#if defined(USE_VCS)
    // disable ASLR to avoid VCS doing later
    // as described in issue #86, VCS will otherwise try to relaunch the process with ASLR disabled
    // in newer versions, a malformed argv will cause the relaunch to fail
    XInfo("Disabling ASLR for better compatibility with VCS");
    int rc = 0;
    int old_personality = personality(0xffffffff);
    if (old_personality != -1 && (old_personality & ADDR_NO_RANDOMIZE) == 0)
        rc = personality(old_personality | ADDR_NO_RANDOMIZE);
    if (old_personality == -1 || rc == -1) { XWarning("Failed to disable ASLR. If you encounter problems, try to disable ASLR manually."); }
#endif

    // find whether the shared library path is provided
    // share library suffix
    const std::string lib_suffix = ".{{__SHARED_LIB_SUFFIX__}}";
    if (argc == 0 || !std::string(this->argv[0]).ends_with(lib_suffix)) {
        // add the shared library path to argv
        for (int i = argc; i > 0; i--) { this->argv[i] = this->argv[i - 1]; }
        this->argv[0] = locateLibPath();
#if defined(USE_VCS)
        vcsLibPathConvert(this->argv[0]);
#endif
        this->argc++;
    }

#if defined(USE_VCS)
    if (vcs_coverage_metrics_mask != 0) {
        // argv was allocated with 128 extra slots; cap prevents silent overflow.
        const int argv_cap = this->argc + 128;
        const auto try_append = [&](const char *key, const std::string &val) {
            if (!has_argv_option(this->argc, this->argv, key)) {
                append_argv_option(this->argc, this->argv, key, argv_cap);
                append_argv_option(this->argc, this->argv, val, argv_cap);
            }
        };
        const std::string metrics = vcs_coverage_metric_string();
        if (!metrics.empty()) try_append("-cm", metrics);
        try_append("-cm_name", "{{__TOP_MODULE_NAME__}}");
        // Anchor .vdb to the .so directory so coverage is written to the
        // release dir regardless of where pytest/the test is invoked from.
        try_append("-cm_dir",
            (std::filesystem::path(vcs_so_dir()) / "{{__TOP_MODULE_NAME__}}.vdb").string());
    }
#endif

    // the main namespace instance doesn't need to load the shared library
    if (!main_ns_flag) {
        XInfo("Using main namespace");
#if defined(USE_VERILATOR)
        this->dut = new DutVerilatorBase(this->argc, this->argv);
#elif defined(USE_VCS)
        this->dut = new DutVcsBase(this->argc, this->argv);
#elif defined(USE_UVS)
        this->dut = new DutUvsBase(this->argc, this->argv);
#elif defined(USE_GSIM)
        this->dut = new DutGSimBase(this->argc, this->argv);
#endif
        main_ns_flag = true;
        lib_handle   = nullptr;
        return;
    }

#if !defined(USE_VCS) && !defined(USE_UVS)
    // get dynamic library path from argv
    if (this->argc == 0) { XFatal("Shared DPI Library Path is required for Simulator"); }

#if defined(__linux__)
    this->lib_handle = dlmopen(LM_ID_NEWLM, this->argv[0], RTLD_NOW | RTLD_DEEPBIND);
#elif defined(WIN32) || defined(_WIN32) || defined(__WIN32) && !defined(__CYGWIN__)
    XFatal("Native Windows API to load library is not supported now");
#else
    if (dlopen(this->argv[0], RTLD_NOLOAD)) {
        XFatal(
            "Dynamic multi-module is only supported in linux!\n"
            "If you want to create multiple module instances, please use `Static multi-module`"
            "(reference link: https://github.com/XS-MLVP/picker/blob/master/README.md).\n"
            "Otherwise, check whether multiple instances of the DUT class have been created."
            );
    } else {
        this->lib_handle = dlopen(this->argv[0], RTLD_NOW | RTLD_LOCAL);
    }
#endif

    if (!this->lib_handle) { XFatal("Failed to open shared DPI library %s, %s", this->argv[0], dlerror()); }
    this->lib_count++;

    // create top module
    dlcreates_t *dlcreates = (dlcreates_t *)dlsym(this->lib_handle, "dlcreates");
    if (!dlcreates) { XFatal("Failed to find dlcreates function"); }
    this->dut = dlcreates(this->argc, this->argv);
#endif
}

uint64_t DutUnifiedBase::GetDPIHandle(std::string name, int towards)
{
    return this->GetDPIHandle((char *)name.c_str(), towards);
}

uint64_t DutUnifiedBase::GetVPIFuncPtr(const char *name)
{
    return this->GetVPIFuncPtr(std::string(name));
}

uint64_t DutUnifiedBase::GetVPIFuncPtr(std::string name)
{
    void *func;
    if (this->lib_handle != nullptr) {
        func = dlsym(this->lib_handle, name.c_str());
    } else {
        func = dlsym(RTLD_DEFAULT, name.c_str());
    }
    if (func == nullptr) { XInfo("Failed to find VPI function %s", name.c_str()); }
    return (uint64_t)func;
}

uint64_t DutUnifiedBase::GetVPIHandleObj(const char *name)
{
    return this->GetVPIHandleObj(std::string(name));
}

uint64_t DutUnifiedBase::GetVPIHandleObj(std::string name)
{
    uint64_t vpi_handle = 0;
#ifndef NO_SV_VPI
    uint64_t _get_vpi_handle_name = this->GetVPIFuncPtr("vpi_handle_by_name");
    std::string scope             = name.size() > 0 ? this->dut->sv_scope + "." + name : this->dut->sv_scope;
    vpi_handle           = ((uint64_t(*)(char *, uint32_t))_get_vpi_handle_name)((char *)scope.c_str(), 0);
#endif
    return vpi_handle;
}

std::string DutUnifiedBase::GetVPIScope() const
{
#if defined(USE_VERILATOR) || defined(USE_VCS) || defined(USE_UVS)
    return this->dut->sv_scope;
#else
    return {};
#endif
}

std::vector<std::string> DutUnifiedBase::VPIInternalSignalList(char *name, int depth)
{
    return VPIInternalSignalList(std::string(name), depth);
}

std::vector<std::string> DutUnifiedBase::VPIInternalSignalList(std::string name, int depth)
{
    std::vector<std::string> res;
#ifndef NO_SV_VPI
    std::string scope = name.size() > 0 ? this->dut->sv_scope + "." + name : this->dut->sv_scope;

    // Define the VPI functions
    typedef uint64_t vpi_handle_t;
    typedef vpi_handle_t (*vpi_handle_by_name_t)(char *, vpi_handle_t);
    typedef vpi_handle_t (*vpi_get_t)(uint32_t, vpi_handle_t);
    typedef vpi_handle_t (*vpi_get_str_t)(uint32_t, vpi_handle_t);
    typedef vpi_handle_t (*vpi_scan_t)(vpi_handle_t);
    typedef vpi_handle_t (*vpi_iterate_t)(uint32_t, vpi_handle_t);
    typedef vpi_handle_t (*vpi_handle_func)(uint32_t, vpi_handle_t);

#define vpiType 1          /* type of object */
#define vpiName 2          /* local name of object */
#define vpiFullName 3      /* full hierarchical name */
#define vpiModule 32       /* module instance */
#define vpiModuleArray 112 /* module instance array */
#define vpiNet 36          /* scalar or vector net */
#define vpiNetArray 114    /* multidimensional net */
#define vpiReg 48          /* scalar or vector reg */
#define vpiRegArray 116    /* multidimensional reg */

    // Get the VPI functions
    vpi_handle_by_name_t _get_vpi_handle_name = (vpi_handle_by_name_t)this->GetVPIFuncPtr("vpi_handle_by_name");
    vpi_get_t _vpi_get                        = (vpi_get_t)this->GetVPIFuncPtr("vpi_get");
    vpi_get_str_t _vpi_get_str                = (vpi_get_str_t)this->GetVPIFuncPtr("vpi_get_str");
    vpi_scan_t _vpi_scan                      = (vpi_scan_t)this->GetVPIFuncPtr("vpi_scan");
    vpi_iterate_t _vpi_iterate                = (vpi_iterate_t)this->GetVPIFuncPtr("vpi_iterate");
    vpi_handle_func _vpi_handle               = (vpi_handle_func)this->GetVPIFuncPtr("vpi_handle");

    // Remove extra "TOP" while input name is empty(TOP)
    std::function<std::string(std::string)> remove_top = [&](std::string sig) {
#ifdef USE_VERILATOR
        return sig.substr(4);
#else
        return sig;
#endif
    };

    // Define the lambda function to traverse the VPI handle
    std::function<void(vpi_handle_t, int)> traverse = [&](vpi_handle_t handle, int depth) {
        if (depth == 0) { return; }
        vpi_handle_t vpi_handle = 0;

        // get vpi reg
        vpi_handle_t regs = _vpi_iterate(vpiReg, handle);
        while ((vpi_handle = _vpi_scan(regs)) != 0) {
            char *name = (char *)_vpi_get_str(vpiFullName, vpi_handle);
            XDebug("Found reg %s", name);
            res.push_back(remove_top(name));
        }

        // get vpi reg array
        vpi_handle_t reg_arrays = _vpi_iterate(vpiRegArray, handle);
        while ((vpi_handle = _vpi_scan(reg_arrays)) != 0) {
            char *name = (char *)_vpi_get_str(vpiFullName, vpi_handle);
            XDebug("Found reg array %s", name);
            res.push_back(remove_top(name));
        }

        // get vpi net
        vpi_handle_t nets = _vpi_iterate(vpiNet, handle);
        while ((vpi_handle = _vpi_scan(nets)) != 0) {
            char *name = (char *)_vpi_get_str(vpiFullName, vpi_handle);
            XDebug("Found net %s", name);
            res.push_back(remove_top(name));
        }

        // get vpi net array
        vpi_handle_t net_arrays = _vpi_iterate(vpiNetArray, handle);
        while ((vpi_handle = _vpi_scan(net_arrays)) != 0) {
            char *name = (char *)_vpi_get_str(vpiFullName, vpi_handle);
            XDebug("Found net array %s", name);
            res.push_back(remove_top(name));
        }

        // get vpi module
        vpi_handle_t modules = _vpi_iterate(vpiModule, handle);
        while ((vpi_handle = _vpi_scan(modules)) != 0) {
            char *name = (char *)_vpi_get_str(vpiFullName, vpi_handle);
            XDebug("Found module %s", name);
            traverse(vpi_handle, depth - 1);
        }

        // get vpi module array
        vpi_handle_t module_arrays = _vpi_iterate(vpiModuleArray, handle);
        while ((vpi_handle = _vpi_scan(module_arrays)) != 0) {
            char *name = (char *)_vpi_get_str(vpiFullName, vpi_handle);
            XDebug("Found module array %s", name);
            traverse(vpi_handle, depth - 1);
        }
    };

    // Start iterating the initial scope
    vpi_handle_t vpi_handle = _get_vpi_handle_name((char *)scope.c_str(), 0);
    XDebug("Traversing %s %d", scope.c_str(), depth);
    if (vpi_handle == 0) { XInfo("Failed to find VPI handle %s", scope.c_str()); return res; }
    XDebug("Found VPI handle 0x%llx, type %lld", vpi_handle, _vpi_get(vpiType, vpi_handle));

    // Traverse the VPI handle
    traverse(vpi_handle, depth);
#endif
    return res;
}

std::string DutUnifiedBase::GetXSignalCFGPath()
{
    char *path = locateLibPath();
    std::filesystem::path p(path);
    std::string parent = p.parent_path().string().empty() ? "." : p.parent_path().string();
    free(path);
    return  parent + "/{{__TOP_MODULE_NAME__}}.xscfg";
}

uint64_t DutUnifiedBase::GetXSignalCFGBasePtr()
{
#ifdef USE_VERILATOR
    if(0 == strcmp("{{__RW_TYPE__}}", "MEM_DIRECT")){
        return (uint64_t)((V{{__TOP_MODULE_NAME__}} *)(this->dut->top))->rootp;
    }
#endif
#ifdef USE_GSIM
    if(0 == strcmp("{{__RW_TYPE__}}", "MEM_DIRECT")){
        return (uint64_t)(this->dut->top);
    }
#endif
    return 0;
}

uint64_t DutUnifiedBase::GetDPIHandle(char *name, int towards)
{
    char *func_name = (char *)malloc(strlen(name) + 128);
    if (towards == 0) {
        sprintf(func_name, "get_%sxx{{__LIB_DPI_FUNC_NAME_HASH__}}", name);
    } else if (towards == 1) {
        sprintf(func_name, "set_%sxx{{__LIB_DPI_FUNC_NAME_HASH__}}", name);
    } else if (towards == -1) {
        strcpy(func_name, name);
    } else {
        XFatal("Invalid DPI function request %s %d", name, towards);
    }

    void *func;
    if (this->lib_handle != nullptr) {
        func = dlsym(this->lib_handle, func_name);
    } else {
        func = dlsym(RTLD_DEFAULT, func_name);
    }

#ifdef USE_VERILATOR
    // Older Verilator releases encode consecutive underscores in DPI export
    // symbols (e.g. get__pin -> get___05Fpin). Newer releases keep the declared
    // C name, so only try the legacy spelling after an exact lookup fails.
    if (func == nullptr) {
        std::string legacy_name = func_name;
        size_t pos = 0;
        while ((pos = legacy_name.find("__", pos)) != std::string::npos) {
            legacy_name.replace(pos, 2, "___05F");
            pos += 6;
        }
        if (legacy_name != func_name) {
            func = dlsym(this->lib_handle != nullptr ? this->lib_handle : RTLD_DEFAULT, legacy_name.c_str());
        }
    }
#endif

    // internal only support read
    if (func == nullptr && towards == 0) { XFatal("Failed to find DPI function %s", func_name); }
    free(func_name);
    return (uint64_t)func;
}
int DutUnifiedBase::simStep(bool dump)
{
    return this->simStep(1, dump);
}
int DutUnifiedBase::simStep(uint64_t cycle, bool dump)
{
    return this->dut->Step(cycle, dump);
}
int DutUnifiedBase::xcommStep(uint64_t base_ptr, uint64_t cycle, bool dump)
{
    DutUnifiedBase *dut = (DutUnifiedBase *)base_ptr;
    return dut->simStep(cycle, dump);
}
int DutUnifiedBase::RefreshComb()
{
    return this->simStep(1, 0);
}
int DutUnifiedBase::Finish()
{
    if (!this->dut) { return 0; }
    this->coverage_database = this->GetCoveragePath();
    const int status = this->dut->Finish();
    delete this->dut;
    this->dut = nullptr;
    // this class maintain the other namespace
    if (this->lib_handle != nullptr) {
        dlclose(this->lib_handle);
        this->lib_count--;
    } else { // this class is using the main namespace
        this->main_ns_flag = false;
    }
    for (int i = 0; i < this->argc; i++) { free(this->argv[i]); }
    free(this->argv);
    this->argv = nullptr;

    return status;
}
void DutUnifiedBase::SetCoverage(const std::string filename)
{
    return this->dut->SetCoverage(filename.c_str());
}
void DutUnifiedBase::SetCoverage(const char *filename)
{
    return this->dut->SetCoverage(filename);
}
void DutUnifiedBase::ResetCoverage()
{
    return this->dut->ResetCoverage();
}
int DutUnifiedBase::GetCovMetrics()
{
    return DutUnifiedBase::coverage_metrics;
}
void DutUnifiedBase::atClone()
{
    if (this->dut) {
        this->dut->atClone();
    }
}
void DutUnifiedBase::SetWaveform(const char *filename)
{
    this->dut->SetWaveform(filename);
#if defined(USE_GSIM) && defined(GSIM_TRACE_FST)
    this->waveform_paused = 0;
#endif
}
void DutUnifiedBase::SetWaveform(const std::string filename)
{
    return this->SetWaveform(filename.c_str());
}
std::string DutUnifiedBase::GetWaveFormat()
{
    return std::string(DutUnifiedBase::waveform_format);
}
void DutUnifiedBase::FlushWaveform()
{
    return this->dut->FlushWaveform();
}
bool DutUnifiedBase::ResumeWaveformDump()
{
#if !defined(USE_GSIM) || defined(GSIM_TRACE_FST)
    this->waveform_paused = 0;
#endif
    return this->dut->ResumeWaveformDump();
}
bool DutUnifiedBase::PauseWaveformDump()
{
#if !defined(USE_GSIM) || defined(GSIM_TRACE_FST)
    this->waveform_paused = 1;
#endif
    return this->dut->PauseWaveformDump();
}
int DutUnifiedBase::WaveformPaused()
{
    return this->waveform_paused;
}
void DutUnifiedBase::WaveformEnable(bool enable)
{
    this->dut->WaveformEnable(enable);
#if defined(USE_GSIM) && defined(GSIM_TRACE_FST)
    this->waveform_paused = !enable;
#endif
}
int DutUnifiedBase::CheckPoint(const char *filename)
{
    return this->dut->CheckPoint(filename);
}

int DutUnifiedBase::CheckPoint(const std::string filename)
{
    return this->dut->CheckPoint(filename.c_str());
}

int DutUnifiedBase::Restore(const char *filename)
{
    return this->dut->Restore(filename);
}

int DutUnifiedBase::Restore(const std::string filename)
{
    return this->dut->Restore(filename.c_str());
}

uint64_t DutUnifiedBase::NativeSignalAddr(const char *name)
{
    return this->dut->NativeSignalAddr(name);
}


DutUnifiedBase::~DutUnifiedBase()
{
    // Clean up the new instance with the shared library
    this->Finish();
}
