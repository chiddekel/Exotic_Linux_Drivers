# ViRGE Stream3D. "make check" needs only a C compiler; the guest targets need podman and
# the emulator directory (see README.md).
CFLAGS ?= -O2 -g
WARN = -Wall -Wextra -Wno-missing-field-initializers
KDIR ?= /usr/src/linux-headers-3.2.0-4-486
VIRGE_EMULATOR_DIR ?= $(abspath ../../../emulator)
COMMIT = $(shell git describe --always --dirty 2>/dev/null || echo unknown)
IMAGE = virge-build
PODMAN = podman run --rm --platform linux/386 --security-opt label=disable -v $(CURDIR):/p -w /p $(IMAGE)
GUEST = build/vs3d-triangle build/vs3d-corridor build/vs3d-bench build/vs3d-probe build/vs3d-test build/vs3d-fbtest build/vs3d-streamtest build/vs3d-restore build/vs3d-walk build/vs3d-widetest build/vs3d-relatetest build/vs3d-potoktest build/vs3d-planstest build/vs3d-picturetest build/vs3d-spanstest build/vs3d-relatebench build/vs3d-potok build/gameprobe build/eipprobe
LIB = lib/setup.c lib/vs3d.c lib/config.c
HDR = $(wildcard potok/*.h lib/*.h driver/*.h demos/*.h engine/*.h tests/*.h)
GCC = $(CC) -std=gnu99 $(CFLAGS) $(WARN) -march=i586 -static

.PHONY: FORCE check layers guest dosbox dosemu tombraider descent2 velocity whiplash in-guest-env install uninstall emulator-dir triangle fbtest streamtest widetest relatetest potoktest walktest autotest soak clean

check: layers build/spans build/potok build/relate build/relcompile build/plans build/host build/world build/view build/ptk build/level01.v3d
	./build/host build/triangle.ppm
	./build/potok build/potok
	./build/relcompile --check
	./build/plans
	./build/relate ALL+clock 60 2>/dev/null
	./build/relate BASE 60 2>/dev/null
	./build/world build/level01.v3d
	./build/view build/level01.v3d 2 1200
	./build/ptk build/scene.ptk
	./build/spans
	python3 tools/report.py --self-test

build/spans: tests/spans.c potok/spans.c $(HDR)
	@mkdir -p build
	$(CC) -std=gnu99 $(CFLAGS) $(WARN) -o $@ tests/spans.c potok/spans.c -lm

# Games and engines know Potok only, never the card.
OVER_POTOK = $(wildcard engine/*.[ch] dosemu/*.[ch]) potok/potok.c potok/potok.h potok/cpu.c potok/relation.c potok/relation.h potok/picture.h potok/spans.c potok/spans.h \
	demos/corridor.c demos/game.c demos/game.h demos/potok.c demos/scene.c demos/scene.h demos/scene_potok.c demos/walk.c
layers:
	@! grep -nE 'vs3d(_ioctl|_regs)?\.h|setup\.h|vs3d_[a-z_]+ *\(' $(OVER_POTOK) | grep -vE 'vs3d_(out|phd|fill)_[a-z]+ *\(' || { echo "these files must use potok.h, not the card" >&2; exit 1; }

POTOK = potok/potok.c potok/virge.c potok/cpu.c potok/relation.c
# lib/vs3d.c with the software card of tests/card.c instead of /dev/vs3d
build/card.o: lib/vs3d.c $(HDR)
	@mkdir -p build
	$(CC) -std=gnu99 $(CFLAGS) $(WARN) -include tests/card_redirect.h -c -o $@ lib/vs3d.c
build/potok: tests/potok.c tests/card.c tests/model.c engine/phd.c $(POTOK) build/card.o lib/setup.c lib/config.c driver/vs3d_core.c $(HDR)
	$(CC) -std=gnu99 $(CFLAGS) $(WARN) -no-pie -o $@ tests/potok.c tests/card.c tests/model.c engine/phd.c $(POTOK) build/card.o lib/setup.c lib/config.c driver/vs3d_core.c -lm

# Ready plans of the prototypes on the driver of this project
OLD = prototypes/potok-v0.27
build/plans: tests/plans.c tests/card.c tests/model.c build/card.o potok/relation.c lib/setup.c lib/config.c driver/vs3d_core.c $(HDR)
	$(CC) -std=gnu99 $(CFLAGS) $(WARN) -Wno-unused-function -I$(OLD) -o $@ tests/plans.c tests/card.c tests/model.c build/card.o potok/relation.c lib/setup.c lib/config.c driver/vs3d_core.c -lm

build/relcompile: tools/relcompile.c potok/relation.c $(HDR)
	@mkdir -p build
	$(CC) -std=gnu99 $(CFLAGS) $(WARN) -o $@ tools/relcompile.c potok/relation.c

# The same test runs in the guest with the driver, as vs3d-relatetest.
build/relate: tests/relate.c tests/card.c tests/model.c build/card.o lib/setup.c lib/config.c driver/vs3d_core.c $(HDR)
	$(CC) -std=gnu99 $(CFLAGS) $(WARN) -o $@ tests/relate.c tests/card.c tests/model.c build/card.o lib/setup.c lib/config.c driver/vs3d_core.c -lm

build/host: tests/host.c tests/model.c lib/setup.c driver/vs3d_core.c $(HDR)
	@mkdir -p build
	$(CC) $(CFLAGS) $(WARN) -o $@ tests/host.c tests/model.c lib/setup.c driver/vs3d_core.c -lm

ENGINE = engine/engine.c demos/game.c
build/world: tests/world.c tests/model.c potok/potok.c $(ENGINE) lib/setup.c driver/vs3d_core.c $(HDR)
	@mkdir -p build
	$(CC) -std=gnu99 $(CFLAGS) $(WARN) -pthread -o $@ tests/world.c tests/model.c potok/potok.c $(ENGINE) lib/setup.c driver/vs3d_core.c -lm

build/view: tests/view.c tests/model.c potok/potok.c $(ENGINE) lib/setup.c driver/vs3d_core.c $(HDR)
	@mkdir -p build
	$(CC) -std=gnu99 $(CFLAGS) $(WARN) -pthread -o $@ tests/view.c tests/model.c potok/potok.c $(ENGINE) lib/setup.c driver/vs3d_core.c -lm

build/ptk: tests/ptk.c tests/model.c potok/potok.c engine/ptk.c lib/setup.c driver/vs3d_core.c $(HDR)
	@mkdir -p build
	$(CC) -std=gnu99 $(CFLAGS) $(WARN) -o $@ tests/ptk.c tests/model.c potok/potok.c engine/ptk.c lib/setup.c driver/vs3d_core.c -lm

build/scancheck: tests/scancheck.c tests/model.c driver/vs3d_core.c $(HDR)
	@mkdir -p build
	$(CC) $(CFLAGS) $(WARN) -o $@ tests/scancheck.c tests/model.c driver/vs3d_core.c -lm

# The offline world compiler runs here, not on the old machine.
build/vs3d-compile: tools/compile.c engine/format.h
	@mkdir -p build
	$(CC) -std=gnu99 $(CFLAGS) $(WARN) -o $@ tools/compile.c -lm
build/%.v3d: demos/%.map build/vs3d-compile
	./build/vs3d-compile $< $@

# Module and guest programs, built inside the Debian 7 container.
guest: build/level01.v3d
	@mkdir -p build
	@podman image exists $(IMAGE) || podman build -q --platform linux/386 -t $(IMAGE) build-env
	$(PODMAN) make -s in-guest-env COMMIT=$(COMMIT)

# Also directly on a Debian 7 with gcc, make and the kernel headers.
build:
	@mkdir -p build
$(GUEST): | build
in-guest-env: $(GUEST)
	@$(MAKE) -s -C $(KDIR) M=$(CURDIR)/driver modules
	@cp driver/vs3d.ko build/

# On the machine with the card, as root, after "make in-guest-env" there or "make guest" elsewhere.
# The module is never loaded because the card was found: a first start that hangs must not come back
# with each boot. "modprobe vs3d" and a line in /etc/modules still work.
KVER ?= 3.2.0-4-486
PREFIX ?= /usr/local
MODDIR = $(DESTDIR)/lib/modules/$(KVER)/extra
install:
	@[ -f build/vs3d.ko ] && [ -f build/vs3d-walk ] && [ -f build/level01.v3d ] || { echo "build first: make in-guest-env build/level01.v3d" >&2; exit 1; }
	install -d $(MODDIR) $(DESTDIR)$(PREFIX)/bin $(DESTDIR)$(PREFIX)/share/vs3d $(DESTDIR)/etc/modprobe.d
	install -m 644 build/vs3d.ko $(MODDIR)/
	install -m 755 $(filter build/vs3d-%,$(GUEST)) $(DESTDIR)$(PREFIX)/bin/
	install -m 644 build/level01.v3d $(DESTDIR)$(PREFIX)/share/vs3d/
	printf '%s\n' 'blacklist s3fb' 'blacklist vs3d' > $(DESTDIR)/etc/modprobe.d/vs3d-blacklist.conf
	[ -n "$(DESTDIR)" ] || depmod $(KVER)

uninstall:
	rm -f $(MODDIR)/vs3d.ko $(addprefix $(DESTDIR)$(PREFIX)/bin/,$(notdir $(filter build/vs3d-%,$(GUEST)))) \
	  $(DESTDIR)$(PREFIX)/share/vs3d/level01.v3d $(DESTDIR)/etc/modprobe.d/vs3d-blacklist.conf
	[ -n "$(DESTDIR)" ] || depmod $(KVER)

# DOSBox 0.74 with a ViRGE whose 3D engine is the card (needs the network once).
DOSBOX_SHA = 13f74916e2d4002bad1978e55727f302ff6df3d9be2f9b0e271501bd0a938e05
dosbox:
	@mkdir -p dosbox/build
	@[ -f dosbox/build/dosbox_0.74.orig.tar.gz ] || curl -fsSL -o dosbox/build/dosbox_0.74.orig.tar.gz \
	  http://archive.debian.org/debian/pool/main/d/dosbox/dosbox_0.74.orig.tar.gz
	@echo "$(DOSBOX_SHA)  dosbox/build/dosbox_0.74.orig.tar.gz" | sha256sum -c --quiet
	@podman image exists virge-dosbox-build || podman build -q --platform linux/386 -t virge-dosbox-build dosbox
	podman run --rm --platform linux/386 --security-opt label=disable -v $(CURDIR):/p virge-dosbox-build sh /p/dosbox/build.sh

# The SDL output of DOSEMU 1.4 for vs3d.ko: 256 colour pictures, and polygons of Tomb Raider.
DOSEMU_URL = http://archive.debian.org/debian/pool/contrib/d/dosemu
dosemu:
	@mkdir -p dosemu/build
	@for f in dosemu_1.4.0+svn.2080.orig.tar.bz2 dosemu_1.4.0+svn.2080-1.debian.tar.gz; do \
	  [ -f dosemu/build/$$f ] || curl -fsSL -o dosemu/build/$$f $(DOSEMU_URL)/$$f || exit 1; done
	@podman image exists virge-dosbox-build || podman build -q --platform linux/386 -t virge-dosbox-build dosbox
	@podman image exists virge-dosemu-build || podman build -q --platform linux/386 -t virge-dosemu-build dosemu
	podman run --rm --platform linux/386 --security-opt label=disable -v $(CURDIR):/p virge-dosemu-build sh /p/dosemu/build.sh

build/vs3d-triangle: demos/triangle.c $(LIB) $(HDR)
	$(GCC) -o $@ demos/triangle.c $(LIB) -lm -lrt
build/vs3d-corridor: demos/corridor.c demos/scene.c demos/scene_potok.c $(POTOK) $(LIB) $(HDR)
	$(GCC) -o $@ demos/corridor.c demos/scene.c demos/scene_potok.c $(POTOK) $(LIB) -lm -lrt
# Changes when the commit does, so that a report never names an old one.
build/commit: FORCE
	@echo '$(COMMIT)' | cmp -s - $@ || echo '$(COMMIT)' > $@
build/vs3d-walk: demos/walk.c $(ENGINE) $(POTOK) $(LIB) $(HDR)
	$(GCC) -pthread -o $@ demos/walk.c $(ENGINE) $(POTOK) $(LIB) -lm -lrt
build/vs3d-bench: bench/bench.c demos/scene.c bench/scene_card.c $(LIB) $(HDR) build/commit $(wildcard driver/*.[ch])
	$(GCC) -DCOMMIT='"$(COMMIT)"' -o $@ bench/bench.c demos/scene.c bench/scene_card.c $(LIB) -lm -lrt
build/vs3d-probe: bench/probe.c $(LIB) $(HDR)
	$(GCC) -o $@ bench/probe.c $(LIB) -lm -lrt
build/vs3d-test: tests/guest.c tests/model.c demos/scene.c bench/scene_card.c $(LIB) $(HDR)
	$(GCC) -pthread -o $@ tests/guest.c tests/model.c demos/scene.c bench/scene_card.c $(LIB) -lm -lrt
build/vs3d-fbtest: tests/fb.c $(LIB) $(HDR)
	$(GCC) -o $@ tests/fb.c $(LIB) -lm -lrt
build/vs3d-streamtest: tests/stream.c demos/scene.c bench/scene_card.c $(LIB) $(HDR)
	$(GCC) -o $@ tests/stream.c demos/scene.c bench/scene_card.c $(LIB) -lm -lrt
build/vs3d-potok: demos/potok.c engine/ptk.c $(POTOK) $(LIB) $(HDR)
	$(GCC) -o $@ demos/potok.c engine/ptk.c $(POTOK) $(LIB) -lm -lrt
build/vs3d-widetest: tests/wide.c demos/scene.c bench/scene_card.c $(LIB) $(HDR)
	$(GCC) -o $@ tests/wide.c demos/scene.c bench/scene_card.c $(LIB) -lm -lrt
build/vs3d-potoktest: tests/potok.c engine/phd.c $(POTOK) $(LIB) $(HDR)
	$(GCC) -o $@ tests/potok.c engine/phd.c $(POTOK) $(LIB) -lm -lrt
build/vs3d-planstest: tests/plans.c potok/relation.c $(LIB) $(HDR)
	$(GCC) -Wno-unused-function -I$(OLD) -o $@ tests/plans.c potok/relation.c $(LIB) -lm -lrt
build/vs3d-relatebench: bench/relate.c $(POTOK) $(LIB) $(HDR)
	$(GCC) -o $@ bench/relate.c $(POTOK) $(LIB) -lm -lrt
build/vs3d-picturetest: tests/picture.c potok/picture.c $(HDR)
	$(GCC) -o $@ tests/picture.c potok/picture.c -lrt
build/vs3d-spanstest: tests/spans.c potok/spans.c $(HDR)
	$(GCC) -o $@ tests/spans.c potok/spans.c -lm
build/vs3d-relatetest: tests/relate.c $(LIB) $(HDR)
	$(GCC) -o $@ tests/relate.c $(LIB) -lm -lrt
build/gameprobe: bench/gameprobe.c
	$(GCC) -o $@ bench/gameprobe.c -lrt
build/eipprobe: bench/eipprobe.c
	$(GCC) -o $@ bench/eipprobe.c -lrt
build/vs3d-restore: tools/restore.c $(HDR)
	$(GCC) -o $@ tools/restore.c

emulator-dir:
	@test -x $(VIRGE_EMULATOR_DIR)/run-test.sh || { \
	  echo "no emulator in $(VIRGE_EMULATOR_DIR); set VIRGE_EMULATOR_DIR=/path/to/emulator" >&2; exit 1; }

triangle: guest emulator-dir
	$(VIRGE_EMULATOR_DIR)/run-test.sh build "./vs3d-triangle 0 triangle.ppm"
fbtest: guest emulator-dir
	$(VIRGE_EMULATOR_DIR)/run-test.sh build "rmmod vs3d; insmod ./vs3d.ko fb=1 && ./vs3d-fbtest && ./vs3d-picturetest && ./vs3d-spanstest 300"
potoktest: guest emulator-dir build/ptk
	./build/ptk build/scene.ptk
	$(VIRGE_EMULATOR_DIR)/run-test.sh build "./vs3d-potok --shot potok.ppm scene.ptk"
	./build/ptk --compare build/scene.ptk $(VIRGE_EMULATOR_DIR)/vm-test/out/potok.ppm
# A game in a window of 86Box, to play. The guest must have it in /games.
# Measurement only. Rebuild the plugin even if the previous revision is present.
.PHONY: tombbench
tombbench: dosemu
	$(MAKE) tombraider GAME="TOMB TOMB.EXE benchmark"

tombraider: GAME = TOMB TOMB.EXE
descent2: GAME = D2 D2DEMO.EXE
velocity: GAME = TV TV.EXE
whiplash: GAME = WHIPLASH WHIP.EXE
tombraider descent2 velocity whiplash: guest emulator-dir
	@[ -f dosemu/build/libplugin_sdl.so ] || $(MAKE) dosemu
	@mkdir -p dosemu/build/game
	@cp build/vs3d.ko build/vs3d-restore dosemu/build/libplugin_sdl.so dosemu/game.sh dosemu/build/game/
	VIRGE_TEST_QPA=$${VIRGE_TEST_QPA:-xcb} $(VIRGE_EMULATOR_DIR)/run-test.sh --games --time 86400 dosemu/build/game "sh ./game.sh $(GAME)"

relatetest: guest emulator-dir
	$(VIRGE_EMULATOR_DIR)/run-test.sh build "./vs3d-relatetest ALL+clock 200 && ./vs3d-relatetest BASE 5 && ./vs3d-planstest && ./vs3d-potoktest"
widetest: guest emulator-dir
	$(VIRGE_EMULATOR_DIR)/run-test.sh build "./vs3d-widetest"
	$(VIRGE_EMULATOR_DIR)/run-test.sh --slow 32 build "./vs3d-widetest"
streamtest: guest emulator-dir
	$(VIRGE_EMULATOR_DIR)/run-test.sh --time 3600 build "./vs3d-streamtest"
	$(VIRGE_EMULATOR_DIR)/run-test.sh --time 3600 --slow 32 build "./vs3d-streamtest"
walktest: guest emulator-dir
	$(VIRGE_EMULATOR_DIR)/run-test.sh --time 3600 build "./vs3d-walk --auto level01.v3d"
	$(VIRGE_EMULATOR_DIR)/run-test.sh --time 3600 --slow 32 build "./vs3d-walk --auto --pages 40 --disk-ms 30 --frames 400 level01.v3d"
autotest: guest emulator-dir
	$(VIRGE_EMULATOR_DIR)/run-test.sh --time 3600 build "./vs3d-test ."
	$(VIRGE_EMULATOR_DIR)/run-test.sh --time 3600 --slow 32 build "./vs3d-test --quick ."
soak: guest emulator-dir
	$(VIRGE_EMULATOR_DIR)/run-test.sh --time 36000 build "./vs3d-test --soak ."

clean:
	rm -rf build
	rm -rf driver/*.o driver/*.ko driver/*.mod.c driver/.*.cmd driver/.tmp_versions driver/modules.order driver/Module.symvers
