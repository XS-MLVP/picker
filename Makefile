SHELL := bash
.SHELLFLAGS := -eu -o pipefail -c
.DEFAULT_GOAL := all

.PHONY: all init build install appimage test test_all test_vpi_all test_mem_direct_all \
        test_all_java test_all_scala clean wheel wheel_install tests smoke_tests unit_tests

include example/example.mk

export NPROC := $(shell (nproc 2>/dev/null || sysctl -n hw.ncpu) 2>/dev/null)
export BUILD_XSPCOMM_SWIG ?= python
PYTHON ?= python3

# Default target should not destroy previous builds
all: init build

init:
	@bash scripts/init.sh
	
build:
	cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_BUILD_PARALLEL=$(NPROC) $(ARGS)
	cmake --build build --parallel $(NPROC)

clean_build:
	rm -rf build

rebuild: clean_build build

install: build
	cmake --install build

appimage: init
	rm -rf AppDir
# Reuse existing build if present; otherwise configure and build
	@if [ ! -f build/CMakeCache.txt ]; then \
		cmake -DCMAKE_INSTALL_PREFIX=/usr . -Bbuild -DCMAKE_BUILD_TYPE=Release -DCMAKE_BUILD_PARALLEL=$(NPROC) $(ARGS); \
	else \
		echo "Using existing build directory for AppImage"; \
	fi
	cmake --build build --parallel $(NPROC)
# Install into AppDir
	DESTDIR="$(CURDIR)/AppDir" cmake --install build
# Pack Final AppImage
	linuxdeploy --appdir AppDir/ --output appimage  --desktop-file src/appimage/picker.desktop --icon-file src/appimage/logo256.png

test: build
	./build/bin/picker -h
	./build/bin/picker pack -h
	./build/bin/picker export -h

test_all:
	rm -rf output
	@for example in $(EXAMPLE_TEST_ALL); do \
		$(MAKE) test_$$example EXAMPLE_LANG=python ARGS="$(ARGS)" || exit $$?; \
	done

test_vpi_all:
	@for lang in cpp golang java lua python scala; do \
		$(MAKE) test_InternalSignals EXAMPLE_LANG=$$lang ARGS="$(ARGS)" || exit $$?; \
	done

test_mem_direct_all:
	@for lang in cpp golang java lua python scala; do \
		$(MAKE) test_CacheSignalCFG EXAMPLE_LANG=$$lang ARGS="$(ARGS)" || exit $$?; \
	done

test_all_java:
	@for example in $(EXAMPLE_TEST_ALL_JAVA); do \
		$(MAKE) test_$$example EXAMPLE_LANG=java ARGS="$(ARGS)" || exit $$?; \
	done

test_all_scala:
	@for example in $(EXAMPLE_TEST_ALL_SCALA); do \
		$(MAKE) test_$$example EXAMPLE_LANG=scala ARGS="$(ARGS)" || exit $$?; \
	done

clean:
	rm -rf temp build dist output app_image_build AppDir picker_out* picker_e203_ifu_ift2icb

wheel:
	cd dependence/xcomm && CFLAGS="$(CFLAGS) -fno-strict-aliasing" $(PYTHON) -m build --wheel
	NO_BUILD_XSPCOMM=1 $(PYTHON) -m build --wheel
	mkdir -p dist && cp dependence/xcomm/dist/*.whl ./dist

wheel_install: wheel
	@echo "Install in a fresh virtual environment: $(PYTHON) -m pip install --find-links=dist uc-picker"

# Run test suite
tests:
	$(MAKE) -C test all

smoke_tests:
	$(MAKE) -C test smoke

unit_tests: build
	cd build && ctest --output-on-failure -j$(NPROC)
