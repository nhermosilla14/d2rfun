#!/usr/bin/env python3
"""Run PCSX2 end-to-end scenarios against d2r.elf."""

import math
import os
import re
import shutil
import signal
import struct
import subprocess
import sys
import time
import wave
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[1]
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from tools import pine, ps2img  # noqa: E402
from tools.convert_song import ConvertError, convert_song  # noqa: E402

ELF_PATH = REPO_ROOT / "d2r.elf"
E2E_DIR = REPO_ROOT / "build" / "e2e"
PINE_TIMEOUT = 20.0
DONE_TIMEOUT = 120.0
POLL_INTERVAL = 0.1
STOP_TIMEOUT = 5.0
DEFAULT_SCENARIOS = (
    "boot", "menu", "empty", "audio", "play", "countdown", "settings",
    "failure", "difficulty", "direct", "sustained", "specials", "pause",
    "library", "packs", "ssc",
)
ALPHA_DURATION = 10.0
BETA_DURATION = 4.0
FIXTURE_MEASURE = "1000\n0100\n0010\n0001"
ALPHA_ROWS = ",\n".join([FIXTURE_MEASURE] * 4)
BETA_ROWS = FIXTURE_MEASURE
SUSTAIN_ROWS = (
    "2[0]00F\n0000\n0000\n3000\n,\n"
    "1[0]K00\n0100\n0010\n0001\n,\n"
    "0400\n0000\n0000\n0300"
)
SPECIALS_ROWS = (
    "1000\n0L00\n00M0\n000F\n,\n"
    "1[0]K00\n0100\n0010\n0001"
)
ALPHA_CHARTS = (
    ("Beginner", 1, ALPHA_ROWS),
    ("Hard", 8, BETA_ROWS),
)
BETA_CHARTS = (("Easy", 2, BETA_ROWS),)
FIXTURE_SONGS = (
    ("Alpha", 440.0, ALPHA_DURATION, ALPHA_CHARTS),
    ("Beta", 660.0, BETA_DURATION, BETA_CHARTS),
)

REQUIRED_BOOT_MODULES = (
    "sbv",
    "iomanX",
    "fileXio",
    "fileXioInit",
    "usbd",
    "hidpad",
    "bdm",
    "bdmfs_fatfs",
    "usbmass_bd",
    "sio2man",
    "mmceman",
    "padman",
    "LIBSD",
    "audsrv",
)

SONG_TEMPLATE = """#TITLE:{name};
#ARTIST:Artist {name};
#OFFSET:0.000;
#BPMS:0.000=120.000;
#STOPS:;
#MUSIC:audio.wav;
{charts}"""
CHART_TEMPLATE = """#NOTES:
     dance-single:
     :
     {difficulty}:
     {meter}:
     0,0,0,0,0:
{rows}
;
"""


def make_gamecfg(image_path):
    config = (
        "[EmuCore]\n"
        "EnableFastBoot = true\n"
        "EnablePINE = true\n"
        "PINESlot = 28011\n"
        "\n"
        "[USB2]\n"
        "Type = Msd\n"
        "Msd_subtype = 0\n"
        f"Msd_ImagePathMsd = {Path(image_path).resolve()}\n"
    )
    renderer = os.environ.get("D2R_E2E_RENDERER")
    if renderer:
        config += f"\n[EmuCore/GS]\nRenderer = {renderer}\n"
    return config


RESULT_KEY_PATTERN = re.compile(r"(?:^|\s)([A-Za-z_][A-Za-z0-9_]*)=")


def parse_result(text):
    """Parse result text into ordered events: one dict per non-empty line.

    Each line holds space-separated ``key=value`` tokens. Values may contain
    spaces and run until the next ``key=`` token.
    """
    events = []
    lines = [line.strip() for line in text.splitlines() if line.strip()]
    for line in lines:
        event = {}
        matches = list(RESULT_KEY_PATTERN.finditer(line))
        for index, match in enumerate(matches):
            start = match.end()
            end = (
                matches[index + 1].start()
                if index + 1 < len(matches)
                else len(line)
            )
            event[match.group(1)] = line[start:end].strip()
        if event:
            events.append(event)
    return events, lines


def flatten_events(events):
    merged = {}
    for event in events:
        merged.update(event)
    return merged


def write_sine_wav(path, frequency=440.0, duration=0.75, rate=48000):
    """Write a 16-bit stereo PCM WAV."""
    frames = int(rate * duration)
    samples = bytearray()
    for index in range(frames):
        value = int(12000 * math.sin(2 * math.pi * frequency * index / rate))
        samples.extend(struct.pack("<hh", value, value))
    with wave.open(str(path), "wb") as wav:
        wav.setnchannels(2)
        wav.setsampwidth(2)
        wav.setframerate(rate)
        wav.writeframes(bytes(samples))


def prepare_songs(scenario_dir, scenario_name):
    src_root = scenario_dir / "src"
    staging_root = scenario_dir / "staging"
    for path in (src_root, staging_root):
        if path.exists():
            shutil.rmtree(path)
    src_root.mkdir(parents=True)

    for name, frequency, duration, charts in FIXTURE_SONGS:
        song_dir = src_root / name
        song_dir.mkdir()
        charts_text = "".join(
            CHART_TEMPLATE.format(difficulty=difficulty, meter=meter, rows=rows)
            for difficulty, meter, rows in charts
        )
        (song_dir / f"{name}.sm").write_text(
            SONG_TEMPLATE.format(name=name, charts=charts_text), encoding="utf-8"
        )
        write_sine_wav(song_dir / "audio.wav", frequency=frequency, duration=duration)
        convert_song(song_dir, staging_root, pack="Test")

    files = {"D2R/TEST.TXT": f"{scenario_name}\n".encode("ascii")}
    songs_root = staging_root / "D2R" / "SONGS"
    for path in sorted(songs_root.rglob("*")):
        if path.is_file():
            relative = path.relative_to(staging_root).as_posix()
            files[relative] = path.read_bytes()
    return files


def prepare_menu(scenario_dir):
    return prepare_songs(scenario_dir, "menu")


def prepare_audio(scenario_dir):
    return prepare_songs(scenario_dir, "audio")


def prepare_play(scenario_dir):
    return prepare_songs(scenario_dir, "play")


def prepare_failure(scenario_dir):
    return prepare_songs(scenario_dir, "failure")


def prepare_countdown(scenario_dir):
    return prepare_songs(scenario_dir, "countdown")


def prepare_settings(scenario_dir):
    return prepare_songs(scenario_dir, "settings")


def prepare_difficulty(scenario_dir):
    return prepare_songs(scenario_dir, "difficulty")


