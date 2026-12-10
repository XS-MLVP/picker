#pragma once
#include "picker.hpp"

namespace picker { namespace codegen {

    std::string replace_dot(const std::string &varName);
    size_t render_md_addr_generator(const std::vector<cpp_variableInfo> &variables, picker::export_opts &opts,
                                    const nlohmann::json &types, bool standalone);
    
}}; // namespace picker::codegen
