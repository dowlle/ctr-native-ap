"""Privacy checks for the Expanded client packages."""
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import zipfile

from expanded_package import (CORTEX_MUSIC, check_distribution, check_podium,
                              stage_cortex_music, stage_podium, write_credits)


class ExpandedPackageTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.home = self.root / "compiler"
        (self.root / "THIRD_PARTY_NOTICES.md").write_text(
            "Lockheart JurnthReinal MMRecompRando apclientpp WebSocket++", encoding="utf-8"
        )

    def test_base_paths_in_runtime_documentation_are_allowed(self):
        (self.root / "runtime.txt").write_text("/Users/ and /home/", encoding="utf-8")
        check_distribution(self.root)

    def test_block_build_paths_inside_world(self):
        with patch.object(Path, "home", return_value=self.home):
            for path in (str(self.home / "src"), r"C:\Users\compiler\src", "/home/compiler/src"):
                for encoding in ("utf-8", "utf-16le"):
                    with self.subTest(path=path, encoding=encoding):
                        with zipfile.ZipFile(self.root / "ctr.apworld", "w", zipfile.ZIP_DEFLATED) as z:
                            z.writestr("ctr/data", path.encode(encoding))
                        with self.assertRaisesRegex(ValueError, "Private build path"):
                            check_distribution(self.root)

    def test_other_machine(self):
        other = self.root / "other-builder"
        (self.root / "lib").write_bytes(str(other / "project").encode("utf-16le"))
        with self.assertRaisesRegex(ValueError, "Private build path"):
            check_distribution(self.root, extra_roots=[other])

    def test_only_the_pinned_patch_decoder_may_name_the_runner(self):
        tools = self.root / "assets/tools"
        tools.mkdir(parents=True)
        path = str(self.home / "work").encode()
        with patch.object(Path, "home", return_value=self.home):
            (tools / "xdelta3").write_bytes(path)
            check_distribution(self.root)
            (tools / "other").write_bytes(path)
            with self.assertRaisesRegex(ValueError, "Private build path"):
                check_distribution(self.root)

    def test_only_credited_cortex_music(self):
        native = Path(__file__).resolve().parents[2]
        song = self.root / CORTEX_MUSIC
        song.parent.mkdir(parents=True)
        with self.assertRaisesRegex(ValueError, "Missing or unrecognized"):
            check_distribution(self.root)
        stage_cortex_music(native, self.root)
        with self.assertRaisesRegex(ValueError, "Missing credit for arbee"):
            check_distribution(self.root)
        (self.root / "THIRD_PARTY_NOTICES.md").write_bytes((native / "THIRD_PARTY_NOTICES.md").read_bytes())
        check_distribution(self.root)
        extra = self.root / "extra.SCA"
        extra.write_bytes(song.read_bytes())
        with self.assertRaisesRegex(ValueError, "Unexpected music"):
            check_distribution(self.root)
        extra.unlink()
        song.write_bytes(b"wrong file")
        with self.assertRaisesRegex(ValueError, "Missing or unrecognized"):
            check_distribution(self.root)

    def test_podium_pair_and_credit(self):
        native = Path(__file__).resolve().parents[2]
        check_podium(native)
        folder = self.root / "assets/podium"
        stage_podium(native, self.root)
        with self.assertRaisesRegex(ValueError, "Missing credit for Anzu"):
            check_distribution(self.root)
        (self.root / "THIRD_PARTY_NOTICES.md").write_bytes((native / "THIRD_PARTY_NOTICES.md").read_bytes())
        check_distribution(self.root)
        with tempfile.TemporaryDirectory() as temp:
            roll = Path(temp) / "resources/credits/expanded.toml"
            roll.parent.mkdir(parents=True)
            roll.write_text('"Project Lead and Development" = ["TheCodingBob"]\n', encoding="utf-8")
            write_credits(native, Path(temp))
            self.assertEqual(roll.read_text(encoding="utf-8").count("Oxide podium win by Anzu"), 1)
            self.assertEqual(roll.read_text(encoding="utf-8").count("Cortex Vortex music by arbee"), 1)
        extra = folder / "other.ctr"
        extra.write_bytes(b"unexpected")
        with self.assertRaisesRegex(ValueError, "Unexpected"):
            check_podium(self.root)
        extra.unlink()
        for asset in folder.iterdir():
            original = asset.read_bytes()
            asset.write_bytes(original[:-1])
            with self.assertRaisesRegex(ValueError, "Unrecognized"):
                check_podium(self.root)
            asset.unlink()
            with self.assertRaisesRegex(ValueError, "incomplete"):
                check_podium(self.root)
            asset.write_bytes(original)
