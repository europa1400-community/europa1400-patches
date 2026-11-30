"""Create or refresh a build table (builds/<id>.ini) for a game file.

The table names functions of one exact build: symbol -> RVA plus a signature (FNV-1a of the first 16 file bytes, so
no game bytes end up in the repository). Only the symbols listed in builds/symbols/<target>.txt are exported. Names and
addresses come from one of two decompilations:

- guild-rebrew (public, https://github.com/maci0/guild-rebrew): rebrew-functions.toml, rows of one module
  (--rebrew DIR --module GOLDDE). Preferred where it covers the build.
- the private decompilation repository: symbols/<PROGRAM>/functions.csv (--program SERVER).

    uv run tools/build_table.py --target server --id server-de-2.06 \
        --file "%GAME_DIR%/Server/server.dll" --program SERVER \
        --description "Die Gilde Gold 2.06 DE (GOG, Steam): server.dll"

    uv run tools/build_table.py --target game --id game-de-2.06-d3d8 --rebrew ../guild-rebrew --module GOLDDE \
        --file GildeGold_TL.exe --description "..."

Data symbols (globals) come from guild-rebrew's rebrew-data.toml of the same module and are written with signature 0
(data has no code to sign; e1400patch check skips them). guild-rebrew has no data rows for the German builds yet; for
those, --data-twins FROM_MODULE FROM_FILE TWIN_MAP derives each address from a module that has the row: every function
pair of TWIN_MAP (guild-rebrew docs/de/map-en-de.csv: en_va,de_va) whose FROM copy uses the address votes for the operand
at the same offset of its twin (same opcode bytes before it). Only a unanimous vote of at least 10 references from at
least 5 functions is accepted.

Game tables also get text_sha256, the code hash that identifies the build in memory (docs/builds.md). --file may then be
a decrypted copy of an encrypted executable (e.g. Steamless output); --sha256 gives the hash of the distributed file, which
is what sha256= must name.

DECOMP_DIR, REBREW_DIR and GAME_DIR are read from .env when not given.
"""

from __future__ import annotations

import argparse
import csv
import hashlib
import os
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SIGNATURE_BYTES = 16


def load_env() -> dict[str, str]:
    values: dict[str, str] = {}
    env = ROOT / ".env"
    if env.exists():
        for line in env.read_text(encoding="utf-8").splitlines():
            line = line.strip()
            if line and not line.startswith("#") and "=" in line:
                key, value = line.split("=", 1)
                values[key.strip()] = value.strip().strip('"')
    values.update({k: v for k, v in os.environ.items() if k in ("GAME_DIR", "DECOMP_DIR", "REBREW_DIR")})
    return values


def fnv1a(data: bytes) -> int:
    value = 2166136261
    for byte in data:
        value = ((value ^ byte) * 16777619) & 0xFFFFFFFF
    return value


