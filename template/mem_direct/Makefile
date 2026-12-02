.PHONY: default
.DELETE_ON_ERROR:
default: export.bin

# gen_addr.cpp includes the generated model header and uses std::filesystem.
# Keep C++17 by default; the Verilator branch below raises this when needed.
MEM_DIRECT_CXX_STANDARD := -std=c++17

UNAME_S := $(shell uname -s)
ifeq ($(UNAME_S), Darwin)
    # macOS: need full path of library
    WHOLE_ARCHIVE_LDFLAGS = -Wl,-force_load,$(LIB_DUT_PATH)
else
    # Linux/GNU: need the name of library
    WHOLE_ARCHIVE_LDFLAGS = -Wl,--whole-archive -l$(LIB_DUT_NAME) -Wl,--no-whole-archive
endif

{% if __SIMULATOR__ == "verilator" %}
LIB_DUT_NAME = DPI${TOP_NAME}
LIB_DUT_PATH := ../build/libDPI${TOP_NAME}.a
MEM_DIRECT_MODEL_HEADER := ../build/DPI$(TOP_NAME)/V$(TOP_NAME)___024root.h

# Verilator --timing models schedule delays with C++20 coroutines. Their root
# header includes verilated_timing.h, so the address generator must use the
# same standard and coroutine flag as the model instead of forcing C++17.
ifneq ($(shell grep -q 'verilated_timing.h' "$(MEM_DIRECT_MODEL_HEADER)" 2>/dev/null && echo yes),)
MEM_DIRECT_CXX_STANDARD := -std=c++20 -fcoroutines
endif

# Use the last VERILATOR_ROOT reported by `verilator -V`
V_ROOT := $(shell verilator -V | grep ROOT | grep verilator | tail -n 1 | awk '{print $$3}')
V_VERSION := $(shell verilator --version 2> /dev/null | cut -f2 -d' ' | tr -d '.')

CXXFLAGS += -I ${V_ROOT}/include -I ${V_ROOT}/include/vltstd/ \
		-I ../build/DPI${TOP_NAME} \
		-L../build  ${CFLAGS}
LDFLAGS += $(WHOLE_ARCHIVE_LDFLAGS) -Wl,-undefined,dynamic_lookup -Wl,-rpath,{{__XSPCOMM_LIB__}}
LDLIBS += -lpthread

# Verilator 5.050+ introduced a new FST writer backed by liblz4.
# Link that after DUT and before -lz to follow Verilator upstream practice.
ifeq ($(TRACE),fst)
ifeq ($(shell expr $(V_VERSION) \>= 5050 2> /dev/null),1)
LDLIBS += -llz4
endif
endif

LDLIBS += -lz -L{{__XSPCOMM_LIB__}} -lxspcomm
{% endif %}

{% if __SIMULATOR__ == "gsim" %}
LIB_DUT_NAME := UT${TOP_NAME}
LIB_DUT_PATH := ../build/libUT${TOP_NAME}.a

CXXFLAGS += -I ../build/_SRC \
		-L../build  \
		 ${CFLAGS} -Wno-unused-command-line-argument
LDFLAGS += $(WHOLE_ARCHIVE_LDFLAGS) -Wl,-rpath,./build # FIXME: Doesn't work in macOS
LDLIBS += -lpthread -lz -ldl
{% endif %}

# OBJS contains the list of object files generated from all .cpp files in the directory
CXXFLAGS += $(MEM_DIRECT_CXX_STANDARD) -I{{__XSPCOMM_INCLUDE__}}

OBJS := $(patsubst %.cpp, %.o, $(wildcard *.cpp))
MEM_DIRECT_CXX_VERSION := $(shell LC_ALL=C $(CXX) -v 2>&1 | grep -E '^(COLLECT_GCC=|Target:|gcc version |.*clang version )')
MEM_DIRECT_COMPILE_SIGNATURE := '$(subst ','"'"',$(CXX) $(MEM_DIRECT_CXX_VERSION) $(CXXFLAGS))'

{% if __SIMULATOR__ == "verilator" %}
MEM_DIRECT_PCH ?= auto
ifneq ($(findstring gcc version ,$(MEM_DIRECT_CXX_VERSION)),)
MEM_DIRECT_PCH_FILE := gen_addr_pch.hpp.gch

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

