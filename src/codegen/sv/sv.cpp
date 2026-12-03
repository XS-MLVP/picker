#include "codegen/sv.hpp"
#include "codegen/render_tags.hpp"
#include "codegen/sv/aggregate.hpp"
#include "codegen/sv/templates.hpp"
#include "codegen/sv/waveform.hpp"
#include <limits>

namespace picker { namespace codegen {

    namespace sv {

        // Named parameter assignments in the same layout as pin_connect. Empty
        // when the module needs no explicit assignments, which keeps generated
        // output for all-default modules byte-for-byte unchanged.
        std::string render_module_parameters(const std::vector<picker::sv_parameter_define> &parameters)
        {
            if (parameters.empty()) { return ""; }
            std::string result = " #(\n";
            for (size_t i = 0; i < parameters.size(); ++i) {
                result += "    ." + parameters[i].name + "(" + parameters[i].value + ")";
                result += i + 1 == parameters.size() ? "\n" : ",\n";
            }
            result += " )";
            return result;
        }

        /// @brief Export external pin for verilog render, contains pin connect,
        /// @param pin
        /// @param pin_connect
        /// @param logic
        /// @param wire
        /// @param dpi_export
        /// @param dpi_impl
        std::vector<picker::sv_signal_define>
        render_external_pin(std::vector<picker::sv_module_define> sv_module_result, std::string &inner_modules, 
                            std::string &logic, std::string &wire, std::string &dpi_export, std::string &dpi_impl,
                            SignalAccessType rw_type)
        {
            std::vector<picker::sv_signal_define> ret;
            inja::Environment env;
            std::set<std::string> declared_pins;
            std::set<std::string> reserved_pins;
            for (const auto &module : sv_module_result) {
                for (int instance = 0; instance < module.module_nums; ++instance) {
                    std::string prefix;
                    if (sv_module_result.size() != 1 || module.module_nums != 1) { prefix = module.module_name + "_"; }
                    if (module.module_nums != 1) { prefix += std::to_string(instance) + "_"; }
                    for (const auto &pin : module.pins) { reserved_pins.insert(prefix + pin.logic_pin); }
                }
            }
            size_t element_number = 0;
            auto module_diffs = sv_module_result.size();
            for (int diff_index = 0; diff_index < module_diffs; diff_index++) {
                auto &module = sv_module_result[diff_index];
                PK_DEBUG("module_name: %s, module_nums: %d", module.module_name.c_str(), module.module_nums);
                const auto module_params = render_module_parameters(module.parameters);
                for (int count_index = 0; count_index < module.module_nums; count_index++) {
                    nlohmann::json data;
                    std::string pin_connect, pin_prefix;
                    auto &pin = module.pins;
                    if (module_diffs != 1 || module.module_nums != 1) pin_prefix = module.module_name + "_";
                    if (module.module_nums != 1) {
                        pin_prefix += std::to_string(count_index) + "_";
                        data["module_subfix"] = "_" + std::to_string(count_index);
                    } else
                        data["module_subfix"] = "";
                    data["module_name"] = module.module_name;
                    data["module_params"] = module_params;
                    PK_DEBUG("module_subfix: %s, pin_prefix: %s", data["module_subfix"].dump().c_str(),
                             pin_prefix.c_str());
                    auto declare_pin = [&]() {
                        const auto name = data["logic_pin"].get<std::string>();
                        if (!declared_pins.insert(name).second) {
                            PK_FATAL("Exported port name collision: %s", name.c_str());
                        }
                        logic += env.render(templates::logic_pin_declaration, data);
                        wire += env.render(templates::wire_pin_declaration, data);
                    };
                    auto export_pin = [&](const picker::sv_signal_define &flat_pin) {
                        ret.push_back(flat_pin);
                        if (rw_type == SignalAccessType::MEM_DIRECT || !flat_pin.array_name.empty()) { return; }
                        data["pin_func_name"] = str_replace_all(flat_pin.logic_pin, ".", "_");
                        dpi_export += env.render(templates::dpi_get_export, data);
                        dpi_impl += env.render(templates::dpi_get_impl, data);
                        if (flat_pin.logic_pin_type != "output") {
                            dpi_export += env.render(templates::dpi_set_export, data);
                            dpi_impl += env.render(templates::dpi_set_impl, data);
                        }
                    };
                    for (int i = 0; i < pin.size(); i++) {
                        picker::sv_signal_define temp_pin = pin[i];
                        temp_pin.logic_pin                = pin_prefix + pin[i].logic_pin;
                        if (pin[i].type_layout) {
                            if (!declared_pins.insert(temp_pin.logic_pin).second)
                                PK_FATAL("Exported port name collision: %s", temp_pin.logic_pin.c_str());
                            pin_connect += "    ." + pin[i].logic_pin + "(" + temp_pin.logic_pin + "),\n";
                            auto aggregate = render_aggregate_port(
                                pin[i], temp_pin.logic_pin,
                                module.module_name + data["module_subfix"].get<std::string>(), rw_type,
                                reserved_pins, element_number);
                            logic += aggregate.logic;
                            wire += aggregate.wire;
                            dpi_export += aggregate.dpi_export;
                            dpi_impl += aggregate.dpi_implementation;
                            for (auto &leaf : aggregate.pins) ret.push_back(std::move(leaf));
                            continue;
                        }
                        data["io_type"]                    = pin[i].logic_pin_type;
                        data["raw_pin"]                    = pin[i].logic_pin;
                        data["logic_pin"]                  = temp_pin.logic_pin;
                        data["logic_pin_type"]             = pin[i].logic_pin_type;
                        data["pin_func_name"]              = str_replace_all(temp_pin.logic_pin, ".", "_");
                        data[tags::lib_dpi_func_name_hash] = std::string(lib_random_hash);
                        const auto value_arg = dpi_argument_name(temp_pin.logic_pin, "value");
                        data["dpi_value_arg"] = value_arg;
                        data["dpi_set_rhs"] = value_arg;
                        // Set empty or [hb:lb] for verilog render
                        data["logic_pin_length"] = pin[i].logic_pin_hb == -1 ?
                                                       "" :
                                                       "[" + std::to_string(pin[i].logic_pin_hb) + ":"
                                                            + std::to_string(pin[i].logic_pin_lb) + "]";
                        std::string dimensions;
                        for (const auto &[left, right] : pin[i].unpacked_dimensions) {
                            dimensions += " [" + std::to_string(left) + ":" + std::to_string(right) + "]";
                        }
                        data["unpacked_dimensions"] = dimensions;
                        data["logic_pin_data_type"] = dimensions.empty() ? "logic" : pin[i].unpacked_element_type;
                        data["wire_pin_data_type"] = dimensions.empty() ? "wire" :
                            str_replace_all(pin[i].unpacked_element_type, "logic", "wire");
                        pin_connect += env.render(templates::pin_connect, data);
                        declare_pin();
                        if (pin[i].unpacked_dimensions.empty()) {
                            export_pin(temp_pin);
                            continue;
                        }

                        if (rw_type == SignalAccessType::DPI) {
                            const auto index_arg = dpi_argument_name(temp_pin.logic_pin, "index");
                            data["dpi_index_arg"] = index_arg;
                            // One indexed accessor pair per array, regardless of element count.
                            // The flat index follows declaration order (last dimension fastest).
                            int64_t size = 1;
                            std::vector<int64_t> strides(pin[i].unpacked_dimensions.size());
                            for (size_t d = strides.size(); d-- > 0;) {
                                strides[d] = size;
                                const auto [left, right] = pin[i].unpacked_dimensions[d];
                                const int64_t length = std::abs(int64_t(left) - right) + 1;
                                if (size > std::numeric_limits<int>::max() / length) {
                                    PK_FATAL("DPI array %s exceeds the supported int index range", temp_pin.logic_pin.c_str());
                                }
                                size *= length;
                            }
                            std::string element = temp_pin.logic_pin;
                            for (size_t d = 0; d < strides.size(); ++d) {
                                const auto [left, right] = pin[i].unpacked_dimensions[d];
                                const auto length = std::abs(int64_t(left) - right) + 1;
                                element += "[" + std::to_string(left);
                                if (length > 1) {
                                    element += std::string(left <= right ? " + " : " - ")
                                               + "((" + index_arg + " / " + std::to_string(strides[d]) + ") % "
                                               + std::to_string(length) + ")";
                                }
                                element += "]";
                            }
                            data["logic_pin"] = element;
                            data["array_size"] = size;
                            dpi_export += env.render(templates::dpi_get_export, data);
                            dpi_impl += env.render(templates::dpi_array_get_impl, data);
                            if (temp_pin.logic_pin_type != "output") {
                                dpi_export += env.render(templates::dpi_set_export, data);
                                dpi_impl += env.render(templates::dpi_array_set_impl, data);
                            }
                        }

                        // Only flatten the binding metadata. RTL storage stays an array;
                        // leaves bind through the shared indexed backend.
                        auto flat_pin = temp_pin;
                        flat_pin.array_name = temp_pin.logic_pin;
                        std::function<void(size_t)> render_elements =
                            [&](size_t dimension) {
                                if (dimension == pin[i].unpacked_dimensions.size()) {
                                    std::string name;
                                    do {
                                        name = "_picker_array_" + std::to_string(element_number++);
                                    } while (reserved_pins.contains(name));
                                    flat_pin.logic_pin = name;
                                    ret.push_back(flat_pin);
                                    return;
                                }
                                const auto [left, right] = pin[i].unpacked_dimensions[dimension];
                                const int step = left <= right ? 1 : -1;
                                for (int64_t index = left;; index += step) {
                                    flat_pin.array_indices.push_back(int(index));
                                    render_elements(dimension + 1);
                                    flat_pin.array_indices.pop_back();
                                    if (index == right) { break; }
                                }
                            };
                        render_elements(0);
                    }
                    if (pin_connect.length() == 0)
                        PK_FATAL(
                            "No port information of src_module was found in the specified file. \nPlease check whether the file name or source module name is correct.");
                    pin_connect.pop_back();
                    pin_connect.pop_back();
                    data["pin_connect"] = pin_connect;
                    // inner module
                    inner_modules = inner_modules + env.render(templates::sub_module, data);
                }
            }
            return ret;
        }

