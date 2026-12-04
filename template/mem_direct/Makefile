.PHONY: default
.DELETE_ON_ERROR:
default: export.bin

# The generated project's CMake build is authoritative for the model toolchain.
# Keep the standalone Makefile usable with an externally built model as well.
-include ../build/.mem_direct.mk
ifneq ($(MEM_DIRECT_CMAKE_CXX),)
override CXX := $(MEM_DIRECT_CMAKE_CXX)
endif
MEM_DIRECT_BASE_CXXFLAGS ?= $(CXXFLAGS)
MEM_DIRECT_BASE_LDFLAGS ?= $(LDFLAGS)

MEM_DIRECT_CXX_VERSION := $(shell LC_ALL=C $(CXX) -v 2>&1 | grep -E '^(COLLECT_GCC=|Target:|gcc version |.*clang version )')
ifneq ($(findstring clang version ,$(MEM_DIRECT_CXX_VERSION)),)
MEM_DIRECT_CXX_FAMILY := clang
else ifneq ($(findstring gcc version ,$(MEM_DIRECT_CXX_VERSION)),)
MEM_DIRECT_CXX_FAMILY := gcc
endif

# gen_addr.cpp includes the generated model header and uses std::filesystem.
# Keep C++17 by default; the Verilator branch below raises this when needed.
MEM_DIRECT_CXX_STANDARD := -std=c++17

UNAME_S := $(shell uname -s)

{% if __SIMULATOR__ == "verilator" %}
LIB_DUT_PATH := ../build/libDPI${TOP_NAME}.a
MEM_DIRECT_MODEL_HEADER := ../build/DPI$(TOP_NAME)/V$(TOP_NAME)___024root.h

# Verilator --timing models schedule delays with C++20 coroutines. Their root
# header includes verilated_timing.h, so the address generator must use the
# same standard and coroutine flag as the model instead of forcing C++17.
ifneq ($(shell grep -q 'verilated_timing.h' "$(MEM_DIRECT_MODEL_HEADER)" 2>/dev/null && echo yes),)
MEM_DIRECT_CXX_STANDARD := -std=c++20
ifneq ($(MEM_DIRECT_CXX_FAMILY),clang)
MEM_DIRECT_CXX_STANDARD += -fcoroutines
endif
endif

# Standalone builds have no CMake toolchain settings.
ifndef MEM_DIRECT_CMAKE_CXX
V_ROOT := $(shell verilator -V | grep ROOT | grep verilator | tail -n 1 | awk '{print $$3}')
MEM_DIRECT_INCLUDES := -I "$(V_ROOT)/include" -I "$(V_ROOT)/include/vltstd" -I ../build/DPI$(TOP_NAME)
MEM_DIRECT_MODEL_LDLIBS := -lpthread
ifeq ($(UNAME_S),Linux)
MEM_DIRECT_MODEL_LDLIBS += -latomic
endif
ifeq ($(TRACE),fst)
V_VERSION := $(shell verilator --version 2> /dev/null | cut -f2 -d' ' | tr -d '.')
ifeq ($(shell expr $(V_VERSION) \>= 5050 2> /dev/null),1)
MEM_DIRECT_MODEL_LDLIBS += -llz4
endif
endif
endif

ifeq ($(UNAME_S),Darwin)
DUT_LDFLAGS = -Wl,-force_load,$(LIB_DUT_PATH) -Wl,-undefined,dynamic_lookup
else
DUT_LDFLAGS = -Wl,--whole-archive $(LIB_DUT_PATH) -Wl,--no-whole-archive
endif
MEM_DIRECT_RPATH := -Wl,-rpath,"{{__XSPCOMM_LIB__}}"
LDLIBS += $(MEM_DIRECT_MODEL_LDLIBS) -lz -L"{{__XSPCOMM_LIB__}}" -lxspcomm
{% endif %}

{% if __SIMULATOR__ == "gsim" %}
# GSIM embeds the generated model in the shared DUT library. Resolve it
# relative to export.bin, including when the generator runs from another cwd.
ifeq ($(UNAME_S),Darwin)
LIB_DUT_PATH := ../build/libUT$(TOP_NAME).dylib
DUT_LDFLAGS = $(LIB_DUT_PATH) -Wl,-rpath,@loader_path/../build
else
LIB_DUT_PATH := ../build/libUT$(TOP_NAME).so
DUT_LDFLAGS = -L../build -lUT$(TOP_NAME) -Wl,-rpath,'$$ORIGIN/../build'
endif
MEM_DIRECT_INCLUDES ?= -I ../build/_SRC
LDLIBS += -lpthread -lz -ldl
{% endif %}

# Keep driver flags such as -flto and -fsanitize for both stages, but apply
# the model's includes, definitions and language standard only when compiling.
MEM_DIRECT_DRIVER_FLAGS = $(MEM_DIRECT_BASE_CXXFLAGS) $(CFLAGS)
MEM_DIRECT_CXXFLAGS = $(MEM_DIRECT_DRIVER_FLAGS) $(MEM_DIRECT_CXX_STANDARD) $(MEM_DIRECT_INCLUDES) -I"{{__XSPCOMM_INCLUDE__}}" $(MEM_DIRECT_MODEL_DEFINES)

