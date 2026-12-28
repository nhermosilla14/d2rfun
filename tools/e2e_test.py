#!/usr/bin/env python3
"""Run PCSX2 end-to-end scenarios against d2r.elf."""

import os
import shutil
import signal
import subprocess
import sys
import time
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[1]
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from tools import pine, ps2img  # noqa: E402

ELF_PATH = REPO_ROOT / "d2r.elf"
E2E_DIR = REPO_ROOT / "build" / "e2e"
PINE_TIMEOUT = 20.0
DONE_TIMEOUT = 120.0
POLL_INTERVAL = 0.1
STOP_TIMEOUT = 5.0

REQUIRED_BOOT_MODULES = (
    "sbv",
    "iomanX",
    "fileXio",
    "fileXioInit",
    "usbd",
    "bdm",
    "bdmfs_fatfs",
    "usbmass_bd",
    "SIO2MAN",
    "PADMAN",
    "LIBSD",
    "audsrv",
)


def make_gamecfg(image_path):
    return (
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


def parse_result(text):
    """Parse space-separated ``key=value`` tokens into a dict plus raw lines."""
    events = {}
    lines = [line.strip() for line in text.splitlines() if line.strip()]
    for line in lines:
        for token in line.split():
            key, sep, value = token.partition("=")
            if sep and key:
                events[key] = value
    return events, lines


def prepare_boot(_scenario_dir):
    return {"D2R/TEST.TXT": b"boot\n"}


def check_boot(events, _lines):
    failures = []
    if events.get("screen") != "boot":
        failures.append(f"expected screen=boot, got {events.get('screen')!r}")
    if events.get("boot") != "ok":
        failures.append(f"expected boot=ok, got {events.get('boot')!r}")
    if events.get("usb") != "mounted":
        failures.append(f"expected usb=mounted, got {events.get('usb')!r}")
    modules = {key: value for key, value in events.items() if key.startswith("mod_")}
    for name in REQUIRED_BOOT_MODULES:
        key = f"mod_{name}"
        if modules.get(key) != "ok":
            failures.append(f"{key}: expected ok, got {modules.get(key)!r}")
    for key, value in sorted(modules.items()):
        if value != "ok":
            failures.append(f"{key}: expected ok, got {value!r}")
    return failures


SCENARIOS = {
    "boot": {"prepare": prepare_boot, "check": check_boot},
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
    names = argv or ["boot"]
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
        except (ps2img.ImageError, OSError, ValueError) as exc:
            print(f"FAIL {name}")
            print(f"  - {exc}")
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
