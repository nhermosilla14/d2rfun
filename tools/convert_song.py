#!/usr/bin/env python3
"""Convert a StepMania song folder into a PS2-ready D2R song folder."""

import argparse
import os
import re
import shutil
import struct
import subprocess
import sys
import wave
from pathlib import Path

PACK_DEFAULT = "Custom"
MAX_NAME_LENGTH = 64
MUSIC_TAG_RE = re.compile(rb"#MUSIC[ \t]*:([^;]*);", re.IGNORECASE)
NOTEDATA_TAG_RE = re.compile(rb"#[ \t]*NOTEDATA[ \t]*:", re.IGNORECASE)
INVALID_NAME_RE = re.compile(r"[^A-Za-z0-9_-]+")


class ConvertError(Exception):
    """Raised when a song cannot be converted."""


def sanitize_name(value, fallback):
    """Reduce a pack or song name to safe ASCII characters, capped at 64 chars."""
    sanitized = INVALID_NAME_RE.sub("_", value).strip("_")
    sanitized = sanitized[:MAX_NAME_LENGTH].strip("_")
    return sanitized or fallback


def _find_simfile(song_dir):
    try:
        files = [entry for entry in song_dir.iterdir() if entry.is_file()]
    except OSError as exc:
        raise ConvertError(f"cannot read song directory {song_dir}: {exc}") from exc

    ssc_files = sorted(
        entry for entry in files if entry.name.lower().endswith(".ssc")
    )
    sm_files = sorted(
        entry for entry in files if entry.name.lower().endswith(".sm")
    )

    if ssc_files:
        candidates = ssc_files
        extension = ".ssc"
    elif sm_files:
        candidates = sm_files
        extension = ".sm"
    else:
        raise ConvertError(f"no .sm or .ssc file found in {song_dir}")

    if len(candidates) > 1:
        names = ", ".join(entry.name for entry in candidates)
        raise ConvertError(
            f"more than one {extension} file found in {song_dir}: {names}"
        )
    return candidates[0], extension


def _read_simfile(sim_file, extension):
    try:
        sim_bytes = sim_file.read_bytes()
    except OSError as exc:
        raise ConvertError(f"cannot read {sim_file.name}: {exc}") from exc

    music_search = sim_bytes
    if extension == ".ssc":
        notedata = NOTEDATA_TAG_RE.search(sim_bytes)
        if notedata is not None:
            music_search = sim_bytes[: notedata.start()]
    match = MUSIC_TAG_RE.search(music_search)
    if match is None:
        raise ConvertError(f"no #MUSIC tag found in {sim_file.name}")
    return sim_bytes, match


def _riff_pcm_tag(path):
    """Return the WAVE format tag from a RIFF/WAVE file, or None if unreadable."""
    try:
        with path.open("rb") as handle:
            header = handle.read(12)
            if (
                len(header) != 12
                or header[0:4] != b"RIFF"
                or header[8:12] != b"WAVE"
            ):
                return None
            while True:
                chunk_header = handle.read(8)
                if len(chunk_header) < 8:
                    return None
                chunk_id, chunk_size = struct.unpack("<4sI", chunk_header)
                if chunk_id == b"fmt ":
                    fmt = handle.read(min(chunk_size, 2))
                    if len(fmt) < 2:
                        return None
                    return struct.unpack("<H", fmt)[0]
                handle.seek(chunk_size + (chunk_size & 1), os.SEEK_CUR)
    except OSError:
        return None


def _wav_is_ps2_ready(path):
    """True for non-empty PCM (tag 1), 16-bit, 48000 Hz, stereo WAV files."""
    if _riff_pcm_tag(path) != 1:
        return False
    try:
        with wave.open(str(path), "rb") as wav:
            return (
                wav.getcomptype() == "NONE"
                and wav.getnchannels() == 2
                and wav.getsampwidth() == 2
                and wav.getframerate() == 48000
                and wav.getnframes() > 0
            )
    except (wave.Error, OSError, EOFError, ValueError):
        return False


def _convert_with_ffmpeg(source, dest):
    command = [
        "ffmpeg",
        "-v",
        "error",
        "-y",
        "-i",
        str(source),
        "-vn",
        "-map_metadata",
        "-1",
        "-ac",
        "2",
        "-ar",
        "48000",
        "-c:a",
        "pcm_s16le",
        "-f",
        "wav",
        str(dest),
    ]
    try:
        result = subprocess.run(command, capture_output=True, text=True)
    except FileNotFoundError as exc:
        raise ConvertError(
            f"ffmpeg is required to convert {source.name} but was not found in PATH"
        ) from exc

    if result.returncode != 0:
        detail = " ".join((result.stderr or result.stdout or "").split())
        message = f"ffmpeg failed to convert {source.name}"
        if detail:
            message = f"{message}: {detail}"
        raise ConvertError(message)

    if not _wav_is_ps2_ready(dest):
        raise ConvertError(
            f"converted audio is not 16-bit 48000 Hz stereo PCM: {source.name}"
        )


