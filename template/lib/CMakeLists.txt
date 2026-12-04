cmake_minimum_required(VERSION 3.15)
if(SIMULATOR STREQUAL "verilator" AND
	(CMAKE_CURRENT_SOURCE_DIR MATCHES "[ \t]" OR CMAKE_CURRENT_BINARY_DIR MATCHES "[ \t]"))
	message(FATAL_ERROR "Verilator project and build paths must not contain whitespace")
endif()
if (APPLE)
	include({{__GENERATOR_TEMPLATE_PATH__}}/toolchain/macos-homebrew-llvm.cmake)
endif ()
set(ModuleName ${PROJECT})
project(${ModuleName} VERSION 1.0)

if(DEFINED CMAKE_BUILD_PARALLEL)
    set(INNER_CMAKE_BUILD_PARALLEL "=${CMAKE_BUILD_PARALLEL}")
endif()

list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)
{% if __HAS_ARRAY_BINDINGS__ or __HAS_AGGREGATE_VIEWS__ %}
include_directories("{{__XSPCOMM_INCLUDE__}}")
{% endif %}
# Save the user/toolchain flags before adding Picker's optimization flags for
# the simulator sources. The address generator has its own compile workload.
set(PICKER_TOOLCHAIN_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
# enable coroutines
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED)
set(PICKER_OPT_FAST "-O3")
set(PICKER_OPT_SLOW "-O0")
set(PICKER_OPT_GLOBAL "-O3")
set(PICKER_USER_CFLAGS "$ENV{CFLAGS}")
set(CFLAGS "${PICKER_USER_CFLAGS} -ftls-model=global-dynamic -fno-strict-aliasing -march=native")

# Keep CMake's compiler flag precedence and move explicit linker arguments
# from -C to the link inputs, where their order relative to the model matters.
separate_arguments(PICKER_CFLAG_ARGUMENTS UNIX_COMMAND "${CFLAGS}")
set(PICKER_COMPILE_FLAGS "")
set(PICKER_LINK_FLAGS "")
set(link_input_found OFF)
set(link_file_suffix "\\.(a|o|so(\\.[0-9]+)*|dylib)")
set(link_operand OFF)
set(compile_operand OFF)
foreach(arg IN LISTS PICKER_CFLAG_ARGUMENTS)
	string(REPLACE "'" "'\\''" quoted "${arg}")
	if(link_operand)
		string(APPEND PICKER_LINK_FLAGS " '${quoted}'")
		if(arg MATCHES "^-(l|framework$|weak_framework$)|^[^-].*${link_file_suffix}$")
			set(link_input_found ON)
		endif()
		set(link_operand OFF)
	elseif(compile_operand)
		string(APPEND PICKER_COMPILE_FLAGS " '${quoted}'")
		set(compile_operand OFF)
	elseif(arg MATCHES "^-l|^-Wl,|^-(Xlinker|framework|weak_framework)$")
		# Keep the leading dash visible so CMake treats the fragment as a flag.
		string(SUBSTRING "${quoted}" 1 -1 quoted)
		string(APPEND PICKER_LINK_FLAGS " -'${quoted}'")
		if(arg MATCHES "^-(l|framework$|weak_framework$)|^-Wl,([^,]+,)*(-l|[^,]*${link_file_suffix}(,|$))")
			set(link_input_found ON)
		endif()
		if(arg MATCHES "^-(l|lto_library|Xlinker|framework|weak_framework)$")
			set(link_operand ON)
		endif()
	elseif(arg MATCHES "^[^-].*${link_file_suffix}$")
		string(APPEND PICKER_LINK_FLAGS " -Xlinker '${quoted}'")
		set(link_input_found ON)
	else()
		string(APPEND PICKER_COMPILE_FLAGS " '${quoted}'")
		if(arg MATCHES "^(-[IDULBFx]|-include|-isystem|-isysroot|--sysroot|-imacros|-iquote|-idirafter|-Xclang|-Xpreprocessor|-Xassembler|-mllvm)$")
			set(compile_operand ON)
		endif()
	endif()
