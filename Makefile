# make            build/fruitstats.elf (needs FruitBasket running on the console)
# make release    build/install-fruitstats.elf, the installer
# make test       the PC tests (no console): the readings, the process list and the screens against tests/fake_ps5.c
# make check      slug, version, icon and app.json, before a release
# make probe      build/fruitstats-probe.elf and -gamemem.elf (probe/*.c say what they do)
# On Windows: sh wsl-build.sh <targets> in WSL. The app goes to the console only with the game closed.
APP := fruitstats
APP_SRCS := sensors.c sensors_ps5.c procs.c gamemem.c chart.c bc7.c
APP_LIBS := -lkernel_sys
FRUITBASKET ?= ../fruitbasket-v0.3.4-official
ifeq ($(wildcard $(FRUITBASKET)/sdk/app.mk),)
$(error FruitBasket not found at $(FRUITBASKET): git clone --branch v0.3.4 https://github.com/hadobedo/FruitBasket, or set FRUITBASKET=)
endif
export FRUITBASKET
APP_TEST := test-pc
include $(FRUITBASKET)/sdk/app.mk
$(LAYOUT_OUTPUTS): icon.png
$(B)/$(APP).elf: sensors.h sensors_ps5.h procs.h gamemem.h chart.h bc7.h

HB := $(B)/host
HOSTCC ?= cc
HOSTFLAGS := -std=gnu11 -O1 -g -Wall -Wextra -Wno-unused-parameter -fsanitize=address,undefined -fno-sanitize-recover=undefined -I.
CORE := tests/fake_ps5.c sensors.c procs.c gamemem.c
HEADERS := sensors.h procs.h gamemem.h chart.h bc7.h tests/testkit.h
$(HB)/test_procs $(HB)/test_sensors: $(HB)/%: tests/%.c $(CORE) $(HEADERS)
	@mkdir -p $(HB)
	$(HOSTCC) $(HOSTFLAGS) -o $@ $< $(CORE) -lm -pthread
$(HB)/test_ui: tests/test_ui.c app.c chart.c bc7.c $(CORE) $(HEADERS) $(LAYOUT_OUTPUTS)
	@mkdir -p $(HB)
	$(HOSTCC) $(HOSTFLAGS) -DFRUITSTATS_TEST -I$(RT) -I$(B) -I$(DESKTOP) -o $@ tests/test_ui.c $(DESKTOP)/phone.c chart.c bc7.c $(CORE) -lm -pthread
test-pc: $(HB)/test_procs $(HB)/test_sensors $(HB)/test_ui
	@for t in $^; do ./$$t || exit 1; done
probe:
	$(MAKE) -C probe
.PHONY: test-pc probe