def _remove_path(path):
    if path.is_symlink() or path.is_file():
        path.unlink()
    elif path.is_dir():
        shutil.rmtree(path)


def _remove_path_quietly(path):
    try:
        _remove_path(path)
    except OSError:
        pass


def _commit(temp_dir, final_dir, backup_dir):
    """Replace final_dir with temp_dir, restoring the old output on failure."""
    had_previous = final_dir.exists() or final_dir.is_symlink()
    if backup_dir.exists() or backup_dir.is_symlink():
        _remove_path(backup_dir)
    if had_previous:
        final_dir.rename(backup_dir)
    try:
        temp_dir.rename(final_dir)
    except BaseException:
        if had_previous and (backup_dir.exists() or backup_dir.is_symlink()):
            backup_dir.rename(final_dir)
        raise
    if had_previous:
        _remove_path_quietly(backup_dir)


def convert_song(song_dir, usb_root, pack=None, name=None):
    """Convert one StepMania song folder into <usb_root>/D2R/SONGS/<pack>/<song>/.

    Returns the output song directory. Raises ConvertError on any input or
    conversion error, leaving an existing output untouched.
    """
    song_dir = Path(song_dir)
    usb_root = Path(usb_root)

    if not song_dir.is_dir():
        raise ConvertError(f"song directory not found: {song_dir}")

    sim_file, extension = _find_simfile(song_dir)
    sim_bytes, music_match = _read_simfile(sim_file, extension)

    music_value = music_match.group(1).decode("utf-8", "surrogateescape").strip()
    if not music_value:
        raise ConvertError(f"#MUSIC tag is empty in {sim_file.name}")

    audio_path = song_dir / music_value.replace("\\", "/")
    if not audio_path.is_file():
        raise ConvertError(f"audio file not found: {audio_path}")

    stem = sim_file.name[: -len(extension)]
    if not stem:
        raise ConvertError(f"invalid {extension} file name: {sim_file.name}")
    wav_name = f"{stem}.wav"
    sim_name = f"{stem}{extension}"

    wav_ready = _wav_is_ps2_ready(audio_path)
    if not wav_ready and shutil.which("ffmpeg") is None:
        raise ConvertError(
            f"ffmpeg is required to convert {audio_path.name} "
            "but was not found in PATH"
        )

    if name is None:
        source_name = song_dir.name or song_dir.resolve().name
    else:
        source_name = name
    song = sanitize_name(source_name, "song")
    pack_name = sanitize_name(PACK_DEFAULT if pack is None else pack, "pack")

    new_sim = (
        sim_bytes[: music_match.start(1)]
        + os.fsencode(wav_name)
        + sim_bytes[music_match.end(1) :]
    )

    pack_dir = usb_root / "D2R" / "SONGS" / pack_name
    final_dir = pack_dir / song
    temp_dir = pack_dir / f".{song}.tmp"
    backup_dir = pack_dir / f".{song}.old"

    try:
        pack_dir.mkdir(parents=True, exist_ok=True)
    except OSError as exc:
        raise ConvertError(f"cannot create output directory {pack_dir}: {exc}") from exc

    try:
        _remove_path(temp_dir)
        temp_dir.mkdir()
        (temp_dir / sim_name).write_bytes(new_sim)
        if wav_ready:
            shutil.copyfile(audio_path, temp_dir / wav_name)
        else:
            _convert_with_ffmpeg(audio_path, temp_dir / wav_name)
        _commit(temp_dir, final_dir, backup_dir)
    except ConvertError:
        raise
    except Exception as exc:
        raise ConvertError(f"failed to convert {song_dir}: {exc}") from exc
    finally:
        _remove_path_quietly(temp_dir)

    return final_dir


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Convert a StepMania song folder into a D2R song folder."
    )
    parser.add_argument(
        "song_dir", help="StepMania song folder containing one .sm or .ssc file"
    )
    parser.add_argument(
        "--out", required=True, help="USB drive root; output goes under D2R/SONGS/"
    )
    parser.add_argument(
        "--pack", help=f"pack folder name (default: {PACK_DEFAULT})"
    )
    parser.add_argument(
        "--name", help="song folder name (default: source folder basename)"
    )
    args = parser.parse_args(argv)

    try:
        output_dir = convert_song(
            args.song_dir, args.out, pack=args.pack, name=args.name
        )
    except (ConvertError, OSError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1

    print(f"Converted song to {output_dir}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