# A cold PCH delays every object by roughly one parse. Prefer it when we have
# another wave of compilation, or when a very large single wave would parse
# gigabytes of root headers concurrently. With a 111 MiB root, a single wave
# of 32 objects was faster without a cold PCH; 64 was faster with it. Use
# 6 GiB of repeated root text between those workloads as a contention proxy.
# The choice is about compile time; the text size does not bound peak RSS.
MEM_DIRECT_HEAVY_ROOT_COUNT := $(shell bytes=$$(wc -c 2>/dev/null < "$(MEM_DIRECT_MODEL_HEADER)"); \
    if [ "$${bytes:-0}" -gt 0 ]; then echo $$(( (6 * 1024 * 1024 * 1024 - 1) / bytes + 1 )); fi)
# make adds -j to MAKEFLAGS after it reads makefiles. These variables are
# evaluated during secondary expansion below. -j can oversubscribe the host,
# so a wave is also limited by the available CPU count when we know it.
MEM_DIRECT_CPUS := $(shell (nproc || sysctl -n hw.ncpu) 2>/dev/null)
MEM_DIRECT_JOB_FLAG = $(firstword $(filter -j%,$(MAKEFLAGS)))
MEM_DIRECT_JOBS = $(or $(patsubst -j%,%,$(MEM_DIRECT_JOB_FLAG)),$(if $(MEM_DIRECT_JOB_FLAG),$(words $(OBJS)),1))
MEM_DIRECT_AFTER_FIRST_OBJ = $(wordlist 2,$(words $(OBJS)),$(MEM_DIRECT_PENDING_OBJS))
MEM_DIRECT_EXTRA_WAVE = $(or $(word $(MEM_DIRECT_JOBS),$(MEM_DIRECT_AFTER_FIRST_OBJ)),\
    $(and $(MEM_DIRECT_CPUS),$(word $(MEM_DIRECT_CPUS),$(MEM_DIRECT_AFTER_FIRST_OBJ))))
MEM_DIRECT_HEAVY_WAVE = $(and $(MEM_DIRECT_HEAVY_ROOT_COUNT),$(word $(MEM_DIRECT_HEAVY_ROOT_COUNT),$(MEM_DIRECT_PENDING_OBJS)))
MEM_DIRECT_USE_PCH = $(or $(MEM_DIRECT_PCH_CACHED),\
    $(and $(word 3,$(MEM_DIRECT_PENDING_OBJS)),$(or $(MEM_DIRECT_EXTRA_WAVE),$(MEM_DIRECT_HEAVY_WAVE))))
else
MEM_DIRECT_USE_PCH := $(filter 1,$(MEM_DIRECT_PCH))
endif

MEM_DIRECT_PCH_PREREQUISITE = $(if $(MEM_DIRECT_USE_PCH),$(MEM_DIRECT_PCH_FILE))
MEM_DIRECT_PCH_FLAGS = $(if $(MEM_DIRECT_USE_PCH),-include gen_addr_pch.hpp -fpch-deps)

# Use a separate header so GCC cannot implicitly pick up a stale PCH when disabled.
gen_addr_pch.hpp:
	@printf '%s\n' '#include "gen_addr.hpp"' > $@

$(MEM_DIRECT_PCH_FILE): gen_addr_pch.hpp gen_addr.hpp .compile_flags $(if $(wildcard $(MEM_DIRECT_PCH_FILE).d),,FORCE)
	$(CXX) $(CXXFLAGS) -x c++-header -MD -MP -MF $@.d.tmp -MT $@ $< -o $@.tmp
	mv $@.d.tmp $@.d
	mv $@.tmp $@

-include $(MEM_DIRECT_PCH_FILE).d
endif
{% endif %}

.PHONY: FORCE
.compile_flags: FORCE
	@printf '%s\n' $(MEM_DIRECT_COMPILE_SIGNATURE) > $@.tmp
	@if cmp -s $@.tmp $@; then rm $@.tmp; else mv $@.tmp $@; fi

export.bin: $(OBJS)
	$(CXX) -o export.bin $^ $(LDFLAGS) $(LDLIBS) $(CXXFLAGS)

# Reusing a PCH does not change the object. The order-only edge makes it
# available before compiling, while -fpch-deps keeps the normal header edges
# even if a later build changes -j or disables the PCH altogether.
.SECONDEXPANSION:
$(OBJS): gen_addr.hpp .compile_flags | $$(MEM_DIRECT_PCH_PREREQUISITE)

%.o: %.cpp
	$(CXX) $(CXXFLAGS) $(MEM_DIRECT_PCH_FLAGS) -MMD -MP -c $< -o $@

-include $(OBJS:.o=.d)
