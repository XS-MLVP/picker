#include "codegen/mem_direct.hpp"
#include "codegen/render_tags.hpp"
#include "codegen/lib.hpp"
#include "../build/ninja.hpp"

namespace picker { namespace codegen {

    // Each translation unit includes the full simulator header, so keep the
    // file size independent of the function size. GCC's expand pass tracks
    // conflicts between stack slots within a function; batching the records
    // limits the number of std::string/vector lifetimes it must consider.
    static constexpr size_t variables_per_file = 5000;
    static constexpr size_t variables_per_function = 250;

    static const std::string variable_info_template =
        "    cpp_variableInfo {{var_hash}} = {\"{{var_name}}\", \"{{var_type}}\", {{var_width}}, {{var_array_size}}, (uint64_t)&(base.{{var_raw_name}}) - (uint64_t)&base, {{var_dimensions}}, {{var_strides}}, {{var_mem_bytes}}, {{var_layout}}, {{var_error}}, {{var_groups}} };\n"
        "    all_vars.push_back({{var_hash}});\n";

    static const std::string scalar_info_template =
        "    register_scalar_variable(\"{{var_name}}\", \"{{var_type}}\", {{var_width}}, "
        "(uint64_t)&(base.{{var_raw_name}}) - (uint64_t)&base, sizeof(base.{{var_raw_name}}), "
        "{{var_layout}}, {{var_error}});\n";

    std::string replace_dot(const std::string &varName)
    {
        // __DOT__ -> .  , fast mode
        std::string out;
        out.reserve(varName.size());
        for (size_t i = 0; i < varName.size(); i++) {
            if (i + 6 < varName.size() && varName[i] == '_' && varName[i + 1] == '_' && varName[i + 2] == 'D'
                && varName[i + 3] == 'O' && varName[i + 4] == 'T' && varName[i + 5] == '_' && varName[i + 6] == '_') {
                out.push_back('.');
                i += 6;
            } else {
                out.push_back(varName[i]);
            }
        }
        return out;
    }

    static void generate_offset(const std::vector<cpp_variableInfo> &variables,
                                std::vector<std::vector<std::string>> &offset_files,
                                std::string &offset_funcs, std::string &offset_funcs_define)
    {
        inja::Environment env;
        const auto scalar_template = env.parse(scalar_info_template);
        const auto record_template = env.parse(variable_info_template);
        nlohmann::json data;

        for (size_t i = 0; i < variables.size(); ++i) {
            const auto index_in_file = i % variables_per_file;
            if (index_in_file == 0) offset_files.emplace_back();
            auto &chunks = offset_files.back();
            if (index_in_file % variables_per_function == 0) chunks.emplace_back();

            const auto &var = variables[i];
            data["var_raw_name"]   = var.name;
            data["var_name"]       = var.public_name.empty() ? replace_dot(var.name) : var.public_name;
            data["var_type"]       = var.type;
            data["var_width"]      = var.width;
            data["var_layout"] = nlohmann::json(var.layout).dump();
            data["var_error"] = nlohmann::json(var.view_error).dump();
            bool reuse_storage = false;
            if (var.native_groups.size() == 1 && var.width > 0) {
                const auto &group = var.native_groups.front();
                auto first_member = var.name;
                for (size_t d = 0; d < var.array_dimensions.size(); ++d) first_member += "[0]";
                reuse_storage = group.member == first_member && group.width == var.width &&
                                group.dimensions == var.array_dimensions;
            }
            // A scalar with no separate bindings needs only literals and the
            // native offset/size here. Its layout ID and diagnostic still go
            // through the same record format as arrays and groups.
            if (var.array_size == 0 && var.array_dimensions.empty() && (var.native_groups.empty() || reuse_storage)) {
                chunks.back() += env.render(scalar_template, data);
                continue;
            }

            data["var_hash"] = "hash_" + std::to_string(std::hash<std::string>{}(var.public_name.empty() ? var.name : var.public_name));
            std::string groups = "{";
            for (const auto &group : var.native_groups) {
                if (reuse_storage) break; // Only a type reference is new for ordinary native values.
                if (groups.size() > 1) groups += ", ";
                groups += "{" + nlohmann::json(group.path).dump() + ", " + std::to_string(group.width) +
                    ", sizeof(base." + group.member + "), (uint64_t)&(base." + group.member + ") - (uint64_t)&base, {";
                for (size_t i = 0; i < group.dimensions.size(); ++i) {
                    if (i) groups += ", ";
                    groups += std::to_string(group.dimensions[i]);
                }
                groups += "}, {";
                for (size_t i = 0; i < group.strides.size(); ++i) {
                    if (i) groups += ", ";
                    groups += "sizeof(base." + group.strides[i] + ")";
                }
                groups += "}}";
            }
            data["var_groups"] = groups + "}";
            data["var_array_size"] = var.array_size;
            std::string dimensions = "{", strides = "{", member = "base." + var.name;
            for (size_t dimension = 0; dimension < var.array_dimensions.size(); ++dimension) {
                if (dimension) { dimensions += ", "; strides += ", "; }
                dimensions += std::to_string(var.array_dimensions[dimension]);
                member += "[0]";
                strides += "sizeof(" + member + ")";
            }
            data["var_dimensions"] = dimensions + "}";
            data["var_strides"] = strides + "}";
            data["var_mem_bytes"] = "sizeof(" + member + ")";
            chunks.back() += env.render(record_template, data);
        }
        for (size_t i = 0; i < offset_files.size(); ++i) {
            const auto name = "render_variable_info_" + std::to_string(i);
            offset_funcs += "    " + name + "(base);\n";
            offset_funcs_define += "void " + name + "(BaseType &base);\n";
        }
    }