OBJS := $(patsubst %.cpp, %.o, $(wildcard *.cpp))
MEM_DIRECT_COMPILE_SIGNATURE := '$(subst ','"'"',$(CXX) $(MEM_DIRECT_CXX_VERSION) $(MEM_DIRECT_CXXFLAGS))'

{% if __SIMULATOR__ == "verilator" %}
MEM_DIRECT_PCH ?= auto
ifeq ($(MEM_DIRECT_CXX_FAMILY),gcc)
MEM_DIRECT_PCH_FILE := gen_addr_pch.hpp.gch
MEM_DIRECT_PCH_INCLUDE = -include gen_addr_pch.hpp -fpch-deps
else ifeq ($(MEM_DIRECT_CXX_FAMILY),clang)
MEM_DIRECT_PCH_FILE := gen_addr_pch.hpp.pch
# Clang emits transitive PCH dependencies in the usual -MMD rules.
MEM_DIRECT_PCH_INCLUDE = -include-pch $(MEM_DIRECT_PCH_FILE)
endif
ifneq ($(MEM_DIRECT_PCH_FILE),)

ifeq ($(MEM_DIRECT_PCH),auto)
MEM_DIRECT_REQUESTED_OBJS := $(OBJS)
ifneq ($(MAKECMDGOALS),)
ifeq ($(filter-out $(OBJS),$(MAKECMDGOALS)),)
MEM_DIRECT_REQUESTED_OBJS := $(MAKECMDGOALS)
endif
endif

# Estimate the work without invoking the compiler. A different compiler/flag
# set or -B rebuilds every requested object. Otherwise count missing objects
# and the obvious timestamp changes; make's depfiles decide actual freshness.
MEM_DIRECT_FLAGS_CURRENT := $(shell printf '%s\n' $(MEM_DIRECT_COMPILE_SIGNATURE) | cmp -s - .compile_flags && echo yes)
MEM_DIRECT_EXISTING_OBJS := $(wildcard $(MEM_DIRECT_REQUESTED_OBJS))
MEM_DIRECT_DIRTY_OBJS := $(filter-out $(MEM_DIRECT_EXISTING_OBJS),$(MEM_DIRECT_REQUESTED_OBJS))
ifneq ($(and $(MEM_DIRECT_FLAGS_CURRENT),$(MEM_DIRECT_EXISTING_OBJS)),)
MEM_DIRECT_DIRTY_OBJS += $(shell for obj in $(MEM_DIRECT_EXISTING_OBJS); do \
    if [ "$${obj%.o}.cpp" -nt "$$obj" ] || [ gen_addr.hpp -nt "$$obj" ] || \
       [ "$(MEM_DIRECT_MODEL_HEADER)" -nt "$$obj" ]; then echo "$$obj"; fi; done)
endif
MEM_DIRECT_PENDING_OBJS = $(if $(and $(MEM_DIRECT_FLAGS_CURRENT),$(if $(findstring B,$(firstword $(MAKEFLAGS))),,yes)),\
                             $(MEM_DIRECT_DIRTY_OBJS),$(MEM_DIRECT_REQUESTED_OBJS))

MEM_DIRECT_PCH_CACHED := $(and $(MEM_DIRECT_FLAGS_CURRENT),$(wildcard $(MEM_DIRECT_PCH_FILE).d),\
    $(shell if [ -f $(MEM_DIRECT_PCH_FILE) ] && [ -f gen_addr_pch.hpp ] && \
        [ ! gen_addr.hpp -nt $(MEM_DIRECT_PCH_FILE) ] && \
        [ ! "$(MEM_DIRECT_MODEL_HEADER)" -nt $(MEM_DIRECT_PCH_FILE) ]; then echo yes; fi))

# make adds -j to MAKEFLAGS after it reads makefiles. These variables are
# evaluated during secondary expansion below. -j can oversubscribe the host,
# so a wave is also limited by the available CPU count when we know it.
MEM_DIRECT_CPUS := $(shell (nproc || sysctl -n hw.ncpu) 2>/dev/null)
MEM_DIRECT_JOB_FLAG = $(firstword $(filter -j%,$(MAKEFLAGS)))
MEM_DIRECT_JOBS = $(or $(patsubst -j%,%,$(MEM_DIRECT_JOB_FLAG)),$(if $(MEM_DIRECT_JOB_FLAG),$(words $(OBJS)),1))

