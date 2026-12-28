# Foundry: a CLAP drum machine for the Akai MPC Sample (64-bit ARM Linux, Cortex-A55).
# Build inside a Linux arm64 image with ./build.sh, which runs `make all test`.
#   make            build/Foundry.clap
#   make test       the tests against the built plug-in (tests/host.cpp) and the sound's fingerprint
#                   (tests/fingerprint.cpp: the output to the bit, against tests/fingerprint.txt)
#   make bench      build/bench: renders busy patterns; tools/bench.sh counts its instructions
#   make sanitize   the tests and fingerprint scenarios under AddressSanitizer and UBSan (build/asan)
#   make sp16-test  the SP-16 edition's tests on an emulated Cortex-A9; sp16-sanitize runs them under the sanitizers
CXX ?= g++
OUT := build
.DEFAULT_GOAL := all
WARN := -Wall -Wextra -Werror
# The MPC's cores. -ffp-contract=fast lets the compiler fuse multiply-adds; nothing here relies on IEEE errno,
# traps or exceptions.
OPT := -O3 -mcpu=cortex-a55 -ffp-contract=fast -fno-math-errno -fno-trapping-math
CXXFLAGS := -std=c++17 $(OPT) $(WARN) -fno-exceptions -fno-rtti -fvisibility=hidden -fPIC -Ithird_party/clap/include -Isrc -I$(OUT)
# Only clap_entry is exported; libstdc++ and libgcc are linked in so the MPC needs nothing beyond libc and libm. -s
# leaves out the symbol table (the code is the same; the exported clap_entry stays).
LDFLAGS := -shared -s -static-libgcc -static-libstdc++ -Wl,--gc-sections -Wl,-z,now -Wl,-O1 -Wl,--version-script=src/exports.map

