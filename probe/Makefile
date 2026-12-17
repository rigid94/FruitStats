# The one-shot probes: `make -C probe` builds build/fruitstats-probe.elf (probe.c) and build/fruitstats-gamemem.elf
# (gamemem.c). They are never sent from here.
PS5_PAYLOAD_SDK ?= /opt/ps5-payload-sdk
LLVM_CONFIG ?= $(shell command -v llvm-config 2>/dev/null)
export LLVM_CONFIG
all: ../build/fruitstats-probe.elf ../build/fruitstats-gamemem.elf
../build/fruitstats-%.elf: %.c ../sensors_ps5.c ../procs.c $(wildcard ../*.h)
	@mkdir -p ../build
	$(PS5_PAYLOAD_SDK)/bin/prospero-clang -O2 -Wall -Wextra -o $@ $(filter %.c,$^) -lkernel_sys
.PHONY: all