endforeach()
if(link_input_found)
	string(STRIP "${PICKER_LINK_FLAGS}" PICKER_LINK_FLAGS)
	string(REPLACE ";" "\\;" PICKER_LINK_FLAGS "${PICKER_LINK_FLAGS}")
else()
	# A flag-only -C may set the linker state for the model's libraries.
	set(PICKER_COMPILE_FLAGS "${CFLAGS}")
	set(PICKER_LINK_FLAGS "")
endif()
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fcoroutines ${PICKER_COMPILE_FLAGS} ${PICKER_OPT_FAST}")

set(SIMULATOR_FLAGS "$ENV{SIMULATOR_FLAGS}")
if(NOT "${SIMULATOR_FLAGS}" STREQUAL "")
	separate_arguments(SIMULATOR_FLAGS NATIVE_COMMAND "${SIMULATOR_FLAGS}")
endif()
set(COVERAGE "$ENV{COVERAGE}")
set(CHECKPOINTS "$ENV{CHECKPOINTS}")
set(VPI "$ENV{VPI}")

# Non-root install
set(CMAKE_BUILD_RPATH "")
if(CMAKE_SYSTEM_NAME MATCHES "Darwin") # macOS
	list(APPEND CMAKE_BUILD_RPATH "@loader_path")
elseif (CMAKE_SYSTEM_NAME MATCHES "Linux")
	list(APPEND CMAKE_BUILD_RPATH "$ORIGIN")
endif()

set(NON_ROOT_INC_DIR "$ENV{HOME}/.local/include")
if(EXISTS ${NON_ROOT_INC_DIR})
	include_directories(${NON_ROOT_INC_DIR})
endif()

set(PICKER_MODEL_LINK_LIBRARIES "")
include(verilator)
include(vcs)
include(uvs)
include(gsim)

# Link model dependencies before libraries passed through -C.
target_link_libraries(${ModuleName} PRIVATE ${PICKER_MODEL_LINK_LIBRARIES} "${PICKER_LINK_FLAGS}")

