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
from pmcs_setup import (DEFAULT_SETTINGS, EXE, cached_compiler, compiler_storage, default_data_dir,
                        install, prepare, read_initial_settings, remove_cached_compiler,
                        remove_leftovers, switch_storage, validate, wizard, write_initial_settings)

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


class SettingsAndStorageTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.gettempdir()) / ("pmcs-stg-" + uuid.uuid4().hex)
        self.pkg = self.root / "pkg"
        self.appdata = self.root / "localappdata" / "Recolored"
        self.pkg.mkdir(parents=True)
        self.addCleanup(shutil.rmtree, self.root, ignore_errors=True)

    def test_default_data_dir_modes(self):
        with patch.dict(os.environ, {"LOCALAPPDATA": str(self.root / "localappdata"), "RECOMPLAUNCHER_DATA": ""}):
            self.assertEqual(default_data_dir(self.pkg), self.appdata)
            (self.pkg / "portable.txt").write_text("portable\n", encoding="utf-8")
            self.assertEqual(default_data_dir(self.pkg), self.pkg.resolve() / "data-pmcs")
            with patch.dict(os.environ, {"RECOMPLAUNCHER_DATA": str(self.root / "override")}):
                self.assertEqual(default_data_dir(self.pkg), self.root / "override")

    def test_read_and_write_initial_settings(self):
        data = self.pkg / "data-pmcs"
        self.assertEqual(read_initial_settings(data), DEFAULT_SETTINGS)
        self.assertEqual(DEFAULT_SETTINGS["backgroundShaders"], "fast")

        # Seed existing unrelated settings.ini key and controls.json bindings
        user = data / "user"
        user.mkdir(parents=True)
        (user / "settings.ini").write_text(
            "# comment\ncustomKey=hello\nresScale=1\nbackgroundShaders=all\n",
            encoding="utf-8",
        )
        (user / "controls.json").write_text(json.dumps({
            "version": 2,
            "shortcuts_version": 3,
            "controller": {"a": "b"},
            "options": {"format": 2, "stick_deadzone": 0.2},
        }), encoding="utf-8")

        write_initial_settings(data, {
            "tvFullScreen": "1",
            "resScale": "2",
            "aspectMode": "3",
            "pmcsHdUi": "0",
            "pmcsNativeFps": "120",
            "backgroundShaders": "fast",
            "button_prompts": "playstation",
        })
        ini = (user / "settings.ini").read_text(encoding="utf-8")
        self.assertIn("customKey=hello", ini)
        self.assertIn("# comment", ini)
        self.assertIn("resScale=2", ini)
        self.assertIn("backgroundShaders=fast", ini)

        ctrl = json.loads((user / "controls.json").read_text(encoding="utf-8"))
        self.assertEqual(ctrl["controller"], {"a": "b"})
        self.assertEqual(ctrl["options"]["stick_deadzone"], 0.2)
        self.assertEqual(ctrl["options"]["button_prompts"], "playstation")

        # Setting back to auto removes button_prompts
        write_initial_settings(data, {"button_prompts": "auto"})
        ctrl2 = json.loads((user / "controls.json").read_text(encoding="utf-8"))
        self.assertNotIn("button_prompts", ctrl2["options"])

        # Fresh controls.json creation when absent
        (user / "controls.json").unlink()
        write_initial_settings(data, {"button_prompts": "playstation"})
        fresh = json.loads((user / "controls.json").read_text(encoding="utf-8"))
        self.assertEqual(fresh, {
            "version": 2,
            "shortcuts_version": 3,
            "options": {"format": 2, "button_prompts": "playstation"},
        })

    def test_switch_storage_and_wizard_commands(self):
        with patch.dict(os.environ, {"LOCALAPPDATA": str(self.root / "localappdata"), "RECOMPLAUNCHER_DATA": ""}):
            pdir = self.pkg.resolve() / "data-pmcs"
            (self.pkg / "portable.txt").write_text("portable\n", encoding="utf-8")
            (self.pkg / "sdk/pmcs/bin").mkdir(parents=True)
            (self.pkg / "sdk/manifest.json").write_text(json.dumps({"version": "v0.2.2-beta"}))
            (self.pkg / "sdk/pmcs/rpx.sha256").write_text("0" * 64)
            (self.pkg / "sdk/pmcs" / EXE).write_bytes(b"exe")

            # Seed portable install
            (pdir / "bin").mkdir(parents=True)
            (pdir / EXE).write_bytes(b"game-exe")
            (pdir / "save").mkdir()
            (pdir / "save/slot.sav").write_bytes(b"save-data")
            (pdir / "install.json").write_text(json.dumps({"version": "v0.2.2-beta", "exe": EXE, "game_dir": "game"}))

            # Welcome-style toggle without migration
            target, warn = switch_storage(self.pkg, pdir, False, migrate=False)
            self.assertEqual(target, self.appdata.resolve())
            self.assertFalse((self.pkg / "portable.txt").exists())
            self.assertTrue((pdir / "save/slot.sav").is_file())
            self.assertEqual(warn, "")

            # Switch back to portable without migration
            target, _ = switch_storage(self.pkg, self.appdata, True, migrate=False)
            self.assertEqual(target, pdir)
            self.assertTrue((self.pkg / "portable.txt").is_file())

            # Wizard save_settings + set_storage with migration
            reqs = "\n".join([
                json.dumps({"cmd": "save_settings", "id": 1, "settings": {"resScale": "1.5", "button_prompts": "playstation"}}),
                json.dumps({"cmd": "set_storage", "id": 2, "portable": False, "migrate": True, "replace": False}),
            ]) + "\n"
            events = []
            with patch("sys.stdin", io.StringIO(reqs)):
                self.assertEqual(wizard(self.pkg, pdir, events.append, storage_locked=False), 0)
            self.assertEqual(events[0]["event"], "hello")
            self.assertTrue(events[0]["portable"])
            self.assertEqual(events[1]["cmd"], "save_settings")
            self.assertTrue(events[1]["ok"])
            self.assertEqual(events[1]["settings"]["resScale"], "1.5")
            self.assertEqual(events[1]["settings"]["button_prompts"], "playstation")
            self.assertEqual(events[2]["cmd"], "set_storage")
            self.assertTrue(events[2]["ok"])
            self.assertFalse(events[2]["portable"])
            self.assertFalse((self.pkg / "portable.txt").exists())
            self.assertTrue((self.appdata / "save/slot.sav").is_file())
            self.assertTrue((self.appdata / "bin/portable.txt").is_file())
            self.assertEqual(read_initial_settings(self.appdata)["button_prompts"], "playstation")

            # Existing destination triggers problem=exists until replace=True
            (pdir / "install.json").parent.mkdir(parents=True, exist_ok=True)
            (pdir / "install.json").write_text(json.dumps({"version": "old"}))
            reqs2 = "\n".join([
                json.dumps({"cmd": "set_storage", "id": 1, "portable": True, "migrate": True, "replace": False}),
                json.dumps({"cmd": "set_storage", "id": 2, "portable": True, "migrate": True, "replace": True}),
            ]) + "\n"
            events2 = []
            with patch("sys.stdin", io.StringIO(reqs2)):
                self.assertEqual(wizard(self.pkg, self.appdata, events2.append, storage_locked=False), 0)
            self.assertFalse(events2[1]["ok"])
            self.assertEqual(events2[1]["problem"], "exists")
            self.assertTrue(events2[2]["ok"])
            self.assertTrue(events2[2]["portable"])
            self.assertTrue(list(self.pkg.glob("data-pmcs-backup-*")))

            # storage_locked refuses set_storage
            events3 = []
            with patch("sys.stdin", io.StringIO(json.dumps({"cmd": "set_storage", "id": 1, "portable": False}) + "\n")):
                self.assertEqual(wizard(self.pkg, pdir, events3.append, storage_locked=True), 0)
            self.assertFalse(events3[1]["ok"])
            self.assertIn("managed by the launcher", events3[1]["message"])

    def test_build_game_without_pkg_portable_txt(self):
        # AppData mode removes pkg/portable.txt; build_game must still stage bin/portable.txt
        from pmcs_setup import build_game
        self.assertFalse((self.pkg / "portable.txt").exists())
        (self.pkg / "SDL3.dll").write_bytes(b"sdl")
        (self.pkg / "sdk/runtime").mkdir(parents=True)
        (self.pkg / "sdk/runtime/libusb-1.0.dll").write_bytes(b"usb")
        (self.pkg / "runtime/assets/sci").mkdir(parents=True)
        (self.pkg / "runtime/assets/sci/language.txt").write_text("en", encoding="utf-8")
        (self.pkg / "tools").mkdir()
        (self.pkg / "tools/build_pmcs.py").write_text("# stub\n", encoding="utf-8")

        data = self.root / "data"
        data.mkdir()
        work = self.root / "work"
        work.mkdir()
        (work / "bin").mkdir()
        (work / EXE).write_bytes(b"built")

        class _FakeProc:
            def __init__(self):
                self.stdout = io.StringIO("PMCS_LINK\n")
                self.returncode = 0
            def __enter__(self): return self
            def __exit__(self, *a): pass

        class _FakeResult:
            returncode = 0
            stdout = json.dumps({"version": "v0.2.2-beta"}).encode()

        with patch("pmcs_setup.subprocess.Popen", return_value=_FakeProc()), \
             patch("pmcs_setup.subprocess.run", return_value=_FakeResult()):
            stage = build_game(self.pkg, data, data / "game", {"version": "v0.2.2-beta"}, lambda e: None, self.root, work)
        self.assertTrue((stage / "bin/portable.txt").is_file())


class ShaderPrebuildIntegrationTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(tempfile.TemporaryDirectory())).resolve()
        self.pkg = self.root / "pkg"
        self.data = self.root / "data"
        self.game = self.root / "game"
        for d in (self.pkg / "sdk/pmcs/bin", self.pkg / "tools/installer", self.game / "code",
                  self.game / "content/shaders", self.game / "meta"):
            d.mkdir(parents=True)
        self.digest = hashlib.sha256(b"fixture").hexdigest()
        (self.pkg / "sdk/manifest.json").write_text(json.dumps({"version": "v0.2.2-beta"}))
        (self.pkg / "sdk/pmcs/rpx.sha256").write_text(self.digest)
        (self.pkg / "sdk/pmcs" / EXE).write_bytes(b"runtime")
        (self.game / "code/main.rpx").write_bytes(b"fixture")
        (self.game / "content/shaders/aa.bfsha.lz").write_bytes(b"dummy")
        (self.game / "meta/meta.xml").write_text("<menu><title_id>000500001F600B00</title_id></menu>")

    def test_no_template_skips_shader_step_cleanly(self):
        events = []
        result = install(self.pkg / "sdk/pmcs", self.data, self.game, "000500001F600B00",
                         "v0.2.2-beta", digest=self.digest, emit=events.append, shader_pkg=self.pkg)
        self.assertNotIn("shader_prebuild", result)
        self.assertFalse((self.data / "user/shader-prebuild").exists())
        plan = next(e for e in events if e["event"] == "plan")
        self.assertNotIn("shaders", [s["id"] for s in plan["steps"]])

        # prepare() fast path also stays clean without template
        lines = []
        self.assertEqual(prepare(self.pkg, self.data, str(self.game), say=lines.append), 0)
        self.assertEqual(lines[-1], "progress 1 Already built")
        self.assertFalse((self.data / "user/shader-prebuild").exists())

    def test_template_present_runs_shader_step_and_is_nonfatal(self):
        tpl = self.pkg / "tools/shadercache/template.bin"
        tpl.parent.mkdir(parents=True)
        tpl.write_bytes(b"WWHT0003-fixture")
        events = []
        with patch("shader_prebuild.prepare", return_value={"status": "ready"}) as prep_mock:
            result = install(self.pkg / "sdk/pmcs", self.data, self.game, "000500001F600B00",
                             "v0.2.2-beta", digest=self.digest, emit=events.append, shader_pkg=self.pkg)
        self.assertEqual(result["shader_prebuild"]["status"], "ready")
        plan = next(e for e in events if e["event"] == "plan")
        self.assertIn("shaders", [s["id"] for s in plan["steps"]])
        self.assertIn({"event": "step", "id": "shaders"}, events)
        prep_mock.assert_called_once()
        args, kwargs = prep_mock.call_args
        self.assertEqual(args[3], (self.data / "user/shader-prebuild").resolve())
        self.assertEqual(kwargs["renderers"], ["vulkan"])
        launcher = json.loads((self.data / "user/shader-prebuild/launcher.json").read_text(encoding="utf-8"))
        self.assertEqual(launcher["template"], str(tpl.resolve()))

        # Failure in shader_prebuild.prepare is non-fatal
        with patch("shader_prebuild.prepare", side_effect=RuntimeError("boom")):
            result2 = install(self.pkg / "sdk/pmcs", self.data, self.game, "000500001F600B00",
                              "v0.2.2-beta", digest=self.digest, emit=events.append, shader_pkg=self.pkg)
        self.assertEqual(result2["shader_prebuild"]["status"], "failed")
        self.assertIn("boom", result2["shader_prebuild"]["message"])
        self.assertTrue((self.data / "install.json").is_file())

    def test_wizard_forwards_skip_and_cancel(self):
        tpl = self.pkg / "tools/shadercache/template.bin"
        tpl.parent.mkdir(parents=True)
        tpl.write_bytes(b"WWHT0003-fixture")
        cancel_file = self.root / "cancel.flag"
        req = json.dumps({
            "cmd": "install",
            "id": 1,
            "path": str(self.game),
            "skip_shader_prebuild": True,
            "shader_prebuild_cancel": str(cancel_file),
        }) + "\n"
        events = []
        with patch("sys.stdin", io.StringIO(req)), \
             patch("pmcs_setup.install", return_value={"ok": True}) as inst_mock:
            self.assertEqual(wizard(self.pkg, self.data, events.append), 0)
        _, kwargs = inst_mock.call_args
        self.assertTrue(kwargs["skip_shader_prebuild"])
        self.assertEqual(kwargs["shader_prebuild_cancel"], str(cancel_file))
        self.assertEqual(kwargs["shader_pkg"], self.pkg)

    def test_launcher_json_written_when_shaderprep_exists_without_template(self):
        (self.pkg / "tools/shaderprep.py").write_text("# stub\n", encoding="utf-8")
        result = install(self.pkg / "sdk/pmcs", self.data, self.game, "000500001F600B00",
                         "v0.2.2-beta", digest=self.digest, shader_pkg=self.pkg)
        self.assertNotIn("shader_prebuild", result)
        launcher_path = self.data / "user/shader-prebuild/launcher.json"
        self.assertTrue(launcher_path.is_file())
        launcher = json.loads(launcher_path.read_text(encoding="utf-8"))
        self.assertEqual(launcher["package"], str(self.pkg.resolve()))
        self.assertEqual(launcher["template"], "")


if __name__ == "__main__":
    unittest.main()
