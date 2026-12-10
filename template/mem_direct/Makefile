NINJA ?= ninja
PYTHON ?= python3
jobs = $(or $(patsubst -j%,%,$(lastword $(filter -j%,$(MAKEFLAGS)))),$(NPROC))
.DEFAULT_GOAL := all
.PHONY: all export.bin
all: export.bin

ifneq ($(wildcard ../rules/project.json),)
export.bin:
	@$(MAKE) -C .. compile
else
# Also support an address generator exported against an externally built model.
-include ../build/.mem_direct.mk
export CXX CXXFLAGS CFLAGS LDFLAGS LDLIBS MEM_DIRECT_CMAKE_CXX MEM_DIRECT_INCLUDES MEM_DIRECT_MODEL_DEFINES MEM_DIRECT_MODEL_LDLIBS MEM_DIRECT_BASE_CXXFLAGS MEM_DIRECT_BASE_LDFLAGS
export.bin:
	@NPROC="$(jobs)" $(PYTHON) standalone.py
	@$(NINJA) $(if $(jobs),-j$(jobs)) $@
endif