DIRECT_SONG_TEMPLATE = """#TITLE:Alpha;
#ARTIST:Artist Alpha;
#OFFSET:0.000;
#BPMS:0.000=120.000;
#STOPS:;
#MUSIC:{music};
{charts}"""


def prepare_packs(_scenario_dir):
    def song_sm(title):
        charts = CHART_TEMPLATE.format(difficulty="Easy", meter=1, rows=BETA_ROWS)
        return SONG_TEMPLATE.format(name=title, charts=charts).encode("utf-8")

    return {
        "D2R/TEST.TXT": b"packs\n",
        "D2R/SONGS/PackA/A1/A1.sm": song_sm("A1"),
        "D2R/SONGS/PackA/A2/A2.sm": song_sm("A2"),
        "D2R/SONGS/PackB/B1/B1.sm": song_sm("B1"),
    }


def prepare_pause(scenario_dir):
    return prepare_songs(scenario_dir, "pause")


def prepare_library(_scenario_dir):
    charts = CHART_TEMPLATE.format(difficulty="Easy", meter=1, rows=BETA_ROWS)
    files = {"D2R/TEST.TXT": b"library\n"}
    for i in range(70):
        title = f"Track{i:02d}"
        sm = SONG_TEMPLATE.format(name=title, charts=charts)
        files[f"D2R/SONGS/Many/Song{i:02d}/Song{i:02d}.sm"] = sm.encode("utf-8")
    return files


def prepare_direct_song(scenario_dir, extension):
    """Stage an unconverted StepMania folder with audio.<extension> as #MUSIC."""
    work = scenario_dir / "direct_src"
    if work.exists():
        shutil.rmtree(work)
    work.mkdir(parents=True)
    source_wav = work / "source.wav"
    write_sine_wav(source_wav, frequency=440.0, duration=4.0, rate=44100)
    if extension == "wav":
        audio_path = source_wav
    else:
        if shutil.which("ffmpeg") is None:
            raise ConvertError(
                f"ffmpeg is required to build the direct {extension} fixture"
            )
        audio_path = work / f"audio.{extension}"
        command = [
            "ffmpeg", "-v", "error", "-y", "-i", str(source_wav),
        ]
        if extension == "mp3":
            command += ["-c:a", "libmp3lame", "-b:a", "128k"]
        else:
            command += ["-c:a", "libvorbis", "-q:a", "2"]
        command.append(str(audio_path))
        result = subprocess.run(command, capture_output=True, text=True)
        if result.returncode != 0 or not audio_path.is_file():
            detail = (result.stderr or result.stdout or "").strip()
            raise ConvertError(f"ffmpeg failed to build {extension} fixture: {detail}")

    charts = CHART_TEMPLATE.format(difficulty="Easy", meter=2, rows=BETA_ROWS)
    sm_text = DIRECT_SONG_TEMPLATE.format(
        music=f"audio.{extension}", charts=charts
    )
    return {
        "D2R/TEST.TXT": b"play\n",
        "D2R/SONGS/Test/Alpha/Alpha.sm": sm_text.encode("utf-8"),
        f"D2R/SONGS/Test/Alpha/audio.{extension}": audio_path.read_bytes(),
    }


def prepare_direct(scenario_dir):
    return prepare_direct_song(scenario_dir, "wav")


def prepare_direct_mp3(scenario_dir):
    return prepare_direct_song(scenario_dir, "mp3")


def prepare_direct_ogg(scenario_dir):
    return prepare_direct_song(scenario_dir, "ogg")


def prepare_sustained(scenario_dir):
    work = scenario_dir / "sustained_src"
    if work.exists():
        shutil.rmtree(work)
    work.mkdir(parents=True)
    audio_path = work / "audio.wav"
    write_sine_wav(audio_path, frequency=520.0, duration=7.0, rate=48000)
    charts = CHART_TEMPLATE.format(
        difficulty="Easy", meter=2, rows=SUSTAIN_ROWS
    )
    sm_text = SONG_TEMPLATE.format(name="Sustain", charts=charts)
    sm_text = sm_text.replace(
        "#MUSIC:audio.wav;\n",
        "#MUSIC:audio.wav;\n#KEYSOUNDS:click.wav;\n",
        1,
    )
    return {
        "D2R/TEST.TXT": b"sustained\n",
        "D2R/SONGS/Test/Sustain/Sustain.sm": sm_text.encode("utf-8"),
        "D2R/SONGS/Test/Sustain/audio.wav": audio_path.read_bytes(),
    }


def prepare_specials(scenario_dir):
    work = scenario_dir / "specials_src"
    if work.exists():
        shutil.rmtree(work)
    work.mkdir(parents=True)
    audio_path = work / "audio.wav"
    write_sine_wav(audio_path, frequency=520.0, duration=5.0, rate=48000)
    charts = CHART_TEMPLATE.format(
        difficulty="Easy", meter=2, rows=SPECIALS_ROWS
    )
    sm_text = SONG_TEMPLATE.format(name="Specials", charts=charts)
    sm_text = sm_text.replace(
        "#MUSIC:audio.wav;\n",
        "#MUSIC:audio.wav;\n#KEYSOUNDS:click.wav;\n",
        1,
    )
    return {
        "D2R/TEST.TXT": b"specials\n",
        "D2R/SONGS/Test/Specials/Specials.sm": sm_text.encode("utf-8"),
        "D2R/SONGS/Test/Specials/audio.wav": audio_path.read_bytes(),
    }


SSC_TEMPLATE = """#VERSION:0.83;
#TITLE:Ssc Song;
#ARTIST:Artist Ssc;
#MUSIC:audio.wav;
#OFFSET:0;
#BPMS:0=120;
#STOPS:;
#KEYSOUNDS:click.wav;
#DELAYS:4=0.5;
#WARPS:8=4;
#TIMESIGNATURES:0=4=4;
#TICKCOUNTS:0=1;
#SPEEDS:0=1=0=0;
#SCROLLS:0=1;
#FAKES:16=1;
#LABELS:0=Label;
#ATTACKS:0=1=0=0=None;
#BGCHANGES:0=bg.png=1;
#NOTEDATA:;
#STEPSTYPE:pump-single;
#DIFFICULTY:Easy;
#METER:1;
#NOTES:
1000
;
#NOTEDATA:;
#STEPSTYPE:dance-single;
#DIFFICULTY:Hard;
#METER:8;
#OFFSET:0;
#BPMS:0=240;
#STOPS:;
#NOTES:
1000
;
#NOTEDATA:;
#STEPSTYPE:dance-single;
#DIFFICULTY:Easy;
#METER:2;
#OFFSET:0;
#BPMS:0=120;
#STOPS:;
#NOTES:
{rows}
;
"""


