"""Run after package_release.py. Set PMCS_GAME_DIR for the full Windows install and boot test."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
from zipfile import ZipFile

from package_release import LAUNCHER, OUTPUT, REGIONS, ROOT, VERSION, host_input, sha256

ARCHIVE = OUTPUT / f"Recolored-{VERSION}-windows-x86_64.zip"


class PortableTests(unittest.TestCase):
    def test_no_guest_inputs(self):
        for path in ("build/pmcs/guest/CNFE01/code_000.o", "build/gen/table.c",
                     "build/release-host/CNFE01/guest/CNFE01/imports.o", "sdk/pmcs/bin/recolored.exe",
                     "sdk/obj/table.obj", "sdk/obj/../code_000.obj", "sdk/pmcs/runtime/assets/pmcs/spirv.bin"):
            with self.subTest(path=path), self.assertRaises(ValueError):
                host_input(path, "CNFE01")

    def test_archive(self):
        self.assertEqual((OUTPUT / "SHA256SUMS.txt").read_text().split(),
                         [sha256(ARCHIVE.read_bytes()), ARCHIVE.name])
        with ZipFile(ARCHIVE) as z:
            self.assertIsNone(z.testzip())
            names = set(z.namelist())
            self.assertEqual(len(names), len(z.namelist()))
            self.assertEqual({n for n in names if n.lower().endswith(".exe")},
                             {LAUNCHER, "tools/python/python.exe", "tools/python/pythonw.exe"})
            for name in names:
                self.assertFalse(name.startswith(("data/", "data-pmcs/", "build/", "sdk/pmcs/")), name)
                if name == "tools/shadercache/template.bin":
                    sys.path.insert(0, str(ROOT / "tools/release"))
                    try:
                        import guard
                    finally:
                        sys.path.pop(0)
                    problems = []
                    guard.check_entry(name, z.read(name), problems)
                    self.assertEqual(problems, [], problems)
                    continue
                self.assertNotRegex(name.lower(), r"(\.(rpx|wux|wud|wua|key|bin|recipes|c)$|/(code_\d+|table|imports)\.o)")
            sdk = json.loads(z.read("sdk/manifest.json"))
            self.assertEqual(sdk["version"], VERSION)
            self.assertEqual(set(sdk["regions"]), set(REGIONS))
            shared = "sdk/host/shared/sdk_support.a"
            self.assertEqual({n for n in names if n.endswith("/sdk_support.a")}, {shared})
            self.assertEqual({n for n in names if Path(n).name == "SDL3.dll"}, {"SDL3.dll"})
            self.assertIn("sdk/runtime/libusb-1.0.dll", names)
            self.assertIn("recomplauncher.json", names)
            rl = json.loads(z.read("recomplauncher.json"))
            self.assertEqual(rl["format"], 1)
            self.assertEqual(rl["repo"], "Flunnk/Recolored")
            for args in sdk["regions"].values():
                self.assertEqual(args.count(shared), 1)
                self.assertEqual(args.count("{gamecode}"), 1)
                self.assertEqual(args.count("{out}"), 1)
                for path in args:
                    if not path.startswith(("-", "{")):
                        self.assertIn(path, names)

    @unittest.skipUnless(os.name == "nt", "Windows host link")
    def test_regional_links(self):
        """Link each packaged host against empty tables, without a game or installer cache."""
        with tempfile.TemporaryDirectory(prefix="Recolored link ") as tmp:
            root = Path(tmp)
            with ZipFile(ARCHIVE) as z:
                z.extractall(root)
            sdk = json.loads((root / "sdk/manifest.json").read_text())
            tools = ROOT / "data/toolchain" / (sdk["toolchain"] + "-ucrt-x86_64") / "bin"
            cxx = tools / "x86_64-w64-mingw32-clang++.exe"
            if not cxx.is_file():
                self.skipTest("local LLVM-MinGW toolchain unavailable")
            # Only these four direct guest calls are outside the runtime's
            # fallback stubs. They must never execute in --build-identity.
            calls = {
                "CNFE01": ("0226DBCC", "0225A598", "02261BF4", "02413868"),
                "CNFP01": ("0226DC58", "0225A624", "02261C80", "02413944"),
            }
            tables = (
                '#include "recomp_table.h"\n'
                'const RecompEntry g_recomp_funcs[] = {{0}};\n'
                'const RecompImport g_recomp_imports[] = {{0}};\n'
                'const unsigned g_recomp_func_count = 0, g_recomp_import_count = 0;\n'
                'const uint32_t g_recomp_entry_point = 0;\n')
            shutil.copyfile(root / "sdk/runtime/libusb-1.0.dll", root / "libusb-1.0.dll")
            for region, args in sdk["regions"].items():
                with self.subTest(region=region):
                    (root / "stub.c").write_text(tables + "".join(
                        f"void f_{addr}(Cpu *c) {{ __builtin_trap(); }}\n" for addr in calls[region]))
                    subprocess.run([tools / "x86_64-w64-mingw32-clang.exe", "-Isdk/include",
                                    "-c", "stub.c", "-o", "stub.o"], cwd=root, check=True)
                    args[args.index("{gamecode}")] = "stub.o"
                    args[args.index("{out}")] = region + ".exe"
                    (root / "link.rsp").write_text("\n".join(f'"{arg}"' for arg in args))
                    subprocess.run([cxx, "@link.rsp"], cwd=root, check=True)
                    info = subprocess.check_output([root / (region + ".exe"), "--build-identity"],
                                                   cwd=root, timeout=30)
                    self.assertEqual(json.loads(info)["version"], VERSION)

    @unittest.skipUnless(os.name == "nt", "Windows launcher")
    def test_setup(self):
        env = {k: v for k, v in os.environ.items()
               if not k.startswith(("WWHD", "PMCS", "VULKAN", "SDL", "PYTHON"))}
        env["PATH"] = os.pathsep.join([os.path.join(env["SYSTEMROOT"], "System32"), env["SYSTEMROOT"]])
        with tempfile.TemporaryDirectory(prefix="Recolored á ") as tmp:
            root = Path(tmp) / "Recolored"
            with ZipFile(ARCHIVE) as z:
                z.extractall(root)
            subprocess.run([root / LAUNCHER, "--self-test"], cwd=root, check=True, timeout=90,
                           env=dict(env, SDL_VIDEO_DRIVER="offscreen"))
            game = os.getenv("PMCS_GAME_DIR")
            if not game:
                return
            # Use a disposable source so the test never renames the supplied dump.
            source = Path(tmp) / "Loadiine"
            for folder in ("code", "content", "meta"):
                shutil.copytree(Path(game) / folder, source / folder)
            game = str(source)
            requests = [dict(cmd="probe", id=1, path=game),
                        dict(cmd="install", id=2, path=game, source="folder"), dict(cmd="quit")]
            result = subprocess.run([root / "tools/python/python.exe", "-X", "utf8",
                                     "tools/installer/setup.py", "--gui-protocol"],
                                    cwd=root, env=env, check=True, encoding="utf-8", stdout=subprocess.PIPE,
                                    input="".join(json.dumps(r) + "\n" for r in requests))
            events = [json.loads(line) for line in result.stdout.splitlines()]
            self.assertEqual([e["ok"] for e in events if e["event"] == "reply"], [True, True], events[-10:])
            data = root / "data-pmcs"
            state = json.loads((data / "install.json").read_text(encoding="utf-8"))
            self.assertEqual(state["version"], VERSION)
            self.assertFalse(list(data.glob("build-*")))
            self.assertFalse((data / "toolchain").exists())
            self.assertFalse(list((root / "tools").rglob("__pycache__")))
            self.assertIn({"event": "step", "id": "cleanup"}, events)
            self.assertFalse(events[-1]["cleanup_warning"])
            self.assertEqual(state["game_dir"], "game")
            self.assertEqual(Path(events[-1]["game_dir"]), (data / "game").resolve())
            self.assertFalse((source / "code/main.rpx").samefile(data / "game/code/main.rpx"))
            source.rename(Path(tmp) / "offline")
            root = root.rename(Path(tmp) / "Moved á")
            data = root / "data-pmcs"
            exe = data / state["exe"]
            stamp = exe.stat().st_mtime_ns
            boot_env = dict(env, WWHD_HIDDEN_WINDOWS="1", WWHD_NO_HOST_INPUT="1", WWHD_NO_GAMEPAD="1",
                            SDL_AUDIO_DRIVER="dummy", WWHD_EXIT_AT_FRAME="180",
                            WWHD_USER_DIR=str(data / "user"), PMCS_SESSION_LOG=str(root / "latest.log"))
            subprocess.run([root / LAUNCHER], cwd=root, env=boot_env, timeout=60, check=True)
            for _ in range(180):
                log = (root / "latest.log").read_text(encoding="utf-8", errors="replace")
                if "game frames" in log:
                    break
                time.sleep(1)
            self.assertEqual(stamp, exe.stat().st_mtime_ns)
            self.assertRegex(log, r"\d+ game frames")
            self.assertIn("data-pmcs/game/code/main.rpx", log.replace("\\", "/"))
            self.assertIn("renderer: Vulkan", log)


if __name__ == "__main__":
    unittest.main()
