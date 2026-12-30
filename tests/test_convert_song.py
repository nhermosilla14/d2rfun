import math
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
import wave
from array import array
from pathlib import Path
from unittest import mock

from tools.convert_song import ConvertError, convert_song, sanitize_name

REPO_ROOT = Path(__file__).resolve().parents[1]
CONVERTER = REPO_ROOT / "tools" / "convert_song.py"


def write_wav(path, *, rate=48000, channels=2, frames=4800, freq=440.0):
    samples = array("h")
    for index in range(frames):
        value = int(0.25 * 32767 * math.sin(2 * math.pi * freq * index / rate))
        for _ in range(channels):
            samples.append(value)
    if sys.byteorder != "little":
        samples.byteswap()
    with wave.open(str(path), "wb") as wav:
        wav.setnchannels(channels)
        wav.setsampwidth(2)
        wav.setframerate(rate)
        wav.writeframes(samples.tobytes())


def make_sm_bytes(music="audio.wav", music_tag=b"#MUSIC"):
    parts = [
        b"// generated test simfile\r\n",
        b"#TITLE:Song Title;\r\n",
        b"#ARTIST:Artist Name;\r\n",
        b"#OFFSET:-0.050;\r\n",
        b"#BPMS:0.000=120.000;\r\n",
        b"#STOPS:;\r\n",
        music_tag + b":" + music.encode("utf-8") + b";\r\n",
        b"#NOTES:\r\n",
        b"     dance-single:\r\n",
        b"     :\r\n",
        b"0000\r\n",
        b";\r\n",
    ]
    return b"".join(parts)


def make_ssc_bytes(
    music="audio.wav", music_tag=b"#MUSIC", chart_music=b"chart_audio.wav"
):
    parts = [
        b"// generated test simfile\r\n",
        b"#VERSION:0.83;\r\n",
        b"#TITLE:Song Title;\r\n",
        b"#ARTIST:Artist Name;\r\n",
        b"#OFFSET:-0.050;\r\n",
        b"#BPMS:0.000=120.000;\r\n",
        b"#STOPS:;\r\n",
        b"#DELAYS:1.000=0.500;\r\n",
        music_tag + b":" + music.encode("utf-8") + b";\r\n",
        b"#NOTEDATA:;\r\n",
        b"#CHARTNAME:First Chart;\r\n",
        b"#STEPSTYPE:dance-single;\r\n",
        b"#DIFFICULTY:Easy;\r\n",
        b"#METER:2;\r\n",
        b"#MUSIC:" + chart_music + b";\r\n",
        b"#NOTES:\r\n",
        b"0000\r\n",
        b";\r\n",
        b"#NOTEDATA:;\r\n",
        b"#STEPSTYPE:dance-single;\r\n",
        b"#DIFFICULTY:Hard;\r\n",
        b"#METER:8;\r\n",
        b"#NOTES:\r\n",
        b"1000\r\n",
        b";\r\n",
    ]
    return b"".join(parts)


def snapshot(directory):
    return {
        str(path.relative_to(directory)): path.read_bytes()
        for path in sorted(directory.rglob("*"))
        if path.is_file()
    }


def work_dirs(root):
    if not root.exists():
        return []
    return [
        path
        for path in root.rglob("*")
        if path.is_dir() and (path.name.endswith(".tmp") or path.name.endswith(".old"))
    ]


class ConvertSongTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.usb_root = self.root / "usb"
        self.song_dir = self.root / "song"
        self.song_dir.mkdir()

    def make_basic_song(self, directory=None, sm_name="MySong.sm"):
        directory = directory or self.song_dir
        directory.mkdir(parents=True, exist_ok=True)
        (directory / sm_name).write_bytes(make_sm_bytes("audio.wav"))
        write_wav(directory / "audio.wav")
        return directory

    def run_cli(self, *args, env=None):
        command = [sys.executable, str(CONVERTER)]
        command.extend(str(arg) for arg in args)
        return subprocess.run(command, capture_output=True, text=True, env=env)

    def assert_cli_error(self, result, needle=None):
        self.assertEqual(result.returncode, 1, result.stderr)
        lines = result.stderr.splitlines()
        self.assertEqual(len(lines), 1, result.stderr)
        self.assertTrue(lines[0].strip())
        if needle is not None:
            self.assertIn(needle.lower(), lines[0].lower())
        self.assertEqual(work_dirs(self.usb_root), [])

    def test_wav_only_conversion_without_ffmpeg(self):
        source_sm = self.song_dir / "MySong.sm"
        source_bytes = make_sm_bytes("audio.wav")
        source_sm.write_bytes(source_bytes)
        source_audio = self.song_dir / "audio.wav"
        write_wav(source_audio)
        before = snapshot(self.song_dir)

        empty_bin = self.root / "no-ffmpeg"
        empty_bin.mkdir()
        with mock.patch.dict(os.environ, {"PATH": str(empty_bin)}):
            output = convert_song(self.song_dir, self.usb_root)

        expected = self.usb_root / "D2R" / "SONGS" / "Custom" / "song"
        self.assertEqual(output, expected)
        self.assertEqual(
            sorted(path.name for path in output.iterdir()),
            ["MySong.sm", "MySong.wav"],
        )

        output_wav = output / "MySong.wav"
        self.assertEqual(output_wav.read_bytes(), source_audio.read_bytes())
        with wave.open(str(output_wav), "rb") as wav:
            self.assertEqual(wav.getcomptype(), "NONE")
            self.assertEqual(wav.getnchannels(), 2)
            self.assertEqual(wav.getsampwidth(), 2)
            self.assertEqual(wav.getframerate(), 48000)
            self.assertGreater(wav.getnframes(), 0)

        output_sm = (output / "MySong.sm").read_bytes()
        expected_sm = source_bytes.replace(
            b"#MUSIC:audio.wav;", b"#MUSIC:MySong.wav;"
        )
        self.assertEqual(output_sm, expected_sm)
        for tag in (
            b"#TITLE:Song Title;",
            b"#ARTIST:Artist Name;",
            b"#OFFSET:-0.050;",
            b"#BPMS:0.000=120.000;",
            b"#STOPS:;",
            b"#NOTES:\r\n",
        ):
            self.assertIn(tag, output_sm)

        self.assertEqual(snapshot(self.song_dir), before)
        self.assertEqual(work_dirs(self.usb_root), [])

    def test_cli_with_pack_and_name_sanitization(self):
        self.make_basic_song()
        result = self.run_cli(
            self.song_dir,
            "--out",
            self.usb_root,
            "--pack",
            "  My Pack!! 2024  ",
            "--name",
            "Weird: Name",
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        output = self.usb_root / "D2R" / "SONGS" / "My_Pack_2024" / "Weird_Name"
        self.assertTrue(output.is_dir())
        self.assertEqual(
            sorted(path.name for path in output.iterdir()),
            ["MySong.sm", "MySong.wav"],
        )
        self.assertIn(b"#MUSIC:MySong.wav;", (output / "MySong.sm").read_bytes())

    def test_sanitize_name_rules(self):
        self.assertEqual(sanitize_name("  My Pack!! 2024  ", "pack"), "My_Pack_2024")
        self.assertEqual(sanitize_name("MiXeD-Case_1", "pack"), "MiXeD-Case_1")
        self.assertEqual(sanitize_name("???", "pack"), "pack")
        self.assertEqual(sanitize_name("", "song"), "song")
        self.assertEqual(sanitize_name("   ", "song"), "song")
        self.assertEqual(sanitize_name("A" * 80, "song"), "A" * 64)

    def test_empty_fallbacks_case_cap_and_weird_source_folder(self):
        weird_dir = self.make_basic_song(self.root / "!!!")

        default_out = convert_song(weird_dir, self.root / "usb-default")
        self.assertEqual(
            default_out,
            self.root / "usb-default" / "D2R" / "SONGS" / "Custom" / "song",
        )

        fallback_out = convert_song(
            weird_dir,
            self.root / "usb-fallback",
            pack="???",
            name="???",
        )
        self.assertEqual(
            fallback_out,
            self.root / "usb-fallback" / "D2R" / "SONGS" / "pack" / "song",
        )

        case_out = convert_song(
            weird_dir,
            self.root / "usb-case",
            pack="MiXeD",
            name="SoNg",
        )
        self.assertEqual(case_out.parent.name, "MiXeD")
        self.assertEqual(case_out.name, "SoNg")

        long_out = convert_song(
            weird_dir,
            self.root / "usb-long",
            pack="P" * 80,
            name="S" * 80,
        )
        self.assertEqual(long_out.parent.name, "P" * 64)
        self.assertEqual(long_out.name, "S" * 64)

    def test_music_tag_and_sm_extension_are_case_insensitive(self):
        source_sm = self.song_dir / "MySong.SM"
        source_bytes = make_sm_bytes("audio.wav", music_tag=b"#music")
        source_sm.write_bytes(source_bytes)
        write_wav(self.song_dir / "audio.wav")

        output = convert_song(self.song_dir, self.usb_root)
        self.assertEqual(
            sorted(path.name for path in output.iterdir()),
            ["MySong.sm", "MySong.wav"],
        )
        expected_sm = source_bytes.replace(
            b"#music:audio.wav;", b"#music:MySong.wav;"
        )
        self.assertEqual((output / "MySong.sm").read_bytes(), expected_sm)

    def test_rerun_overwrites_and_is_idempotent(self):
        self.make_basic_song()
        output = convert_song(self.song_dir, self.usb_root)
        (output / "stale.txt").write_text("old")

        changed_sm = make_sm_bytes("audio.wav").replace(
            b"#TITLE:Song Title;", b"#TITLE:Changed Title;"
        )
        (self.song_dir / "MySong.sm").write_bytes(changed_sm)

        second_output = convert_song(self.song_dir, self.usb_root)
        self.assertEqual(second_output, output)
        self.assertFalse((output / "stale.txt").exists())
        self.assertEqual(
            sorted(path.name for path in output.iterdir()),
            ["MySong.sm", "MySong.wav"],
        )
        self.assertIn(b"#TITLE:Changed Title;", (output / "MySong.sm").read_bytes())

        first_rerun = snapshot(output)
        convert_song(self.song_dir, self.usb_root)
        self.assertEqual(snapshot(output), first_rerun)
        self.assertEqual(work_dirs(self.usb_root), [])

    def test_failed_conversion_keeps_existing_output_and_cleans_temp(self):
        if os.name != "posix":
            self.skipTest("fake ffmpeg executable requires a POSIX host")

        self.make_basic_song()
        output = convert_song(self.song_dir, self.usb_root)
        previous = snapshot(output)

        write_wav(self.song_dir / "audio.wav", rate=22050, channels=1)
        fake_bin = self.root / "fake-bin"
        fake_bin.mkdir()
        fake_ffmpeg = fake_bin / "ffmpeg"
        fake_ffmpeg.write_text(
            f"#!{sys.executable}\n"
            "import sys\n"
            "with open(sys.argv[-1], 'wb') as handle:\n"
            "    handle.write(b'not a wav file')\n"
        )
        fake_ffmpeg.chmod(0o755)

        with mock.patch.dict(os.environ, {"PATH": str(fake_bin)}):
            with self.assertRaises(ConvertError):
                convert_song(self.song_dir, self.usb_root)

        self.assertEqual(snapshot(output), previous)
        self.assertEqual(work_dirs(self.usb_root), [])

    def test_ssc_conversion_with_wav_copy_without_ffmpeg(self):
        source_ssc = self.song_dir / "MySong.ssc"
        source_bytes = make_ssc_bytes("audio.wav")
        source_ssc.write_bytes(source_bytes)
        source_audio = self.song_dir / "audio.wav"
        write_wav(source_audio)
        before = snapshot(self.song_dir)

        empty_bin = self.root / "no-ffmpeg"
        empty_bin.mkdir()
        with mock.patch.dict(os.environ, {"PATH": str(empty_bin)}):
            output = convert_song(self.song_dir, self.usb_root)

        expected = self.usb_root / "D2R" / "SONGS" / "Custom" / "song"
        self.assertEqual(output, expected)
        self.assertEqual(
            sorted(path.name for path in output.iterdir()),
            ["MySong.ssc", "MySong.wav"],
        )
        self.assertEqual(
            (output / "MySong.wav").read_bytes(), source_audio.read_bytes()
        )
        output_ssc = (output / "MySong.ssc").read_bytes()
        expected_ssc = source_bytes.replace(
            b"#MUSIC:audio.wav;", b"#MUSIC:MySong.wav;"
        )
        self.assertEqual(output_ssc, expected_ssc)
        for tag in (
            b"#VERSION:0.83;",
            b"#TITLE:Song Title;",
            b"#ARTIST:Artist Name;",
            b"#DELAYS:1.000=0.500;",
            b"#MUSIC:chart_audio.wav;",
            b"#NOTEDATA:;\r\n",
            b"#STEPSTYPE:dance-single;",
            b"#NOTES:\r\n",
        ):
            self.assertIn(tag, output_ssc)
        self.assertEqual(snapshot(self.song_dir), before)
        self.assertEqual(work_dirs(self.usb_root), [])

    def test_ssc_extension_and_music_tag_are_case_insensitive(self):
        source_ssc = self.song_dir / "MySong.SSC"
        source_bytes = make_ssc_bytes("audio.wav", music_tag=b"#music")
        source_ssc.write_bytes(source_bytes)
        write_wav(self.song_dir / "audio.wav")

        output = convert_song(self.song_dir, self.usb_root)
        self.assertEqual(
            sorted(path.name for path in output.iterdir()),
            ["MySong.ssc", "MySong.wav"],
        )
        expected_ssc = source_bytes.replace(
            b"#music:audio.wav;", b"#music:MySong.wav;"
        )
        self.assertEqual((output / "MySong.ssc").read_bytes(), expected_ssc)

    def test_ssc_preferred_over_sm_even_with_multiple_sm(self):
        (self.song_dir / "Other.sm").write_bytes(make_sm_bytes("audio.wav"))
        (self.song_dir / "Second.sm").write_bytes(make_sm_bytes("audio.wav"))
        (self.song_dir / "MySong.ssc").write_bytes(make_ssc_bytes("audio.wav"))
        write_wav(self.song_dir / "audio.wav")

        output = convert_song(self.song_dir, self.usb_root)
        self.assertEqual(
            sorted(path.name for path in output.iterdir()),
            ["MySong.ssc", "MySong.wav"],
        )
        self.assertIn(
            b"#MUSIC:MySong.wav;", (output / "MySong.ssc").read_bytes()
        )

    @unittest.skipUnless(shutil.which("ffmpeg"), "ffmpeg not available; skipping")
    def test_ssc_nonconforming_wav_converted_with_ffmpeg(self):
        ssc_bytes = make_ssc_bytes("audio.wav")
        (self.song_dir / "MySong.ssc").write_bytes(ssc_bytes)
        write_wav(self.song_dir / "audio.wav", rate=22050, channels=1, frames=2205)
        before = snapshot(self.song_dir)

        output = convert_song(self.song_dir, self.usb_root)

        self.assertEqual(
            sorted(path.name for path in output.iterdir()),
            ["MySong.ssc", "MySong.wav"],
        )
        with wave.open(str(output / "MySong.wav"), "rb") as wav:
            self.assertEqual(wav.getcomptype(), "NONE")
            self.assertEqual(wav.getnchannels(), 2)
            self.assertEqual(wav.getsampwidth(), 2)
            self.assertEqual(wav.getframerate(), 48000)
            self.assertGreater(wav.getnframes(), 0)
        expected_ssc = ssc_bytes.replace(
            b"#MUSIC:audio.wav;", b"#MUSIC:MySong.wav;"
        )
        self.assertEqual((output / "MySong.ssc").read_bytes(), expected_ssc)
        self.assertEqual(snapshot(self.song_dir), before)
        self.assertEqual(work_dirs(self.usb_root), [])

    def test_error_no_sm_or_ssc_file(self):
        write_wav(self.song_dir / "audio.wav")
        result = self.run_cli(self.song_dir, "--out", self.usb_root)
        self.assert_cli_error(result, "no .sm or .ssc file found")
        self.assertFalse((self.usb_root / "D2R").exists())

    def test_error_two_sm_files(self):
        write_wav(self.song_dir / "audio.wav")
        (self.song_dir / "a.sm").write_bytes(make_sm_bytes("audio.wav"))
        (self.song_dir / "b.SM").write_bytes(make_sm_bytes("audio.wav"))
        result = self.run_cli(self.song_dir, "--out", self.usb_root)
        self.assert_cli_error(result, "more than one .sm")
        self.assertFalse((self.usb_root / "D2R").exists())

    def test_error_two_ssc_files(self):
        write_wav(self.song_dir / "audio.wav")
        (self.song_dir / "a.ssc").write_bytes(make_ssc_bytes("audio.wav"))
        (self.song_dir / "b.SSC").write_bytes(make_ssc_bytes("audio.wav"))
        (self.song_dir / "c.sm").write_bytes(make_sm_bytes("audio.wav"))
        result = self.run_cli(self.song_dir, "--out", self.usb_root)
        self.assert_cli_error(result, "more than one .ssc")
        self.assertFalse((self.usb_root / "D2R").exists())

    def test_error_ssc_missing_global_music_tag(self):
        content = make_ssc_bytes("audio.wav").replace(
            b"#MUSIC:audio.wav;\r\n", b""
        )
        (self.song_dir / "MySong.ssc").write_bytes(content)
        write_wav(self.song_dir / "audio.wav")
        result = self.run_cli(self.song_dir, "--out", self.usb_root)
        self.assert_cli_error(result, "#music")
        self.assertFalse((self.usb_root / "D2R").exists())

    def test_error_missing_music_tag(self):
        content = make_sm_bytes("audio.wav").replace(
            b"#MUSIC:audio.wav;\r\n", b""
        )
        (self.song_dir / "MySong.sm").write_bytes(content)
        write_wav(self.song_dir / "audio.wav")
        result = self.run_cli(self.song_dir, "--out", self.usb_root)
        self.assert_cli_error(result, "#music")
        self.assertFalse((self.usb_root / "D2R").exists())

    def test_error_missing_audio_file(self):
        (self.song_dir / "MySong.sm").write_bytes(make_sm_bytes("missing.ogg"))
        result = self.run_cli(self.song_dir, "--out", self.usb_root)
        self.assert_cli_error(result, "missing.ogg")
        self.assertFalse((self.usb_root / "D2R").exists())

    def test_error_invalid_audio_file(self):
        (self.song_dir / "MySong.sm").write_bytes(make_sm_bytes("audio.wav"))
        (self.song_dir / "audio.wav").write_bytes(b"")
        result = self.run_cli(self.song_dir, "--out", self.usb_root)
        self.assert_cli_error(result)
        self.assertFalse((self.usb_root / "D2R" / "SONGS" / "Custom" / "song").exists())

    def test_error_missing_ffmpeg_when_needed(self):
        (self.song_dir / "MySong.sm").write_bytes(make_sm_bytes("audio.wav"))
        write_wav(self.song_dir / "audio.wav", rate=22050, channels=1)
        empty_bin = self.root / "empty-bin"
        empty_bin.mkdir()
        env = os.environ.copy()
        env["PATH"] = str(empty_bin)

        result = self.run_cli(self.song_dir, "--out", self.usb_root, env=env)

        self.assert_cli_error(result, "ffmpeg")
        self.assertFalse((self.usb_root / "D2R").exists())

    def test_cli_usage_error_exits_2(self):
        result = self.run_cli(self.song_dir)
        self.assertEqual(result.returncode, 2)

    @unittest.skipUnless(shutil.which("ffmpeg"), "ffmpeg not available; skipping")
    def test_nonconforming_wav_converted_with_ffmpeg(self):
        sm_bytes = make_sm_bytes("audio.wav")
        (self.song_dir / "MySong.sm").write_bytes(sm_bytes)
        write_wav(self.song_dir / "audio.wav", rate=22050, channels=1, frames=2205)
        before = snapshot(self.song_dir)

        output = convert_song(self.song_dir, self.usb_root)

        with wave.open(str(output / "MySong.wav"), "rb") as wav:
            self.assertEqual(wav.getcomptype(), "NONE")
            self.assertEqual(wav.getnchannels(), 2)
            self.assertEqual(wav.getsampwidth(), 2)
            self.assertEqual(wav.getframerate(), 48000)
            self.assertGreater(wav.getnframes(), 0)
        expected_sm = sm_bytes.replace(
            b"#MUSIC:audio.wav;", b"#MUSIC:MySong.wav;"
        )
        self.assertEqual((output / "MySong.sm").read_bytes(), expected_sm)
        self.assertEqual(snapshot(self.song_dir), before)
        self.assertEqual(work_dirs(self.usb_root), [])

    @unittest.skipUnless(shutil.which("ffmpeg"), "ffmpeg not available; skipping")
    def test_ogg_and_mp3_converted_with_ffmpeg(self):
        result = subprocess.run(
            ["ffmpeg", "-hide_banner", "-encoders"],
            capture_output=True,
            text=True,
        )
        available = result.stdout + result.stderr
        formats = [
            ("ogg", "libvorbis", ["-c:a", "libvorbis", "-q:a", "4"]),
            ("mp3", "libmp3lame", ["-c:a", "libmp3lame", "-b:a", "128k"]),
        ]
        tested = 0
        for extension, encoder, codec_args in formats:
            if encoder not in available:
                continue
            with self.subTest(format=extension):
                case_dir = self.root / f"case-{extension}"
                case_dir.mkdir()
                write_wav(case_dir / "source.wav")
                audio = case_dir / f"audio.{extension}"
                subprocess.run(
                    [
                        "ffmpeg",
                        "-v",
                        "error",
                        "-y",
                        "-i",
                        str(case_dir / "source.wav"),
                        *codec_args,
                        str(audio),
                    ],
                    check=True,
                    capture_output=True,
                )
                sm_bytes = make_sm_bytes(f"audio.{extension}")
                (case_dir / "MySong.sm").write_bytes(sm_bytes)
                before = snapshot(case_dir)

                usb_root = self.root / f"usb-{extension}"
                output = convert_song(case_dir, usb_root)

                with wave.open(str(output / "MySong.wav"), "rb") as wav:
                    self.assertEqual(wav.getcomptype(), "NONE")
                    self.assertEqual(wav.getnchannels(), 2)
                    self.assertEqual(wav.getsampwidth(), 2)
                    self.assertEqual(wav.getframerate(), 48000)
                    self.assertGreater(wav.getnframes(), 0)
                self.assertIn(
                    b"#MUSIC:MySong.wav;", (output / "MySong.sm").read_bytes()
                )
                self.assertEqual(snapshot(case_dir), before)
                self.assertEqual(work_dirs(usb_root), [])
                tested += 1
        if tested == 0:
            self.skipTest("ffmpeg has no libvorbis or libmp3lame encoder")


if __name__ == "__main__":
    unittest.main()
