#include "ninja.hpp"
#include "picker.hpp"
#include <algorithm>
#include <cerrno>
#include <cctype>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <unistd.h>
#ifdef __linux__
#include <sched.h>
#endif

namespace picker::build {

static std::string escape(const std::string &s, const std::string &special, char prefix)
{
    if (s.find_first_of("\r\n") != s.npos) throw std::runtime_error("Newline in a build argument: " + s);
    std::string result;
    for (char c : s) {
        if (special.find(c) != special.npos) result += prefix;
        result += c;
    }
    return result;
}

std::string value(const std::string &s)
{
    return escape(s, "$", '$');
}
std::string path_token(const fs::path &p)
{
    return escape(p.string(), " $:", '$');
}

std::string shell_arg(const std::string &s)
{
    if (!s.empty()
        && s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_@%+=:,./-") == s.npos)
        return s;
    std::string quoted = "'";
    for (char c : s) {
        if (c == '\'')
            quoted += "'\\''";
        else
            quoted += c;
    }
    return quoted + "'";
}

std::string arguments(const Words &words)
{
    std::string result;
    for (const auto &word : words) {
        if (!result.empty()) result += ' ';
        result += value(shell_arg(word));
    }
    return result;
}

Words split_flags(const std::string &text)
{
    Words words;
    std::string word;
    char quote   = 0;
    bool started = false;
    for (size_t i = 0; i < text.size(); ++i) {
        char c = text[i];
        if (!quote && (std::isspace(static_cast<unsigned char>(c)) || c == ';')) {
            if (started) words.push_back(word);
            word.clear();
            started = false;
            continue;
        }
        started = true;
        if (quote && c == quote)
            quote = 0;
        else if (!quote && (c == '\'' || c == '"'))
            quote = c;
        else if (c == '\\' && quote != '\''
                 && (!quote || (i + 1 < text.size() && (text[i + 1] == '"' || text[i + 1] == '\\')))) {
            if (++i == text.size()) throw std::runtime_error("Trailing backslash in flags: " + text);
            word += text[i];
        } else
            word += c;
    }
    if (quote) throw std::runtime_error("Unclosed quote in flags: " + text);
    if (started) words.push_back(word);
    return words;
}

std::string read(const fs::path &path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("Cannot read " + path.string());
    return {std::istreambuf_iterator<char>(in), {}};
}

bool write_changed(const fs::path &path, const std::string &text)
{
    if (fs::is_regular_file(path) && fs::file_size(path) == text.size() && read(path) == text) return false;
    if (!path.parent_path().empty()) fs::create_directories(path.parent_path());
    std::string tmp = path.string() + ".XXXXXX";
    int fd          = mkstemp(tmp.data());
    if (fd < 0) throw std::runtime_error("Cannot create " + tmp);
    size_t written = 0;
    while (written < text.size()) {
        ssize_t n = ::write(fd, text.data() + written, text.size() - written);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        written += size_t(n);
    }
    if (close(fd) != 0 || written != text.size() || ::rename(tmp.c_str(), path.c_str()) != 0) {
        ::unlink(tmp.c_str());
        throw std::runtime_error("Cannot publish " + path.string());
    }
    return true;
}

void dependencies(const fs::path &file, const fs::path &target, const Words &inputs)
{
    auto token       = [](const std::string &s) { return escape(value(s), " \\#", '\\'); };
    std::string line = token(target.string()) + ':';
    for (const auto &p : std::set<std::string>(inputs.begin(), inputs.end())) line += " " + token(p);
    write_changed(file, line + "\n");
}

std::string output(const Words &command)
{
    std::string invocation;
    for (const auto &arg : command) invocation += shell_arg(arg) + ' ';
    FILE *pipe = popen(invocation.c_str(), "r");
    if (!pipe) throw std::runtime_error("Could not run " + invocation);
    std::string text;
    char buf[1024];
    while (fgets(buf, sizeof(buf), pipe)) text += buf;
    if (pclose(pipe) != 0) throw std::runtime_error("Command failed: " + invocation);
    return text.substr(0, text.find_last_not_of(" \t\r\n") + 1);
}

std::string env(const char *name, const std::string &fallback)
{
    const char *v = getenv(name);
    return v ? v : fallback;
}

std::string picker_executable()
{
    return appimage::is_running_as_appimage() ? env("APPIMAGE", get_executable_path()) : get_executable_path();
}

fs::path executable(const std::string &name)
{
    auto usable = [](const fs::path &p) { return fs::is_regular_file(p) && access(p.c_str(), X_OK) == 0; };
    if (name.find('/') != name.npos) return usable(name) ? fs::absolute(name) : fs::path{};
    std::istringstream paths(env("PATH"));
    std::string dir;
    while (std::getline(paths, dir, ':')) {
        auto p = fs::path(dir) / name;
        if (usable(p)) return fs::absolute(p);
    }
    return {};
}

Words sdk_files(const fs::path &root, const fs::path &dest, std::ostream &graph, Words &dirs)
{
    Words files;
    if (!fs::is_directory(root)) return files;
    dirs.push_back(root.string());
    for (auto it = fs::recursive_directory_iterator(root); it != fs::recursive_directory_iterator(); ++it) {
        if (it->is_directory()) {
            if (it->path().filename() == "__pycache__")
                it.disable_recursion_pending();
            else
                dirs.push_back(it->path().string());
        } else if (it->is_regular_file())
            files.push_back(it->path().string());
    }
    std::sort(files.begin(), files.end());
    for (auto &file : files) {
        const auto target = (dest / fs::path(file).lexically_relative(root)).lexically_normal();
        graph << "build " << path_token(target) << ": copy " << path_token(file) << '\n';
        file = target.string();
    }
    return files;
}

unsigned cpu_count()
{
    unsigned count = std::max(1u, std::thread::hardware_concurrency());
#ifdef __linux__
    cpu_set_t cpus;
    if (sched_getaffinity(0, sizeof(cpus), &cpus) == 0) count = std::max(1, CPU_COUNT(&cpus));

    // A container may have affinity to every host CPU but a much smaller CPU quota.
    // In cgroup v2 the tightest numeric cpu.max on the path to the root wins.
    std::ifstream membership("/proc/self/cgroup");
    for (std::string line; std::getline(membership, line);) {
        if (!line.starts_with("0::/")) continue;
        auto group = fs::path(line.substr(3)).lexically_normal();
        for (;;) {
            std::ifstream limit(fs::path("/sys/fs/cgroup") / group.relative_path() / "cpu.max");
            uint64_t quota, period;
            if (limit >> quota >> period && quota && period)
                count = std::min<uint64_t>(count, 1 + (quota - 1) / period);
            if (group == group.root_path()) break;
            group = group.parent_path();
        }
        break;
    }
#endif
    return count;
}

std::string Options::get(const std::string &key, const std::string &fallback) const
{
    const auto it = find(key);
    return it == end() ? fallback : it->second;
}

bool Options::enabled(const std::string &key) const
{
    auto flag = get(key);
    std::transform(flag.begin(), flag.end(), flag.begin(), [](unsigned char c) { return std::tolower(c); });
    return flag == "1" || flag == "true" || flag == "on";
}

int inputs(const Words &args)
{
    if (args.empty() || args.front() == "--help") {
        std::puts(
            "picker inputs {dut|ports|probe|uvm|rtl-deps|archive-deps|verilator-version} [name=value ...] [-- arguments ...]\nUsed by the build.ninja of an exported project.");
        return args.empty() ? 1 : 0;
    }
    Options opts;
    for (auto it = args.begin() + 1; it != args.end(); ++it) {
        if (*it == "--") {
            opts.positional.assign(it + 1, args.end());
            break;
        }
        auto pos = it->find('=');
        if (pos == it->npos) throw std::invalid_argument("Expected name=value, got " + *it);
        opts[it->substr(0, pos)] = it->substr(pos + 1);
    }
    if (args[0] == "dut")
        dut_inputs(opts);
    else if (args[0] == "ports")
        read_ports(opts);
    else if (args[0] == "probe")
        probe_inputs(opts);
    else if (args[0] == "uvm")
        uvm_inputs(opts);
    else if (args[0] == "rtl-deps")
        rtl_deps(opts);
    else if (args[0] == "archive-deps")
        archive_deps(opts);
    else if (args[0] == "verilator-version")
        check_verilator(opts);
    else
        throw std::invalid_argument("Unknown build input task: " + args[0]);
    return 0;
}

static constexpr std::string_view input_marker = "\n# Resolved build inputs\n";
void manifest(const std::string &settings, const std::string &inputs, const fs::path &directory)
{
    write_changed(directory / "build.ninja", settings + std::string(input_marker) + inputs);
}

std::string settings_prefix()
{
    const std::string text = read("build.ninja");
    const auto at          = text.find(input_marker);
    if (at == text.npos) throw std::runtime_error("Missing Picker input section in build.ninja");
    return text.substr(0, at);
}
} // namespace picker::build
