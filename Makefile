EE_BIN  = d2r.elf
EE_OBJS = src/main.o
EE_LIBS = -ldebug
EE_CFLAGS += -Wall -Wextra

ifeq ($(strip $(PS2SDK)),)
$(error PS2SDK is not set; export PS2DEV, PS2SDK and PATH as described in README.md)
endif

.PHONY: all clean run reset emu

all: $(EE_BIN)

clean:
	rm -f $(EE_BIN) $(EE_OBJS)

run: $(EE_BIN)
	ps2client execee host:$(EE_BIN)

reset:
	ps2client reset

emu: $(EE_BIN)
	pcsx2-qt -elf "$(abspath $(EE_BIN))"

include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal
