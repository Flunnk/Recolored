"""Run with python tools/installer/test_pmcs_setup.py."""
import hashlib
import io
import json
import os
import sys
from unittest.mock import patch
from pathlib import Path
import tempfile
import shutil
import uuid
import unittest

_HERE = str(Path(__file__).resolve().parent)
if _HERE not in sys.path:
    sys.path.insert(0, _HERE)
from pmcs_setup import (EXE, cached_compiler, compiler_storage, install, prepare,
                        remove_cached_compiler, remove_leftovers, validate, wizard)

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

    def make_install(self):
        data = Path(self.enterContext(tempfile.TemporaryDirectory())).resolve()
        (data / "bin").mkdir()
        (data / EXE).write_bytes(b"old exe")
        (data / "save").mkdir()
        (data / "save/slot").write_bytes(b"save")
        state = dict(version="test", exe=EXE, game_dir=str(self.root), title_id="000500001F600B00")
        (data / "install.json").write_text(json.dumps(state), encoding="utf-8")
        return data

    def test_make_portable_and_move(self):
        data = self.make_install()
        (self.root / "sdk/pmcs/bin").mkdir(parents=True)
        (self.root / "sdk/manifest.json").write_text('{"version":"test"}')
        (self.root / "sdk/pmcs/rpx.sha256").write_text(self.digest)
        (self.root / "sdk/pmcs" / EXE).write_bytes(b"replacement")
        (self.root / "unrelated.txt").touch()
        (self.root / "content/sub").mkdir()
        (self.root / "content/sub/file").write_bytes(b"original")
        events = []
        req = json.dumps(dict(cmd="install", source="portable"))
        with patch("sys.stdin", io.StringIO(req)), patch("pmcs_setup.build_game") as build:
            self.assertEqual(wizard(self.root, data, events.append), 0)
            build.assert_not_called()
        self.assertTrue(events[0]["external_game"])
        self.assertTrue(events[-1]["ok"], events[-1])
        self.assertEqual(events[-1]["game_dir"], str(data / "game"))
        state = json.loads((data / "install.json").read_text())
        self.assertEqual(state["game_dir"], "game")
        self.assertEqual({f.name for f in (data / "game").iterdir()}, {"code", "content", "meta"})
        self.assertEqual((data / EXE).read_bytes(), b"old exe")
        self.assertEqual((data / "save/slot").read_bytes(), b"save")
        (self.root / "content/sub/file").write_bytes(b"changed")
        self.assertEqual((data / "game/content/sub/file").read_bytes(), b"original")
        (self.root / "code/main.rpx").rename(self.root / "offline")
        events.clear()
        with patch("sys.stdin", io.StringIO("")):
            wizard(self.root, data, events.append)
        self.assertFalse(events[0]["external_game"])
        self.assertEqual(events[0]["installed"]["game_dir"], str(data / "game"))
        with patch("pmcs_setup.copy_game") as copy:
            install(None, data, data / "game", state["title_id"], "test", digest=self.digest)
            copy.assert_not_called()

    def test_copy_failure_preserves_install(self):
        data = self.make_install()
        before = (data / "install.json").read_bytes()
        for target in ("pmcs_setup.shutil.copyfile", "pmcs_setup.publish"):
            with self.subTest(target=target), patch(target, side_effect=OSError("disk error")):
                with self.assertRaises(OSError):
                    install(None, data, self.root, "000500001F600B00", "test", digest=self.digest)
                self.assertEqual((data / "install.json").read_bytes(), before)
                self.assertFalse((data / "game").exists())
                self.assertFalse(list(data.glob("build-*")))
                self.assertTrue((self.root / "code/main.rpx").is_file())

    def test_replacement_and_rollback(self):
        data = self.make_install()
        tid = "000500001F600B00"
        install(None, data, self.root, tid, "test", digest=self.digest)
        (data / "game/content/file").write_bytes(b"only copy")
        with patch("pmcs_setup.publish", side_effect=OSError("locked")):
            with self.assertRaises(OSError):
                install(None, data, self.root, tid, "test", digest=self.digest)
        self.assertEqual((data / "game/content/file").read_bytes(), b"only copy")
        install(None, data, self.root, tid, "test", digest=self.digest)
        self.assertEqual(next(data.glob("game-backup-*/content/file")).read_bytes(), b"only copy")

    def test_no_space_or_nested_destination(self):
        data = self.make_install()
        with patch("pmcs_setup.shutil.disk_usage") as usage:
            usage.return_value.free = 0
            with self.assertRaisesRegex(ValueError, "space"):
                install(None, data, self.root, "000500001F600B00", "test", digest=self.digest)
        with self.assertRaisesRegex(ValueError, "separate"):
            install(None, self.root / "content/app", self.root, "000500001F600B00", "test", digest=self.digest)
        self.assertFalse((self.root / "content/app").exists())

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


