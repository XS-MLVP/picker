#pragma once

#include "picker.hpp"
#include "codegen/names.hpp"
#include "parser/sv.hpp"
#include "parser/firrtl.hpp"

namespace picker { namespace codegen {

    /// @brief render all files in src_dir to dst_dir recursively
    /// @param src_dir
    /// @param dst_dir
    /// @param data
    /// @param env
    void recursive_render(std::string &src_dir, std::string &dst_dir, nlohmann::json &data, inja::Environment &env);

    void export_language_package(const std::filesystem::path &source, const std::filesystem::path &destination,
                                 nlohmann::json &data);

    bool has_build_config(const std::filesystem::path &rules);
    void rebuild_port_database(export_opts &opts, const std::filesystem::path &path);

    // Build assets are copied verbatim; only source templates and legacy custom templates use Inja.
    void export_template_file(const std::filesystem::path &source, const std::filesystem::path &destination,
                              const nlohmann::json &data, inja::Environment &env, bool verbatim = false);

    std::string signal_name(const picker::sv_signal_define &pin);

    // Bind leaves to xcomm's shared indexed DPI/native array backend.
    std::string render_array_binding(const picker::sv_signal_define &pin, const std::string &language,
                                     const std::string &element);
    void configure_array_bindings(const std::vector<picker::sv_signal_define> &pins, const picker::export_opts &opts,
                                  nlohmann::json &data);

    // Add language-native array views over the already bound XData elements.
    bool render_array_ports(const std::vector<picker::sv_signal_define> &pins, const std::string &language,
                            std::string &declarations, std::string &initialization,
                            const MemberNames *names = nullptr);

    /// @brief render all svdpi files, build related files and copy other files
    /// @param opts
    /// @param external_pin
    /// @param internal_pin
    std::vector<picker::sv_signal_define> lib(picker::export_opts &opts,
                                              const std::vector<picker::sv_module_define> sv_module_result,
                                              const std::vector<picker::sv_signal_define> &internal_pin,
                                              nlohmann::json &signal_tree_json);

    using native_func = void (*)(picker::export_opts &opts, std::vector<picker::sv_signal_define> external_pin,
                std::vector<picker::sv_signal_define> internal_signal, nlohmann::json &result);

    native_func get_native_signal_processer(picker::export_opts &opts, nlohmann::json &result);
}} // namespace picker::codegen