def prepare_ssc(scenario_dir):
    work = scenario_dir / "ssc_src"
    if work.exists():
        shutil.rmtree(work)
    work.mkdir(parents=True)
    audio_path = work / "audio.wav"
    write_sine_wav(audio_path, frequency=520.0, duration=5.0, rate=48000)
    return {
        "D2R/TEST.TXT": b"ssc\n",
        "D2R/SONGS/Test/Ssc Song/SscSong.ssc": SSC_TEMPLATE.format(
            rows=SPECIALS_ROWS
        ).encode("utf-8"),
        "D2R/SONGS/Test/Ssc Song/audio.wav": audio_path.read_bytes(),
    }


def prepare_empty(_scenario_dir):
    return {"D2R/TEST.TXT": b"empty\n"}


def prepare_boot(_scenario_dir):
    return {"D2R/TEST.TXT": b"boot\n"}


def check_boot(events, _lines):
    failures = []
    merged = flatten_events(events)
    if merged.get("screen") != "boot":
        failures.append(f"expected screen=boot, got {merged.get('screen')!r}")
    if merged.get("boot") != "ok":
        failures.append(f"expected boot=ok, got {merged.get('boot')!r}")
    if merged.get("usb") != "mounted":
        failures.append(f"expected usb=mounted, got {merged.get('usb')!r}")
    if merged.get("mmce") != "missing":
        failures.append(f"expected mmce=missing, got {merged.get('mmce')!r}")
    if merged.get("input_hidpad") != "ready":
        failures.append(
            "expected input_hidpad=ready, got "
            f"{merged.get('input_hidpad')!r}"
        )
    modules = {key: value for key, value in merged.items() if key.startswith("mod_")}
    for name in REQUIRED_BOOT_MODULES:
        key = f"mod_{name}"
        if modules.get(key) != "ok":
            failures.append(f"{key}: expected ok, got {modules.get(key)!r}")
    for key, value in sorted(modules.items()):
        if value != "ok":
            failures.append(f"{key}: expected ok, got {value!r}")
    return failures


def check_menu(events, _lines):
    failures = []
    if len(events) < 4:
        failures.append(f"expected at least 4 events, got {len(events)}")
        return failures
    first = events[0]
    if first.get("screen") != "songlist":
        failures.append(f"event 0: expected screen=songlist, got {first.get('screen')!r}")
    if first.get("songs") != "2":
        failures.append(f"event 0: expected songs=2, got {first.get('songs')!r}")
    if first.get("titles") != "Alpha|Beta":
        failures.append(
            f"event 0: expected titles=Alpha|Beta, got {first.get('titles')!r}"
        )
    difficulty = next(
        (
            event
            for event in events[1:-1]
            if event.get("screen") == "difficulty"
        ),
        None,
    )
    if difficulty is None:
        failures.append("expected a screen=difficulty event before gameplay")
    else:
        if difficulty.get("song") != "Beta":
            failures.append(
                f"difficulty event: expected song=Beta, got {difficulty.get('song')!r}"
            )
        if difficulty.get("difficulties") != "Easy:2":
            failures.append(
                "difficulty event: expected difficulties=Easy:2, got "
                f"{difficulty.get('difficulties')!r}"
            )
    gameplay = [
        (index, event)
        for index, event in enumerate(events[1:-1], start=1)
        if event.get("screen") == "gameplay"
    ]
    if not gameplay:
        failures.append("expected a screen=gameplay event after the song list")
    else:
        song = gameplay[0][1].get("song")
        if song != "Beta":
            failures.append(f"gameplay event: expected song=Beta, got {song!r}")
    last = events[-1]
    if last.get("screen") != "songlist":
        failures.append(
            f"last event: expected screen=songlist, got {last.get('screen')!r}"
        )
    return failures


def check_empty(events, _lines):
    failures = []
    message = next((e for e in events if e.get("screen") == "message"), None)
    if message is None:
        failures.append("expected a screen=message event")
    elif message.get("reason") != "no_songs":
        failures.append(
            f"message event: expected reason=no_songs, got {message.get('reason')!r}"
        )
    return failures


def check_audio(events, _lines):
    failures = []

    def find(predicate):
        for index, event in enumerate(events):
            if predicate(event):
                return index, event
        return None, None

    difficulty_index, difficulty = find(
        lambda event: event.get("screen") == "difficulty"
    )
    if difficulty_index is None:
        failures.append("expected a screen=difficulty event")
    elif difficulty.get("song") != "Alpha":
        failures.append(
            "difficulty event: expected song=Alpha, got "
            f"{difficulty.get('song')!r}"
        )

    gameplay_index, gameplay = find(lambda event: event.get("screen") == "gameplay")
    if gameplay_index is None:
        failures.append("expected a screen=gameplay event")
    elif gameplay.get("song") != "Alpha":
        failures.append(
            f"gameplay event: expected song=Alpha, got {gameplay.get('song')!r}"
        )
    elif gameplay.get("difficulty") != "Beginner":
        failures.append(
            "gameplay event: expected difficulty=Beginner, got "
            f"{gameplay.get('difficulty')!r}"
        )

    started_index, _ = find(lambda event: event.get("audio") == "started")
    if started_index is None:
        failures.append("expected an audio=started event")

    clock_index, clock = find(lambda event: event.get("audio") == "clock")
    if clock_index is None:
        failures.append("expected an audio=clock event")
    else:
        try:
            clock_time = float(clock.get("time", ""))
        except ValueError:
            failures.append(
                f"audio=clock event: invalid time {clock.get('time')!r}"
            )
        else:
            if clock_time < 1.0:
                failures.append(f"audio=clock time {clock_time:.3f} is below 1.0")
            if clock_time > ALPHA_DURATION:
                failures.append(
                    f"audio=clock time {clock_time:.3f} exceeds fixture duration "
                    f"{ALPHA_DURATION:.1f}"
                )

    stopped_index, _ = find(lambda event: event.get("audio") == "stopped")
    if stopped_index is None:
        failures.append("expected an audio=stopped event")

    indices = [gameplay_index, started_index, clock_index, stopped_index]
    if all(index is not None for index in indices) and indices != sorted(indices):
        failures.append(
            "expected events in order: gameplay, audio=started, audio=clock, "
            "audio=stopped"
        )

    last = events[-1] if events else {}
    if last.get("screen") != "songlist":
        failures.append(
            f"last event: expected screen=songlist, got {last.get('screen')!r}"
        )
    return failures


