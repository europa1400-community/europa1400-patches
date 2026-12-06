"""Package the staged build into release archives (dist/).

Every archive is meant to be extracted into the game directory:

    e1400patch.zip            e1400patch/  (loader, shim, tool, build tables, default configuration, licenses)
    <patch id>.zip            patches/<id>/ (manifest, module, data)
    <mod id>.zip              mods/<id>/
    gfxfix.zip            d3d8.dll + gfxfix.ini for the game directory root (monitor choice)
    e1400patch-symbols.zip    PDB files for crash analysis (not for players)
    release.json              machine readable list of the packages (for the database/manager)
    SHA256SUMS.txt

Each archive is also written with its version in the name (<name>-<version>.zip); the unversioned names are the stable
"latest" download links.

    uv run tools/package.py [--build build] [--out dist]
"""

from __future__ import annotations

import argparse
import configparser
import hashlib
import json
import re
import shutil
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SKIP_SUFFIXES = {".pdb", ".ilk", ".lib", ".exp"}


def manifest(path: Path) -> configparser.ConfigParser:
    parser = configparser.ConfigParser(interpolation=None, inline_comment_prefixes=(";",))
    parser.read(path, encoding="utf-8")
    return parser


def archive_ini(archive: zipfile.ZipFile, name: str) -> configparser.ConfigParser:
    parser = configparser.ConfigParser(interpolation=None, inline_comment_prefixes=(";",))
    parser.optionxform = str
    parser.read_string(archive.read(name).decode("utf-8"), source=name)
    return parser


def check_packaged_modules(loader: Path, modules: list[tuple[Path, str]]) -> None:
    with zipfile.ZipFile(loader) as archive:
        tables = [
            archive_ini(archive, name)
            for name in archive.namelist()
            if re.fullmatch(r"e1400patch/builds/[^/]+\.ini", name)
        ]
    builds = {(table["build"]["target"], table["build"]["id"]): table for table in tables}
    for path, manifest_name in modules:
        with zipfile.ZipFile(path) as archive:
            patch = archive_ini(archive, manifest_name)
            local_prefix = manifest_name.rsplit("/", 1)[0] + "/builds/"
            local_tables = {
                name[len(local_prefix):-4]: archive_ini(archive, name)
                for name in archive.namelist()
                if name.startswith(local_prefix) and name.endswith(".ini") and "/" not in name[len(local_prefix):]
            }
        if local_tables and patch.getint("patch", "api", fallback=0) < 3:
            raise ValueError(f"{path.name}: patch-local build tables require API 3")
        for target in patch["patch"]["targets"].split(","):
            target = target.strip()
            symbols = set(filter(None, map(str.strip, patch.get("symbols", target, fallback="").split(","))))
            for build_id in patch["builds"][target].split(","):
                build_id = build_id.strip()
                if build_id == "*" and not symbols:
                    continue
                table = builds.get((target, build_id))
                if table is None:
                    raise ValueError(f"{path.name}: packaged loader lacks {target} build {build_id}")
                available = set(table["symbols"]) if table.has_section("symbols") else set()
                local = local_tables.pop(build_id, None)
                if local is not None:
                    if any(local.get("build", key, fallback="") != table["build"][key]
                           for key in ("id", "target", "sha256")):
                        raise ValueError(f"{path.name}: patch-local build {build_id} does not match packaged loader")
                    if local.has_section("symbols"):
                        available.update(local["symbols"])
                missing = symbols - available
                if missing:
                    raise ValueError(f"{path.name}: packaged build {build_id} lacks {', '.join(sorted(missing))}")

        if local_tables:
            raise ValueError(f"{path.name}: unlisted patch-local builds {', '.join(sorted(local_tables))}")


def add_tree(archive: zipfile.ZipFile, source: Path, prefix: str) -> None:
    for file in sorted(source.rglob("*")):
        if file.is_file() and file.suffix.lower() not in SKIP_SUFFIXES:
            archive.write(file, f"{prefix}/{file.relative_to(source).as_posix()}")


