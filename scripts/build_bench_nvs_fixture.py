#!/usr/bin/env python3
"""Offline NVS fixture builder for a future isolated, blank spare board.

No serial, device, broker, flash, network or production configuration access.
Inputs are evidence bindings supplied by the operator, not verified hardware.
"""
from __future__ import annotations

import argparse
from datetime import datetime, timezone
from hashlib import sha256
from importlib.metadata import version
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest
from zoneinfo import ZoneInfo
import zlib

GENERATOR = "esp-idf-nvs-partition-gen"
GENERATOR_VERSION = "0.2.0"
PAGE = 4096
ERASED = b"\xff"
EARLIEST_UNIX = 1700000000
ROOT = Path(__file__).resolve().parents[1]


def commissioning_day(utc: str) -> int:
    if not re.fullmatch(r"\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}Z", utc):
        raise ValueError("expected UTC YYYY-MM-DDTHH:MM:SSZ")
    instant = datetime.fromisoformat(utc[:-1] + "+00:00")
    if instant.timestamp() < EARLIEST_UNIX or instant.year > 2103:
        raise ValueError("commissioning time outside reviewed range")
    local = instant.astimezone(ZoneInfo("Europe/Berlin"))
    return (local.year - 1900) * 366 + local.timetuple().tm_yday


def validate_size(size: int) -> None:
    if not 3 * PAGE <= size <= 1024 * 1024 or size % PAGE:
        raise ValueError("partition size must be page-aligned within reviewed bounds")


def csv_bytes(day: int) -> bytes:
    return (
        "key,type,encoding,value\n"
        "localwatering,namespace,,\n"
        f"blockedday,data,u32,{day}\n"
    ).encode("ascii")


def u32(data: bytes) -> int:
    return int.from_bytes(data, "little")


