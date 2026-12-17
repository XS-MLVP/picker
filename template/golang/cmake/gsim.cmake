add_definitions(-DUSE_GSIM)

function(XSGolangTarget)
	set(CMAKE_BUILD_RPATH "")
	if(CMAKE_SYSTEM_NAME MATCHES "Darwin")
		list(APPEND CMAKE_BUILD_RPATH "@loader_path")
	elseif(CMAKE_SYSTEM_NAME MATCHES "Linux")
		list(APPEND CMAKE_BUILD_RPATH "$ORIGIN")
	endif()
	list(APPEND CMAKE_BUILD_RPATH "{{__XSPCOMM_LIB__}}")
	list(APPEND CMAKE_BUILD_RPATH "$ENV{HOME}/.local/lib")
	list(APPEND CMAKE_BUILD_RPATH "/usr/local/lib")

	cmake_parse_arguments(
		XSP
		""
		"RTL_MODULE_NAME"
		"CUSTOM_LIBS;CUSTOM_LINK_OPTIONS"
		""
		${ARGN}
	)

	if(NOT DEFINED XSP_RTL_MODULE_NAME)
		message(FATAL_ERROR "RTL_MODULE_NAME not defined")
	endif()

	set(RTLModuleName ${XSP_RTL_MODULE_NAME})
	set(CustomLibs ${XSP_CUSTOM_LIBS})
	set(CustomLinkOptions ${XSP_CUSTOM_LINK_OPTIONS})
	include_directories(${CMAKE_CURRENT_SOURCE_DIR})
	add_library(UT${RTLModuleName} SHARED IMPORTED)
	set_property(TARGET UT${RTLModuleName} PROPERTY IMPORTED_LOCATION
		${CMAKE_CURRENT_SOURCE_DIR}/libUT${RTLModuleName}${CMAKE_SHARED_LIBRARY_SUFFIX})

	set_property(SOURCE dut.i PROPERTY CPLUSPLUS ON)
	swig_add_library(UT_${PROJECT_NAME} TYPE SHARED LANGUAGE go SOURCES dut.i)
	target_link_libraries(UT_${PROJECT_NAME} PRIVATE UT${RTLModuleName} xspcomm ${CustomLibs} ${CMAKE_DL_LIBS})
	target_link_options(UT_${PROJECT_NAME} PRIVATE ${CustomLinkOptions})
	if(APPLE)
		target_link_options(UT_${PROJECT_NAME} PRIVATE "-Wl,-undefined,dynamic_lookup")
	endif()
	set_target_properties(UT_${PROJECT_NAME} PROPERTIES
		SUFFIX ".so"
		SWIG_COMPILE_OPTIONS "-module;UT_${PROJECT_NAME}"
	)
endfunction()