def check_play(events, _lines):
    failures = []
    if len(events) < 4:
        failures.append(f"expected at least 4 events, got {len(events)}")
        return failures
    first = events[0]
    if first.get("screen") != "songlist":
        failures.append(f"event 0: expected screen=songlist, got {first.get('screen')!r}")
    if first.get("songs") != "2":
        failures.append(f"event 0: expected songs=2, got {first.get('songs')!r}")
    if first.get("titles") != "Alpha|Beta":
        failures.append(
            f"event 0: expected titles=Alpha|Beta, got {first.get('titles')!r}"
        )

    difficulty = next(
        (
            event
            for event in events
            if event.get("screen") == "difficulty"
        ),
        None,
    )
    if difficulty is None:
        failures.append("expected a screen=difficulty event")
    elif difficulty.get("difficulties") != "Beginner:1|Hard:8":
        failures.append(
            "difficulty event: expected difficulties=Beginner:1|Hard:8, got "
            f"{difficulty.get('difficulties')!r}"
        )

    gameplay_index = next(
        (
            index
            for index, event in enumerate(events)
            if event.get("screen") == "gameplay"
        ),
        None,
    )
    if gameplay_index is None:
        failures.append("expected a screen=gameplay event")
    elif events[gameplay_index].get("song") != "Alpha":
        failures.append(
            "gameplay event: expected song=Alpha, got "
            f"{events[gameplay_index].get('song')!r}"
        )
    elif events[gameplay_index].get("difficulty") != "Beginner":
        failures.append(
            "gameplay event: expected difficulty=Beginner, got "
            f"{events[gameplay_index].get('difficulty')!r}"
        )

    results_index = next(
        (
            index
            for index, event in enumerate(events)
            if event.get("screen") == "results"
        ),
        None,
    )
    if results_index is None:
        failures.append("expected a screen=results event")
    else:
        results = events[results_index]
        expected = {
            "song": "Alpha",
            "score": "100000000",
            "max_combo": "16",
            "marvelous": "16",
            "perfect": "0",
            "great": "0",
            "good": "0",
            "boo": "0",
            "miss": "0",
        }
        for key, value in expected.items():
            if results.get(key) != value:
                failures.append(
                    f"results event: expected {key}={value}, got {results.get(key)!r}"
                )

    if (
        gameplay_index is not None
        and results_index is not None
        and gameplay_index >= results_index
    ):
        failures.append("expected screen=gameplay before screen=results")

    last = events[-1]
    if last.get("screen") != "songlist":
        failures.append(
            f"last event: expected screen=songlist, got {last.get('screen')!r}"
        )
    elif results_index is None or results_index >= len(events) - 1:
        failures.append("expected screen=songlist after screen=results")
    return failures


def check_countdown(events, _lines):
    failures = []
    first = events[0] if events else {}
    if first.get("screen") != "songlist" or first.get("songs") != "2":
        failures.append(
            "event 0: expected songlist songs=2, got "
            f"{first.get('screen')!r} songs={first.get('songs')!r}"
        )
    if not any(event.get("screen") == "difficulty" for event in events):
        failures.append("expected a screen=difficulty event")
    if not any(event.get("screen") == "gameplay" for event in events):
        failures.append("expected a screen=gameplay event")
    if not events or events[-1].get("screen") != "songlist":
        failures.append("expected final screen=songlist")
    countdown = [event for event in events if "countdown" in event]
    stages = [event.get("countdown") for event in countdown]
    expected = ["start", "mid", "done", "playing"]
    if stages != expected:
        failures.append(
            f"countdown stages: expected {expected}, got {stages!r}"
        )
        return failures
    try:
        start_rem = float(countdown[0].get("remaining", ""))
        start_time = float(countdown[0].get("time", ""))
        mid_rem = float(countdown[1].get("remaining", ""))
        mid_time = float(countdown[1].get("time", ""))
        done_time = float(countdown[2].get("time", ""))
        playing_time = float(countdown[3].get("time", ""))
    except ValueError:
        failures.append("countdown event has invalid numeric value")
        return failures
    if start_rem < 2.8:
        failures.append(f"countdown start remaining too small: {start_rem:.3f}")
    if abs(start_time) > 0.2:
        failures.append(f"audio advanced during countdown start: {start_time:.3f}")
    if not (1.5 <= mid_rem <= 2.7):
        failures.append(f"countdown mid remaining out of range: {mid_rem:.3f}")
    if abs(mid_time) > 0.2:
        failures.append(f"audio advanced during countdown mid: {mid_time:.3f}")
    if abs(done_time) > 0.3:
        failures.append(f"audio clock at countdown end out of range: {done_time:.3f}")
    if playing_time < 0.5:
        failures.append(f"audio did not advance after countdown: {playing_time:.3f}")
    return failures


