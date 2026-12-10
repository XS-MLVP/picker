NINJA ?= ninja
jobs = $(or $(patsubst -j%,%,$(lastword $(filter -j%,$(MAKEFLAGS)))),$(NPROC))
.DEFAULT_GOAL := all
.NOTPARALLEL:
.PHONY: all comp run copy_xspcomm clean help
all comp run copy_xspcomm:
	@python3 configure_uvm.py
	@$(NINJA) $(if $(jobs),-j$(jobs)) $@
clean:
	@python3 configure_uvm.py clean
help:
	@echo 'Targets: all comp copy_xspcomm run clean'
