import tempfile
import unittest
import zipfile
from pathlib import Path

from tools.build_community_mod import ModBuildError, build_package


VALID_MANIFEST = """format_version = 1
id = "community.example"
version = "1.0.0"
name = "Example package"
author = "Test author"
description = "A test package."
license = "MIT"
resolver = "declarative"
save_compatibility = "shared"

[[target]]
game_id = "swordcraft2"
rom_sha1 = "cbc4382b1fff2e1b2d3112ae8fbf290aec662121"

[[feature]]
id = "max-money"
name = "Max money"
group = "Cheats"
default_enabled = false

[[cheat]]
feature = "max-money"
format = "codebreaker"
codes = ["8300155C E0FF"]
"""


class CommunityModBuilderTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.source = self.root / "source"
        self.source.mkdir()
        (self.source / "manifest.toml").write_text(VALID_MANIFEST, encoding="utf-8")
        (self.source / "README.md").write_text("Test instructions.\n", encoding="utf-8")
        self.output = self.root / "dist" / "community-example.zip"

    def tearDown(self):
        self.temp.cleanup()

    def test_builds_standard_zip_with_root_manifest(self):
        package, files = build_package(self.source, self.output)
        self.assertEqual(package, "community.example 1.0.0")
        self.assertEqual(files, ["manifest.toml", "README.md"])
        with zipfile.ZipFile(self.output) as archive:
            self.assertEqual(set(archive.namelist()), {"manifest.toml", "README.md"})
            self.assertIsNone(archive.testzip())

    def test_rejects_wrong_rom_target(self):
        bad = VALID_MANIFEST.replace(
            "cbc4382b1fff2e1b2d3112ae8fbf290aec662121",
            "0" * 40
        )
        (self.source / "manifest.toml").write_text(bad, encoding="utf-8")
        with self.assertRaisesRegex(ModBuildError, "supported USA game image"):
            build_package(self.source, self.output)

    def test_rejects_cheat_enabled_by_default(self):
        bad = VALID_MANIFEST.replace("default_enabled = false", "default_enabled = true")
        (self.source / "manifest.toml").write_text(bad, encoding="utf-8")
        with self.assertRaisesRegex(ModBuildError, "default to disabled"):
            build_package(self.source, self.output)

    def test_rejects_malformed_code_line(self):
        bad = VALID_MANIFEST.replace("8300155C E0FF", "not-a-code")
        (self.source / "manifest.toml").write_text(bad, encoding="utf-8")
        with self.assertRaisesRegex(ModBuildError, "invalid code line"):
            build_package(self.source, self.output)

    def test_rejects_unknown_sections_and_future_asset_placeholders(self):
        bad = VALID_MANIFEST + '\n[[asset]]\nfeature = "max-money"\n'
        (self.source / "manifest.toml").write_text(bad, encoding="utf-8")
        with self.assertRaisesRegex(ModBuildError, "unsupported manifest"):
            build_package(self.source, self.output)

    def test_rejects_nested_assets_instead_of_silently_ignoring_them(self):
        (self.source / "sprites").mkdir()
        with self.assertRaisesRegex(ModBuildError, "nested folders"):
            build_package(self.source, self.output)

    def test_rejects_unlisted_file_types(self):
        (self.source / "custom.png").write_bytes(b"not yet a supported resource")
        with self.assertRaisesRegex(ModBuildError, "unsupported package file"):
            build_package(self.source, self.output)

    def test_rejects_symlinks(self):
        outside = self.root / "outside.txt"
        outside.write_text("do not package", encoding="utf-8")
        link = self.source / "README.md"
        link.unlink()
        try:
            link.symlink_to(outside)
        except (OSError, NotImplementedError):
            self.skipTest("symlinks are unavailable on this platform")
        with self.assertRaisesRegex(ModBuildError, "symbolic links"):
            build_package(self.source, self.output)


if __name__ == "__main__":
    unittest.main()