def check_settings(events, _lines):
    failures = []
    settings_events = [event for event in events if "settings" in event]
    expected = [
        ("open", "packs"), ("value", None), ("close", "packs"),
        ("open", "songs"), ("close", "songs"),
        ("open", "difficulty"), ("close", "difficulty"),
        ("open", "gameplay"), ("close", "gameplay"),
        ("open", "gameplay_active"), ("close", "gameplay_active"),
    ]
    if len(settings_events) < len(expected):
        failures.append(
            f"expected at least {len(expected)} settings events, "
            f"got {len(settings_events)}"
        )
        return failures
    for index, (kind, source) in enumerate(expected):
        event = settings_events[index]
        if event.get("settings") != kind:
            failures.append(
                f"settings event {index}: expected settings={kind}, got "
                f"{event.get('settings')!r}"
            )
        if source is not None and event.get("from") != source:
            failures.append(
                f"settings event {index}: expected from={source}, got "
                f"{event.get('from')!r}"
            )
    first_open = settings_events[0]
    if first_open.get("selected") != "0" or first_open.get("items") != "1":
        failures.append(
            "settings open from packs: expected selected=0 items=1, got "
            f"selected={first_open.get('selected')!r} "
            f"items={first_open.get('items')!r}"
        )
    if first_open.get("countdown") != "3":
        failures.append(
            "settings open from packs: expected countdown=3, got "
            f"{first_open.get('countdown')!r}"
        )
    value_event = settings_events[1]
    if value_event.get("countdown") != "2":
        failures.append(
            f"settings value: expected countdown=2, got "
            f"{value_event.get('countdown')!r}"
        )
    songs_open = settings_events[3]
    if songs_open.get("countdown") != "2":
        failures.append(
            f"settings open from songs: expected countdown=2, got "
            f"{songs_open.get('countdown')!r}"
        )
    if not any(event.get("screen") == "songlist" for event in events):
        failures.append("expected a screen=songlist event")
    if not any(event.get("screen") == "difficulty" for event in events):
        failures.append("expected a screen=difficulty event")
    if not any(event.get("screen") == "gameplay" for event in events):
        failures.append("expected a screen=gameplay event")
    if not events or events[-1].get("screen") != "songlist":
        failures.append("expected final screen=songlist")

    countdown = [
        event for event in events
        if event.get("countdown") in ("start", "mid", "done", "playing")
    ]
    stages = [event.get("countdown") for event in countdown]
    if stages != ["start", "done", "playing"]:
        failures.append(
            f"countdown stages: expected ['start', 'done', 'playing'], got {stages!r}"
        )
    else:
        try:
            start_rem = float(countdown[0].get("remaining", ""))
            start_time = float(countdown[0].get("time", ""))
            done_time = float(countdown[1].get("time", ""))
            playing_time = float(countdown[2].get("time", ""))
        except ValueError:
            failures.append("countdown event has invalid numeric value")
            return failures
        if not (1.8 <= start_rem <= 2.0):
            failures.append(
                f"countdown start remaining: expected ~2.0, got {start_rem:.3f}"
            )
        if abs(start_time) > 0.2:
            failures.append(f"audio advanced at countdown start: {start_time:.3f}")
        if abs(done_time) > 0.3:
            failures.append(f"audio clock at countdown end out of range: {done_time:.3f}")
        if playing_time < 0.5:
            failures.append(f"audio did not advance after countdown: {playing_time:.3f}")

    gameplay_open = settings_events[7]
    gameplay_close = settings_events[8]
    try:
        open_rem = float(gameplay_open.get("remaining", ""))
        open_time = float(gameplay_open.get("time", ""))
        close_rem = float(gameplay_close.get("remaining", ""))
        close_time = float(gameplay_close.get("time", ""))
    except ValueError:
        failures.append("gameplay settings event has invalid numeric value")
        return failures
    if not (1.0 <= open_rem <= 2.0):
        failures.append(
            f"settings open during countdown remaining out of range: {open_rem:.3f}"
        )
    if abs(open_time) > 0.2:
        failures.append(f"audio advanced while settings open in countdown: {open_time:.3f}")
    if abs(close_rem - open_rem) > 0.25:
        failures.append(
            "countdown moved while settings were open during gameplay: "
            f"open={open_rem:.3f} close={close_rem:.3f}"
        )
    if abs(close_time) > 0.2:
        failures.append(f"audio advanced after closing settings: {close_time:.3f}")
    active_open = settings_events[9]
    active_close = settings_events[10]
    try:
        active_open_time = float(active_open.get("time", ""))
        active_close_time = float(active_close.get("time", ""))
    except ValueError:
        failures.append("active gameplay settings event has invalid time")
        return failures
    if active_open_time < 0.4:
        failures.append(
            f"settings opened from active gameplay too early: {active_open_time:.3f}"
        )
    if abs(active_close_time - active_open_time) > 0.25:
        failures.append(
            "audio clock moved while settings were open in gameplay: "
            f"open={active_open_time:.3f} close={active_close_time:.3f}"
        )
    return failures


def check_failure(events, _lines):
    failures = []
    if len(events) != 5:
        failures.append(f"expected 5 events, got {len(events)}")
        return failures
    expected_screens = [
        "songlist", "difficulty", "gameplay", "failure", "songlist",
    ]
    for index, expected in enumerate(expected_screens):
        actual = events[index].get("screen")
        if actual != expected:
            failures.append(
                f"event {index}: expected screen={expected}, got {actual!r}"
            )

    if events[0].get("songs") != "2" or events[0].get("titles") != "Alpha|Beta":
        failures.append(
            "songlist event: expected songs=2 titles=Alpha|Beta, got "
            f"songs={events[0].get('songs')!r} "
            f"titles={events[0].get('titles')!r}"
        )
    if events[1].get("song") != "Alpha":
        failures.append(
            f"difficulty event: expected song=Alpha, got {events[1].get('song')!r}"
        )
    if events[2].get("song") != "Alpha":
        failures.append(
            f"gameplay event: expected song=Alpha, got {events[2].get('song')!r}"
        )
    failure = events[3]
    expected = {
        "song": "Alpha",
        "score": "0",
        "max_combo": "0",
        "gauge": "0",
    }
    for key, value in expected.items():
        if failure.get(key) != value:
            failures.append(
                f"failure event: expected {key}={value}, got "
                f"{failure.get(key)!r}"
            )
    return failures


def check_difficulty(events, _lines):
    failures = []
    if len(events) != 6:
        failures.append(f"expected 6 events, got {len(events)}")
        return failures
    expected_screens = ["songlist", "difficulty", "songlist", "gameplay",
                        "results", "songlist"]
    for index, expected in enumerate(expected_screens):
        actual = events[index].get("screen")
        if actual != expected:
            failures.append(
                f"event {index}: expected screen={expected}, got {actual!r}"
            )

    difficulty = events[1]
    if difficulty.get("song") != "Alpha":
        failures.append(
            f"difficulty event: expected song=Alpha, got {difficulty.get('song')!r}"
        )
    if difficulty.get("selected") != "0":
        failures.append(
            "difficulty event: expected selected=0, got "
            f"{difficulty.get('selected')!r}"
        )
    if difficulty.get("difficulties") != "Beginner:1|Hard:8":
        failures.append(
            "difficulty event: expected difficulties=Beginner:1|Hard:8, got "
            f"{difficulty.get('difficulties')!r}"
        )

    gameplay = events[3]
    if gameplay.get("song") != "Alpha":
        failures.append(
            f"gameplay event: expected song=Alpha, got {gameplay.get('song')!r}"
        )
    if gameplay.get("difficulty") != "Hard":
        failures.append(
            "gameplay event: expected difficulty=Hard, got "
            f"{gameplay.get('difficulty')!r}"
        )
    if gameplay.get("meter") != "8":
        failures.append(
            f"gameplay event: expected meter=8, got {gameplay.get('meter')!r}"
        )

    results = events[4]
    expected = {
        "song": "Alpha",
        "score": "100000000",
        "max_combo": "4",
        "marvelous": "4",
        "perfect": "0",
        "great": "0",
        "good": "0",
        "boo": "0",
        "miss": "0",
    }
    for key, value in expected.items():
        if results.get(key) != value:
            failures.append(
                f"results event: expected {key}={value}, got {results.get(key)!r}"
            )
    return failures


