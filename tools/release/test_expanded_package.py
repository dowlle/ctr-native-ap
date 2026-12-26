"""Privacy checks for the Expanded client packages."""
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import zipfile

from expanded_package import check_distribution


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
