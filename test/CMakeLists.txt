include_directories(../include)

# Keep the assertions in test targets active in optimized builds.
if(MSVC)
    add_compile_options(/UNDEBUG)
else()
    add_compile_options(-UNDEBUG)
endif()

list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)

include(parser_internalcfg)
include(parser_verilator_root)
include(picker_utils)
include(parser_internalcfg_unit)
include(parser_verilator_root_unit)
include(parser_verilator_trace_unit)
include(parser_gsim_root_unit)
include(parser_sv_collect_unit)
include(parser_sv_unit)
include(parser_uvm_unit)
include(parser_map_unit)
include(test_common)
include(filelist_unit)
include(codegen_filelist)
include(codegen_sv_param)
include(codegen_recursive_render)
include(codegen_sv_param_multi)
include(rtl_config)

set(PICKER_EXAMPLE_DIR "${PROJECT_SOURCE_DIR}/example")
set(PICKER_TEST_DATA_DIR "${PROJECT_SOURCE_DIR}/test/data")

enable_testing()

target_compile_definitions(test_parser_internalcfg PRIVATE PICKER_EXAMPLE_DIR="${PICKER_EXAMPLE_DIR}")

add_test(NAME test_picker_utils COMMAND test_picker_utils)
add_test(NAME test_parser_internalcfg COMMAND test_parser_internalcfg)
add_test(NAME test_parser_verilator_root COMMAND test_parser_verilator_root "${PICKER_TEST_DATA_DIR}/VTop___024root.h")
add_test(NAME test_parser_internalcfg_unit COMMAND test_parser_internalcfg_unit)
add_test(NAME test_parser_verilator_root_unit COMMAND test_parser_verilator_root_unit)
add_test(NAME test_parser_verilator_trace_v5_026 COMMAND test_parser_verilator_trace_unit "${PICKER_TEST_DATA_DIR}/verilator_trace/v5_026")
add_test(NAME test_parser_verilator_trace_v5_048 COMMAND test_parser_verilator_trace_unit "${PICKER_TEST_DATA_DIR}/verilator_trace/v5_048")
add_test(NAME test_parser_gsim_root_unit COMMAND test_parser_gsim_root_unit)
add_test(NAME test_parser_sv_collect_unit COMMAND test_parser_sv_collect_unit)
add_test(NAME test_parser_sv_unit COMMAND test_parser_sv_unit)
add_test(NAME test_parser_uvm_unit COMMAND test_parser_uvm_unit)
add_test(NAME test_parser_map_unit COMMAND test_parser_map_unit)
add_test(NAME test_filelist_unit COMMAND test_filelist_unit)
add_test(NAME test_codegen_filelist COMMAND test_codegen_filelist)
add_test(NAME test_codegen_sv_param COMMAND test_codegen_sv_param)
add_test(NAME test_codegen_recursive_render COMMAND test_codegen_recursive_render)
add_test(NAME test_codegen_sv_param_multi COMMAND test_codegen_sv_param_multi)
add_test(NAME test_rtl_config COMMAND test_rtl_config)

add_test(NAME test_parser_verilator_trace_dtype_scope
    COMMAND test_parser_verilator_trace_dtype_unit "${PICKER_TEST_DATA_DIR}/verilator_trace/dtype")
add_test(NAME test_parser_verilator_trace_dtype_array
    COMMAND test_parser_verilator_trace_dtype_array_unit "${PICKER_TEST_DATA_DIR}/verilator_trace/dtype_array")
add_test(NAME test_parser_verilator_trace_dtype_array_v5_026
    COMMAND test_parser_verilator_trace_dtype_array_unit "${PICKER_TEST_DATA_DIR}/verilator_trace/dtype_array_v5_026" 1)
add_test(NAME test_parser_verilator_trace_structure COMMAND test_parser_verilator_trace_structure_unit)
add_test(NAME test_parser_verilator_trace_v5_054
    COMMAND test_parser_verilator_trace_latest_unit "${PICKER_TEST_DATA_DIR}/verilator_trace/v5_054")
add_test(NAME test_parser_verilator_trace_v5_054_array
    COMMAND test_parser_verilator_trace_array_latest_unit "${PICKER_TEST_DATA_DIR}/verilator_trace/v5_054_array")

add_executable(test_native_layout_unit test_native_layout_unit.cpp)
target_link_libraries(test_native_layout_unit parser test_common)
add_test(NAME test_native_layout_unit COMMAND test_native_layout_unit)