ifeq ($(MEM_DIRECT_CXX_FAMILY),clang)
# On Clang 18 the 111 MiB root was faster without a cold PCH for 2--3
# waves at -j4 and for one wave at -j64. Reuse warm PCHs as usual, but
# require work in a fourth wave before creating a cold PCH automatically.
mem_direct_after_wave = $(wordlist 2,$(words $(OBJS)),$(wordlist $(1),$(words $(OBJS)),$(2)))
mem_direct_fourth_wave = $(call mem_direct_after_wave,$(1),\
    $(call mem_direct_after_wave,$(1),$(call mem_direct_after_wave,$(1),$(MEM_DIRECT_PENDING_OBJS))))
MEM_DIRECT_USE_PCH = $(or $(MEM_DIRECT_PCH_CACHED),$(call mem_direct_fourth_wave,$(MEM_DIRECT_JOBS)),\
    $(and $(MEM_DIRECT_CPUS),$(call mem_direct_fourth_wave,$(MEM_DIRECT_CPUS))))
else
# A cold GCC PCH delays every object by roughly one parse. It can pay off
# with another wave of compilation, or when a single wave would parse
# gigabytes of root headers concurrently. 6 GiB of repeated root text is
# a contention proxy, between the measured 32- and 64-shard workloads on a
# 111 MiB root. It does not bound peak RSS.
MEM_DIRECT_HEAVY_ROOT_COUNT := $(shell bytes=$$(wc -c 2>/dev/null < "$(MEM_DIRECT_MODEL_HEADER)"); \
    if [ "$${bytes:-0}" -gt 0 ]; then echo $$(( (6 * 1024 * 1024 * 1024 - 1) / bytes + 1 )); fi)
MEM_DIRECT_AFTER_FIRST_OBJ = $(wordlist 2,$(words $(OBJS)),$(MEM_DIRECT_PENDING_OBJS))
MEM_DIRECT_EXTRA_WAVE = $(or $(word $(MEM_DIRECT_JOBS),$(MEM_DIRECT_AFTER_FIRST_OBJ)),\
    $(and $(MEM_DIRECT_CPUS),$(word $(MEM_DIRECT_CPUS),$(MEM_DIRECT_AFTER_FIRST_OBJ))))
MEM_DIRECT_HEAVY_WAVE = $(and $(MEM_DIRECT_HEAVY_ROOT_COUNT),$(word $(MEM_DIRECT_HEAVY_ROOT_COUNT),$(MEM_DIRECT_PENDING_OBJS)))
MEM_DIRECT_USE_PCH = $(or $(MEM_DIRECT_PCH_CACHED),\
    $(and $(word 3,$(MEM_DIRECT_PENDING_OBJS)),$(or $(MEM_DIRECT_EXTRA_WAVE),$(MEM_DIRECT_HEAVY_WAVE))))
endif
else
MEM_DIRECT_USE_PCH := $(filter 1,$(MEM_DIRECT_PCH))
endif

MEM_DIRECT_PCH_PREREQUISITE = $(if $(MEM_DIRECT_USE_PCH),$(MEM_DIRECT_PCH_FILE))
MEM_DIRECT_PCH_FLAGS = $(if $(MEM_DIRECT_USE_PCH),$(MEM_DIRECT_PCH_INCLUDE))

# Use a separate header so GCC cannot implicitly pick up a stale PCH when disabled.
gen_addr_pch.hpp:
	@printf '%s\n' '#include "gen_addr.hpp"' > $@

$(MEM_DIRECT_PCH_FILE): gen_addr_pch.hpp gen_addr.hpp .compile_flags $(if $(wildcard $(MEM_DIRECT_PCH_FILE).d),,FORCE)
	$(CXX) $(MEM_DIRECT_CXXFLAGS) -c -x c++-header -MD -MP -MF $@.d.tmp -MT $@ $< -o $@.tmp
	mv $@.d.tmp $@.d
	mv $@.tmp $@

-include $(MEM_DIRECT_PCH_FILE).d
endif
{% endif %}

.PHONY: FORCE
.compile_flags: FORCE
	@printf '%s\n' $(MEM_DIRECT_COMPILE_SIGNATURE) > $@.tmp
	@if cmp -s $@.tmp $@; then rm $@.tmp; else mv $@.tmp $@; fi

# Driver flags can include libraries needed by the model and its dependencies.
export.bin: $(OBJS) $(LIB_DUT_PATH)
	$(CXX) $(MEM_DIRECT_BASE_LDFLAGS) -o $@ \
		$(OBJS) $(DUT_LDFLAGS) $(MEM_DIRECT_RPATH) $(LDLIBS) $(MEM_DIRECT_DRIVER_FLAGS)

# Reusing a PCH does not change the object. The order-only edge makes it
# available before compiling. Retain normal header dependencies even if a
# later build changes -j or disables the PCH altogether.
.SECONDEXPANSION:
$(OBJS): gen_addr.hpp .compile_flags | $$(MEM_DIRECT_PCH_PREREQUISITE)

%.o: %.cpp
	$(CXX) $(MEM_DIRECT_CXXFLAGS) $(MEM_DIRECT_PCH_FLAGS) -MMD -MP -c $< -o $@

-include $(OBJS:.o=.d)
