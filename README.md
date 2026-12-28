# D2R

D2R is an open-source dance rhythm game for the PlayStation 2, in the spirit of Dance Dance Revolution. It plays StepMania-format songs loaded from a USB drive and supports USB dance mats as well as regular PS2 controllers and controller-port dance mats. It is built with [PS2SDK](https://github.com/ps2dev/ps2sdk).

> **Status:** early development. The repository currently builds a PS2 ELF that boots to a placeholder screen; gameplay is not implemented yet.

## Prerequisites

- [ps2dev](https://github.com/ps2dev/ps2dev) toolchain: PS2SDK, the EE/IOP cross compilers, gsKit and ps2client. The prebuilt release tarball works; this project is built against the `ps2dev-ubuntu-latest` release extracted to `~/ps2dev`.
- GNU make and a C toolchain on the host.
- PCSX2 (`pcsx2-qt`) to run the ELF on a PC, or a real PS2 running PS2Link (or uLaunchELF for standalone ELFs).

The PS2SDK makefiles read these environment variables:

```sh
export PS2DEV="$HOME/ps2dev"
export PS2SDK="$PS2DEV/ps2sdk"
export GSKIT="$PS2DEV/gsKit"
export PATH="$PATH:$PS2DEV/bin:$PS2DEV/ee/bin:$PS2DEV/iop/bin:$PS2DEV/dvp/bin:$PS2SDK/bin"
```

## Build

```sh
make          # builds d2r.elf
make clean    # removes build output
```

## Run

In PCSX2:

```sh
make emu      # runs pcsx2-qt -elf "$PWD/d2r.elf"
```

Or directly, passing an absolute path to the ELF:

```sh
pcsx2-qt -elf "$PWD/d2r.elf"
```

On a real PS2 running PS2Link (`PS2HOSTNAME` or `-h <ip>` selects the console):

```sh
make run      # ps2client execee host:d2r.elf
make reset    # ps2client reset
```

For a standalone PS2, copy `d2r.elf` to a USB drive or memory card and launch it with uLaunchELF.

## Project layout

```
Makefile      PS2SDK build rules (EE ELF)
src/main.c    Entry point and boot screen
```

## License

Not chosen yet.