def write_zip(out: Path, name: str, version: str, fill) -> list[Path]:
    written = []
    for file_name in (f"{name}.zip", f"{name}-{version}.zip"):
        path = out / file_name
        with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as archive:
            fill(archive)
        written.append(path)
    return written


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--build", default="build")
    parser.add_argument("--out", default="dist")
    args = parser.parse_args()

    stage = ROOT / args.build / "stage"
    out = ROOT / args.out
    loader = stage / "e1400patch"
    if not (loader / "server.dll").exists():
        print(f"no staged loader in {loader}; build first", file=sys.stderr)
        return 1
    if out.resolve() in (ROOT, ROOT / "package"):
        print(f"refusing to write into {out}", file=sys.stderr)
        return 1
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    version = (ROOT / args.build / "version.txt").read_text().strip()  # written by CMake
    api = int(
        re.search(
            r"#define E1400_PATCH_API_VERSION (\d+)", (ROOT / "include/e1400patch/patch_api.h").read_text()
        ).group(1)
    )
    release = {"version": version, "patch_api": api, "packages": []}
    written: list[Path] = []

    def fill_loader(archive: zipfile.ZipFile) -> None:
        add_tree(archive, loader, "e1400patch")
        archive.write(ROOT / "LICENSE", "e1400patch/LICENSE.txt")
        archive.write(ROOT / "vendor" / "minhook" / "LICENSE.txt", "e1400patch/THIRD-PARTY-MinHook.txt")
        archive.write(ROOT / "package" / "INSTALL.txt", "e1400patch/INSTALL.txt")
        archive.write(ROOT / "include/e1400patch/patch_api.h", "e1400patch/sdk/include/e1400patch/patch_api.h")
        archive.write(ROOT / "docs/api-v2.md", "e1400patch/sdk/API.md")
        add_tree(archive, ROOT / "examples/memory-edit", "e1400patch/sdk/examples/memory-edit")
        for tool in ("edit_hash.py", "build_table.py"):
            archive.write(ROOT / "tools" / tool, f"e1400patch/sdk/tools/{tool}")

    written += write_zip(out, "e1400patch", version, fill_loader)
    release["packages"].append(
        {"id": "e1400patch", "kind": "loader", "version": version, "api": api, "archive": "e1400patch.zip"}
    )

    modules = []
    for kind_dir in ("patches", "mods"):
        for directory in sorted((stage / kind_dir).glob("*")) if (stage / kind_dir).exists() else []:
            if not (directory / "patch.ini").exists():
                continue
            info = manifest(directory / "patch.ini")
            patch = info["patch"]
            patch_id, patch_version = patch.get("id"), patch.get("version", "0.0.0")

            written += write_zip(
                out,
                patch_id,
                patch_version,
                lambda archive, d=directory, k=kind_dir, i=patch_id: add_tree(archive, d, f"{k}/{i}"),
            )
            modules.append((out / f"{patch_id}.zip", f"{kind_dir}/{directory.name}/patch.ini"))
            release["packages"].append(
                {
                    "id": patch_id,
                    "kind": patch.get("kind", "patch"),
                    "name": patch.get("name", patch_id),
                    "version": patch_version,
                    "api": patch.getint("api"),
                    "targets": patch.get("targets", ""),
                    "builds": dict(info["builds"]) if info.has_section("builds") else {},
                    "requires": ["e1400patch"] + [r.strip() for r in patch.get("requires", "").split(",") if r.strip()],
                    "archive": f"{patch_id}.zip",
                }
            )

    try:
        check_packaged_modules(out / "e1400patch.zip", modules)
    except (ValueError, KeyError, configparser.Error) as error:
        print(f"package compatibility: {error}", file=sys.stderr)
        return 1

    gfxfix = stage / "gfxfix" / "d3d8.dll"
    if gfxfix.exists():
        mf_version = version

        def fill_gfxfix(archive: zipfile.ZipFile) -> None:
            archive.write(gfxfix, "d3d8.dll")
            archive.write(ROOT / "package" / "gfxfix.ini", "gfxfix.ini")
            archive.write(ROOT / "package" / "GFXFIX.txt", "GFXFIX.txt")
            archive.write(ROOT / "LICENSE", "GFXFIX-LICENSE.txt")

        written += write_zip(out, "gfxfix", mf_version, fill_gfxfix)
        release["packages"].append(
            {"id": "gfxfix", "kind": "shim", "name": "gfxfix", "version": mf_version, "archive": "gfxfix.zip"}
        )

    symbols = out / f"e1400patch-symbols-{version}.zip"
    with zipfile.ZipFile(symbols, "w", zipfile.ZIP_DEFLATED) as archive:
        for pdb in sorted(stage.rglob("*.pdb")):
            archive.write(pdb, pdb.relative_to(stage).as_posix())
    written.append(symbols)

    (out / "release.json").write_text(json.dumps(release, indent=2) + "\n", encoding="utf-8")
    written.append(out / "release.json")
    sums = [f"{hashlib.sha256(path.read_bytes()).hexdigest()}  {path.name}" for path in written]
    (out / "SHA256SUMS.txt").write_text("\n".join(sums) + "\n", encoding="utf-8")
    for path in written:
        print(path.relative_to(ROOT))
    return 0


if __name__ == "__main__":
    sys.exit(main())
