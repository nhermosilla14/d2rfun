# D2R

D2R is an open-source dance rhythm game for the PlayStation 2, in the spirit of Dance Dance Revolution. It plays StepMania-format songs loaded from a USB drive and supports USB dance mats as well as regular PS2 controllers and controller-port dance mats. It is built with [PS2SDK](https://github.com/ps2dev/ps2sdk).

> **Status:** early development. The repository currently builds a PS2 ELF that boots to a placeholder screen; gameplay is not implemented yet.

## Prerequisites

- [ps2dev](https://github.com/ps2dev/ps2dev) toolchain: PS2SDK, the EE/IOP cross compilers, gsKit and ps2client. The prebuilt release tarball works; this project is built against the `ps2dev-ubuntu-latest` release extracted to `~/ps2dev`.
- GNU make and a C toolchain on the host.
- Python 3 to run the song converter and host tests; `ffmpeg` on `PATH` to convert OGG, MP3 or non-conforming WAV audio.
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

## Preparing songs

Convert a StepMania song folder (one `.sm` simfile plus its referenced audio) into a PS2-ready folder on a USB drive:

```sh
python3 tools/convert_song.py <song_dir> --out <usb_root> [--pack <pack>] [--name <song>]
```

- Output goes to `<usb_root>/D2R/SONGS/<pack>/<song>/`.
- `<pack>` defaults to `Custom` and `<song>` defaults to the source folder name. Both are reduced to ASCII letters, digits, `_` and `-` (runs of other characters become `_`, leading/trailing `_` are trimmed, length is capped at 64 characters).
- The output folder contains `<stem>.sm` and `<stem>.wav`, where `<stem>` is the source `.sm` name without its extension. The `.sm` is copied unchanged except `#MUSIC`, which is rewritten to `<stem>.wav`.
- A WAV source that is already 16-bit, 44100 Hz stereo PCM is copied unchanged. OGG, MP3 and non-conforming WAV sources require `ffmpeg` on `PATH`; the converter produces a 16-bit, 44100 Hz stereo PCM WAV.
- Re-running the converter replaces the existing song folder. Source files are never modified.

Example:

```sh
python3 tools/convert_song.py ~/songs/MySong --out /media/usb --pack "Dance Mix"
```

## Tests

The host-side Python tests need no PS2SDK environment:

```sh
make test
```

The converter tests cover WAV-only songs, sanitization, overwrite and atomic failure, error cases, and `ffmpeg` conversion. OGG/MP3 and non-conforming WAV tests use `ffmpeg` when it is installed and are skipped otherwise.

## Project layout

```
Makefile                   PS2SDK build rules and host test target
src/main.c                 Entry point and boot screen
tools/convert_song.py      StepMania song folder converter
tests/test_convert_song.py Tests for the song converter
```

## License

Not chosen yet.
