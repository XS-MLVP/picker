# Compatibility entry point: keep make -C and familiar targets for callers,
# while Ninja owns dependencies, per-file compilation and the shared job budget.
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
# Snapshot Make environment overrides, then hand the target to Ninja with the
# same job limit. Each public target maps to a Ninja target of the same name.
release compile test coverage:
	@PICKER_JOBS="$(jobs)" $(PYTHON) rules/discover_build_inputs.py settings
	@$(NINJA) $(if $(jobs),-j$(jobs)) $@

clean:
	@printf '# rules/discover_build_inputs.py lists model sources, address probes and SDK files here on first build.\n' > rules/discovered_sources_and_sdk_files.ninja
	@rm -rf build
	@rm -f mem_direct/gen_addr*.o mem_direct/gen_addr_pch.hpp.gch mem_direct/gen_addr_pch.hpp.pch mem_direct/export.bin