def check_direct(events, _lines):
    failures = []
    if len(events) < 5:
        failures.append(f"expected at least 5 events, got {len(events)}")
        return failures
    first = events[0]
    if first.get("screen") != "songlist":
        failures.append(f"event 0: expected screen=songlist, got {first.get('screen')!r}")
    if first.get("songs") != "1":
        failures.append(f"event 0: expected songs=1, got {first.get('songs')!r}")
    if first.get("titles") != "Alpha":
        failures.append(f"event 0: expected titles=Alpha, got {first.get('titles')!r}")
    difficulty = next(
        (event for event in events if event.get("screen") == "difficulty"), None
    )
    if difficulty is None:
        failures.append("expected a screen=difficulty event")
    elif difficulty.get("difficulties") != "Easy:2":
        failures.append(
            "difficulty event: expected difficulties=Easy:2, got "
            f"{difficulty.get('difficulties')!r}"
        )
    gameplay = next(
        (event for event in events if event.get("screen") == "gameplay"), None
    )
    if gameplay is None:
        failures.append("expected a screen=gameplay event")
    elif gameplay.get("song") != "Alpha" or gameplay.get("difficulty") != "Easy":
        failures.append(
            "gameplay event: expected song=Alpha difficulty=Easy, got "
            f"song={gameplay.get('song')!r} difficulty={gameplay.get('difficulty')!r}"
        )
    else:
        if gameplay.get("meter") != "2":
            failures.append(f"gameplay event: expected meter=2, got {gameplay.get('meter')!r}")
    results = next(
        (event for event in events if event.get("screen") == "results"), None
    )
    if results is None:
        failures.append("expected a screen=results event")
    else:
        expected = {
            "song": "Alpha",
            "score": "100000000",
            "max_combo": "4",
            "marvelous": "4",
            "perfect": "0",
            "great": "0",
            "good": "0",
            "boo": "0",
            "miss": "0",
        }
        for key, value in expected.items():
            if results.get(key) != value:
                failures.append(
                    f"results {key}: expected {value}, got {results.get(key)!r}"
                )
    if events[-1].get("screen") != "songlist":
        failures.append(
            f"last event: expected screen=songlist, got {events[-1].get('screen')!r}"
        )
    return failures


def check_sustained(events, _lines):
    failures = []
    if len(events) != 5:
        failures.append(f"expected 5 events, got {len(events)}")
        return failures
    expected_screens = [
        "songlist", "difficulty", "gameplay", "results", "songlist",
    ]
    for index, expected in enumerate(expected_screens):
        actual = events[index].get("screen")
        if actual != expected:
            failures.append(
                f"event {index}: expected screen={expected}, got {actual!r}"
            )

    first = events[0]
    if first.get("songs") != "1" or first.get("titles") != "Sustain":
        failures.append(
            "songlist event: expected songs=1 titles=Sustain, got "
            f"songs={first.get('songs')!r} titles={first.get('titles')!r}"
        )
    difficulty = events[1]
    if difficulty.get("song") != "Sustain":
        failures.append(
            f"difficulty event: expected song=Sustain, got "
            f"{difficulty.get('song')!r}"
        )
    if difficulty.get("difficulties") != "Easy:2":
        failures.append(
            "difficulty event: expected difficulties=Easy:2, got "
            f"{difficulty.get('difficulties')!r}"
        )
    gameplay = events[2]
    if gameplay.get("song") != "Sustain":
        failures.append(
            f"gameplay event: expected song=Sustain, got "
            f"{gameplay.get('song')!r}"
        )
    if gameplay.get("difficulty") != "Easy":
        failures.append(
            "gameplay event: expected difficulty=Easy, got "
            f"{gameplay.get('difficulty')!r}"
        )
    if gameplay.get("meter") != "2":
        failures.append(
            f"gameplay event: expected meter=2, got {gameplay.get('meter')!r}"
        )

    results = events[3]
    expected = {
        "song": "Sustain",
        "score": "100000000",
        "max_combo": "6",
        "marvelous": "6",
        "perfect": "0",
        "great": "0",
        "good": "0",
        "boo": "0",
        "miss": "0",
        "holds": "2",
        "held": "2",
        "letgo": "0",
        "missed": "0",
        "full_combo": "1",
    }
    for key, value in expected.items():
        if results.get(key) != value:
            failures.append(
                f"results {key}: expected {value}, got {results.get(key)!r}"
            )
    return failures


def check_specials(events, _lines):
    failures = []
    if len(events) != 5:
        failures.append(f"expected 5 events, got {len(events)}")
        return failures
    expected_screens = [
        "songlist", "difficulty", "gameplay", "results", "songlist",
    ]
    for index, expected in enumerate(expected_screens):
        actual = events[index].get("screen")
        if actual != expected:
            failures.append(
                f"event {index}: expected screen={expected}, got {actual!r}"
            )

    first = events[0]
    if first.get("songs") != "1" or first.get("titles") != "Specials":
        failures.append(
            "songlist event: expected songs=1 titles=Specials, got "
            f"songs={first.get('songs')!r} titles={first.get('titles')!r}"
        )
    difficulty = events[1]
    if difficulty.get("song") != "Specials":
        failures.append(
            f"difficulty event: expected song=Specials, got "
            f"{difficulty.get('song')!r}"
        )
    if difficulty.get("difficulties") != "Easy:2":
        failures.append(
            "difficulty event: expected difficulties=Easy:2, got "
            f"{difficulty.get('difficulties')!r}"
        )
    gameplay = events[2]
    if gameplay.get("song") != "Specials":
        failures.append(
            f"gameplay event: expected song=Specials, got "
            f"{gameplay.get('song')!r}"
        )
    if gameplay.get("difficulty") != "Easy":
        failures.append(
            "gameplay event: expected difficulty=Easy, got "
            f"{gameplay.get('difficulty')!r}"
        )
    if gameplay.get("meter") != "2":
        failures.append(
            f"gameplay event: expected meter=2, got {gameplay.get('meter')!r}"
        )

    results = events[3]
    expected = {
        "song": "Specials",
        "score": "100000000",
        "max_combo": "6",
        "marvelous": "6",
        "perfect": "0",
        "great": "0",
        "good": "0",
        "boo": "0",
        "miss": "0",
        "holds": "0",
        "held": "0",
        "letgo": "0",
        "missed": "0",
        "full_combo": "1",
        "mines": "1",
        "mine_hits": "0",
        "mines_avoided": "1",
        "lifts": "1",
        "lift_hits": "1",
        "fakes": "1",
    }
    for key, value in expected.items():
        if results.get(key) != value:
            failures.append(
                f"results {key}: expected {value}, got {results.get(key)!r}"
            )
    return failures