@patch.dict(os.environ, {"WWHD_TOOLCHAIN_DIR": ""})
class CompilerCleanupTests(unittest.TestCase):
    def setUp(self):
        self.data = Path(self.enterContext(tempfile.TemporaryDirectory())).resolve()
        self.name = json.loads((Path(__file__).resolve().parents[2] / "sdk/manifest.json").read_text())["toolchain"]
        self.pin = json.loads(Path(__file__).with_name("toolchains.json").read_text())["toolchains"][self.name]
        self.folder = self.data / "toolchain" / self.pin["dir"]
        (self.folder / "bin").mkdir(parents=True)
        (self.folder / "bin/clang.exe").write_bytes(b"compiler")
        self.marker = self.folder / ".wwhd-toolchain"
        self.marker.write_text(self.pin["sha256"] + "\n")
        (self.data / "game").mkdir()
        (self.data / "game/keep").touch()

    def run_install(self, build):
        with patch("pmcs_setup.build_game", side_effect=build):
            return install(self.data, self.data, self.data / "game", "test", "1",
                           manifest={"toolchain": self.name}, emit=self.events.append,
                           compiler=lambda name, root: root / "toolchain" / self.pin["dir"] / "bin")

    def fake_build(self, pkg, data, game, manifest, emit, toolchain, work):
        self.assertTrue((toolchain / "clang.exe").exists())
        (work / "temp.o").touch()
        (work / "app/bin").mkdir(parents=True)
        (work / "app" / EXE).write_bytes(b"runtime")
        return work / "app"

    def test_cleanup_after_success(self):
        self.events = []
        result = self.run_install(self.fake_build)
        self.assertFalse(result["cleanup_warning"])
        self.assertFalse((self.data / "toolchain").exists())
        self.assertFalse(list(self.data.glob("build-*")))
        self.assertTrue((self.data / "game/keep").exists())
        self.assertEqual((self.data / EXE).read_bytes(), b"runtime")
        self.assertIn(dict(event="step", id="cleanup"), self.events)

    def test_failed_build_and_publish_keep_compiler(self):
        self.events = []
        with self.assertRaises(ValueError):
            self.run_install(ValueError("build failed"))
        with patch("pmcs_setup.publish", side_effect=OSError("locked")), self.assertRaises(OSError):
            self.run_install(self.fake_build)
        self.assertTrue(self.marker.exists())
        self.assertFalse(list(self.data.glob("build-*")))

    def test_cleanup_error_does_not_invalidate_game(self):
        self.events = []
        with patch("pmcs_setup.remove_cached_compiler", side_effect=PermissionError("locked")):
            result = self.run_install(self.fake_build)
        self.assertIn("locked", result["cleanup_warning"])
        self.assertTrue((self.data / EXE).is_file())
        self.assertTrue((self.data / "install.json").is_file())

    def test_keep_external_or_unmarked_compiler(self):
        other = self.data / "other"
        with patch.dict(os.environ, {"WWHD_TOOLCHAIN_DIR": str(self.folder)}):
            self.assertFalse(remove_cached_compiler(self.data, self.name))
        self.assertFalse(remove_cached_compiler(self.data, self.name, other))
        self.marker.write_text("wrong pin")
        self.assertFalse(remove_cached_compiler(self.data, self.name))
        self.marker.unlink()
        self.assertFalse(remove_cached_compiler(self.data, self.name))
        self.assertEqual(compiler_storage(self.data, self.name, other), other)
        self.assertTrue((self.folder / "bin/clang.exe").exists())

    def test_preserve_other_versions_and_resume_download(self):
        cache = self.folder.parent
        partial = cache / (Path(self.pin["url"]).name + ".part")
        partial.touch()
        self.assertEqual(cached_compiler(self.data, self.name), self.folder)
        self.assertTrue(remove_cached_compiler(self.data, self.name))
        self.assertTrue(partial.exists())
        self.assertEqual(compiler_storage(self.data, self.name, self.data / "work"), self.data)


class PrepareTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.gettempdir()) / ("pmcs-prep-" + uuid.uuid4().hex)
        self.pkg = self.root / "pkg"
        self.data = self.root / "data"
        self.game = self.root / "game"
        for d in (self.pkg / "sdk/pmcs/bin", self.game / "code", self.game / "content", self.game / "meta"):
            d.mkdir(parents=True)
        self.digest = hashlib.sha256(b"fixture").hexdigest()
        (self.pkg / "sdk/manifest.json").write_text(json.dumps({"version": "v0.2.0-beta"}))
        (self.pkg / "sdk/pmcs/rpx.sha256").write_text(self.digest)
        (self.pkg / "sdk/pmcs" / EXE).write_bytes(b"runtime")
        (self.game / "code/main.rpx").write_bytes(b"fixture")
        (self.game / "content/file").write_bytes(b"data")
        (self.game / "meta/meta.xml").write_text("<menu><title_id>000500001F600B00</title_id></menu>")
        self.addCleanup(shutil.rmtree, self.root, ignore_errors=True)

    def test_prepare_wrong_input(self):
        lines = []
        rc = prepare(self.pkg, self.data, str(self.root / "missing"), say=lines.append)
        self.assertEqual(rc, 1)
        self.assertTrue(any(line.startswith("wrong-input game ") for line in lines), lines)

    def test_prepare_install_and_already_built_with_kept_copy(self):
        lines = []
        rc = prepare(self.pkg, self.data, str(self.game), say=lines.append)
        self.assertEqual(rc, 0, lines)
        self.assertEqual(lines[-1], "progress 1 Ready to play")
        self.assertTrue((self.data / "install.json").is_file())
        self.assertTrue((self.data / EXE).is_file())

        # Repeat with original copy path -> fast path
        lines2 = []
        self.assertEqual(prepare(self.pkg, self.data, str(self.game), say=lines2.append), 0)
        self.assertEqual(lines2[-1], "progress 1 Already built")

        # Repeat with no --game argument (keeps_copy: true) -> fast path
        shutil.rmtree(self.game)
        lines3 = []
        self.assertEqual(prepare(self.pkg, self.data, None, say=lines3.append), 0)
        self.assertEqual(lines3[-1], "progress 1 Already built")

    def test_prepare_cleans_cancelled_leftovers(self):
        (self.data / "bin").mkdir(parents=True)
        stale_tmp = self.data / ("a" * 32 + ".tmp")
        stale_bin_tmp = self.data / "bin" / ("b" * 32 + ".tmp")
        stale_build = self.data / "build-deadbeef"
        keep_file = self.data / "save_keep.bin"
        stale_tmp.write_bytes(b"x")
        stale_bin_tmp.write_bytes(b"y")
        stale_build.mkdir()
        (stale_build / "part").write_bytes(b"z")
        keep_file.write_bytes(b"ok")
        remove_leftovers(self.data)
        self.assertFalse(stale_tmp.exists())
        self.assertFalse(stale_bin_tmp.exists())
        self.assertFalse(stale_build.exists())
        self.assertTrue(keep_file.exists())

    def test_prepare_with_synthetic_wua(self):
        import test_wua
        region = builds.by_name("CNFE01")
        wua_path = self.root / "game.wua"
        meta = (f"<menu><title_id>{region.title_id}</title_id>"
                "<title_version>16</title_version></menu>").encode()
        zw = test_wua._ZWriter()
        zw.add(f"{region.title_id}_v16/code/main.rpx", b"fixture")
        zw.add(f"{region.title_id}_v16/meta/meta.xml", meta)
        zw.add(f"{region.title_id}_v16/content/file", b"data")
        wua_path.write_bytes(zw.finish())
        lines = []
        rc = prepare(self.pkg, self.data, str(wua_path), say=lines.append)
        self.assertEqual(rc, 0, lines)
        self.assertEqual(lines[-1], "progress 1 Ready to play")
        lines2 = []
        self.assertEqual(prepare(self.pkg, self.data, str(wua_path), say=lines2.append), 0)
        self.assertEqual(lines2[-1], "progress 1 Already built")


if __name__ == "__main__":
    unittest.main()
