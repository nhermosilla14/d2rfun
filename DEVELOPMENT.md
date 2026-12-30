# D2R Development Guide

This document covers building D2R from source, running development builds, the asset
pipeline, tests, CI/releases and the source layout. User-facing setup and gameplay
instructions are in [README.md](README.md).

## Prerequisites

- [ps2dev](https://github.com/ps2dev/ps2dev) toolchain: PS2SDK, the EE/IOP cross
  compilers, gsKit and ps2client. The prebuilt release tarball works; this project is built
  against the `ps2dev-ubuntu-latest` release extracted into a local `ps2dev` directory. The
  PS2SDK `ports` libraries (`libmad`, `libogg`, `libvorbis`, `libvorbisfile` under
  `$PS2SDK/ports`) are linked for on-PS2 audio decoding and are included in that release.
- GNU make and a C toolchain on the host.
- Python 3 to run tests and optional developer tools; `ffmpeg` on `PATH` for the MP3/OGG
  converter tests.
- PCSX2 (`pcsx2-qt`) to run the ELF on a PC, or a real PS2 running PS2Link (or uLaunchELF
  for standalone ELFs).
- `dosfstools` (`mkfs.vfat`) and a Python virtual environment for the PCSX2 end-to-end
  tests (see [Tests](#tests)).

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

## Running development builds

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

For a standalone PS2, copy `d2r.elf` to a USB drive or memory card and launch it with
uLaunchELF.

The boot stack in `src/ps2/boot.c` embeds the IOP modules the ELF needs (`iomanX`, `fileXio`,
the USB mass-storage stack, ps2sdk `sio2man` + `padman` + `mmceman` for pads and MMCE
cards, `audsrv` and the built-in `d2r_hidpad` USB dance mat driver), so no files next to
the ELF are required at runtime. At boot the game brings up the GS and shows a short D2R
splash screen first so the display locks on immediately, then resets the IOP, loads the
module stack and looks for storage on USB (`mass:`) and in either memory-card slot using an
MMCE device (`mmce0:`/`mmce1:`).

## Interface assets

The UI artwork lives under `assets/`:

- `assets/source/` holds the design references and backgrounds (`background_with_hud.jpeg`,
  `menu_background.jpeg`, the boot `splash.jpeg`, and the original mockups).
- `assets/fonts/Montserrat-BlackItalic.ttf` is the display font, distributed under the SIL
  Open Font License (`assets/fonts/OFL.txt`).
- `assets/generated/*.bin` contains the raw texture data (power-of-two tiled
  menu/stage/splash backgrounds in 16-bit color, RGBA arrows extracted from the design, and
  the bitmap font atlas) that `src/ps2/assets_blob.S` embeds into `d2r.elf`.
- `src/ps2/font.c` renders antialiased text from the embedded font atlas;
  `src/ps2/texupload.c` uploads the textures into GS VRAM at boot.
- `docs/screenshots/` holds README captures.

The generated `.bin` files are committed so a normal `make` needs only PS2SDK. To regenerate
them after changing source artwork or the font, install the asset tooling and run the
generator:

```sh
python3 -m pip install -r requirements-assets.txt
python3 tools/build_assets.py
```

## Optional song converter

Songs play directly without conversion, so this tool is not needed for normal use. It
remains useful for arranging a folder into the `D2R/SONGS/<pack>/<song>/` layout, producing
a 48 kHz WAV for lower PS2 decode load, or generating end-to-end fixtures:

```sh
python3 tools/convert_song.py <song_dir> --out <usb_root> [--pack <pack>] [--name <song>]
```

- The source folder must contain a single `.sm` or `.ssc` file (case-insensitive). When
  both exist, `.ssc` is preferred; multiple files of the chosen extension fail with an
  error, and a folder with neither fails with `no .sm or .ssc file found`.
- Output goes to `<usb_root>/D2R/SONGS/<pack>/<song>/`.
- `<pack>` defaults to `Custom` and `<song>` defaults to the source folder name. Both are
  reduced to ASCII letters, digits, `_` and `-` (runs of other characters become `_`,
  leading/trailing `_` are trimmed, length is capped at 64 characters).
- The output folder contains `<stem>.ssc` and `<stem>.wav` for a `.ssc` source, or
  `<stem>.sm` and `<stem>.wav` for a `.sm` source, where `<stem>` is the source simfile
  name without its extension. The simfile is copied unchanged except its first (global)
  `#MUSIC` tag, which is rewritten to `<stem>.wav`; `.ssc` per-chart `#MUSIC` tags are
  left untouched.
- A WAV source that is already 16-bit, 48000 Hz stereo PCM is copied unchanged. OGG, MP3
  and non-conforming WAV sources require `ffmpeg` on `PATH`; the converter produces a
  16-bit, 48000 Hz stereo PCM WAV (the SPU2's native rate).
- Re-running the converter replaces the existing song folder. Source files are never
  modified.

## Tests

The host tests need no PS2SDK environment:

```sh
make test
```

`make test` builds and runs the C core tests under `tests/host/` with the host `cc` and
then runs the Python unittest suite.

- `tests/host/test_simfile.c` covers the simfile parser and beat-to-time mapping: metadata,
  `#MUSIC` basename, offset sign, BPM segments, stops, row counts, chords, sustained-note
  parsing (`2`/`4` heads and `3` tails across rows/measures/BPM/stops, shared hold/roll
  tails, lane open-head replacement, unmatched `3` and dropped unclosed heads, in-place
  compaction order, `skipped_symbols`), fake, lift and mine note parsing/order/limits,
  bracket-aware row tokenizer and `[n]` keysound suffixes on all note symbols (valid,
  malformed, overflow, unterminated, suffix-on-`0`/`3`, 4-column limit with suffixes), `K`
  auto-keysound events with BPM/stop time mapping and event limit, `#KEYSOUNDS`
  trimming/empty/excess/absent/copying across charts, comments and CRLF, difficulty/meter
  headers, multi-chart parsing with copied metadata and difficulty ordering, chart limits,
  error codes and fixed limits. It also covers `.ssc` detection and parsing: global
  metadata/timing/keysounds, `#NOTEDATA:;` blocks with `dance-single` filtering, skipped
  incomplete/non-dance blocks, difficulty ordering, per-chart `#OFFSET`/`#BPMS`/`#STOPS`
  override and fallback with the `#VERSION` 0.70 split-timing threshold, chart-only BPMs and
  explicit empty overrides, unsupported tags ignored, all note symbols/keysound suffixes,
  metadata/keysound copying, chart limits, `sim_parse` first-chart selection and error
  mapping.
- `tests/host/test_gameplay.c` covers gameplay rules: judgement windows, names,
  StepMania point weights and gauge deltas, row grouping and chord resolution (largest
  signed offset, Miss overrides), press handling (earliest-note priority, lane isolation,
  chords, ignored presses), miss marking with `max_out` draining, ScoreKeeperNormal
  scoring progression with the final point bonus and 100,000,000 all-Marvelous total, the
  reusable score-event helper and empty-chart guard, combo/max combo (Great or better
  continues and chords add every note; Good/Boo/Miss reset), full-combo invalidation,
  dance gauge deltas/clamping/failure (seven misses from 500 still fail), hold head
  activation, missed-hold pending/tail outcome, 0.25 s decay/repress/Let Go/Held-at-tail,
  roll head activation, 0.5 s decay even while held, roll re-press sustain without tap
  counts/combo, missed-roll pending/tail outcome, simultaneous hold+roll independence,
  event-output capacity, Let Go failure stopping updates, sustained scoring units and
  tail-grace finish deferral, autoplay with held lane masks and roll re-presses, fake
  exclusion from notes/scoring/rows/finish/autoplay, `fakes_total` counting/reset,
  keysound-only chart metadata ignored by gameplay, lift release-only judgement across all
  timing windows, press-ignored lifts, release outside-window/Miss behavior, lift
  row/chord/scoring-unit/combo/gauge/full-combo contributions, `lifts_total`/`lifts_hit`,
  autoplay lift pre-hold mask and ideal-time releases, lift finish/tail grace, mine press
  hit windows/nearest/tie selection, press consumption, -160 gauge hit/failure stopping
  updates, held-crossing and avoidance windows, chord/lane independence, update capacity
  and NULL output, mine finish/tail grace, autoplay mine avoidance, synthetic autoplay
  press conflicts, and mine/fake/lift counter resets on `gameplay_init`; plus the finish
  predicate, autoplay over parsed and constructed tap charts, and reset behavior.
- `tests/host/test_wav.c` covers the WAV header validator: canonical headers with 44100 and
  48000 Hz sample rates, unknown chunks and odd-size padding, `fmt ` after `data`, prefix
  buffers where the data payload extends past the buffer, unsupported formats and
  format/truncation errors.
- `tests/host/test_hidpad.c` covers the USB HID dance mat report decoder: the idle report,
  the four arrow panels, face and menu buttons, the ignored center panel, the HID hat
  switch, combined presses and ignored axis/vendor bytes.
- `tests/host/test_storage.c` covers the storage roots and combined scanning: default
  device root order (`mass:`, `mmce0:`, `mmce1:`), scanning temporary USB and MMCE song
  trees into one title-sorted list, device-prefixed folder paths, pack grouping/filtering,
  invalid-chart fallback and empty/rootless scans. It also covers case-insensitive `.ssc`
  discovery, `.ssc` preference over `.sm`, deterministic lexicographic selection among
  multiple `.ssc`/`.sm` files, metadata/selected filename from `.ssc`, and keeping the
  folder fallback when the selected `.ssc` fails to parse instead of using a sibling
  `.sm`.
- `tests/host/test_settings.c` covers the settings model: default countdown value and
  labels/range/unit, Left/Right adjustment and clamping, invalid indexes, and reset.
- `tests/host/test_resample.c` covers the streaming PCM resampler: 48 kHz passthrough,
  44.1 -> 48 kHz length and constant preservation, 8 -> 48 kHz sine range/mono duplication,
  small-chunk feeding, finish flush and push-after-finish rejection.
- `tests/test_convert_song.py` covers the optional song converter: WAV-only songs (48 kHz
  output), sanitization, overwrite and atomic failure, error cases, `ffmpeg` conversion,
  and `.ssc` conversion (output naming, global `#MUSIC` rewrite with chart blocks
  preserved, `.ssc` preference over `.sm`, multiple same-extension errors, missing-file
  error text and case-insensitive `.SSC`). OGG/MP3 and non-conforming WAV tests use
  `ffmpeg` when it is installed and are skipped otherwise.

### PCSX2 end-to-end test

The end-to-end runner boots `d2r.elf` in PCSX2 with a generated FAT32 USB disk image, waits
for the game's test-mode flag over PINE and checks the result file written back to the
image.

Prerequisites:

- the ps2dev environment exported as above, with its `bin` directory on `PATH` (the runner
  uses `mips64r5900el-ps2-elf-nm` to find the test flag);
- `mkfs.vfat` from `dosfstools`;
- a graphical session (`WAYLAND_DISPLAY` or `DISPLAY` must be set; a short PCSX2 window
  appears while the test runs);
- the Python test dependencies in `.venv`:

```sh
python3 -m venv .venv
.venv/bin/pip install -r requirements-dev.txt
```

Build and run on the current desktop:

```sh
make && make test-e2e
```

To run the suite without opening PCSX2 windows on your desktop, use Xvfb with Mesa's
software OpenGL renderer:

```sh
make && make test-e2e-headless
```

`make test-e2e-headless` runs `tools/e2e_test.py` under `xvfb-run` with
`D2R_E2E_RENDERER=12` (OpenGL) and `LIBGL_ALWAYS_SOFTWARE=1`, which keeps the test display
separate from the desktop. It needs `xvfb-run`/`Xvfb` and Mesa software GL. The runner's
`D2R_E2E_RENDERER` environment variable appends a `[EmuCore/GS] Renderer` override to the
per-scenario PCSX2 config.

`make test-e2e` uses `.venv/bin/python` when it exists. By default it runs sixteen scenarios
in order, each with its own FAT32 USB image and `D2R/TEST.TXT` pointing at a scenario in
the game:

- `boot`: logs the module load results, USB state and MMCE presence to `D2R/RESULT.TXT`;
  the test asserts every module loaded (including the embedded `hidpad` driver and the
  readable `d2rpad:state` device, `sio2man` and `mmceman`), `boot=ok`, `usb=mounted`,
  `mmce=missing` (PCSX2 has no MMCE device) and `input_hidpad=ready`.
- `menu`: generates two fixture songs with sine WAVs and converts them with
  `tools/convert_song.py` into `D2R/SONGS/Test/`: `Alpha` (Beginner 16 tap notes and Hard
  4 tap notes at 120 BPM over a 10 s WAV) and `Beta` (Easy 4 tap notes over a 4 s WAV).
  The test asserts the song list reports both titles, that an injected Down then Cross
  opens the difficulty screen for `Beta` (`Easy:2`), that confirming it opens the gameplay
  screen for `Beta` at `Easy`, and that an injected Start then pause-menu Exit returns to
  the song list.
- `empty`: uses a USB image without songs and asserts the game logs the `no_songs` message
  state.
- `audio`: uses the same fixture songs, opens `Alpha` from the song list and asserts the
  game reports `audio=started`, an `audio=clock` position of at least 1.0 s and at most the
  10 s `Alpha` duration, `audio=stopped` after pause-menu Exit, and a final song list
  state.
- `play`: uses the same fixture songs, opens `Alpha` from the song list with autoplay
  enabled (it presses each note at its ideal time through the normal judgement path),
  confirms the default difficulty and asserts the event order: song list with
  `Alpha|Beta`, difficulty list `Beginner:1|Hard:8`, gameplay for `Alpha` at Beginner
  (16 notes), results with `score=100000000`, `max_combo=16`, `marvelous=16` and all other
  judgement counts 0, and a final song list after Cross.
- `countdown`: opens `Alpha` and asserts the pre-song countdown: `countdown=start`
  (remaining 3.0, audio time 0), `countdown=mid` (remaining ~2.6, audio still paused),
  `countdown=done` (countdown over at audio time ~0), then `countdown=playing` (audio clock
  past 0.5 s) before pause-menu Exit returns to the song list.
- `settings`: starts at the pack browser, opens Settings with Select, lowers Countdown
  Time from 3 to 2 s, closes with Select, and reopens/closes Settings from the song list,
  difficulty screen, gameplay countdown and active gameplay (verifying audio/countdown
  stay frozen while open); `Alpha` then uses the configured 2 s countdown and the pause
  menu returns to the song list.
- `failure`: uses the same fixture songs, opens `Alpha` at Beginner without autoplay and
  lets seven notes miss; the dance gauge reaches zero mid-song, the audio stops and the
  failure screen logs `screen=failure song=Alpha score=0 max_combo=0 gauge=0`, then Confirm
  returns to the song list.
- `difficulty`: uses the same fixture songs, opens `Alpha`, checks the difficulty list
  `Beginner:1|Hard:8`, injects Back to return to the song list, reopens `Alpha`, selects
  Hard, confirms and autoplays to results `score=100000000`, `max_combo=4`,
  `marvelous=4`, then returns to the song list.
- `direct`: stages an unconverted original-style folder (`Alpha.sm` with
  `#MUSIC:audio.wav`) containing a 44.1 kHz sine WAV and verifies autoplay through gameplay
  to results (`score=100000000`, `max_combo=4`, `marvelous=4`) and back to the song list,
  exercising streaming decode, resampling and prebuffering.
- `sustained`: stages an unconverted `Sustain` folder with a 7 s WAV and an Easy chart
  containing a hold (`2` at beat 0, `3` at beat 3), four tap rows, a roll (`4` at beat 8,
  `3` at beat 11), a decorative fake in the hold row, `#KEYSOUNDS:click.wav`, `[0]` note
  suffixes and a `K` event; autoplay reaches results and the test asserts the song list ->
  difficulty -> gameplay -> results -> song list sequence with unchanged
  `score=100000000`, `max_combo=6`, `marvelous=6`, all other tap counts 0, `holds=2`,
  `held=2`, `letgo=0`, `missed=0` and `full_combo=1` (with zero mines/lifts and `fakes=1`
  logged).
- `specials`: stages an unconverted `Specials` folder with a 5 s WAV, `#KEYSOUNDS` metadata
  and an Easy chart containing a tap, lift, mine and fake in measure 1 plus four tap rows
  (with a keysound suffix and `K` event) in measure 2; autoplay releases the lift at its
  ideal time and avoids the mine, and the test asserts the song list -> difficulty ->
  gameplay -> results -> song list sequence with `score=100000000`, `max_combo=6`,
  `marvelous=6`, all other tap counts 0, `holds=0`, `held=0`, `letgo=0`, `missed=0`,
  `full_combo=1`, `mines=1`, `mine_hits=0`, `mines_avoided=1`, `lifts=1`, `lift_hits=1`
  and `fakes=1`.
- `pause`: autoplays `Alpha`, waits for the song clock to pass 0.5 s (after the countdown),
  opens the pause menu with Start, verifies the song clock is frozen while paused, resumes and checks the clock advances, pauses again and selects
  Restart to check the clock resets near zero, then pauses again and selects Exit to return
  to the song list.
- `library`: stages 70 minimal songs under one pack and asserts the song list reports
  `songs=70` with all titles sorted (guards the raised 1024-song limit in the actual ELF).
- `packs`: stages `PackA` (`A1`, `A2`) and `PackB` (`B1`), asserts the pack browser lists
  `All songs`, `PackA`, `PackB` with counts, opens All songs (`A1|A2|B1`), returns to packs
  with Back, opens PackA (`A1|A2`), returns and opens PackB (`B1`). Existing scenarios
  automatically confirm All songs when the input script expects the song list.
- `ssc`: stages an unconverted `SscSong.ssc` and 5 s WAV under `Test/Ssc Song/` with
  `#VERSION:0.83`, global metadata/timing/`#KEYSOUNDS`, ignored unsupported timing/visual
  tags, a skipped `pump-single` block, a `Hard` dance-single block with its own BPMs, and an
  `Easy` dance-single block with own timing and the specials-style tap/lift/mine/fake/
  keysound rows; autoplay reaches results and the test asserts `songs=1 titles=Ssc Song`,
  difficulty `Easy:2|Hard:8 selected=0`, gameplay `Ssc Song`/`Easy`/meter 2, the exact
  results (`score=100000000`, `max_combo=6`, `marvelous=6`, `holds=0`, `held=0`,
  `letgo=0`, `missed=0`, `full_combo=1`, `mines=1`, `mine_hits=0`, `mines_avoided=1`,
  `lifts=1`, `lift_hits=1`, `fakes=1`) and return to the song list.

Two optional scenarios, `direct_mp3` and `direct_ogg`, stage the same folder with
`audio.mp3` or `audio.ogg` encoded with `ffmpeg` and run the same assertions. They need
`ffmpeg` with libmp3lame/libvorbis encoders on `PATH` and can be run explicitly:

```sh
python3 tools/e2e_test.py direct_mp3 direct_ogg
```

Extra scenario names can be passed to `python3 tools/e2e_test.py <scenario>`.

Artifacts are kept under `build/e2e/<scenario>/`: `usb.img`, `gamecfg.ini`, `pcsx2.log` and
`pcsx2.out` (the `menu`, `audio`, `play`, `failure` and `difficulty` scenarios also keep
their generated `src/` and `staging/` fixtures).

## Continuous integration and releases

GitHub Actions builds and tests the game in `.github/workflows/ci.yml`:

- Pushes to `main`, pull requests targeting `main`, and manual `workflow_dispatch` runs
  execute the host tests (`make test`, with `ffmpeg` installed so the MP3/OGG converter
  tests run), build `d2r.elf` against the ps2dev `ubuntu-latest` toolchain, and upload the
  ELF as the `d2r-elf` workflow artifact.
- Pushing a version tag matching `v*` also creates a GitHub Release for that tag after the
  build and tests pass. The release attaches a stripped `d2r.elf` (~3.2 MB) and
  `SHA256SUMS`; an existing release for the tag is updated in place.

To publish a release from the `d2rfun` repository (`origin`), bump the version as needed,
then push a tag:

```sh
git tag v1.0.0
git push origin v1.0.0
```

The release runs automatically from the tag; no local build is required. PCSX2 end-to-end
tests are not part of the GitHub workflow and are still run locally with `make test-e2e`.

## Project layout

```text
LICENSE                    MIT license for the D2R core
Makefile                   PS2SDK build rules and host/e2e test targets
.github/workflows/ci.yml   GitHub Actions build/test and tag-driven ELF release workflow
requirements-dev.txt       Python packages for the PCSX2 e2e tests
src/ps2/main.c             Entry point and frame loop
src/ps2/boot.c/.h          IOP reset, embedded modules (USB/BDM, SIO2/MMCE, HID), media detection
src/ps2/input.c/.h         libpad polling, USB HID mat polling, button bindings and edge detection
src/iop/hidpad/            custom IOP USB HID dance mat driver (d2rpad:state)
src/ps2/storage.c/.h       USB/MMCE song scan (mass:, mmce0:, mmce1:) and pack grouping/filtering
src/ps2/settings.c/.h      Settings model (countdown time and future configurable rows)
tests/host/test_settings.c Host tests for the settings model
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
src/core/simfile.c/.h      StepMania .sm/.ssc parser, multi-chart model and timing mapping
src/core/gameplay.c/.h     Judgement windows, scoring, combo, gauge, session end and autoplay rules
src/core/wav.c/.h          Portable WAV header validator
src/core/resample.c/.h     Streaming stereo PCM cubic-Hermite resampler
tools/convert_song.py      Optional StepMania folder converter/test helper
tools/ps2img.py            FAT32 USB disk image builder/reader
tools/pine.py              PINE client for reading EE memory from PCSX2
tools/e2e_test.py          PCSX2 end-to-end test runner
tests/host/test_simfile.c  Host tests for the simfile parser and timing
tests/host/test_gameplay.c Host tests for judgement, scoring, gauge and session rules
tests/host/test_hidpad.c   Host tests for the USB HID dance mat report decoder
tests/host/test_storage.c  Host tests for USB/MMCE root scanning, ordering and pack filters
tests/host/test_resample.c Host tests for the streaming PCM resampler
tests/host/test_wav.c      Host tests for the WAV header validator
tests/test_convert_song.py Tests for the optional song converter
```

## License

D2R is released under the [MIT License](LICENSE) except for the bundled Montserrat Black
Italic font, which is under the SIL Open Font License
([assets/fonts/OFL.txt](assets/fonts/OFL.txt)). See the License and Trademarks sections of
[README.md](README.md) for details.
