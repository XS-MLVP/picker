# make builds {{__TOP_MODULE_NAME__}} in {% if __VERBOSE__ == "ON" %}UT_{{__TOP_MODULE_NAME__}}/{% else %}./{% endif %} by default. `make test` runs the example.
# See {{__TARGET_LANGUAGE__}}/build.ninja for this package's files and test command.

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