        /// @brief Export internal signal for verilog render, only contains dpi
        /// get function
        /// @param pin
        /// @param dpi_export
        /// @param dpi_impl
        void render_internal_signal(std::vector<picker::sv_signal_define> pin, std::string &dpi_export,
                                    std::string &dpi_impl)
        {
            inja::Environment env;
            nlohmann::json data;
            for (int i = 0; i < pin.size(); i++) {
                data["logic_pin"]                  = pin[i].logic_pin;
                data["logic_pin_type"]             = pin[i].logic_pin_type;
                data["pin_func_name"]              = str_replace_all(pin[i].logic_pin, ".", "_");
                data[tags::lib_dpi_func_name_hash] = std::string(lib_random_hash);
                data["dpi_value_arg"]              = dpi_argument_name(pin[i].logic_pin, "value");

                // Set empty or [hb:lb] for verilog render
                data["logic_pin_length"] = pin[i].logic_pin_hb == -1 ? "" :
                                                                       "[" + std::to_string(pin[i].logic_pin_hb) + ":"
                                                                           + std::to_string(pin[i].logic_pin_lb) + "]";

                dpi_export = dpi_export + env.render(templates::dpi_get_export, data);
                dpi_impl   = dpi_impl + env.render(templates::dpi_get_impl, data);
            }
        };

