# D2R

![D2R gameplay capture](docs/screenshots/gameplay.png)

D2R is an open-source dance rhythm game for the PlayStation 2, in the spirit of Dance
Dance Revolution. It plays StepMania-format songs directly from a USB drive or an MMCE
memory card, with no conversion needed, and supports regular PS2 controllers,
controller-port dance mats and the DragonRise USB dance mat.

> **Disclaimer**: This is very much done using AI. I did design most of it and provide
> some guidance, but the implementation relies heavily on AI-generated code and logic and
> it will remain as such, since I don't care (it's just a hobby project).

## Requirements

- A PlayStation 2 (or PCSX2 on a PC).
- A FAT32-formatted USB drive or an MMCE memory card (SD2PSX, MemCard PRO2 and similar
  devices).
- A PS2 controller, controller-port dance mat, or DragonRise `0079:0011` USB dance mat.
- StepMania song folders (`.sm` or `.ssc` files with MP3, OGG Vorbis or PCM WAV
  audio).

## Install

1. Download the latest `d2r.elf` from the
   [Releases page](https://github.com/nhermosilla14/d2rfun/releases/latest).
2. Copy `d2r.elf` and your songs to the USB drive or MMCE SD card using this layout:

   ```text
   USB drive / MMCE SD card
   ├── d2r.elf
   └── D2R/
       └── SONGS/
           └── My Pack/
               └── My Song/
                   ├── My Song.sm
                   └── audio.mp3
   ```

3. On a PS2, open uLaunchELF, browse to the drive (`mass:/`, `mmce0:/` or `mmce1:/`) and
   run `d2r.elf`. The ELF is self-contained; no extra files are needed next to it.

Songs can live on a USB drive and/or MMCE cards at the same time. An MMCE device in the
first memory-card slot is `mmce0:` and the second slot is `mmce1:`. MMCE and MX4SIO share
the memory-card bus, so use one or the other; MX4SIO is not supported.

On PCSX2, boot `d2r.elf` and attach a FAT32 USB image containing the `D2R` folder:

```sh
pcsx2-qt -elf /path/to/d2r.elf
```

PCSX2 does not emulate MMCE cards, so use a USB image there.

## Adding songs

Original StepMania song folders work as-is; there is no conversion step and no extra
files are written next to your songs.

- Put each song in `D2R/SONGS/<pack>/<song>/`. The pack name is simply the folder name
  directly under `D2R/SONGS/`.
- The song folder must contain a `.sm` or `.ssc` file at its top level with at least one
  `dance-single` chart. When a folder has both, `.ssc` is preferred; if there are several
  files of the preferred extension, the lexicographically smallest filename is used
  (case-insensitive, with the original filename breaking ties). An invalid `.ssc` is not
  replaced by a sibling `.sm`.
  - `.sm` files use the standard `#NOTES` block syntax.
  - `.ssc` files use `#NOTEDATA:;` chart blocks with `#STEPSTYPE` (`dance-single` charts
    are loaded, other step types are skipped), `#DIFFICULTY`, `#METER` and raw `#NOTES` rows.
    Supported global tags are `#VERSION`, `#TITLE`, `#ARTIST`, `#MUSIC`, `#OFFSET`, `#BPMS`,
    `#STOPS` and `#KEYSOUNDS`. With `#VERSION` 0.70 or newer, per-chart `#OFFSET`, `#BPMS`
    and `#STOPS` override the matching global values, while absent fields inherit the global
    timing. Unsupported `.ssc` timing and visual tags (such as `#DELAYS`, `#WARPS`,
    `#TIMESIGNATURES`, `#TICKCOUNTS`, `#COMBOS`, `#SPEEDS`, `#SCROLLS`, `#FAKES`, `#LABELS`,
    `#ATTACKS`, `#BGCHANGES` and per-chart `#MUSIC`) are ignored.
- Charts may use taps (`1`), holds (`2` head, `3` tail), rolls (`4` head, `3` tail), lifts
  (`L`), mines (`M`) and decorative fakes (`F`). Keysound metadata is accepted: `K`
  auto-keysound rows, optional `[n]` suffixes on note symbols and
  `#KEYSOUNDS:file1,file2,...` lists are parsed and retained, but keysound audio is not
  played. Other note symbols are skipped.
- The audio file named by the `#MUSIC` tag must be in the same folder (subdirectories are
  not supported). Supported formats are MP3, OGG Vorbis, and PCM WAV (16-bit stereo,
  44.1 kHz or 48 kHz). Audio is decoded and resampled on the PS2 during play, so MP3 and
  OGG songs do not need to be converted to WAV.
- Song titles come from `#TITLE` (falling back to the folder name); artists come from
  `#ARTIST`.
- Up to 1024 songs are listed across all devices. If the same pack name exists on USB and
  an MMCE card, the packs are merged.

An optional converter (`tools/convert_song.py`) can arrange a song folder into
`D2R/SONGS/<pack>/<song>/` and convert its audio to 48 kHz WAV. It accepts one `.sm` or
`.ssc` file per folder (case-insensitive, preferring `.ssc` when both exist), writes
`<stem>.sm` or `<stem>.ssc` with the global `#MUSIC` rewritten to `<stem>.wav`, and errors
if the folder has no `.sm`/`.ssc` file or multiple files of the preferred extension. See
[DEVELOPMENT.md](DEVELOPMENT.md#optional-song-converter).

The game opens on a pack browser with an **All songs** entry plus every pack and its song
count. **All songs** shows the combined library sorted by title; selecting a pack shows
only its songs. Circle returns from a song list to the pack browser.

## Controls

| Action | PS2 controller / controller-port mat | DragonRise USB dance mat |
| --- | --- | --- |
| Move in menus | D-pad Up / Down | Up / Down arrow panels |
| Confirm | Cross or Start | Cross face button or Start |
| Back | Circle | Circle face button |
| Open/close Settings (any screen) | Select | Select face button |
| Hit lanes in gameplay | D-pad or Square / Cross / Triangle / Circle (left / down / up / right) | Four arrow panels |
| Pause in gameplay | Start | Start |

The DragonRise USB mat also has face buttons that mirror the controller bindings, and it
can be used at the same time as a regular controller. Its fifth center panel is not
mapped. Holding a button or panel does not repeat menu moves.

## Settings

Press **Select** on any screen to open the Settings overlay. It opens over whatever you
were doing; closing it returns you there. While Settings is open during gameplay, audio
playback and the song clock stay paused; the countdown is frozen too.

- **Up / Down** chooses a setting.
- **Left / Right** changes its value.
- **Circle** or **Select** closes Settings and returns to the previous screen.

Footer hints show **SELECT: SETTINGS** across menus, gameplay, results, failure and
message screens.

Current settings:

- **Countdown Time** (0–15 seconds, default 3 seconds): how long the GET READY countdown
  lasts before a song begins. Set it to 0 to start songs immediately. A changed value
  applies the next time you start a song. Settings are kept for the current session and
  reset when the game restarts.

## Gameplay

Choose a pack, choose a song, then choose a difficulty. Every `dance-single` chart in the
`.sm` or `.ssc` file is listed with its difficulty name and level meter, sorted as
Beginner, Easy, Medium, Hard, Challenge and Edit (unknown or missing names appear
afterwards, with missing names shown as "Normal").

Starting a chart shows a **GET READY** countdown (3 seconds by default; configurable in
Settings) counting down 3, 2, 1. The music stays paused while the arrows scroll in, and
notes are not judged until the song starts, so songs whose first notes land right at the
beginning are still playable. During the countdown, Start opens the pause menu (to
resume, restart or exit), and Select opens Settings.

Arrows scroll toward the receptors at the top of the screen. Hit each arrow when it reaches
its receptor:

| Judgement | Timing window | Point weight | Gauge |
| --- | --- | --- | --- |
| Marvelous | within 22.5 ms | 10 | +8 |
| Perfect | within 45 ms | 9 | +8 |
| Great | within 90 ms | 5 | +4 |
| Good | within 135 ms | 0 | 0 |
| Boo | within 180 ms | 0 | -40 |
| Miss | later than 180 ms or not hit | 0 | -80 |

Scoring follows StepMania's default dance rules. Notes that share a row (a chord) are
scored once when the last note in the row is judged: any Miss on the row makes the row a
Miss, otherwise the note with the largest signed timing offset decides the row judgement.
Each song is normalised to a maximum of 100,000,000 points; the point weights above feed
per-row and hold/roll-outcome scoring events, and the final Perfect-or-better event receives
the remaining point bonus, so an all-Marvelous, all-Held chart totals exactly 100,000,000.
Empty presses that hit no pending note are ignored and cost nothing.

Combo continues when a row is Great or better, adding every note in a chord to the combo,
and resets when a row is Good, Boo or Miss. A separate full-combo flag starts true and is
cleared when a row is judged Good, Boo or Miss (or a hold/roll is Let Go); the results
screen shows FULL COMBO when it survives. Receptors brighten while their lane is held or
was just hit, and a judgement flash appears in the middle of the screen.

Holds (`2` head, `3` tail) look like a normal arrow with a silver/grey body and a tapered
tail cap. Step on the head inside its normal timing window, then keep the lane held until
the tail reaches the receptor. While held, hold life stays full; releasing drains it over
0.25 s, and pressing the lane again before it runs out restores full life, so short foot
adjustments recover. Releasing less than 0.25 s before the tail still finishes as Held. If
life reaches 0 the hold is Let Go immediately: it costs 80 gauge (same as a Miss), clears
FULL COMBO, leaves the combo counter unchanged, and uses its scoring event at zero weight.
A Held tail adds +8 gauge and a Marvelous-weight scoring event, keeps combo and FULL
COMBO, and adds no extra tap judgement count. A Missed hold head behaves as a normal tap
Miss; its tail resolves as MISSED with no extra score or gauge change. Holds in different
lanes are independent and freeze while paused, in Settings, or during the countdown.
`HELD`, `LET GO` and `MISSED` feedback appears near the lane.

Rolls (`4` head, `3` tail) use an amber/orange body with repeated darker chevron bands,
clearly distinct from silver holds. A roll starts on its head press like a hold, but its
life always drains over 0.5 s even while the lane is held; each fresh press of the lane
while the roll is active restores full life. Repeated presses every 0.5 s or faster keep it
alive, while holding the lane without re-pressing lets it Let Go. Roll body presses do not
add combo or tap judgement counts. Roll Let Go, Held and Missed outcomes use the same
scoring, gauge, full-combo and results rules as holds; `Held: held/total` counts holds and
rolls together.

Lifts (`L`) are arrows with a bright cyan/green double-chevron marker. A lift is judged
when you release its lane inside the normal timing windows, not when you press it; pressing
or holding the lane does nothing. Releasing outside the window does nothing, and a lift left
unreleased past 180 ms becomes a Miss. Lift judgements use the same row scoring, combo,
gauge, full-combo and tap count rules as taps. Results report `Lifts: hit/total` alongside
Held and Fakes.

Mines (`M`) are red spiky markers that must be avoided. A mine is hit if its lane is
freshly pressed within 0.090 s of the mine time, or if the lane is held as the mine crosses
the receptor; hitting one drains 160 gauge (clamped at zero, and reaching zero fails the
song) without changing score, combo, full combo, tap counts or notes judged. Letting a
mine pass the 0.090 s window resolves it as avoided with no effect. Mines in different
lanes are independent and autoplay avoids them.

Fakes (`F`) are ghosted translucent arrows that scroll past the receptor as decoration.
They are never judged, scored or counted in combos, tap counts, scoring units or finishing,
pressing near them does nothing, and autoplay ignores them. `K` auto-keysound events and
keysound indices are metadata only; they draw nothing and have no gameplay effect.

The bar in the HUD is a **dance gauge**, not a song timeline. It starts at 50% (500 of
1000) and uses the per-row gauge deltas in the table above, clamped to 0-100%. The filled
slots form a traffic-light gradient from red through yellow to green. If the gauge reaches
zero, the song stops immediately and a **FAILED** screen shows your score. Otherwise, when
the song ends, the results screen shows your score, max combo, counts for each judgement,
`Held: h/t  Lifts: lh/lt  Fakes: f`, `Mines: mh hit  ma avoided` and FULL COMBO when
earned. The HUD, results and failure screens show scores zero-padded to nine digits so
100,000,000 fits without clipping. Cross or Circle returns to the song list from either
screen.

Press Start during gameplay to open the pause menu:

- **Resume** continues from the same position.
- **Restart** restarts the current chart and song from the beginning.
- **Exit to menu** stops the song and returns to the song list.

While paused, audio playback, the song clock and active hold/roll life are frozen. Up/Down
selects an option, Cross or Start confirms, and Circle resumes. Use **Exit to menu** to
stop the song and return to the song list; Select opens Settings instead.

## Troubleshooting

- **"No storage found"** — connect a FAT32 USB drive or an MMCE card and restart the
  game. Make sure the drive is recognized by uLaunchELF.
- **"No songs found"** — check that songs are in `D2R/SONGS/<pack>/<song>/` and that each
  song folder has a top-level `.sm` or `.ssc` file.
- **"Song error — Cannot load song chart"** — the `.sm` or `.ssc` file could not be parsed
  or has no `dance-single` chart. Try opening the file in StepMania or re-exporting the
  chart. When a folder contains both formats, `.ssc` is selected and a broken `.ssc` is not
  replaced by the sibling `.sm`.
- **"Audio error"** — the file named by `#MUSIC` is missing, is in a subdirectory, is not
  a supported format, or failed to decode. Use MP3, OGG Vorbis, or PCM WAV (16-bit
  stereo, 44.1 kHz or 48 kHz), in the same folder as the `.sm` or `.ssc` file.
- **A song is missing from the list** — check the `D2R/SONGS/` folder layout, the `.sm`
  or `.ssc` extension, and the 1024-song limit. Files outside `D2R/SONGS/` are ignored.

## Development

Building from source, running the tests, the release workflow, UI assets, optional
developer tools and the project layout are documented in
[DEVELOPMENT.md](DEVELOPMENT.md).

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
