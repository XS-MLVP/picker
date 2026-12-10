## set top = __TOP_MODULE_NAME__
## set lang = __TARGET_LANGUAGE__
## set package_dir = "."
## if __VERBOSE__ == "ON"
## set package_dir = "UT_" + top
## endif
# {{top}} uses {{__SIMULATOR__}} with {{lower(__RW_TYPE__)}} signal access. The default {{lang}} package directory is {{package_dir}}/
## if lang == "python"
# libUT_{{top}}.py imports _UT_{{top}}.so, which links the DUT model libUT{{top}}.{{__SHARED_LIB_SUFFIX__}}.
# __init__.py exports DUT{{top}}. Its signal database is {{top}}.xscfg{% if __COPY_XSPCOMM_LIB__ %} and its runtime is in xspcomm/{% endif %}.
# See python/dut.py for the port bindings. Edit python/example.py and run its copy at ./example.py with `make test`.
## else if lang == "cpp"
# make builds UT{{top}}_example and libUT{{top}}.{{__SHARED_LIB_SUFFIX__}}. Edit cpp/example.cpp and run it with `make test`.
## else if lang == "golang"
# make builds golang/src/UT_{{top}} inside the package directory. Edit golang/example.go and run it with `make test`.
## else if lang == "lua"
# make builds UT_{{top}}.lua and _UT_{{top}}.so. Edit lua/example.lua and run it with `make test`.
## else
# make builds UT_{{top}}-{{lang}}.jar. Edit {{lang}}/example.{{lang}} and run its com.ut.example class with `make test`.
## endif

NINJA ?= ninja
PYTHON ?= python3
NPROC ?= {{__BUILD_THREADS__}}
jobs = $(or $(patsubst -j%,%,$(lastword $(filter -j%,$(MAKEFLAGS)))),$(NPROC))

.DEFAULT_GOAL := all
# These targets all delegate to Ninja; do not start several Ninja processes
# concurrently from a parallel Make invocation.
.NOTPARALLEL:
.PHONY: all release compile test coverage clean
all: release
# Pass Make settings and the job limit to Ninja.
release compile test coverage:
	@PICKER_JOBS="$(jobs)" $(PYTHON) rules/discover_build_inputs.py settings
	@$(NINJA) $(if $(jobs),-j$(jobs)) $@

clean:
	@printf '# rules/discover_build_inputs.py lists model sources, address probes and SDK files here on first build.\n' > rules/discovered_sources_and_sdk_files.ninja
	@rm -rf build
	@rm -f mem_direct/gen_addr*.o mem_direct/gen_addr_pch.hpp.gch mem_direct/gen_addr_pch.hpp.pch mem_direct/export.bin
