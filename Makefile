# SPDX-License-Identifier: GPL-2.0-or-later
# make x86      build/x86/SYSFETCH.EXE, for FreeDOS and other DOS on x86. Needs Open Watcom: WATCOM=its directory
# make riscv    build/riscv/SYSFETCH.EXE, for DOS on RISC-V. Needs github.com/Opvolger/dos-riscv: DOS_RISCV=its directory
# make          what can be built here
DOS_RISCV ?= $(firstword $(wildcard ../dos-riscv ../dos-win31-jh7110) ../dos-riscv)
WATCOM ?= /opt/watcom
SRC := sysfetch.c sysf_x86.h sysf_rv.h

all: $(if $(wildcard $(WATCOM)/binl64/wcl),x86) $(if $(wildcard $(DOS_RISCV)/lib/crt0.c),riscv)
	@$(if $^,:,echo "Set WATCOM or DOS_RISCV: see README.md"; exit 1)
x86: build/x86/SYSFETCH.EXE
riscv: build/riscv/SYSFETCH.EXE

build/x86/SYSFETCH.EXE: $(SRC) Makefile
	@mkdir -p $(@D)
	WATCOM=$(WATCOM) PATH=$(WATCOM)/binl64:$$PATH INCLUDE=$(WATCOM)/h \
		wcl -q -bt=dos -ms -0 -os -s -wx -we -fo=$(@D)/ -fe=$@ -l=dos sysfetch.c

# The compiler options and the C library are those of dos-riscv
build/riscv/SYSFETCH.EXE: $(SRC) Makefile
	@mkdir -p $(@D)
	$(MAKE) -C $(DOS_RISCV) SYSFETCH=$(CURDIR) build/programs/SYSFETCH.EXE
	cp $(DOS_RISCV)/build/programs/SYSFETCH.EXE $@
clean:
	rm -rf build
.PHONY: all x86 riscv clean