    static void write_offset_files(const std::vector<std::vector<std::string>> &offset_files, const std::string &dst_dir,
                                   const std::string &prefix)
    {
        // Each file is emitted directly: a two-pass regex/inja expansion made
        // the generated function name impossible to follow from the template.
        // Write into the destination after rendering source templates: the emitted C++
        // contains nested braces such as {{".field", 1, ...}} for struct
        // layouts, which inja would otherwise parse as a template expression.
        for (size_t i = 0; i < offset_files.size(); ++i) {
            const auto path = dst_dir + "/" + prefix + std::to_string(i) + ".cpp";
            std::string source = "#include \"gen_addr.hpp\"\n\n";
            std::string calls;
            const auto &chunks = offset_files[i];
            for (size_t j = 0; j < chunks.size(); ++j) {
                const auto name = "render_variable_info_chunk_" + std::to_string(j);
                source += "static void " + name + "(BaseType &base)\n{\n";
                source += chunks[j];
                source += "}\n\n";
                calls += "    " + name + "(base);\n";
            }
            source += "void render_variable_info_" + std::to_string(i) + "(BaseType &base)\n{\n" + calls + "}\n";
            write_file(path, source);
        }
    }

    size_t render_md_addr_generator(const std::vector<cpp_variableInfo> &variables, picker::export_opts &opts,
                                    const nlohmann::json &types, bool standalone)
    {
        if (variables.empty()) { return 0; }
        inja::Environment env;
        nlohmann::json data;
        std::string erro_message;
        std::vector<std::vector<std::string>> offset_files;
        std::string offset_funcs, offset_funcs_define; // Calls and declarations for the generated offset functions.
        const std::filesystem::path source = opts.source_dir;
        const auto rules = source.parent_path() / "lib/rules";
        std::string dst_dir = opts.target_dir;
        if (!std::filesystem::create_directories(dst_dir)) { PK_FATAL("Target directory already exists: %s", dst_dir.c_str()); }
        generate_offset(variables, offset_files, offset_funcs, offset_funcs_define);
        data[tags::top_module_name] = opts.source_module_name_list[0];
        data[tags::native_type_ids] = nlohmann::json::array();
        for (const auto &[id, type] : types.items()) data[tags::native_type_ids].push_back(nlohmann::json(id).dump());
        data[tags::render_variable_info_sub]        = "    // generated by codegen\n" + offset_funcs;
        data[tags::render_variable_info_sub_define] = offset_funcs_define;
        auto cpplib_location = picker::get_xcomm_lib("lib", erro_message);
        if (cpplib_location.empty()) { PK_FATAL("%s", erro_message.c_str()); }
        data[tags::xspcomm_lib]     = cpplib_location;
        data[tags::xspcomm_include] = picker::get_xcomm_lib("include", erro_message);
        data[tags::simulator]       = opts.sim;
        for (auto name : {"gen_addr.hpp", "gen_addr.cpp"})
            export_template_file(source / name, std::filesystem::path(dst_dir) / name, data, env);
        const bool ninja = std::filesystem::is_regular_file(source / "probe.ninja");
        const bool config_build = has_build_config(rules);
        if (standalone && !ninja) export_template_file(source / "Makefile", dst_dir + "/Makefile", data, env, config_build);
        if (standalone && !ninja && std::filesystem::exists(source / "standalone.py")) {
            for (auto name : {"standalone.py", "native.py", "build.ninja", "sources.ninja"})
                export_template_file(source / name, std::filesystem::path(dst_dir) / name, data, env, config_build);
            export_template_file(rules / "common.py", dst_dir + "/common.py", data, env, config_build);
            const nlohmann::json config = {{"top", opts.source_module_name_list[0]}, {"sim", opts.sim},
                                           {"lib", cpplib_location}, {"include", data.at(tags::xspcomm_include)}};
            write_file(dst_dir + "/probe.json", config.dump(2) + "\n");
        }
        // After rendering: these files are final C++, not templates.
        const auto prefix = ninja || std::filesystem::is_regular_file(rules / "configure.py") ? "offsets_" : "gen_addr_sub_";
        write_offset_files(offset_files, dst_dir, prefix);
        if (standalone && ninja) build::export_probe(opts,offset_files.size());
        return offset_files.size();
    }

}}; // namespace picker::codegen