def verify_fixture(image: bytes, size: int, day: int) -> None:
    """Narrow independent check of a fresh unencrypted v2 image, not a flash reader."""
    validate_size(size)
    if len(image) != size or image[-PAGE:] != ERASED * PAGE:
        raise ValueError("wrong image size or missing erased spare page")
    records = []
    sequences = set()
    for offset in range(0, size, PAGE):
        page = image[offset:offset + PAGE]
        if page == ERASED * PAGE:
            continue
        if (u32(page[:4]) not in (0xfffffffe, 0xfffffffc)
                or page[8] != 0xfe
                or u32(page[28:32]) != zlib.crc32(page[4:28], 0xffffffff)):
            raise ValueError("unexpected page header")
        sequence = u32(page[4:8])
        if sequence in sequences:
            raise ValueError("duplicate page sequence")
        sequences.add(sequence)
        bitmap = page[32:64]
        if bitmap[-1] & 0xf0 != 0xf0:
            raise ValueError("unexpected bitmap padding")
        for index in range(126):
            state = (bitmap[index // 4] >> (2 * (index % 4))) & 3
            entry = page[64 + 32 * index:96 + 32 * index]
            if state == 3 and entry == ERASED * 32:
                continue
            if state != 2 or entry[2:4] != b"\x01\xff":
                raise ValueError("unexpected entry state or span")
            if u32(entry[4:8]) != zlib.crc32(entry[:4] + entry[8:], 0xffffffff):
                raise ValueError("entry CRC mismatch")
            key, separator, padding = entry[8:24].partition(b"\0")
            if not separator or any(b not in (0, 255) for b in padding):
                raise ValueError("invalid key")
            if entry[1] == 1 and entry[25:] == ERASED * 7:
                value = entry[24]
            elif entry[1] == 4 and entry[28:] == ERASED * 4:
                value = u32(entry[24:28])
            else:
                raise ValueError("unexpected data type or padding")
            records.append((entry[0], entry[1], key, value))
    if sorted(records) != [(0, 1, b"localwatering", 1), (1, 4, b"blockedday", day)]:
        raise ValueError("unexpected namespace or marker")


def build(output: Path, utc: str, size: int, source: str, table: str, board: str) -> dict:
    day = commissioning_day(utc)
    validate_size(size)
    if not re.fullmatch(r"[0-9a-f]{40}", source) or not re.fullmatch(r"[0-9a-f]{64}", table):
        raise ValueError("full source and partition-table digests required")
    if not re.fullmatch(r"bench-[a-z0-9-]{1,32}", board):
        raise ValueError("bench alias required")
    if version(GENERATOR) != GENERATOR_VERSION:
        raise ValueError("unexpected generator version")
    output = output.absolute()
    if ROOT == output.resolve() or ROOT in output.resolve().parents:
        raise ValueError("output must be outside the repository")
    # Exclusive fresh output directory; no replacement or cleanup of existing data.
    output.mkdir(mode=0o700, exist_ok=False)
    payload = csv_bytes(day)
    (output / "fixture.csv").write_bytes(payload)
    subprocess.run(
        [sys.executable, "-I", "-m", "esp_idf_nvs_partition_gen",
         "generate", "fixture.csv", "fixture.bin", str(size), "--version", "2"],
        cwd=output, check=True, timeout=60,
    )
    image = (output / "fixture.bin").read_bytes()
    verify_fixture(image, size, day)
    receipt = {
        "status": "OFFLINE_ONLY_NOT_FLASH_AUTHORITY",
        "source_sha": source, "partition_table_sha256": table,
        "partition_name": "nvs", "partition_size": size, "board_alias": board,
        "commissioning_utc": utc, "timezone": "Europe/Berlin", "blockedday": day,
        "generator": GENERATOR, "generator_version": GENERATOR_VERSION,
        "python": sys.version.split()[0],
        "csv_sha256": sha256(payload).hexdigest(),
        "image_sha256": sha256(image).hexdigest(),
        "physical_evidence": "NOT_VERIFIED",
    }
    (output / "receipt.json").write_text(json.dumps(receipt, indent=2, sort_keys=True) + "\n")
    return receipt


class OfflineTests(unittest.TestCase):
    def test_day_boundaries(self):
        self.assertEqual(commissioning_day("2024-02-29T12:00:00Z"), 124 * 366 + 60)
        self.assertEqual(commissioning_day("2026-12-31T23:30:00Z"), 127 * 366 + 1)
        self.assertEqual(commissioning_day("2026-03-29T00:59:59Z"),
                         commissioning_day("2026-03-29T01:00:00Z"))
        for stamp in ("2026-02-30T00:00:00Z", "2026-12-31", "2026-01-01T00:00:00+00:00",
                      "2020-01-01T00:00:00Z"):
            with self.assertRaises(ValueError):
                commissioning_day(stamp)
        for size in (0, PAGE, 3 * PAGE + 1, 2 * 1024 * 1024):
            with self.assertRaises(ValueError):
                validate_size(size)

    def test_vendor_fixture(self):
        # Synthetic evidence only; never a device-specific artifact.
        with tempfile.TemporaryDirectory(prefix="nvs-fixture-test-") as tmp:
            first, second = Path(tmp) / "a", Path(tmp) / "b"
            args = ("2026-12-31T23:30:00Z", 5 * PAGE, "a" * 40, "b" * 64, "bench-ci")
            a, b = build(first, *args), build(second, *args)
            self.assertEqual(a, b)
            self.assertEqual(a["blockedday"], 127 * 366 + 1)
            self.assertEqual((first / "fixture.csv").read_bytes(), csv_bytes(a["blockedday"]))
            image = (first / "fixture.bin").read_bytes()
            self.assertEqual(image, (second / "fixture.bin").read_bytes())
            self.assertEqual(a["image_sha256"], sha256(image).hexdigest())
            with self.assertRaises(FileExistsError):
                build(first, *args)
            with self.assertRaises(ValueError):
                verify_fixture(image, args[1], a["blockedday"] - 1)
            changed = bytearray(image)
            changed[64 + 24] ^= 1
            with self.assertRaises(ValueError):
                verify_fixture(bytes(changed), args[1], a["blockedday"])
            with self.assertRaises(ValueError):
                verify_fixture(image[:-1], args[1], a["blockedday"])


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--self-test", action="store_true")
    parser.add_argument("--output", type=Path)
    parser.add_argument("--commissioning-utc")
    parser.add_argument("--partition-size", type=lambda v: int(v, 0))
    parser.add_argument("--source-sha")
    parser.add_argument("--partition-table-sha256")
    parser.add_argument("--board-alias")
    args = parser.parse_args()
    bindings = (args.output, args.commissioning_utc, args.partition_size,
                args.source_sha, args.partition_table_sha256, args.board_alias)
    if args.self_test:
        if any(v is not None for v in bindings):
            parser.error("self-test accepts no device bindings")
        unittest.main(argv=[sys.argv[0]])
    elif all(v is not None for v in bindings):
        print(json.dumps(build(*bindings), sort_keys=True))
    else:
        parser.error("all offline artifact bindings required")


if __name__ == "__main__":
    main()
