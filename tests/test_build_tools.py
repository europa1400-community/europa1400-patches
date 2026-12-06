"""Source-only checks for public SDK generation; no game files required."""

from __future__ import annotations

import configparser
import contextlib
import hashlib
import io
import json
from pathlib import Path
import shutil
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch
import zipfile

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
from build_table import PeFile, requested_symbols  # noqa: E402
from edit_hash import edit_hash, main as hash_main  # noqa: E402
import package as packaging_tool  # noqa: E402


def fixture_pe() -> bytes:
    """Construct a minimal PE containing our own 'abc' data, not game content."""
    data = bytearray(1024)
    data[:2] = b"MZ"
    struct.pack_into("<I", data, 0x3C, 0x80)
    data[0x80:0x84] = b"PE\0\0"
    struct.pack_into("<HHIIIHH", data, 0x84, 0x14C, 1, 0, 0, 0, 224, 0)
    struct.pack_into("<I", data, 0x98 + 28, 0x400000)
    struct.pack_into("<IIII", data, 0x98 + 224 + 8, 512, 0x1000, 512, 512)
    data[512:515] = b"abc"
    return bytes(data)


class BuildTools(unittest.TestCase):
    def test_named_patch_sites(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "symbols.txt"
            path.write_text("# comment\nfunction\nconstant = function + 0x123 # reviewed offset\n")
            self.assertEqual(requested_symbols(path), [("function", "function", 0), ("constant", "function", 0x123)])
            path.write_text("function\nfunction\n")
            with self.assertRaisesRegex(ValueError, "duplicate"):
                requested_symbols(path)
            path.write_text("site=function+-4\n")
            with self.assertRaises(ValueError):
                requested_symbols(path)

    def test_edit_hash_range_and_relocations(self):
        image = PeFile(fixture_pe())
        self.assertEqual(edit_hash(image, 0x1000, 0, 3), 0x1A47E90B)
        for offset, length in ((-1, 1), (16, 1), (0, 0), (15, 2), (0, 17)):
            with self.subTest(offset=offset, length=length), self.assertRaises(ValueError):
                edit_hash(image, 0x1000, offset, length)
        with self.assertRaisesRegex(ValueError, "file bytes"):
            edit_hash(image, 0x3000, 0, 4)
        image.relocated.add(0x1001)
        with self.assertRaisesRegex(ValueError, "relocated"):
            edit_hash(image, 0x1000, 0, 3)

    def test_truncated_file_cannot_produce_a_signature(self):
        image = PeFile(fixture_pe()[:513])
        self.assertIsNone(image.signature(0x1000))
        with self.assertRaisesRegex(ValueError, "file bytes"):
            edit_hash(image, 0x1000, 0, 3)

    def test_hash_tool_checks_build_identity(self):
        with tempfile.TemporaryDirectory() as tmp:
            file = Path(tmp) / "fixture.exe"
            file.write_bytes(fixture_pe())
            table = Path(tmp) / "fixture.ini"
            parser = configparser.ConfigParser()
            parser["build"] = {"sha256": hashlib.sha256(file.read_bytes()).hexdigest()}
            parser["symbols"] = {"site": f"0x1000,0x{PeFile(file.read_bytes()).signature(0x1000):08x}"}
            with table.open("w") as stream:
                parser.write(stream)
            argv = ["edit_hash.py", "--file", str(file), "--table", str(table), "--symbol", "site", "--length", "3"]
            output = io.StringIO()
            with patch.object(sys, "argv", argv), contextlib.redirect_stdout(output):
                self.assertEqual(hash_main(), 0)
            self.assertEqual(output.getvalue().strip(), "expected_hash=0x1a47e90b")
            file.write_bytes(file.read_bytes() + b"changed")
            with (
                patch.object(sys, "argv", argv),
                contextlib.redirect_stderr(io.StringIO()),
                self.assertRaises(SystemExit),
            ):
                hash_main()

    def test_package_includes_sdk_and_api_requirements(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            sources = [
                "LICENSE",
                "vendor/minhook/LICENSE.txt",
                "package/INSTALL.txt",
                "include/e1400patch/patch_api.h",
                "docs/api-v2.md",
                "tools/edit_hash.py",
                "tools/build_table.py",
                "examples/memory-edit/memory_edit.c",
                "examples/memory-edit/patch.ini",
            ]
            for name in sources:
                destination = root / name
                destination.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(ROOT / name, destination)
            stage = root / "build/stage/e1400patch"
            stage.mkdir(parents=True)
            (stage / "server.dll").write_bytes(b"own packaging fixture")
            tables = stage / "builds"
            tables.mkdir()
            table = tables / "sample.ini"
            table.write_text("[build]\nid=sample\ntarget=game\n[symbols]\nknown=0x1000,0x00000000\n")
            (root / "build/version.txt").write_text("1.2.3")
            module = root / "build/stage/patches/example"
            module.mkdir(parents=True)
            (module / "patch.ini").write_text(
                "[patch]\nid=example\nversion=1.0.0\napi=2\ntargets=game\n"
                "[builds]\ngame=sample\n[symbols]\ngame=known\n"
            )
            with (
                patch.object(packaging_tool, "ROOT", root),
                patch.object(sys, "argv", ["package.py"]),
                contextlib.redirect_stdout(io.StringIO()),
            ):
                self.assertEqual(packaging_tool.main(), 0)
                table.write_text("[build]\nid=sample\ntarget=game\n[symbols]\n")
                with contextlib.redirect_stderr(io.StringIO()) as stderr:
                    self.assertEqual(packaging_tool.main(), 1)
                self.assertIn("packaged build sample lacks known", stderr.getvalue())
                table.write_text("[build]\nid=sample\ntarget=game\n[symbols]\nknown=0x1000,0x00000000\n")
                self.assertEqual(packaging_tool.main(), 0)
                identity = "[build]\nid=sample\ntarget=game\nsha256=" + "a" * 64 + "\n"
                table.write_text(identity + "[symbols]\n")
                local = module / "builds/sample.ini"
                local.parent.mkdir()
                local.write_text(identity + "[symbols]\nknown=0x1000,0x00000000\n")
                patch_ini = module / "patch.ini"
                patch_ini.write_text(patch_ini.read_text().replace("api=2", "api=3"))
                self.assertEqual(packaging_tool.main(), 0)
                with zipfile.ZipFile(root / "dist/example.zip") as archive:
                    self.assertIn("patches/example/builds/sample.ini", archive.namelist())
                local.write_text(local.read_text().replace("a" * 64, "b" * 64))
                with contextlib.redirect_stderr(io.StringIO()) as stderr:
                    self.assertEqual(packaging_tool.main(), 1)
                self.assertIn("patch-local build sample does not match packaged loader", stderr.getvalue())
                local.write_text(identity + "[symbols]\nknown=0x1000,0x00000000\n")
                self.assertEqual(packaging_tool.main(), 0)
            release = json.loads((root / "dist/release.json").read_text())
            self.assertEqual(release["patch_api"], 3)
            self.assertTrue(all(item["api"] == 3 for item in release["packages"]))
            with zipfile.ZipFile(root / "dist/e1400patch.zip") as archive:
                for name in (
                    "include/e1400patch/patch_api.h",
                    "API.md",
                    "tools/edit_hash.py",
                    "tools/build_table.py",
                    "examples/memory-edit/memory_edit.c",
                ):
                    self.assertIn(f"e1400patch/sdk/{name}", archive.namelist())


if __name__ == "__main__":
    unittest.main()