class PeFile:
    def __init__(self, data: bytes) -> None:
        self.data = data
        pe = struct.unpack_from("<I", data, 0x3C)[0]
        if data[:2] != b"MZ" or data[pe : pe + 4] != b"PE\0\0":
            raise ValueError("not a PE file")
        machine, sections, _, _, _, optional_size, _ = struct.unpack_from("<HHIIIHH", data, pe + 4)
        if machine != 0x14C:
            raise ValueError("not a 32-bit x86 PE file")
        optional = pe + 24
        self.image_base = struct.unpack_from("<I", data, optional + 28)[0]
        self.sections = []
        self.code: tuple[int, int] | None = None
        self.encrypted = False
        table = optional + optional_size
        for i in range(sections):
            entry = table + 40 * i
            virtual_size, virtual_address, raw_size, raw_pointer = struct.unpack_from("<IIII", data, entry + 8)
            characteristics = struct.unpack_from("<I", data, entry + 36)[0]
            if data[entry : entry + 8].rstrip(b"\0") == b".bind":
                self.encrypted = True
            if characteristics & 0x20000000 and self.code is None:  # IMAGE_SCN_MEM_EXECUTE
                self.code = (virtual_address, raw_size)
            self.sections.append((virtual_address, raw_size, raw_pointer))
        # bytes of relocated absolute addresses (HIGHLOW): masked in signatures, they differ between builds
        self.relocated: set[int] = set()
        reloc_rva, reloc_size = struct.unpack_from("<II", data, optional + 96 + 5 * 8)
        block = self.at(reloc_rva, reloc_size) if reloc_rva else None
        position = 0
        while block and position + 8 <= len(block):
            page, size = struct.unpack_from("<II", block, position)
            if size < 8:
                break
            for i in range((size - 8) // 2):
                entry = struct.unpack_from("<H", block, position + 8 + 2 * i)[0]
                if entry >> 12 == 3:
                    self.relocated.update(range(page + (entry & 0xFFF), page + (entry & 0xFFF) + 4))
            position += size

    def signature(self, rva: int) -> int | None:
        window = self.at(rva, SIGNATURE_BYTES)
        if window is None:
            return None
        return fnv1a(bytes(0 if rva + i in self.relocated else b for i, b in enumerate(window)))

    def text_sha256(self) -> str | None:
        """Code hash: SHA-256 of SizeOfRawData bytes of the first executable section (= e1400_image_text_sha256)."""
        code = self.at(*self.code) if self.code else None
        return hashlib.sha256(code).hexdigest() if code is not None else None

    def at(self, rva: int, size: int) -> bytes | None:
        for virtual_address, raw_size, raw_pointer in self.sections:
            if virtual_address <= rva and rva - virtual_address + size <= raw_size:
                offset = raw_pointer + rva - virtual_address
                return self.data[offset : offset + size]
        return None


_STORES: dict[Path, dict] = {}


def rebrew_store(path: Path) -> dict:
    """A guild-rebrew TOML store, parsed once (rebrew-functions.toml is large)."""
    import tomllib

    if path not in _STORES:
        with open(path, "rb") as file:
            _STORES[path] = tomllib.load(file)
    return _STORES[path]


def rebrew_functions(directory: Path, module: str, wanted: list[str]) -> dict[str, int]:
    """Names of one module from guild-rebrew's function store (rows keyed "<MODULE>.0x<va>")."""
    rows = rebrew_store(directory / "rebrew-functions.toml")
    functions: dict[str, int] = {}
    ambiguous: set[str] = set()
    for key, row in rows.items():
        if not isinstance(row, dict) or not key.startswith(f"{module}.0x") or not row.get("name"):
            continue
        address = int(key.split(".", 1)[1], 16)
        if row["name"] in functions and functions[row["name"]] != address:
            ambiguous.add(row["name"])
        functions.setdefault(row["name"], address)
    for name in ambiguous:
        if name in wanted:
            print(f"  ambiguous in guild-rebrew {module}: {name} (skipped)", file=sys.stderr)
        del functions[name]
    return functions


def rebrew_data(directory: Path, module: str) -> dict[str, int]:
    """Globals of one module from guild-rebrew's data store (rows keyed "<MODULE>.0x<va>")."""
    rows = rebrew_store(directory / "rebrew-data.toml")
    data: dict[str, int] = {}
    for key, row in rows.items():
        if isinstance(row, dict) and key.startswith(f"{module}.0x") and row.get("name"):
            data.setdefault(row["name"], int(key.split(".", 1)[1], 16))
    return data


TWIN_MIN_VOTES = 10
TWIN_MIN_FUNCTIONS = 5


def twin_vote(source: PeFile, target: PeFile, twins: list[tuple[int, int]], address: int) -> tuple[int | None, str]:
    """Address in target of the global at address in source, voted by twin functions (see the module docstring)."""
    import collections

    needle = struct.pack("<I", address)
    votes: collections.Counter[int] = collections.Counter()
    voters: set[int] = set()
    functions = 0
    starts = [va for va, _ in twins]
    for i, (va_a, va_b) in enumerate(twins):
        size = min((starts[i + 1] if i + 1 < len(starts) else va_a + 0x400) - va_a, 0x2000)
        code_a = source.at(va_a - source.image_base, size) or b""
        code_b = target.at(va_b - target.image_base, size) or b""
        offsets = [k for k in range(len(code_a) - 3) if code_a[k : k + 4] == needle]
        if offsets:
            functions += 1
        for k in offsets:
            if k >= 3 and k + 4 <= len(code_b) and code_a[k - 3 : k] == code_b[k - 3 : k]:
                votes[struct.unpack_from("<I", code_b, k)[0]] += 1
                voters.add(va_a)
    total = sum(votes.values())
    detail = f"{functions} function(s) use it, {len(voters)} voted: " + ", ".join(
        f"0x{v:08x} ({n} votes)" for v, n in votes.most_common(3))
    if len(votes) == 1 and total >= TWIN_MIN_VOTES and len(voters) >= TWIN_MIN_FUNCTIONS:
        return next(iter(votes)), detail
    return None, detail


def decomp_functions(directory: Path, program: str) -> dict[str, int]:
    functions: dict[str, int] = {}
    with open(directory / "symbols" / program / "functions.csv", newline="", encoding="utf-8") as file:
        for row in csv.DictReader(file):
            functions.setdefault(row["name"], int(row["address"], 16))
    return functions


def main() -> int:
    env = load_env()
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--target", required=True, choices=["server", "game"])
    parser.add_argument("--id", required=True, help="build id, e.g. server-de-2.06")
    parser.add_argument("--file", required=True, help="the game file of this build")
    parser.add_argument("--description", default="")
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--module", help="guild-rebrew module, e.g. GOLDDE (names from --rebrew)")
    source.add_argument("--program", help="program key in the private decompilation repo, e.g. SERVER")
    parser.add_argument("--rebrew", default=env.get("REBREW_DIR"), help="guild-rebrew checkout (default: REBREW_DIR)")
    parser.add_argument("--decomp", default=env.get("DECOMP_DIR"), help="decompilation repository (default: DECOMP_DIR)")
    parser.add_argument("--sha256", help="SHA-256 of the distributed file, when --file is a decrypted copy of it")
    parser.add_argument("--file-name", help="file name for file= (default: the name of --file)")
    parser.add_argument("--symbols", help="symbol list (default: builds/symbols/<target>.txt)")
    parser.add_argument("--data-twins", nargs=3, metavar=("FROM_MODULE", "FROM_FILE", "TWIN_MAP"),
                        help="derive data symbols missing in --module from FROM_MODULE by twin functions")
    args = parser.parse_args()

    if args.module and not args.rebrew:
        parser.error("--rebrew or REBREW_DIR (.env) is required with --module")
    if args.program and not args.decomp:
        parser.error("--decomp or DECOMP_DIR (.env) is required with --program")
    if args.data_twins and not args.module:
        parser.error("--data-twins needs --module (the data rows come from guild-rebrew)")
    path = Path(os.path.expandvars(args.file.replace("%GAME_DIR%", env.get("GAME_DIR", ""))))
    data = path.read_bytes()
    image = PeFile(data)
    if image.encrypted:
        parser.error(f"{path} is encrypted (SteamStub); use a decrypted copy and give the distributed file's --sha256")
    file_sha256 = (args.sha256 or hashlib.sha256(data).hexdigest()).lower()
    wanted = [
        line.split("#", 1)[0].strip()
        for line in Path(args.symbols or ROOT / "builds" / "symbols" / f"{args.target}.txt").read_text().splitlines()
    ]
    wanted = [name for name in wanted if name]

    data_symbols: dict[str, int] = {}
    if args.module:
        functions = rebrew_functions(Path(args.rebrew), args.module, wanted)
        data_symbols = rebrew_data(Path(args.rebrew), args.module)
        origin = f"guild-rebrew module {args.module}"
    else:
        functions = decomp_functions(Path(args.decomp), args.program)
        origin = "the decompilation symbols"
    derived: dict[str, str] = {}
    if args.data_twins:
        from_module, from_file, twin_map = args.data_twins
        source = PeFile(Path(from_file).read_bytes())
        source_data = rebrew_data(Path(args.rebrew), from_module)
        with open(twin_map, newline="", encoding="utf-8") as file:
            twins = sorted((int(row["en_va"], 16), int(row["de_va"], 16)) for row in csv.DictReader(file))
        for name in wanted:
            if name in functions or name in data_symbols or name not in source_data:
                continue
            if name in rebrew_functions(Path(args.rebrew), from_module, [name]):
                continue  # a function missing in this build, not a global
            address, detail = twin_vote(source, image, twins, source_data[name])
            print(f"  {name}: {from_module} 0x{source_data[name]:08x} -> {detail}", file=sys.stderr)
            if address is not None:
                data_symbols[name] = address
                derived[name] = f"from {from_module} 0x{source_data[name]:08x} by {detail}"

    lines = [
        f"; Generated by tools/build_table.py from {origin}. Names, RVAs and signatures only.",
        "[build]",
        f"id={args.id}",
        f"target={args.target}",
        f"file={args.file_name or path.name}",
        f"sha256={file_sha256}",
    ]
    if args.target == "game":  # the exe has a fixed base: its code in memory equals the file (DLLs get relocated)
        lines.append(f"text_sha256={image.text_sha256()}")
    lines += [f"description={args.description}", "[symbols]"]
    missing = []
    source_functions = set()
    if args.module:
        for module in {args.module} | ({args.data_twins[0]} if args.data_twins else set()):
            source_functions |= set(rebrew_functions(Path(args.rebrew), module, wanted))
    for name in wanted:
        if name not in functions and name in data_symbols and name not in source_functions:
            rva = data_symbols[name] - image.image_base
            if name in derived:
                lines.append(f"; {name}: data, {derived[name]}")
            lines.append(f"{name}=0x{rva:08x},0x00000000")
            continue
        if name not in functions:
            missing.append(name)
            continue
        rva = functions[name] - image.image_base
        signature = image.signature(rva)
        if signature is None:
            missing.append(name)
            continue
        lines.append(f"{name}=0x{rva:08x},0x{signature:08x}")
    out = ROOT / "builds" / f"{args.id}.ini"
    out.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\r\n")
    print(f"{out}: {len(wanted) - len(missing)} symbol(s)")
    for name in missing:
        print(f"  not found: {name}", file=sys.stderr)
    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main())