        void render_signal_tree(const std::vector<picker::sv_signal_define> &external_pin,
                                const std::vector<picker::sv_signal_define> &internal_signal, std::string &signal_tree,
                                nlohmann::json &signal_tree_json)
        {
            // iterate the signal pin and generate the signal tree by TRIE tree
            // get all the signal name and sort them
            std::vector<picker::sv_signal_define> signal_list;
            std::set<std::string> arrays;
            for (auto pin : external_pin) {
                if (!pin.aggregate_name.empty()) {
                    if (!arrays.insert(pin.aggregate_name).second) { continue; }
                    pin.logic_pin = pin.aggregate_name;
                    const auto layout = nlohmann::json::parse(*pin.type_layout);
                    pin.logic_pin_hb = layout["packed"].get<bool>() ? layout["width"].get<int>() - 1 : -1;
                    pin.unpacked_dimensions.clear();
                } else if (!pin.array_name.empty()) {
                    if (!arrays.insert(pin.array_name).second) { continue; }
                    pin.logic_pin = pin.array_name;
                }
                signal_list.push_back(pin);
            }
            for (auto pin : internal_signal) { signal_list.push_back(pin); }

            // sort the signal list for handle the signal tree
            std::sort(signal_list.begin(), signal_list.end(),
                      [](auto &a, auto &b) { return a.logic_pin < b.logic_pin; });

            // split the string by delimiter, only considering the last one in
            // consecutive delimiters  AAA__1_BBB_C => (AAA_, 1, BBB, C)
            auto split = [](const std::string &str, char delimiter) {
                std::vector<std::string> tokens;
                std::stringstream ss;
                bool last_was_delimiter = false;
                for (char ch : str) {
                    if (ch == delimiter) {
                        ss << ch;
                        last_was_delimiter = true;
                    } else {
                        if (last_was_delimiter) {
                            tokens.push_back(ss.str().substr(0, ss.str().size() - 1));
                            ss.str("");
                        }
                        ss << ch;
                        last_was_delimiter = false;
                    }
                }
                if (!ss.str().empty()) { tokens.push_back(ss.str()); }
                return tokens;
            };

            // Creat trie node typedef for signal tree
            struct TrieNode {
                std::map<std::string, TrieNode *> children;
                bool isEndOfWord = false;
                std::string part_name, pin_type;
                int high_bit = -1, low_bit = -1;
                std::vector<std::pair<int, int>> dimensions;
                std::shared_ptr<const std::string> type_layout;
            };

            // Build the TRIE
            TrieNode *root = new TrieNode();
            for (auto signal : signal_list) {
                std::vector<std::string> signal_split = split(str_replace_all(signal.logic_pin, ".", "_"), '_');
                TrieNode *current                     = root;
                for (auto part_name : signal_split) {
                    if (current->children.find(part_name) == current->children.end()) {
                        TrieNode *new_node           = new TrieNode();
                        new_node->part_name          = part_name;
                        current->children[part_name] = new_node;
                    }
                    current = current->children[part_name];
                }
                current->isEndOfWord = true;
                current->high_bit    = signal.logic_pin_hb;
                current->low_bit     = signal.logic_pin_lb;
                current->pin_type    = signal.logic_pin_type;
                current->dimensions  = signal.unpacked_dimensions;
                current->type_layout = signal.type_layout;
            }

            // Auto merge words with '_', if one node has only one child and not
            // number, merge them, (AAA_, 1, BBB, C) => (AAA_, 1, BBB_C)
            auto is_number = [](const std::string &s) {
                return !s.empty()
                       && std::find_if(s.begin(), s.end(), [](unsigned char c) { return !std::isdigit(c); }) == s.end();
            };

            std::function<void(TrieNode *)> merge_trie = [&](TrieNode *node) {
                while (!node->isEndOfWord && node->children.size() == 1 && !is_number(node->part_name)
                       && !is_number(node->children.begin()->first)) {
                    auto child = node->children.begin();
                    if (node->part_name.size() > 0) { node->part_name += "_"; }
                    node->part_name += child->second->part_name;
                    TrieNode *temp = child->second;
                    node->children.clear();
                    for (auto &schild : temp->children) {
                        node->children[schild.first] = schild.second;
                        PK_DEBUG("transfer son %s", schild.first.c_str());
                    }
                    if (temp->isEndOfWord) {
                        node->isEndOfWord = true;
                        node->high_bit    = temp->high_bit;
                        node->low_bit     = temp->low_bit;
                        node->pin_type    = temp->pin_type;
                        node->dimensions  = temp->dimensions;
                        node->type_layout = temp->type_layout;
                    }
                    delete temp;
                    PK_DEBUG("merge %s", node->part_name.c_str());
                }
                for (auto &child : node->children) { merge_trie(child.second); }
            };
            merge_trie(root);
            if (root->part_name != "") {
                TrieNode *new_root                  = new TrieNode();
                new_root->children[root->part_name] = root;
                root                                = new_root;
            } // if root is not empty, json generator may lost the root part

            // convert the TRIE to json
            std::function<void(TrieNode *, nlohmann::json &)> trie_to_json = [&](TrieNode *node, nlohmann::json &json) {
                if (node->isEndOfWord) {
                    json["Pin"]  = node->pin_type;
                    json["High"] = node->high_bit;
                    json["Low"]  = node->low_bit;
                    json["_"]    = true;
                    if (!node->dimensions.empty()) { json["Unpacked"] = node->dimensions; }
                    if (node->type_layout) { json["Layout"] = nlohmann::json::parse(*node->type_layout); }
                }
                std::vector<std::pair<std::string, std::string>> rename_keys;
                for (const auto &child : node->children) {
                    if (child.first != child.second->part_name) {
                        PK_DEBUG("JSON child rename %s to %s", child.first.c_str(), child.second->part_name.c_str());
                        rename_keys.emplace_back(child.first, child.second->part_name);
                    }
                }
                for (const auto &rename : rename_keys) {
                    node->children[rename.second] = node->children[rename.first];
                    node->children.erase(rename.first);
                }
                for (auto &child : node->children) {
                    PK_DEBUG("JSON child %s", child.first.c_str());
                    nlohmann::json child_json;
                    trie_to_json(child.second, child_json);
                    json[child.first] = child_json;
                }
            };

            // json2string
            nlohmann::json &tries = signal_tree_json;
            trie_to_json(root, tries);
            signal_tree = tries.dump(4);

            // free the memory
            std::function<void(TrieNode *)> delete_trie = [&](TrieNode *node) {
                for (auto &child : node->children) { delete_trie(child.second); }
                delete node;
            };
            delete_trie(root);
        }