SOURCES := src/foundry.cpp
HEADERS := $(wildcard src/*.h src/ui/*.h) $(OUT)/screen-art.h

$(OUT)/bake-screen: tools/bake-screen.cpp
	@mkdir -p $(OUT)
	$(CXX) -std=c++17 -O2 $(WARN) $< -lpng -o $@

$(OUT)/screen-art.h: assets/foundry-panel.png $(OUT)/bake-screen
	$(OUT)/bake-screen $< > $@.tmp && mv $@.tmp $@

.PHONY: all test bench clean fingerprint-update sanitize
all: $(OUT)/Foundry.clap

$(OUT)/Foundry.clap: $(SOURCES) $(HEADERS) src/exports.map Makefile
	@mkdir -p $(OUT)
	$(CXX) $(CXXFLAGS) $(SOURCES) $(LDFLAGS) -o $@

$(OUT)/host: tests/host.cpp tests/wav.h src/mpc_preview.h src/wave_file.h src/wave.h src/melodee_screen.h src/sample_screen.h src/fx.h src/dsp.h src/params.h Makefile
	@mkdir -p $(OUT)
	$(CXX) -std=c++17 -O2 $(WARN) -Ithird_party/clap/include tests/host.cpp -ldl -o $@

$(OUT)/fingerprint: tests/fingerprint.cpp tests/fingerprint_scenarios.h tests/audio_checks.h Makefile
	@mkdir -p $(OUT)
	$(CXX) -std=c++17 -O2 $(WARN) -Ithird_party/clap/include tests/fingerprint.cpp -ldl -o $@

test: $(OUT)/Foundry.clap $(OUT)/host $(OUT)/fingerprint
	$(OUT)/host $(OUT)/Foundry.clap $(OUT)
	$(OUT)/fingerprint $(OUT)/Foundry.clap --audio
	$(OUT)/fingerprint $(OUT)/Foundry.clap tests/fingerprint.txt > /dev/null

# The sound's hashes after a change meant to change the sound (see tests/fingerprint.cpp).
fingerprint-update: $(OUT)/Foundry.clap $(OUT)/fingerprint
	$(OUT)/fingerprint $(OUT)/Foundry.clap > tests/fingerprint.txt

$(OUT)/bench: tests/bench.cpp $(SOURCES) $(HEADERS) Makefile
	@mkdir -p $(OUT)
	$(CXX) -std=c++17 $(OPT) $(WARN) -g -Ithird_party/clap/include -Isrc -I$(OUT) tests/bench.cpp -o $@

bench: $(OUT)/bench

# The tests and every fingerprint scenario under AddressSanitizer and UBSan (build/asan): any read past a buffer,
# leak or undefined behaviour stops it. The fingerprints' hashes hold only for the release flags, so a mismatch
# there (exit 1) is expected; a sanitizer's report aborts instead (abort_on_error for both, so UBSan's is not an exit 1).
SAN := -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer -g1
SAN_RUN := ASAN_OPTIONS=detect_leaks=1:abort_on_error=1 UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1:abort_on_error=1
sanitize: $(OUT)/screen-art.h
	@mkdir -p $(OUT)/asan
	$(CXX) $(subst -O3,-O1,$(CXXFLAGS)) $(SAN) $(SOURCES) -shared -Wl,--version-script=src/exports.map -o $(OUT)/asan/Foundry.clap
	$(CXX) -std=c++17 -O1 $(SAN) -Ithird_party/clap/include tests/host.cpp -ldl -o $(OUT)/asan/host
	$(CXX) -std=c++17 -O1 $(SAN) -Ithird_party/clap/include tests/fingerprint.cpp -ldl -o $(OUT)/asan/fingerprint
	$(SAN_RUN) $(OUT)/asan/host $(OUT)/asan/Foundry.clap $(OUT)/asan
	$(SAN_RUN) $(OUT)/asan/fingerprint $(OUT)/asan/Foundry.clap --audio
	@$(SAN_RUN) \
	    $(OUT)/asan/fingerprint $(OUT)/asan/Foundry.clap tests/fingerprint.txt > $(OUT)/asan/fingerprint.log 2>&1; \
	    rc=$$?; if [ $$rc -gt 1 ]; then cat $(OUT)/asan/fingerprint.log; exit $$rc; fi; echo "sanitize: every fingerprint scenario ran clean"
	$(CXX) $(WAVE_TEST_FLAGS) -O1 $(SAN) tests/wave_file.cpp -pthread -o $(OUT)/asan/wave-file
	$(SAN_RUN) $(OUT)/asan/wave-file

clean:
	rm -rf $(OUT)

# SP-16. Bake the art with the build machine's compiler, then cross-compile the plug-in.
SP16_CXX ?= arm-linux-gnueabi-g++
SP16_OPT := -O3 -march=armv7-a -mtune=cortex-a9 -mfpu=neon -mfloat-abi=softfp -ffp-contract=fast -fno-math-errno -fno-trapping-math
SP16_FLAGS := -DFOUNDRY_SP16 -D_FILE_OFFSET_BITS=64 -DFOUNDRY_VERSION='"0.8.0-sp16.4"' -Ithird_party/sp16plugins
SP16_FONTS := assets/fonts/BarlowCondensed-BoldItalic.ttf assets/fonts/Barlow-SemiBold.ttf
SP16_HEADERS := $(HEADERS) $(OUT)/sp16-art.h $(wildcard third_party/sp16plugins/sixteen/*.h)
SP16_RUN ?= qemu-arm -cpu cortex-a9 -L /opt/sp16/sysroot
SP16_TEST_FLAGS := -std=c++17 -O2 $(WARN) -Wno-psabi -Ithird_party/clap/include -Ithird_party/sp16plugins
# The reader of the drums' own files, tested without the plug-in around it.
WAVE_TEST_FLAGS := -std=c++17 $(WARN) -DFOUNDRY_SP16 -D_FILE_OFFSET_BITS=64 -Isrc

.PHONY: sp16 sp16-preview sp16-test sp16-driftos-check sp16-patches-check sp16-neon-parity sp16-sanitize
sp16: $(OUT)/Foundry-sp16.clap
sp16-preview: $(OUT)/preview/data/driftos/Plugins/Foundry.clap

$(OUT)/bake-sp16: tools/bake-sp16.cpp Makefile
	@mkdir -p $(OUT)
	$(CXX) -std=c++17 -O2 $(WARN) $< $$(pkg-config --cflags --libs freetype2 libpng) -o $@

$(OUT)/sp16-art.h: $(OUT)/bake-sp16 $(SP16_FONTS) assets/sp16/foundry.png
	$^ > $@.tmp && mv $@.tmp $@

$(OUT)/Foundry-sp16.clap: $(SOURCES) $(SP16_HEADERS) src/exports.map Makefile
	$(SP16_CXX) $(subst $(OPT),$(SP16_OPT),$(CXXFLAGS)) $(SP16_FLAGS) $(SOURCES) $(LDFLAGS) -o $@

$(OUT)/preview/data/driftos/Plugins/Foundry.clap: $(SOURCES) $(SP16_HEADERS) src/exports.map Makefile
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) $(SP16_FLAGS) $(SOURCES) $(LDFLAGS) -o $@

$(OUT)/sp16-fingerprint: tests/fingerprint.cpp tests/fingerprint_scenarios.h tests/sp16_patches.h tests/audio_checks.h Makefile
	@mkdir -p $(OUT)
	$(SP16_CXX) $(SP16_TEST_FLAGS) $< -static-libstdc++ -static-libgcc -ldl -o $@

$(OUT)/sp16-host: tests/sp16.cpp tests/sp16_waves.h tests/wav.h $(SP16_HEADERS) Makefile
	@mkdir -p $(OUT)
	$(SP16_CXX) $(SP16_TEST_FLAGS) -DFOUNDRY_SP16 -D_FILE_OFFSET_BITS=64 -I$(OUT) $< -static-libstdc++ -static-libgcc -pthread -ldl -o $@

$(OUT)/sp16-wave-file: tests/wave_file.cpp src/wave_file.h src/wave.h src/dsp.h src/params.h Makefile
	@mkdir -p $(OUT)
	$(SP16_CXX) $(SP16_OPT) $(WAVE_TEST_FLAGS) -Wno-psabi $< -static-libstdc++ -static-libgcc -pthread -o $@

# The same unit build without NEON runs the plain code shared with the MPC edition.
$(OUT)/Foundry-sp16-vfp.clap: $(SOURCES) $(SP16_HEADERS) src/exports.map Makefile
	$(SP16_CXX) $(subst $(OPT),$(subst -mfpu=neon,-mfpu=vfpv3,$(SP16_OPT)),$(CXXFLAGS)) $(SP16_FLAGS) $(SOURCES) $(LDFLAGS) -o $@

# Capture the unit's actual audio mode independently of the scalar comparison.
# Require every row, including the block cuts and dense automation scenarios.
sp16-driftos-check: $(OUT)/Foundry-sp16.clap $(OUT)/sp16-fingerprint
	@mkdir -p $(OUT)/sp16
	FOUNDRY_SP16_FPSCR=driftos $(SP16_RUN) $(OUT)/sp16-fingerprint $(OUT)/Foundry-sp16.clap tests/fingerprint-sp16-driftos.txt > $(OUT)/sp16/neon-parity-neon.txt
	cmp tests/fingerprint-sp16-driftos.txt $(OUT)/sp16/neon-parity-neon.txt

# Random patches against what the 0.8.0-sp16.1 build renders: a fast path has to hold for every setting.
sp16-patches-check: $(OUT)/Foundry-sp16.clap $(OUT)/sp16-fingerprint
	@mkdir -p $(OUT)/sp16
	$(SP16_RUN) $(OUT)/sp16-fingerprint $(OUT)/Foundry-sp16.clap --sp16-patches tests/fingerprint-sp16-patches.txt > $(OUT)/sp16/patches-neon.txt
	cmp tests/fingerprint-sp16-patches.txt $(OUT)/sp16/patches-neon.txt

sp16-neon-parity: sp16-driftos-check sp16-patches-check $(OUT)/Foundry-sp16-vfp.clap
	FOUNDRY_SP16_FPSCR=driftos $(SP16_RUN) $(OUT)/sp16-fingerprint $(OUT)/Foundry-sp16-vfp.clap > $(OUT)/sp16/neon-parity-vfp.txt
	cmp $(OUT)/sp16/neon-parity-vfp.txt $(OUT)/sp16/neon-parity-neon.txt
	$(SP16_RUN) $(OUT)/sp16-fingerprint $(OUT)/Foundry-sp16-vfp.clap --sp16-patches > $(OUT)/sp16/patches-vfp.txt
	cmp $(OUT)/sp16/patches-vfp.txt $(OUT)/sp16/patches-neon.txt
	@echo "SP-16 NEON parity: $$(cat $(OUT)/sp16/neon-parity-neon.txt $(OUT)/sp16/patches-neon.txt | wc -l) renders match the build without NEON"

# The SP-16 edition and its tests under the same sanitizers as `make sanitize`, built for the machine that runs them.
sp16-sanitize: $(SP16_HEADERS)
	@mkdir -p $(OUT)/asan/sp16
	$(CXX) $(subst $(OPT),-O1,$(CXXFLAGS)) $(SP16_FLAGS) $(SAN) $(SOURCES) -shared -Wl,--version-script=src/exports.map -o $(OUT)/asan/Foundry-sp16.clap
	$(CXX) $(subst -O2,-O1,$(SP16_TEST_FLAGS)) -DFOUNDRY_SP16 $(SAN) -I$(OUT) tests/sp16.cpp -pthread -ldl -o $(OUT)/asan/sp16-host
	$(SAN_RUN) $(OUT)/asan/sp16-host $(OUT)/asan/Foundry-sp16.clap $(OUT)/asan/sp16

sp16-test: sp16 sp16-driftos-check sp16-patches-check $(OUT)/sp16-host $(OUT)/sp16-wave-file
	@mkdir -p $(OUT)/sp16
	sp16-check-glibc $(OUT)/Foundry-sp16.clap
	$(SP16_RUN) $(OUT)/sp16-wave-file
	$(SP16_RUN) $(OUT)/sp16-host $(OUT)/Foundry-sp16.clap $(OUT)/sp16
	$(SP16_RUN) $(OUT)/sp16-fingerprint $(OUT)/Foundry-sp16.clap --audio
	$(SP16_RUN) $(OUT)/sp16-fingerprint $(OUT)/Foundry-sp16.clap --sp16-neon
	$(SP16_RUN) $(OUT)/sp16-fingerprint $(OUT)/Foundry-sp16.clap tests/fingerprint-sp16.txt > $(OUT)/sp16/fingerprint.log
	cmp tests/fingerprint-sp16.txt $(OUT)/sp16/fingerprint.log