def check_ssc(events, _lines):
    failures = []
    if len(events) != 5:
        failures.append(f"expected 5 events, got {len(events)}")
        return failures
    expected_screens = [
        "songlist", "difficulty", "gameplay", "results", "songlist",
    ]
    for index, expected in enumerate(expected_screens):
        actual = events[index].get("screen")
        if actual != expected:
            failures.append(
                f"event {index}: expected screen={expected}, got {actual!r}"
            )

    first = events[0]
    if first.get("songs") != "1" or first.get("titles") != "Ssc Song":
        failures.append(
            "songlist event: expected songs=1 titles=Ssc Song, got "
            f"songs={first.get('songs')!r} titles={first.get('titles')!r}"
        )
    difficulty = events[1]
    if difficulty.get("song") != "Ssc Song":
        failures.append(
            f"difficulty event: expected song=Ssc Song, got "
            f"{difficulty.get('song')!r}"
        )
    if difficulty.get("selected") != "0":
        failures.append(
            "difficulty event: expected selected=0, got "
            f"{difficulty.get('selected')!r}"
        )
    if difficulty.get("difficulties") != "Easy:2|Hard:8":
        failures.append(
            "difficulty event: expected difficulties=Easy:2|Hard:8, got "
            f"{difficulty.get('difficulties')!r}"
        )
    gameplay = events[2]
    if gameplay.get("song") != "Ssc Song":
        failures.append(
            f"gameplay event: expected song=Ssc Song, got "
            f"{gameplay.get('song')!r}"
        )
    if gameplay.get("difficulty") != "Easy":
        failures.append(
            "gameplay event: expected difficulty=Easy, got "
            f"{gameplay.get('difficulty')!r}"
        )
    if gameplay.get("meter") != "2":
        failures.append(
            f"gameplay event: expected meter=2, got {gameplay.get('meter')!r}"
        )

    results = events[3]
    expected = {
        "song": "Ssc Song",
        "score": "100000000",
        "max_combo": "6",
        "marvelous": "6",
        "perfect": "0",
        "great": "0",
        "good": "0",
        "boo": "0",
        "miss": "0",
        "holds": "0",
        "held": "0",
        "letgo": "0",
        "missed": "0",
        "full_combo": "1",
        "mines": "1",
        "mine_hits": "0",
        "mines_avoided": "1",
        "lifts": "1",
        "lift_hits": "1",
        "fakes": "1",
    }
    for key, value in expected.items():
        if results.get(key) != value:
            failures.append(
                f"results {key}: expected {value}, got {results.get(key)!r}"
            )
    return failures


def check_pause(events, _lines):
    failures = []
    first = events[0] if events else {}
    if first.get("screen") != "songlist" or first.get("songs") != "2":
        failures.append(
            "event 0: expected songlist songs=2, got "
            f"{first.get('screen')!r} songs={first.get('songs')!r}"
        )
    gameplay = next(
        (event for event in events if event.get("screen") == "gameplay"), None
    )
    if gameplay is None or gameplay.get("song") != "Alpha":
        failures.append("expected gameplay for Alpha")
    pauses = {}
    for event in events:
        if event.get("pause") in ("open", "held", "resumed", "advanced", "restarted"):
            pauses[event["pause"]] = event
    expected_keys = ("open", "held", "resumed", "advanced", "restarted")
    for key in expected_keys:
        if key not in pauses:
            failures.append(f"missing pause={key} event")
    if all(key in pauses for key in expected_keys):
        try:
            times = {key: float(pauses[key].get("time", "")) for key in expected_keys}
        except ValueError:
            failures.append("pause event has invalid time")
            times = {}
        if times:
            if times["open"] < 0.1:
                failures.append(f"pause open time too small: {times['open']:.3f}")
            if abs(times["held"] - times["open"]) > 0.2:
                failures.append(
                    "paused clock moved too far: "
                    f"open={times['open']:.3f} held={times['held']:.3f}"
                )
            if times["resumed"] < times["held"] - 0.05:
                failures.append("resume clock went backwards")
            if times["advanced"] < times["resumed"] + 0.2:
                failures.append(
                    "resumed clock did not advance: "
                    f"resumed={times['resumed']:.3f} advanced={times['advanced']:.3f}"
                )
            if times["restarted"] > 0.5 or times["restarted"] > times["advanced"] - 0.2:
                failures.append(
                    "restart did not reset time: "
                    f"advanced={times['advanced']:.3f} restarted={times['restarted']:.3f}"
                )
    if not events or events[-1].get("screen") != "songlist":
        failures.append("expected final screen=songlist after exit")
    return failures


def check_library(events, _lines):
    failures = []
    first = events[0] if events else {}
    if first.get("screen") != "songlist":
        failures.append(f"expected screen=songlist, got {first.get('screen')!r}")
    if first.get("songs") != "70":
        failures.append(f"expected songs=70, got {first.get('songs')!r}")
    expected = "|".join(f"Track{i:02d}" for i in range(70))
    if first.get("titles") != expected:
        failures.append("song list titles did not contain all 70 sorted tracks")
    return failures


def check_packs(events, _lines):
    failures = []
    expected = [
        ("packs", {"count": "3", "selected": "0",
                   "names": "All_songs|PackA|PackB"}),
        ("songlist", {"pack": "All_songs", "songs": "3",
                      "titles": "A1|A2|B1"}),
        ("packs", {"count": "3", "selected": "0",
                   "names": "All_songs|PackA|PackB"}),
        ("songlist", {"pack": "PackA", "songs": "2",
                      "titles": "A1|A2"}),
        ("packs", {"count": "3", "selected": "1",
                   "names": "All_songs|PackA|PackB"}),
        ("songlist", {"pack": "PackB", "songs": "1", "titles": "B1"}),
    ]
    if len(events) < len(expected):
        failures.append(
            f"expected {len(expected)} events, got {len(events)}"
        )
        return failures
    for index, (screen, fields) in enumerate(expected):
        event = events[index]
        if event.get("screen") != screen:
            failures.append(
                f"event {index}: expected screen={screen}, got "
                f"{event.get('screen')!r}"
            )
        for key, value in fields.items():
            if event.get(key) != value:
                failures.append(
                    f"event {index} {key}: expected {value}, got "
                    f"{event.get(key)!r}"
                )
    return failures


SCENARIOS = {
    "boot": {"prepare": prepare_boot, "check": check_boot},
    "menu": {"prepare": prepare_menu, "check": check_menu},
    "empty": {"prepare": prepare_empty, "check": check_empty},
    "audio": {"prepare": prepare_audio, "check": check_audio},
    "play": {"prepare": prepare_play, "check": check_play},
    "countdown": {"prepare": prepare_countdown, "check": check_countdown},
    "settings": {"prepare": prepare_settings, "check": check_settings},
    "failure": {"prepare": prepare_failure, "check": check_failure},
    "difficulty": {"prepare": prepare_difficulty, "check": check_difficulty},
    "direct": {"prepare": prepare_direct, "check": check_direct},
    "direct_mp3": {"prepare": prepare_direct_mp3, "check": check_direct},
    "direct_ogg": {"prepare": prepare_direct_ogg, "check": check_direct},
    "sustained": {"prepare": prepare_sustained, "check": check_sustained},
    "specials": {"prepare": prepare_specials, "check": check_specials},
    "ssc": {"prepare": prepare_ssc, "check": check_ssc},
    "pause": {"prepare": prepare_pause, "check": check_pause},
    "library": {"prepare": prepare_library, "check": check_library},
    "packs": {"prepare": prepare_packs, "check": check_packs},
}