        void render_extend_sv(nlohmann::json &global_data, std::string &extend_sv)
        {
            inja::Environment env;
            nlohmann::json data;
            data[tags::lib_dpi_func_name_hash] = std::string(lib_random_hash);
            extend_sv                          = env.render(templates::dpi_finish, data);
        }

    } // namespace sv
    /// @brief render the fragments that top.sv and top.v inject
    /// (pin connections, declarations, DPI export/implementation, waveform code)
    /// @param global_render_data
    /// @param external_pin
    /// @param internal_signal
    std::vector<picker::sv_signal_define> gen_sv_param(nlohmann::json &global_render_data,
                                                       const std::vector<picker::sv_module_define> &sv_module_result,
                                                       const std::vector<picker::sv_signal_define> &internal_signal,
                                                       nlohmann::json &signal_tree_json,
                                                       const std::string &wave_file_name, const std::string &simulator, SignalAccessType rw_type)
    {
        std::string inner_modules, logic, wire, dpi_export, dpi_impl, signal_tree, extend_sv;

        auto external_pin = sv::render_external_pin(sv_module_result, inner_modules, logic, wire, dpi_export, dpi_impl, rw_type);
        sv::render_internal_signal(internal_signal, dpi_export, dpi_impl);
        sv::render_sv_waveform(simulator, wave_file_name, global_render_data);
        sv::render_signal_tree(external_pin, internal_signal, signal_tree, signal_tree_json);
        sv::render_extend_sv(global_render_data, extend_sv);

        switch (rw_type)
        {
            case SignalAccessType::DPI:
                global_render_data[tags::logic_pin_declaration]  = logic;
                break;
            case SignalAccessType::MEM_DIRECT:
                global_render_data[tags::logic_pin_declaration]  = "/*verilator public_flat_rw_on*/\n" + logic + "/*verilator public_off*/\n";
                break;
        }
        
        global_render_data[tags::wire_pin_declaration]   = wire;
        global_render_data[tags::inner_modules]          = inner_modules;
        global_render_data[tags::dpi_function_export]    = dpi_export;
        global_render_data[tags::dpi_function_implement] = dpi_impl;
        global_render_data[tags::extend_sv]              = extend_sv;
        global_render_data[tags::lib_dpi_func_name_hash] = std::string(lib_random_hash);
        global_render_data[tags::signal_tree]                 = signal_tree;
        return external_pin;
    }

}} // namespace picker::codegen
