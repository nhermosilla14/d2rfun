"""Minimal PINE client for reading EE memory from a running PCSX2 instance."""

import os
import shutil
import socket
import struct
import subprocess
import time
from pathlib import Path

OPCODE_MSG_READ32 = 0x02
NM_TOOL = "mips64r5900el-ps2-elf-nm"
MAX_REPLY_SIZE = 1 << 20


class PineError(Exception):
    """Raised when PINE communication fails."""


def socket_candidates():
    """Return the PINE Unix socket paths to try, in order."""
    paths = []
    runtime_dir = os.environ.get("XDG_RUNTIME_DIR")
    if runtime_dir:
        paths.append(Path(runtime_dir) / "pcsx2.sock")
    paths.append(Path(f"/run/user/{os.getuid()}") / "pcsx2.sock")
    paths.append(Path("/tmp/pcsx2.sock"))
    unique = []
    for path in paths:
        if path not in unique:
            unique.append(path)
    return unique


def remove_stale_sockets():
    """Unlink PINE sockets that no process is listening on; return removed paths."""
    removed = []
    for path in socket_candidates():
        if not path.exists():
            continue
        sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        sock.settimeout(0.5)
        try:
            sock.connect(str(path))
        except OSError:
            try:
                path.unlink()
                removed.append(str(path))
            except OSError:
                pass
        finally:
            sock.close()
    return removed


class PineClient:
    """Read memory from PCSX2 over the PINE Unix socket."""

    def __init__(self, path=None, timeout=5.0):
        self._path = Path(path) if path else None
        self._timeout = timeout
        self._sock = None

    def connect(self, retry_timeout=20.0, interval=0.2):
        """Connect, retrying until ``retry_timeout`` seconds have elapsed."""
        deadline = time.monotonic() + retry_timeout
        candidates = [self._path] if self._path else socket_candidates()
        last_error = "socket does not exist"
        while True:
            for path in candidates:
                if not path.exists():
                    last_error = f"{path}: socket does not exist"
                    continue
                sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                sock.settimeout(self._timeout)
                try:
                    sock.connect(str(path))
                except OSError as exc:
                    sock.close()
                    last_error = f"{path}: {exc}"
                    continue
                self._sock = sock
                return
            if time.monotonic() >= deadline:
                tried = ", ".join(str(p) for p in candidates)
                raise PineError(
                    f"could not connect to PINE within {retry_timeout:.1f}s "
                    f"(tried {tried}; last error: {last_error})"
                )
            time.sleep(interval)

    def _read_exact(self, count):
        data = bytearray()
        while len(data) < count:
            chunk = self._sock.recv(count - len(data))
            if not chunk:
                raise PineError("PINE socket closed unexpectedly")
            data.extend(chunk)
        return bytes(data)

    def _request(self, payload):
        if self._sock is None:
            raise PineError("not connected")
        self._sock.sendall(struct.pack("<I", len(payload) + 4) + payload)
        (size,) = struct.unpack("<I", self._read_exact(4))
        if size < 5 or size > MAX_REPLY_SIZE:
            raise PineError(f"invalid PINE reply size: {size}")
        body = self._read_exact(size - 4)
        status = body[0]
        if status != 0:
            raise PineError(f"PINE request failed with status {status:#x}")
        return body[1:]

    def read32(self, address):
        """Read a 32-bit little-endian word at an EE RAM address."""
        reply = self._request(bytes([OPCODE_MSG_READ32]) + struct.pack("<I", address))
        if len(reply) != 4:
            raise PineError(f"unexpected read32 reply length: {len(reply)}")
        return struct.unpack("<I", reply)[0]

    def read(self, address, length):
        """Read ``length`` bytes starting at an EE RAM address."""
        if length < 0:
            raise ValueError("length must not be negative")
        if length == 0:
            return b""
        start = address & ~3
        end = (address + length + 3) & ~3
        raw = bytearray()
        for offset in range(0, end - start, 4):
            raw.extend(struct.pack("<I", self.read32(start + offset)))
        skip = address - start
        return bytes(raw[skip:skip + length])

    def close(self):
        if self._sock is not None:
            self._sock.close()
            self._sock = None

    def __enter__(self):
        return self

    def __exit__(self, exc_type, exc, tb):
        self.close()


def find_symbol(elf_path, name):
    """Return the address of symbol ``name`` in an EE ELF using ps2dev's nm."""
    elf_path = Path(elf_path)
    if not elf_path.is_file():
        raise FileNotFoundError(f"ELF not found: {elf_path}")
    nm = shutil.which(NM_TOOL)
    if nm is None:
        raise PineError(
            f"{NM_TOOL} not found on PATH; add the ps2dev bin directory to PATH"
        )
    result = subprocess.run([nm, str(elf_path)], capture_output=True, text=True)
    if result.returncode != 0:
        raise PineError(f"{NM_TOOL} failed on {elf_path}: {result.stderr.strip()}")
    for line in result.stdout.splitlines():
        parts = line.split()
        if len(parts) >= 3 and parts[2] == name:
            try:
                return int(parts[0], 16)
            except ValueError:
                continue
    raise LookupError(f"symbol {name!r} not found in {elf_path}")
