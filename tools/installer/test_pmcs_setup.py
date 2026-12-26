"""Run with python tools/installer/test_pmcs_setup.py."""
import hashlib
import io
import json
import sys
from unittest.mock import patch
from pathlib import Path
import tempfile
import shutil
import uuid
import unittest

from pmcs_setup import validate, wizard

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "recomp"))
import builds


class LoadiineTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.gettempdir()) / ("pmcs-test-" + uuid.uuid4().hex)
        self.root.mkdir()
        self.addCleanup(shutil.rmtree, self.root)
        for folder in ("code", "content", "meta"):
            (self.root / folder).mkdir()
        (self.root / "content/file").touch()
        (self.root / "code/main.rpx").write_bytes(b"fixture")
        self.digest = hashlib.sha256(b"fixture").hexdigest()
        self.metadata("000500001F600B00")

    def metadata(self, tid):
        (self.root / "meta/meta.xml").write_text(f"<menu><title_id>{tid}</title_id></menu>")

    def test_loadiine_paths(self):
        for tid in ("000500001F600B00", "00050000101F6000", "00050000101F5F00"):
            self.metadata(tid.lower())
            for path in (self.root, self.root / "code", self.root / "code/main.rpx"):
                self.assertEqual(validate(path, self.digest), (self.root.resolve(), tid))

    def test_portable_requires_matching_region(self):
        for name in ("CNFE01", "CNFP01"):
            region = builds.by_name(name)
            self.metadata(region.title_id)
            with patch("builds.by_sha256", return_value=region) as identify:
                self.assertEqual(validate(self.root, None), (self.root.resolve(), region.title_id))
                identify.assert_called_once_with(self.digest)
                self.metadata("000500001F600B00" if name == "CNFE01" else "000500001F600A00")
                with self.assertRaisesRegex(ValueError, "does not match"):
                    validate(self.root, None)

    def test_invalid_dump_never_downloads_or_installs(self):
        (self.root / "sdk").mkdir()
        (self.root / "sdk/manifest.json").write_text(json.dumps(
            dict(version="test", regions={}, toolchain="test")))
        events = []
        req = json.dumps(dict(cmd="install", path=str(self.root)))
        with patch("sys.stdin", io.StringIO(req)), patch("pmcs_setup.build_game") as build:
            self.assertEqual(wizard(self.root, self.root / "data", events.append), 0)
            build.assert_not_called()
        self.assertFalse(events[-1]["ok"])
        self.assertIn("Unsupported main.rpx", events[-1]["message"])
        self.assertFalse((self.root / "data/install.json").exists())

    def test_wrong_game(self):
        self.metadata("0005000010143500")
        with self.assertRaises(ValueError):
            validate(self.root, self.digest)

    def test_inconsistent_metadata(self):
        (self.root / "code/app.xml").write_text("<app><title_id>00050000101F6000</title_id></app>")
        with self.assertRaises(ValueError):
            validate(self.root, self.digest)

    def test_wrong_executable(self):
        with self.assertRaises(ValueError):
            validate(self.root, "0" * 64)

    def test_incomplete(self):
        for name in ("code/main.rpx", "meta", "content"):
            part = self.root / name
            hidden = part.rename(self.root / "hidden")
            with self.assertRaises(ValueError):
                validate(self.root, self.digest)
            hidden.rename(part)


if __name__ == "__main__":
    unittest.main()
