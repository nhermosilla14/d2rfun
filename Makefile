EE_BIN  = d2r.elf
EE_OBJS = src/main.o
EE_LIBS = -ldebug
EE_CFLAGS += -Wall -Wextra

# Host-only targets must work without the PS2SDK environment.
PS2_GOALS := all clean run reset emu
NEEDS_PS2SDK := $(if $(MAKECMDGOALS),$(filter $(PS2_GOALS),$(MAKECMDGOALS)),1)

ifneq ($(NEEDS_PS2SDK),)
ifeq ($(strip $(PS2SDK)),)
$(error PS2SDK is not set; export PS2DEV, PS2SDK and PATH as described in README.md)
endif
endif

.PHONY: all clean run reset emu test

all: $(EE_BIN)

clean:
	rm -f $(EE_BIN) $(EE_OBJS)

run: $(EE_BIN)
	ps2client execee host:$(EE_BIN)

reset:
	ps2client reset

emu: $(EE_BIN)
	pcsx2-qt -elf "$(abspath $(EE_BIN))"

test:
	python3 -m unittest discover -s tests -t . -p 'test_*.py'

ifneq ($(NEEDS_PS2SDK),)
include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal
endif