if(RW_TYPE STREQUAL "MEM_DIRECT" AND (SIMULATOR STREQUAL "verilator" OR SIMULATOR STREQUAL "gsim"))
	string(TOUPPER "${CMAKE_BUILD_TYPE}" PICKER_BUILD_TYPE)
	set(PICKER_ADDR_CXX_FLAGS "${PICKER_TOOLCHAIN_CXX_FLAGS} ${CMAKE_CXX_FLAGS_${PICKER_BUILD_TYPE}}")
	get_directory_property(PICKER_ADDR_LINK_OPTIONS LINK_OPTIONS)
	string(REPLACE ";" " " PICKER_ADDR_LINK_OPTIONS "${PICKER_ADDR_LINK_OPTIONS}")
	set(PICKER_ADDR_LINK_FLAGS "${CMAKE_EXE_LINKER_FLAGS} ${CMAKE_EXE_LINKER_FLAGS_${PICKER_BUILD_TYPE}} ${PICKER_ADDR_LINK_OPTIONS}")
	# These are recipe arguments in the generated make include. Preserve Make's
	# special characters as well as any shell quoting supplied in the flags.
	foreach(flag_var PICKER_ADDR_CXX_FLAGS PICKER_ADDR_LINK_FLAGS)
		string(REPLACE "$" "$$" ${flag_var} "${${flag_var}}")
		string(REPLACE "#" "\\#" ${flag_var} "${${flag_var}}")
	endforeach()
	set(PICKER_ADDR_SETTINGS
		"MEM_DIRECT_CMAKE_CXX := \"${CMAKE_CXX_COMPILER}\" ${CMAKE_CXX_COMPILER_ARG1}\n")
	string(APPEND PICKER_ADDR_SETTINGS "MEM_DIRECT_BASE_CXXFLAGS := ${PICKER_ADDR_CXX_FLAGS}\n"
		"MEM_DIRECT_BASE_LDFLAGS := ${PICKER_ADDR_LINK_FLAGS}\n")
	set(model_target ${ModuleName})
	if(SIMULATOR STREQUAL "verilator")
		set(model_target DPI${ModuleName})
		set(model_libraries "$<TARGET_GENEX_EVAL:${model_target},${PICKER_MODEL_LINK_LIBRARIES}>")
		# Reuse Verilator's resolved driver dependencies: threading, atomic,
		# tracing and any -LDFLAGS passed to Verilator all come from this target.
		string(APPEND PICKER_ADDR_SETTINGS
			"MEM_DIRECT_MODEL_LDLIBS := $<$<BOOL:${model_libraries}>:\"$<JOIN:${model_libraries},\" \">\">\n")
	endif()
	set(model_includes "$<TARGET_GENEX_EVAL:${model_target},$<TARGET_PROPERTY:${model_target},INCLUDE_DIRECTORIES>>")
	set(model_defines "$<TARGET_GENEX_EVAL:${model_target},$<TARGET_PROPERTY:${model_target},COMPILE_DEFINITIONS>>")
	string(APPEND PICKER_ADDR_SETTINGS
		"MEM_DIRECT_INCLUDES := $<$<BOOL:${model_includes}>:-I\"$<JOIN:${model_includes},\" -I\">\">\n"
		"MEM_DIRECT_MODEL_DEFINES := $<$<BOOL:${model_defines}>:-D\"$<JOIN:${model_defines},\" -D\">\">\n")
	file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/.mem_direct.mk" CONTENT "${PICKER_ADDR_SETTINGS}")
endif()

# Add CUSTOM_INCLUDE_FILES as target
if(NOT "${EXTRA_INC}" STREQUAL "")
	message(STATUS "Using dynamic library include: ${EXTRA_INC}")
	separate_arguments(EXTRA_INC_LIST NATIVE_COMMAND ${EXTRA_INC})
	file(COPY ${EXTRA_INC_LIST} DESTINATION ${CMAKE_CURRENT_BINARY_DIR})
	# set_target_properties(
	# 	CUSTOM_INCLUDE_FILES
	# 	PROPERTIES  	
	# 	"${EXTRA_INC_LIST}")
endif()

set_target_properties(
	${ModuleName}
	PROPERTIES CXX_STANDARD 20
						 CXX_STANDARD_REQUIRED ON
						 CXX_EXTENSIONS ON
						 OUTPUT_NAME "UT${ModuleName}")
add_custom_command(
	TARGET ${ModuleName}
	PRE_BUILD
	COMMAND bash -c "date '+start +%s'"
)

add_custom_command(
	TARGET ${ModuleName}
	POST_BUILD
	COMMAND bash -c "date '+end +%s'"
)

# Create release directory and Copy output files
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/UT_${ModuleName})
add_custom_command(
	TARGET ${ModuleName}
	POST_BUILD
	COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:${ModuleName}>
					${CMAKE_BINARY_DIR}/UT_${ModuleName}
	COMMAND ${CMAKE_COMMAND} -E $<IF:$<TARGET_EXISTS:DPI${ModuleName}>,copy,true>
					$<$<TARGET_EXISTS:DPI${ModuleName}>:$<TARGET_FILE:DPI${ModuleName}>>
					$<$<TARGET_EXISTS:DPI${ModuleName}>:${CMAKE_BINARY_DIR}/UT_${ModuleName}>
	# COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:CUSTOM_INCLUDE_FILES>
	# 				${CMAKE_BINARY_DIR}/UT_${ModuleName}
	COMMENT "Copying ${ModuleName} to ${CMAKE_BINARY_DIR}/UT_${ModuleName}")
