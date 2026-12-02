#Makefile for {{__TOP_MODULE_NAME__}}

export SIMULATOR = {{__SIMULATOR__}}
export TRACE := {{__TRACE__}}
export PROJECT := {{__TOP_MODULE_NAME__}}
export TARGET := UT_{{__TOP_MODULE_NAME__}}
export VERBOSE := {{__VERBOSE__}}
export EXAMPLE := {{__EXAMPLE__}}
export TLANG := {{__TARGET_LANGUAGE__}}
export SIMULATOR_FLAGS := {{__VFLAG__}}
export CFLAGS := {{__CFLAG__}}
export COVERAGE := {{__COVERAGE__}}
export CHECKPOINTS := {{__CHECKPOINTS__}}
export VPI := {% if __HAS_VPI_VIEWS__ %}ON{% else %}OFF{% endif %}
export RW_TYPE := {{__RW_TYPE__}}
export NPROC := {{__BUILD_THREADS__}}

ifeq ($(SIMULATOR), verilator)
MEM_DIRECT_TARGET_FILE := build/DPI{{__TOP_MODULE_NAME__}}/V{{__TOP_MODULE_NAME__}}___024root.h
endif
ifeq ($(SIMULATOR), gsim)
MEM_DIRECT_TARGET_FILE := build/_SRC/{{__TOP_MODULE_NAME__}}.h
endif

all: release 

compile:
	mkdir -p build
	@test -f {{__TOP_MODULE_NAME__}}.xscfg || cp ${TARGET}/{{__TOP_MODULE_NAME__}}.xscfg {{__TOP_MODULE_NAME__}}.xscfg
	cp pli.tab build/pli.tab
	@echo -n "[TIME LOG] {{__SIMULATOR__}} generate START: "  && date +%s.%3N
	/usr/bin/time cmake . -Bbuild -DSIMULATOR=$(SIMULATOR) -DTRACE=$(TRACE) -DPROJECT=$(PROJECT) -DCMAKE_BUILD_PARALLEL=$(NPROC) -DRW_TYPE=$(RW_TYPE)
	@echo -n "[TIME LOG] {{__SIMULATOR__}} generate END: " && date +%s.%3N
	/usr/bin/time cmake --build build --config release --parallel $(NPROC)
	@echo -n "[TIME LOG] {{__SIMULATOR__}} build END: " && date +%s.%3N

ifeq ($(RW_TYPE), MEM_DIRECT)
ifdef MEM_DIRECT_TARGET_FILE
	@test -f "$(MEM_DIRECT_TARGET_FILE)" || { echo "Missing generated model header: $(MEM_DIRECT_TARGET_FILE)" >&2; exit 1; }
	# The model header can already exist after a failed build. Mark successful
	# generation separately so the retry can generate missing shards or reuse them.
	@set -e; \
		if [ ! -f mem_direct/.generated ] || [ ! -f mem_direct/Makefile ]; then \
			echo -n "[TIME LOG] mem_direct export START: "; date +%s.%3N; \
			rm -rf mem_direct; \
			"{{__GENERATOR_PICKER_PATH__}}" export "$(MEM_DIRECT_TARGET_FILE)" \
				--source_dir "{{__GENERATOR_TEMPLATE_PATH__}}/mem_direct" --target_dir ./mem_direct \
				--source_module_name $(PROJECT) --sim $(SIMULATOR); \
			touch mem_direct/.generated; \
			echo -n "[TIME LOG] mem_direct export END: "; date +%s.%3N; \
		fi
	@echo -n "[TIME LOG] mem_direct gen START: " && date +%s.%3N
	@$(MAKE) -C mem_direct -j$(NPROC) TOP_NAME=$(PROJECT)
	@./mem_direct/export.bin $(PROJECT).xscfg
	@rm -rf mem_direct_tmp
	@echo -n "[TIME LOG] mem_direct gen END: " && date +%s.%3N
endif
endif

release: compile
	@cp -r build/${TARGET} .
ifeq ($(SIMULATOR), vcs)
ifeq ($(COVERAGE), ON)
	@cp build/coverage/coverage coverage/coverage
endif
endif
	# Bring .vdb alongside the .so so the runtime -cm_dir (anchored to the .so
	# directory by dut_base.cpp) finds the database and appends new testdata.
	@cp -r build/${PROJECT}.vdb . 2>/dev/null || true
	@cp build/_SRC/*.h ${TARGET}/ 2>/dev/null|| true
	@cp build/_SRC/*.hpp ${TARGET}/ 2>/dev/null|| true
	@cp *.hpp ${TARGET}/
	@mv {{__TOP_MODULE_NAME__}}.xscfg ${TARGET}/{{__TOP_MODULE_NAME__}}.xscfg
	@make -f mk/${TLANG}.mk
	

ifeq ($(VERBOSE), OFF) # if VERBOSE is OFF
	@rm -rf build cmake cpp mk python java scala golang lua CMakeLists.txt dut_base.* 2>/dev/null|| true
	@rm -rf ${TARGET}.cpp filelist.f *.fst 2>/dev/null|| true
	@rm -rf mem_direct
	@mv ${TARGET}/*.v ${TARGET}/*.sv . 2>/dev/null|| true
	@cd ${TARGET} && make purge
ifeq ($(COVERAGE), OFF)
	@rm Makefile
	@rm *.v *.sv
endif
endif

coverage:
ifeq ($(COVERAGE), ON)
ifeq ($(SIMULATOR), verilator)
	@rm -rf coverage/
	@verilator_coverage -write-info coverage.info ./V${PROJECT}_coverage.dat
	@genhtml coverage.info --output-directory coverage
else
# TODO: add vcs?
	@echo $(SIMULATOR) TBD
endif
else
	@echo coverage is not on
endif

clean:
