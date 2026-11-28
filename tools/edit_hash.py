"""Print the API v2 expected hash for an edit site, without distributing game bytes.

uv run tools/edit_hash.py --file <original-exe> --table builds/<build>.ini \
    --symbol <patch-site> --offset 1 --length 4

The file must match the table's SHA-256 and the site's masked signature. Only
non-relocated bytes within the symbol's 16-byte verification window are accepted.
"""

from __future__ import annotations

import argparse
import configparser
import hashlib
import struct
from pathlib import Path

from build_table import PeFile, fnv1a


def edit_hash(image: PeFile, rva: int, offset: int, length: int) -> int:
    if not 0 <= offset < 16 or not 1 <= length <= 16 - offset:
        raise ValueError("edit must fit within the symbol's 16-byte window")
    position = rva + offset
    data = image.at(position, length)
    if data is None or len(data) != length:
        raise ValueError("edit is not backed by file bytes")
    if any(b in image.relocated for b in range(position, position + length)):
        raise ValueError("edit includes relocated bytes; use an appropriate hook")
    return fnv1a(data)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--file", required=True, type=Path)
    parser.add_argument("--table", required=True, type=Path)
    parser.add_argument("--symbol", required=True)
    parser.add_argument("--offset", default=0, type=lambda value: int(value, 0))
    parser.add_argument("--length", required=True, type=lambda value: int(value, 0))
    args = parser.parse_args()
    try:
        data = args.file.read_bytes()
        table = configparser.ConfigParser(interpolation=None)
        table.optionxform = str
        with args.table.open(encoding="utf-8-sig") as stream:
            table.read_file(stream)
        if hashlib.sha256(data).hexdigest() != table["build"]["sha256"].lower():
            raise ValueError("file SHA-256 does not match the build table")
        rva, signature = (int(value.strip(), 0) for value in table["symbols"][args.symbol].split(","))
        image = PeFile(data)
        if image.signature(rva) != signature:
            raise ValueError("symbol signature does not match the build table")
        expected = edit_hash(image, rva, args.offset, args.length)
    except (OSError, KeyError, ValueError, struct.error, configparser.Error) as error:
        parser.error(str(error))
    print(f"expected_hash=0x{expected:08x}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
