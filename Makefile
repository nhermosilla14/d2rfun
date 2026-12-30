EE_BIN  = d2r.elf

IRX_MODULES = iomanX fileXio usbd bdm bdmfs_fatfs usbmass_bd audsrv sio2man mmceman padman
IRX_DIR = $(PS2SDK)/iop/irx
GEN_DIR = build/gen
HIDPAD_DIR = src/iop/hidpad
HIDPAD_IRX = build/iop/d2r_hidpad.irx
GEN_SRCS = $(addprefix $(GEN_DIR)/,$(addsuffix _irx.c,$(IRX_MODULES))) \
	$(GEN_DIR)/d2r_hidpad_irx.c
GEN_OBJS = $(GEN_SRCS:.c=.o)

EE_OBJS = src/ps2/main.o src/ps2/boot.o src/ps2/render.o src/ps2/font.o src/ps2/texupload.o \
	src/ps2/assets_blob.o src/ps2/audiodecode.o src/ps2/input.o \
	src/ps2/storage.o src/ps2/settings.o src/ps2/app.o src/ps2/audio.o src/ps2/testmode.o \
	src/core/simfile.o src/core/gameplay.o src/core/wav.o src/core/hidpad.o \
	src/core/resample.o \
	$(GEN_OBJS)
EE_INCS += -Isrc -I$(GSKIT)/include -I$(PS2SDK)/ports/include
EE_LDFLAGS += -L$(GSKIT)/lib -L$(PS2SDK)/ports/lib
EE_CFLAGS += -Wall -Wextra -MMD -MP
EE_LIBS = -lgskit -ldmakit -lpad -laudsrv -lfileXio -lpatches -ldebug \
	-lvorbisfile -lvorbis -logg -lmad -lm

PYTHON_E2E := $(if $(wildcard .venv/bin/python),.venv/bin/python,python3)

HOST_TEST_DIR := build/host-tests
CORE_SRCS := $(wildcard src/core/*.c)
CORE_HDRS := $(wildcard src/core/*.h)
HOST_TEST_SRCS := $(wildcard tests/host/test_*.c)
HOST_TEST_BINS := $(patsubst tests/host/%.c,$(HOST_TEST_DIR)/%,$(HOST_TEST_SRCS))
HOST_CFLAGS := -std=c11 -O2 -g -Wall -Wextra

# Host-only targets must work without the PS2SDK environment.
PS2_GOALS := all run reset emu
NEEDS_PS2SDK := $(if $(MAKECMDGOALS),$(filter $(PS2_GOALS),$(MAKECMDGOALS)),1)

ifneq ($(NEEDS_PS2SDK),)
ifeq ($(strip $(PS2SDK)),)
$(error PS2SDK is not set; export PS2DEV, PS2SDK and PATH as described in README.md)
endif
endif

.PHONY: all clean run reset emu test test-e2e test-e2e-headless

all: $(EE_BIN)

clean:
	rm -f $(EE_BIN) $(EE_OBJS) $(EE_OBJS:.o=.d) $(GEN_SRCS)
	rm -rf $(HOST_TEST_DIR) build/iop

run: $(EE_BIN)
	ps2client execee host:$(EE_BIN)

reset:
	ps2client reset

emu: $(EE_BIN)
	pcsx2-qt -elf "$(abspath $(EE_BIN))"

test: $(HOST_TEST_BINS)
	@for t in $(HOST_TEST_BINS); do \
		echo "Running $$t"; \
		./$$t || exit 1; \
	done
	python3 -m unittest discover -s tests -t . -p 'test_*.py'

$(HOST_TEST_DIR)/%: tests/host/%.c $(CORE_SRCS) $(CORE_HDRS)
	@mkdir -p $(HOST_TEST_DIR)
	$(CC) $(HOST_CFLAGS) -Isrc $(CORE_SRCS) $< -o $@ -lm

$(HOST_TEST_DIR)/test_storage: tests/host/test_storage.c src/ps2/storage.c \
		src/ps2/storage.h $(CORE_HDRS)
	@mkdir -p $(HOST_TEST_DIR)
	$(CC) $(HOST_CFLAGS) -Isrc $(CORE_SRCS) src/ps2/storage.c $< -o $@ -lm

$(HOST_TEST_DIR)/test_settings: tests/host/test_settings.c \
		src/ps2/settings.c src/ps2/settings.h
	@mkdir -p $(HOST_TEST_DIR)
	$(CC) $(HOST_CFLAGS) -Isrc src/ps2/settings.c $< -o $@ -lm

test-e2e:
	$(PYTHON_E2E) tools/e2e_test.py

test-e2e-headless:
	LIBGL_ALWAYS_SOFTWARE=1 D2R_E2E_RENDERER=12 \
		xvfb-run -a -s "-screen 0 1280x720x24 +extension GLX +render -noreset" \
		env -u WAYLAND_DISPLAY QT_QPA_PLATFORM=xcb \
		$(PYTHON_E2E) tools/e2e_test.py

ifneq ($(NEEDS_PS2SDK),)
ASSET_BINS = $(wildcard assets/generated/*.bin)

src/ps2/assets_blob.o: src/ps2/assets_blob.S $(ASSET_BINS)
	$(EE_CC) $(EE_CFLAGS) -c $< -o $@

$(HIDPAD_IRX): $(wildcard $(HIDPAD_DIR)/*.c) $(wildcard $(HIDPAD_DIR)/*.h) \
		$(HIDPAD_DIR)/imports.lst $(HIDPAD_DIR)/Makefile
	+$(MAKE) -C $(HIDPAD_DIR)

$(GEN_DIR)/d2r_hidpad_irx.c: $(HIDPAD_IRX)
	@mkdir -p $(GEN_DIR)
	$(PS2SDK)/bin/bin2c $< $@ d2r_hidpad_irx

$(GEN_DIR)/%_irx.c: $(IRX_DIR)/%.irx
	@mkdir -p $(GEN_DIR)
	$(PS2SDK)/bin/bin2c $< $@ $*_irx

include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal

-include $(EE_OBJS:.o=.d)
endif