def stop_process(proc):
    """Terminate PCSX2 and its process group, killing it if it does not exit."""
    if proc.poll() is not None:
        return
    try:
        os.killpg(proc.pid, signal.SIGTERM)
    except ProcessLookupError:
        return
    try:
        proc.wait(timeout=STOP_TIMEOUT)
    except subprocess.TimeoutExpired:
        try:
            os.killpg(proc.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
        proc.wait()


def wait_for_done(client, proc, done_addr):
    """Wait for PINE to report a non-zero g_test_done, or raise."""
    deadline = time.monotonic() + PINE_TIMEOUT
    while True:
        if proc.poll() is not None:
            raise pine.PineError(f"PCSX2 exited early with code {proc.returncode}")
        try:
            client.connect(retry_timeout=0.5, interval=POLL_INTERVAL)
            break
        except pine.PineError:
            if time.monotonic() >= deadline:
                raise
    deadline = time.monotonic() + DONE_TIMEOUT
    last_error = None
    while True:
        if proc.poll() is not None:
            raise pine.PineError(f"PCSX2 exited early with code {proc.returncode}")
        try:
            if client.read32(done_addr) != 0:
                return
            last_error = None
        except (pine.PineError, OSError) as exc:
            # PINE answers MsgRead32 with a failure status until the VM is running.
            last_error = str(exc)
        if time.monotonic() >= deadline:
            detail = f"; last error: {last_error}" if last_error else ""
            raise pine.PineError(
                f"timed out after {DONE_TIMEOUT:.0f}s waiting for g_test_done{detail}"
            )
        time.sleep(POLL_INTERVAL)


def run_scenario(name, spec, elf_path, done_addr):
    scenario_dir = E2E_DIR / name
    scenario_dir.mkdir(parents=True, exist_ok=True)
    usb_path = scenario_dir / "usb.img"
    cfg_path = scenario_dir / "gamecfg.ini"
    log_path = scenario_dir / "pcsx2.log"
    out_path = scenario_dir / "pcsx2.out"

    files = spec["prepare"](scenario_dir)
    ps2img.make_usb_image(usb_path, files)
    cfg_path.write_text(make_gamecfg(usb_path), encoding="utf-8")
    pine.remove_stale_sockets()

    cmd = [
        "pcsx2-qt",
        "-batch",
        "-nogui",
        "-fastboot",
        "-gamecfg",
        str(cfg_path),
        "-elf",
        str(elf_path),
        "-logfile",
        str(log_path),
    ]
    with open(out_path, "wb") as output:
        proc = subprocess.Popen(
            cmd,
            stdout=output,
            stderr=subprocess.STDOUT,
            stdin=subprocess.DEVNULL,
            start_new_session=True,
        )

    error = None
    try:
        client = pine.PineClient()
        try:
            wait_for_done(client, proc, done_addr)
        finally:
            client.close()
    except (pine.PineError, OSError) as exc:
        error = str(exc)
    finally:
        stop_process(proc)

    failures = []
    result_text = ""
    if error:
        failures.append(error)
    try:
        raw = ps2img.read_image_file(usb_path, "/D2R/RESULT.TXT")
        result_text = raw.decode("utf-8", errors="replace")
    except FileNotFoundError:
        failures.append("D2R/RESULT.TXT was not found in the USB image")
    except Exception as exc:  # noqa: BLE001 - report any image read failure
        failures.append(f"cannot read D2R/RESULT.TXT: {exc}")

    if result_text:
        events, lines = parse_result(result_text)
        failures.extend(spec["check"](events, lines))
    return not failures, failures, result_text, scenario_dir


def preflight():
    if not (os.environ.get("WAYLAND_DISPLAY") or os.environ.get("DISPLAY")):
        print(
            "no graphical session: set WAYLAND_DISPLAY or DISPLAY before "
            "running the e2e test",
            file=sys.stderr,
        )
        return False
    if not os.environ.get("XDG_RUNTIME_DIR"):
        runtime = Path(f"/run/user/{os.getuid()}")
        if runtime.is_dir():
            os.environ["XDG_RUNTIME_DIR"] = str(runtime)
        elif os.environ.get("WAYLAND_DISPLAY"):
            print(
                "XDG_RUNTIME_DIR is not set and /run/user/<uid> is missing",
                file=sys.stderr,
            )
            return False
    if shutil.which("pcsx2-qt") is None:
        print("pcsx2-qt was not found on PATH", file=sys.stderr)
        return False
    try:
        import pyfatfs  # noqa: F401
    except ImportError:
        print(
            "pyfatfs is not installed. Create the venv and install requirements-dev.txt:\n"
            "  python3 -m venv .venv && .venv/bin/pip install -r requirements-dev.txt",
            file=sys.stderr,
        )
        return False
    return True


def main(argv):
    names = list(argv) if argv else list(DEFAULT_SCENARIOS)
    unknown = [name for name in names if name not in SCENARIOS]
    if unknown:
        available = ", ".join(SCENARIOS)
        print(
            f"unknown scenario(s): {', '.join(unknown)} (available: {available})",
            file=sys.stderr,
        )
        return 2
    if not ELF_PATH.is_file():
        print(f"{ELF_PATH} not found; run `make` first", file=sys.stderr)
        return 1
    if not preflight():
        return 1
    try:
        done_addr = pine.find_symbol(ELF_PATH, "g_test_done")
    except (pine.PineError, LookupError, FileNotFoundError) as exc:
        print(f"cannot resolve g_test_done: {exc}", file=sys.stderr)
        return 1

    all_ok = True
    for name in names:
        print(f"[e2e] scenario {name}", flush=True)
        try:
            ok, failures, result_text, scenario_dir = run_scenario(
                name, SCENARIOS[name], ELF_PATH, done_addr
            )
        except (ps2img.ImageError, ConvertError, OSError, ValueError) as exc:
            print(f"FAIL {name}")
            print(f"  - {exc}")
            print(f"  artifacts: {E2E_DIR / name}")
            all_ok = False
            continue
        if ok:
            print(f"PASS {name}")
        else:
            all_ok = False
            print(f"FAIL {name}")
            for failure in failures:
                print(f"  - {failure}")
            print(f"  artifacts: {scenario_dir}")
        if result_text:
            print(f"RESULT.TXT ({scenario_dir / 'usb.img'}):")
            for line in result_text.splitlines():
                print(f"  {line}")
        else:
            print("RESULT.TXT is empty or missing")
    return 0 if all_ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
