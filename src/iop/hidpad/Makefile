IOP_BIN = ../../../build/iop/d2r_hidpad.irx
IOP_OBJS_DIR = ../../../build/iop/obj/
IOP_OBJS = main.o imports.o
IOP_CFLAGS += -Wall -Wextra

.DEFAULT_GOAL := all

include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.iopglobal

.PHONY: all
all: $(IOP_BIN)
