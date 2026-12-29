# D2R

![D2R gameplay capture](docs/screenshots/gameplay.png)

D2R is an open-source dance rhythm game for the PlayStation 2, in the spirit of Dance Dance Revolution. It plays StepMania-format songs loaded from a USB drive or MMCE memory-card storage (SD2PSX, MemCard PRO2 and other MMCE devices) and supports USB dance mats as well as regular PS2 controllers and controller-port dance mats. It is built with [PS2SDK](https://github.com/ps2dev/ps2sdk). The USB support part is actually the main reason why I did this: I wanted something like Guitar Fun (by Hermes), but for DDR songs, and I only had a cheap USB dance mat available.

> **Disclaimer**: This is very much done using AI. I did design most of it and provide some guidance, but the implementation relies heavily on AI-generated code and logic and it will remain as such, since I don't care (it's just a hobby project).

## Prerequisites

- [ps2dev](https://github.com/ps2dev/ps2dev) toolchain: PS2SDK, the EE/IOP cross compilers, gsKit and ps2client. The prebuilt release tarball works; this project is built against the `ps2dev-ubuntu-latest` release extracted into a local `ps2dev` directory. The PS2SDK `ports` libraries (`libmad`, `libogg`, `libvorbis`, `libvorbisfile` under `$PS2SDK/ports`) are linked for on-PS2 audio decoding and are included in that release.
- GNU make and a C toolchain on the host.
- Python 3 to run the song converter and host tests; `ffmpeg` on `PATH` to convert OGG, MP3 or non-conforming WAV audio.
- PCSX2 (`pcsx2-qt`) to run the ELF on a PC, or a real PS2 running PS2Link (or uLaunchELF for standalone ELFs).
- `dosfstools` (`mkfs.vfat`) and a Python virtual environment for the PCSX2 end-to-end tests (see [Tests](#tests)).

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

`d2r.elf` is self-contained: the IOP modules it needs (`iomanX`, `fileXio`, the USB
mass-storage stack, ps2sdk `sio2man` + `padman` + `mmceman` for pads and MMCE cards,
`audsrv` and the built-in `d2r_hidpad` USB dance mat driver) are embedded at build time, so no files next to the ELF are
required. At boot the game brings up the GS and shows a short D2R splash screen first so the
display locks on immediately, then resets the IOP, loads the module stack and looks for
storage on USB (`mass:`) and in either memory-card slot using an MMCE device
(`mmce0:`/`mmce1:`).

Songs can live on a USB drive and/or an MMCE SD card; the game scans
`mass:/D2R/SONGS/<pack>/<song>/`, `mmce0:/D2R/SONGS/<pack>/<song>/` and
`mmce1:/D2R/SONGS/<pack>/<song>/` and combines every song with a `.sm` file into one list,
sorted by title (up to 1024 songs across all sources). Each song plays from the device it was
found on. An MMCE device in the first memory-card slot is `mmce0:`; the second slot is
`mmce1:`. MMCE and MX4SIO share the memory-card bus, so only one of them can be used at a time;
MX4SIO itself is not supported. Put the `D2R` folder from the converter at the root of the USB
drive or SD card.

With any prepared storage holding at least one playable song, the game opens a pack browser listing an **All songs** entry followed by every pack folder under `D2R/SONGS/` in alphabetical order, with song counts (packs with the same name across USB/MMCE are merged case-insensitively).

- In the pack browser, D-pad Up/Down moves the pack selection and Cross opens that pack's song list. **All songs** shows the combined title-sorted library exactly as before; a specific pack shows only songs from that pack.
- In a song list (the active pack name appears in the header plaque), D-pad Up/Down moves the song selection, Cross loads the selected song's `.sm` and opens a difficulty screen, and Circle (or Select) returns to the pack browser. Each row shows the song's `#TITLE` (folder name when empty) and `#ARTIST`.
- The difficulty screen lists every `dance-single` chart with its difficulty name and level meter (Beginner, Easy, Medium, Hard, Challenge, Edit, sorted in that order; unknown or missing difficulty names appear after them, with missing shown as "Normal"). Up/Down chooses a difficulty, Cross (or Start) starts that chart, and Circle (or Select) returns to the song list. Every song shows this step, even single-chart songs.
- Confirming a difficulty streams the song audio named by `#MUSIC` from the song folder and opens the gameplay screen. Original StepMania song folders work directly: MP3, OGG Vorbis and PCM WAV (16-bit stereo, 44.1 or 48 kHz) are decoded on the PS2 in the audio reader thread, resampled to 48 kHz when needed, and streamed through a 1 MiB PCM ring buffer (`src/ps2/audio.c`, `src/ps2/audiodecode.c`). No WAV conversion is required and no files are written next to the songs. Four arrow lanes with direction-shaped arrows (left, down, up, right) scroll that chart's notes toward the receptors at the top of the screen, synced to the audio playback position.
- Hit each arrow when it reaches its receptor using the d-pad or the face buttons in the same positions: Square = left, Cross = down, Triangle = up, Circle = right. The timing windows are Marvelous (22.5 ms), Perfect (45 ms), Great (90 ms), Good (135 ms), Boo (180 ms) and Miss (past the window). Non-Miss hits build combo and score; Miss breaks the combo. The HUD shows the song title, score, current combo and a judgement flash, and receptors brighten while their lane is held or recently hit.
- The bar in the HUD is a dance gauge, not a song timeline: it starts at 50% and rises on hits (more for better timing) up to 100%, while Boos and Misses drain it. The filled slots form a traffic-light gradient from red through yellow to green. If the gauge ever reaches zero, the song stops immediately and a red "FAILED" screen shows the score; otherwise finishing the song shows the results screen.
- A DragonRise `0079:0011` USB HID dance mat (the common PC/USB dance pad) also works at the same time as the controller: the four foot panels hit the matching lanes, its face buttons mirror the controller bindings, Start confirms (and opens the pause menu in gameplay) and Select/Back returns (and exits to the song list in gameplay). The fifth center panel is not mapped. Holding a panel does not repeat menu moves.
- Start opens a translucent pause menu over the gameplay screen with Resume, Restart and Exit to the song list. Up/Down choose an option, Cross or Start confirms, and Circle or Select resumes. While paused, audio output and the song clock freeze; Resume continues from the same position, Restart starts the same chart and song from the beginning, and Exit stops audio and returns to the song list. Select during gameplay still quits directly to the song list without showing results.
- When the song ends (all notes judged and the audio finished), the results screen shows the score, max combo and the count of each judgement. Cross or Circle returns to the song list; starting another song resets all gameplay state.
- If the `.sm` file cannot be loaded or has no `dance-single` chart, a "Song error" message ("Cannot load song chart") shows. If the song audio cannot be opened, is an unsupported format, or fails to decode (MP3/OGG decode errors, or WAV not PCM 16-bit stereo 44.1/48 kHz), an "Audio error" message shows the reason. Cross or Circle returns to the song list from either message.

Without a USB drive or MMCE card the game shows a "No storage found" message; with mounted storage that has no songs it shows "No songs found". Both screens stay responsive.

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

## Interface assets

The UI artwork lives under `assets/`:

- `assets/source/` holds the design references and backgrounds (`background_with_hud.jpeg`, `menu_background.jpeg`, the boot `splash.jpeg`, and the original mockups).
- `assets/fonts/Montserrat-BlackItalic.ttf` is the display font, distributed under the SIL Open Font License (`assets/fonts/OFL.txt`).
- `assets/generated/*.bin` contains the raw texture data (power-of-two tiled menu/stage/splash backgrounds in 16-bit color, RGBA arrows extracted from the design, and the bitmap font atlas) that `src/ps2/assets_blob.S` embeds into `d2r.elf`.
- `src/ps2/font.c` renders antialiased text from the embedded font atlas; `src/ps2/texupload.c` uploads the textures into GS VRAM at boot.

The generated `.bin` files are committed so a normal `make` needs only PS2SDK. To regenerate them after changing source artwork or the font, install the asset tooling and run the generator:

```sh
python3 -m pip install -r requirements-assets.txt
python3 tools/build_assets.py
```

## Preparing songs

Original StepMania folders can be copied straight into `D2R/SONGS/<pack>/<song>/` and played directly when `#MUSIC` names an MP3, OGG Vorbis or 44.1/48 kHz 16-bit stereo PCM WAV. Converting with the host script remains optional and produces a 48 kHz WAV that skips runtime decoding (useful for exotic formats or to keep CPU load low), as well as arranging files into the library layout:

```sh
python3 tools/convert_song.py <song_dir> --out <usb_root> [--pack <pack>] [--name <song>]
```

- Output goes to `<usb_root>/D2R/SONGS/<pack>/<song>/`.
- `<pack>` defaults to `Custom` and `<song>` defaults to the source folder name. Both are reduced to ASCII letters, digits, `_` and `-` (runs of other characters become `_`, leading/trailing `_` are trimmed, length is capped at 64 characters).
- The output folder contains `<stem>.sm` and `<stem>.wav`, where `<stem>` is the source `.sm` name without its extension. The `.sm` is copied unchanged except `#MUSIC`, which is rewritten to `<stem>.wav`.
- A WAV source that is already 16-bit, 48000 Hz stereo PCM is copied unchanged. OGG, MP3 and non-conforming WAV sources require `ffmpeg` on `PATH`; the converter produces a 16-bit, 48000 Hz stereo PCM WAV (the SPU2's native rate).
- Re-running the converter replaces the existing song folder. Source files are never modified.

Example:

```sh
python3 tools/convert_song.py <song_dir> --out <usb_root> --pack "Dance Mix" --name "My Song"
```

## Tests

The host tests need no PS2SDK environment:

```sh
make test
```

`make test` builds and runs the C core tests under `tests/host/` with the host `cc` and then runs the Python unittest suite.

- `tests/host/test_simfile.c` covers the simfile parser and beat-to-time mapping: metadata, `#MUSIC` basename, offset sign, BPM segments, stops, row counts, chords, skipped symbols, comments and CRLF, difficulty/meter headers, multi-chart parsing with copied metadata and difficulty ordering, chart limits, error codes and fixed limits.
- `tests/host/test_gameplay.c` covers gameplay rules: judgement windows, names and scores, press handling (earliest-note priority, lane isolation, chords, ignored presses), miss marking with `max_out` draining, combo and max combo, dance gauge deltas/clamping/failure, the finish predicate, autoplay over a parsed fixture chart and a constructed chart, and reset on `gameplay_init`.
- `tests/host/test_wav.c` covers the WAV header validator: canonical headers with 44100 and 48000 Hz sample rates, unknown chunks and odd-size padding, `fmt ` after `data`, prefix buffers where the data payload extends past the buffer, unsupported formats and format/truncation errors.
- `tests/host/test_hidpad.c` covers the USB HID dance mat report decoder: the idle report, the four arrow panels, face and menu buttons, the ignored center panel, the HID hat switch, combined presses and ignored axis/vendor bytes.
- `tests/host/test_storage.c` covers the storage roots and combined scanning: default device root order (`mass:`, `mmce0:`, `mmce1:`), scanning temporary USB and MMCE song trees into one title-sorted list, device-prefixed folder paths, invalid-chart fallback and empty/rootless scans.
- `tests/host/test_resample.c` covers the streaming PCM resampler: 48 kHz passthrough, 44.1 -> 48 kHz length and constant preservation, 8 -> 48 kHz sine range/mono duplication, small-chunk feeding, finish flush and push-after-finish rejection.
- `tests/test_convert_song.py` covers the song converter: WAV-only songs (48 kHz output), sanitization, overwrite and atomic failure, error cases, and `ffmpeg` conversion. OGG/MP3 and non-conforming WAV tests use `ffmpeg` when it is installed and are skipped otherwise.

### PCSX2 end-to-end test

The end-to-end runner boots `d2r.elf` in PCSX2 with a generated FAT32 USB disk image, waits for the game's test-mode flag over PINE and checks the result file written back to the image.

Prerequisites:

- the ps2dev environment exported as above, with its `bin` directory on `PATH` (the runner uses `mips64r5900el-ps2-elf-nm` to find the test flag);
- `mkfs.vfat` from `dosfstools`;
- a graphical session (`WAYLAND_DISPLAY` or `DISPLAY` must be set; a short PCSX2 window appears while the test runs);
- the Python test dependencies in `.venv`:

```sh
python3 -m venv .venv
.venv/bin/pip install -r requirements-dev.txt
```

Build and run:

```sh
make && make test-e2e
```

`make test-e2e` uses `.venv/bin/python` when it exists. By default it runs eleven scenarios in order, each with its own FAT32 USB image and `D2R/TEST.TXT` pointing at a scenario in the game:

- `boot`: logs the module load results, USB state and MMCE presence to `D2R/RESULT.TXT`; the test asserts every module loaded (including the embedded `hidpad` driver and the readable `d2rpad:state` device, `sio2man` and `mmceman`), `boot=ok`, `usb=mounted`, `mmce=missing` (PCSX2 has no MMCE device) and `input_hidpad=ready`.
- `menu`: generates two fixture songs with sine WAVs and converts them with `tools/convert_song.py` into `D2R/SONGS/Test/`: `Alpha` (Beginner 16 tap notes and Hard 4 tap notes at 120 BPM over a 10 s WAV) and `Beta` (Easy 4 tap notes over a 4 s WAV). The test asserts the song list reports both titles, that an injected Down then Cross opens the difficulty screen for `Beta` (`Easy:2`), that confirming it opens the gameplay screen for `Beta` at `Easy`, and that an injected Start/Select returns to the song list.
- `empty`: uses a USB image without songs and asserts the game logs the `no_songs` message state.
- `audio`: uses the same fixture songs, opens `Alpha` from the song list and asserts the game reports `audio=started`, an `audio=clock` position of at least 1.0 s and at most the 10 s `Alpha` duration, `audio=stopped` after Start/Select, and a final song list state.
- `play`: uses the same fixture songs, opens `Alpha` from the song list with autoplay enabled (it presses each note at its ideal time through the normal judgement path), confirms the default difficulty and asserts the event order: song list with `Alpha|Beta`, difficulty list `Beginner:1|Hard:8`, gameplay for `Alpha` at Beginner (16 notes), results with `score=16000`, `max_combo=16`, `marvelous=16` and all other judgement counts 0, and a final song list after Cross.
- `failure`: uses the same fixture songs, opens `Alpha` at Beginner without autoplay and lets seven notes miss; the dance gauge reaches zero mid-song, the audio stops and the failure screen logs `screen=failure song=Alpha score=0 max_combo=0 gauge=0`, then Confirm returns to the song list.
- `difficulty`: uses the same fixture songs, opens `Alpha`, checks the difficulty list `Beginner:1|Hard:8`, injects Back to return to the song list, reopens `Alpha`, selects Hard, confirms and autoplays to results `score=4000`, `max_combo=4`, `marvelous=4`, then returns to the song list.
- `direct`: stages an unconverted original-style folder (`Alpha.sm` with `#MUSIC:audio.wav`) containing a 44.1 kHz sine WAV and verifies autoplay through gameplay to results (`score=4000`, `max_combo=4`, `marvelous=4`) and back to the song list, exercising streaming decode, resampling and prebuffering.
- `pause`: autoplays `Alpha`, opens the pause menu with Start, verifies the song clock is frozen while paused, resumes and checks the clock advances, pauses again and selects Restart to check the clock resets near zero, then pauses again and selects Exit to return to the song list.
- `library`: stages 70 minimal songs under one pack and asserts the song list reports `songs=70` with all titles sorted (guards the raised 1024-song limit in the actual ELF).
- `packs`: stages `PackA` (`A1`, `A2`) and `PackB` (`B1`), asserts the pack browser lists `All songs`, `PackA`, `PackB` with counts, opens All songs (`A1|A2|B1`), returns to packs with Back, opens PackA (`A1|A2`), returns and opens PackB (`B1`). Existing scenarios automatically confirm All songs when the input script expects the song list.

Two optional scenarios, `direct_mp3` and `direct_ogg`, stage the same folder with `audio.mp3` or `audio.ogg` encoded with `ffmpeg` and run the same assertions. They need `ffmpeg` with libmp3lame/libvorbis encoders on `PATH` and can be run explicitly:

```sh
python3 tools/e2e_test.py direct_mp3 direct_ogg
```

Extra scenario names can be passed to `python3 tools/e2e_test.py <scenario>`.

Artifacts are kept under `build/e2e/<scenario>/`: `usb.img`, `gamecfg.ini`, `pcsx2.log` and `pcsx2.out` (the `menu`, `audio`, `play`, `failure` and `difficulty` scenarios also keep their generated `src/` and `staging/` fixtures).

## Continuous integration and releases

GitHub Actions builds and tests the game in `.github/workflows/ci.yml`:

- Pushes to `main`, pull requests targeting `main`, and manual `workflow_dispatch` runs
  execute the host tests (`make test`, with `ffmpeg` installed so the MP3/OGG converter
  tests run), build `d2r.elf` against the ps2dev `ubuntu-latest` toolchain, and upload the
  ELF as the `d2r-elf` workflow artifact.
- Pushing a version tag matching `v*` also creates a GitHub Release for that tag after the
  build and tests pass. The release attaches a stripped `d2r.elf` (~3.2 MB) and
  `SHA256SUMS`; an existing release for the tag is updated in place.

To publish a release from the `d2rfun` repository (`origin`):

```sh
git tag v0.1.0
git push origin v0.1.0
```

The release runs automatically from the tag; no local build is required. PCSX2 end-to-end
tests are not part of the GitHub workflow and are still run locally with `make test-e2e`.

## Project layout

```
LICENSE                    MIT license for the D2R core
Makefile                   PS2SDK build rules and host/e2e test targets
.github/workflows/ci.yml   GitHub Actions build/test and tag-driven ELF release workflow
requirements-dev.txt       Python packages for the PCSX2 e2e tests
src/ps2/main.c             Entry point and frame loop
src/ps2/boot.c/.h          IOP reset, embedded modules (USB/BDM, SIO2/MMCE, HID), media detection
src/ps2/input.c/.h         libpad polling, USB HID mat polling, button bindings and edge detection
src/iop/hidpad/            custom IOP USB HID dance mat driver (d2rpad:state)
src/ps2/storage.c/.h       USB/MMCE song scan (mass:, mmce0:, mmce1:) and pack grouping/filtering
src/ps2/app.c/.h           Screen state machine: packs, songs, difficulty, gameplay, results, failure, messages
src/ps2/audio.c/.h         audsrv streaming threads, resampling/prebuffer and audio-derived song clock
src/ps2/audiodecode.c/.h   MP3 (libmad), OGG Vorbis and WAV streaming decoders
src/ps2/render.c/.h        gsKit init, tiled backgrounds, arrows and all game screens
src/ps2/font.c/.h          TTF-derived bitmap font atlas rendering
src/ps2/texupload.c/.h     batched GS VRAM texture uploader
src/ps2/assets_blob.S      embeds generated UI textures with .incbin
src/ps2/assets_meta.h      generated font metrics and background tile layout
assets/source/             design references, backgrounds and boot splash artwork
assets/fonts/              Montserrat Black Italic and its OFL license
assets/generated/          generated embedded texture binaries
docs/screenshots/          README gameplay capture from the running PS2 build
tools/build_assets.py      converts source artwork/font into embedded assets
src/ps2/testmode.c/.h      TEST.TXT scenario runner, input injection and RESULT.TXT writer
src/core/input.h           Semantic input bits shared by app and test mode
src/core/hidpad.c/.h       DragonRise 0079:0011 HID report decoder and panel mapping
src/core/simfile.c/.h      StepMania .sm parser, multi-chart model and beat-to-time mapping
src/core/gameplay.c/.h     Judgement windows, scoring, combo, session end and autoplay rules
src/core/wav.c/.h          Portable WAV header validator
src/core/resample.c/.h     Streaming stereo PCM cubic-Hermite resampler
tools/convert_song.py      StepMania song folder converter
tools/ps2img.py            FAT32 USB disk image builder/reader
tools/pine.py              PINE client for reading EE memory from PCSX2
tools/e2e_test.py          PCSX2 end-to-end test runner
tests/host/test_simfile.c  Host tests for the simfile parser and timing
tests/host/test_gameplay.c Host tests for judgement, scoring, gauge and session rules
tests/host/test_hidpad.c   Host tests for the USB HID dance mat report decoder
tests/host/test_storage.c  Host tests for USB/MMCE root scanning, ordering and pack filters
tests/host/test_resample.c Host tests for the streaming PCM resampler
tests/host/test_wav.c      Host tests for the WAV header validator
tests/test_convert_song.py Tests for the song converter
```

## License

The D2R core (source code and original project assets) is released under the
[MIT License](LICENSE); see `LICENSE` for the full text.

The bundled Montserrat Black Italic font (`assets/fonts/Montserrat-BlackItalic.ttf`) is
licensed separately under the [SIL Open Font License, Version 1.1](assets/fonts/OFL.txt)
(Copyright 2024 The Montserrat.Git Project Authors) and is not covered by the MIT License.
Third-party libraries linked at build time keep their own licenses.

## Trademarks

Dance Dance Revolution is a registered trademark of Konami Digital Entertainment Co., Ltd.
D2R is an unofficial, fan-made project and is not affiliated with, authorized by, endorsed
by, or sponsored by Konami. References to Dance Dance Revolution are used for
identification and reference purposes only.

PlayStation is a registered trademark of Sony Interactive Entertainment Inc. All other
trademarks and trade names are the property of their respective owners.
