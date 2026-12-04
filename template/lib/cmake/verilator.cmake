cmake_policy(SET CMP0058 NEW)
if(SIMULATOR STREQUAL "verilator")

	add_definitions(-DUSE_VERILATOR)

	# Get VERILATOR_ROOT from verilator command output
	execute_process(
		COMMAND bash -c "verilator -V|grep ROOT|grep verilator|tail -n 1|awk '{print $3}'"
		OUTPUT_VARIABLE CMD_VERILATOR_ROOT
		OUTPUT_STRIP_TRAILING_WHITESPACE
	)
	find_package(verilator 5.020 REQUIRED PATHS ${CMD_VERILATOR_ROOT} NO_DEFAULT_PATH)
{% if __HAS_AGGREGATE_VIEWS__ %}
	if(verilator_VERSION VERSION_LESS "5.048")
		message(FATAL_ERROR "Struct and multidimensional packed-array views require Verilator 5.048 or newer (found ${verilator_VERSION})")
	endif()
{% endif %}
	include_directories(${VERILATOR_ROOT}/include
											${VERILATOR_ROOT}/include/vltstd)

	# Trace
	if("${TRACE}" STREQUAL "fst")
		set(TRACE_FLAG TRACE_FST)
		add_definitions(-DVL_TRACE)
	elseif("${TRACE}" STREQUAL "vcd")
		if(verilator_VERSION VERSION_LESS "5.036")
			set(TRACE_FLAG TRACE)
		else()
			set(TRACE_FLAG TRACE_VCD)
		endif()
		add_definitions(-DVL_TRACE)
	else()
		set(TRACE_FLAG "")
	endif()
	message(STATUS "Verilator ${verilator_VERSION}, trace option: ${TRACE_FLAG}")

	# Filelist is passed to verilator with -f below, it reports the files it reads
	# back to cmake through <prefix>_DEPS
	# set coverage flags
	if(${COVERAGE} STREQUAL "ON")
		set(COVERAGE_FLAG "COVERAGE")
		add_definitions(-DVL_COVERAGE)
	else()
		set(COVERAGE_FLAG "")
	endif()
	# set save/restore flags

	if(${CHECKPOINTS} STREQUAL "ON")
		add_definitions(-DVL_SAVEABLE)
		set(SIMULATOR_FLAGS ${SIMULATOR_FLAGS} "--savable")
	endif()
	# set vpi flags
	if(${VPI} STREQUAL "ON")
		add_definitions(-DVL_VPI)
		# add vpi flags in SIMULATOR_FLAGS
		set(SIMULATOR_FLAGS ${SIMULATOR_FLAGS} "--vpi" "--public-flat-rw")
	endif()

	set(SIMULATOR_FLAGS ${SIMULATOR_FLAGS} "--MMD" "--MP" "--MAKEFLAGS" "-DVL_INLINE_OPT=inline" "-O3" "--instr-count-dpi" "0")
	message(STATUS "Verilator flags: ${SIMULATOR_FLAGS}")


	set(VERILATE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/DPI${ModuleName})
	include_directories(${VERILATE_DIRECTORY})

	add_library(DPI${ModuleName} STATIC)
	verilate(
		DPI${ModuleName}
		SOURCES
		${ModuleName}_top.sv
		TOP_MODULE
		${ModuleName}_top
		PREFIX
		V${ModuleName}
		INCLUDE_DIRS
		${CMAKE_CURRENT_SOURCE_DIR}
		DIRECTORY
		${VERILATE_DIRECTORY}
		${COVERAGE_FLAG}
		${TRACE_FLAG}
		OPT_FAST
		${PICKER_OPT_FAST}
		OPT_SLOW
		${PICKER_OPT_SLOW}
		OPT_GLOBAL
		${PICKER_OPT_GLOBAL}
		VERILATOR_ARGS
		-Wno-fatal
		-f
		${CMAKE_CURRENT_SOURCE_DIR}/filelist.f
		${SIMULATOR_FLAGS}
		-CFLAGS
		"-fPIC ${CFLAGS}")
	message(STATUS "Verilator generated files in ${VERILATE_DIRECTORY}")
	add_library(dut_base STATIC dut_base.cpp)
	add_dependencies(dut_base DPI${ModuleName})

	add_library(${ModuleName} SHARED dut_base)

	if (APPLE)
		target_link_libraries(${ModuleName} PRIVATE
			"-Wl,-force_load,$<TARGET_FILE:DPI${ModuleName}>"
			dl
			z
    	)
	else()
    	target_link_libraries(${ModuleName} PRIVATE
			"-Wl,--whole-archive"
			DPI${ModuleName}
			"-Wl,--no-whole-archive"
			dl
    	)
	endif()
	get_property(PICKER_MODEL_LINK_LIBRARIES TARGET DPI${ModuleName} PROPERTY INTERFACE_LINK_LIBRARIES)

	execute_process(
		COMMAND ${CMAKE_COMMAND} -E copy
		${VERILATE_DIRECTORY}/V${ModuleName}__Dpi.h
		${CMAKE_BINARY_DIR}/UT_${ModuleName}/UT_${ModuleName}_dpi.hpp
	)

endif()
