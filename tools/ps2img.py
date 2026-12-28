"""Build and inspect FAT32 disk images used as the PCSX2 USB mass-storage drive."""

import posixpath
import re
import shutil
import struct
import subprocess
import tempfile
from pathlib import Path

SECTOR_SIZE = 512
MBR_PARTITION_OFFSET = 446
MBR_SIGNATURE_OFFSET = 510
PARTITION_START_LBA = 2048
PARTITION_START_OFFSET = PARTITION_START_LBA * SECTOR_SIZE
PARTITION_TYPE_FAT32_LBA = 0x0C
LABEL_RE = re.compile(r"^[A-Z0-9_-]{1,11}$")


class ImageError(Exception):
    """Raised when a USB disk image cannot be built or read."""


def _import_pyfatfs():
    try:
        from pyfatfs.PyFatFS import PyFatFS
    except ImportError as exc:
        raise ImportError(
            "pyfatfs is required for FAT image tooling; "
            "install requirements-dev.txt in the project venv"
        ) from exc
    return PyFatFS


def _normalize_fat_path(path):
    normalized = posixpath.normpath("/" + str(path).replace("\\", "/").lstrip("/"))
    if normalized == "/" or normalized.startswith("/.."):
        raise ValueError(f"invalid FAT path: {path!r}")
    return normalized


def _build_mbr(partition_sectors):
    mbr = bytearray(SECTOR_SIZE)
    entry = bytearray(16)
    entry[0] = 0x00
    entry[1:4] = b"\xfe\xff\xff"  # CHS fields are unused; LBA fields below are authoritative.
    entry[4] = PARTITION_TYPE_FAT32_LBA
    entry[5:8] = b"\xfe\xff\xff"
    struct.pack_into("<II", entry, 8, PARTITION_START_LBA, partition_sectors)
    mbr[MBR_PARTITION_OFFSET:MBR_PARTITION_OFFSET + len(entry)] = entry
    mbr[MBR_SIGNATURE_OFFSET:MBR_SIGNATURE_OFFSET + 2] = b"\x55\xaa"
    return bytes(mbr)


def _populate_partition(part_path, files, size, label):
    if not LABEL_RE.match(label):
        raise ValueError("label must be 1-11 characters of A-Z, 0-9, '_' or '-'")
    with open(part_path, "wb") as handle:
        handle.truncate(size)
    try:
        result = subprocess.run(
            ["mkfs.vfat", "-F", "32", "-n", label, str(part_path)],
            capture_output=True,
            text=True,
        )
    except FileNotFoundError as exc:
        raise ImageError("mkfs.vfat not found; install dosfstools") from exc
    if result.returncode != 0:
        detail = (result.stderr or result.stdout).strip()
        raise ImageError(f"mkfs.vfat failed for {part_path}: {detail}")
    PyFatFS = _import_pyfatfs()
    fat = PyFatFS(str(part_path), preserve_case=True)
    try:
        for name in sorted(files):
            fat_path = _normalize_fat_path(name)
            parent = posixpath.dirname(fat_path)
            if parent != "/":
                fat.makedirs(parent, recreate=True)
            with fat.open(fat_path, "wb") as handle:
                handle.write(files[name])
    finally:
        fat.close()


def make_usb_image(path, files, size_mib=64, label="D2RUSB"):
    """Create a disk image with an MBR and one FAT32 partition holding ``files``.

    ``files`` maps POSIX relative paths (e.g. ``"D2R/TEST.TXT"``) to bytes.
    The partition starts at 1 MiB and fills the rest of the image.
    """
    if size_mib <= 1:
        raise ValueError("size_mib must be greater than 1")
    partition_size = (size_mib - 1) * 1024 * 1024
    if partition_size % SECTOR_SIZE:
        raise ValueError("partition size must be a multiple of the sector size")
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="d2r-img-") as tmp:
        part_path = Path(tmp) / "part.img"
        _populate_partition(part_path, files, partition_size, label.upper())
        with open(path, "wb") as out:
            out.write(_build_mbr(partition_size // SECTOR_SIZE))
            out.write(bytes(PARTITION_START_OFFSET - SECTOR_SIZE))
            with open(part_path, "rb") as part:
                shutil.copyfileobj(part, out)


def partition_region(image_path):
    """Return ``(offset, length)`` of the first MBR partition in a disk image."""
    with open(image_path, "rb") as handle:
        mbr = handle.read(SECTOR_SIZE)
    if len(mbr) < SECTOR_SIZE:
        raise ImageError(f"{image_path} is too small to contain an MBR")
    if mbr[MBR_SIGNATURE_OFFSET:MBR_SIGNATURE_OFFSET + 2] != b"\x55\xaa":
        raise ImageError(f"{image_path} has no MBR boot signature")
    start_lba, sectors = struct.unpack_from("<II", mbr, MBR_PARTITION_OFFSET + 8)
    if start_lba == 0 or sectors == 0:
        raise ImageError(f"{image_path} has no partition entry")
    return start_lba * SECTOR_SIZE, sectors * SECTOR_SIZE


def extract_partition(image_path):
    """Return the FAT partition bytes from a disk image."""
    offset, length = partition_region(image_path)
    with open(image_path, "rb") as handle:
        handle.seek(offset)
        data = handle.read(length)
    if len(data) != length:
        raise ImageError(f"{image_path} is truncated")
    return data


def read_image_file(image_path, fat_path):
    """Read a file from the FAT partition of a disk image."""
    offset, length = partition_region(image_path)
    normalized = _normalize_fat_path(fat_path)
    PyFatFS = _import_pyfatfs()
    with tempfile.TemporaryDirectory(prefix="d2r-img-") as tmp:
        part_path = Path(tmp) / "part.img"
        with open(image_path, "rb") as src, open(part_path, "wb") as dst:
            src.seek(offset)
            remaining = length
            while remaining > 0:
                chunk = src.read(min(1024 * 1024, remaining))
                if not chunk:
                    raise ImageError(f"{image_path} is truncated")
                dst.write(chunk)
                remaining -= len(chunk)
        fat = PyFatFS(str(part_path), preserve_case=True)
        try:
            if not fat.exists(normalized):
                raise FileNotFoundError(fat_path)
            with fat.open(normalized, "rb") as handle:
                return handle.read()
        finally:
            fat.close()
