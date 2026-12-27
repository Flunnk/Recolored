"""Loadiine validation and installation for the local PMCS Windows build."""
import filecmp
import hashlib
import json
import os
from pathlib import Path
import shutil
import stat
import subprocess
import sys
import tempfile
import uuid
import xml.etree.ElementTree as ET

TITLE_IDS = {"000500001F600B00", "000500001F600A00", "00050000101F6000", "00050000101F5F00"}
EXE = "bin/recolored.exe"
GAME = "game"
GAME_DIRS = ("code", "content", "meta")


def validate(path, digest):
    if not path:
        raise ValueError("Choose the extracted Paper Mario: Color Splash folder.")
    root = Path(path).resolve()
    if root.name.lower() == "main.rpx" and root.is_file():
        root = root.parent
    if root.name.lower() == "code" and not (root / "code").is_dir():
        root = root.parent
    rpx = root / "code/main.rpx"
    if not rpx.is_file():
        raise ValueError("Missing code/main.rpx. Choose your Paper Mario: Color Splash folder.")
    for name in ("content", "meta"):
        if not (root / name).is_dir() or not any((root / name).iterdir()):
            raise ValueError(f"Missing or empty {name} folder.")
    ids = set()
    for name in ("meta/meta.xml", "code/app.xml"):
        xml = root / name
        if not xml.exists() and name == "code/app.xml":
            continue
        tree = ET.parse(xml)
        values = {(e.text or "").strip().upper().replace("-", "") for e in tree.iter()
                  if e.tag.split("}")[-1] == "title_id"}
        if not values or not values <= TITLE_IDS:
            raise ValueError(f"Missing or unsupported Paper Mario: Color Splash title ID in {name}.")
        ids.update(values)
    if len(ids) != 1:
        raise ValueError("The title IDs in code/app.xml and meta/meta.xml do not match.")
    actual = hashlib.sha256(rpx.read_bytes()).hexdigest()
    if digest is None:
        from builds import by_sha256
        region = by_sha256(actual)
        if not region or region.name not in ("CNFE01", "CNFP01"):
            raise ValueError("Unsupported main.rpx. Use an unmodified USA (CNFE01) or EUR (CNFP01) dump.")
        if region.title_id not in ids:
            raise ValueError(f"The title ID does not match the {region.name} main.rpx.")
    elif actual != digest:
        raise ValueError("This main.rpx differs from the compiled PMCS build. Use the matching dump for this executable.")
    return root, ids.pop()


def publish(dest, source=None, state=None):
    stage = dest.with_name(uuid.uuid4().hex + ".tmp")
    try:
        if source is not None:
            shutil.copyfile(source, stage)
        else:
            stage.write_text(json.dumps(state, indent=2, ensure_ascii=False), encoding="utf-8")
        stage.replace(dest)
    finally:
        stage.unlink(missing_ok=True)


def game_files(root):
    # Never follow a junction back into the destination or outside the dump.
    pending = [Path(name) for name in GAME_DIRS]
    while pending:
        rel = pending.pop()
        path = root / rel
        info = path.lstat()
        if stat.S_ISLNK(info.st_mode) or getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT:
            raise ValueError(f"Game files must be local files, not links: {path}")
        if stat.S_ISDIR(info.st_mode):
            pending.extend(rel / child.name for child in path.iterdir())
            yield rel, None
        elif stat.S_ISREG(info.st_mode):
            yield rel, info.st_size
        else:
            raise ValueError(f"Unsupported game file: {path}")


def copy_game(source, target, emit):
    files = list(game_files(source))
    total = sum(size or 0 for _, size in files)
    if shutil.disk_usage(target.parent).free < total:
        raise ValueError(f"Not enough space for the game copy. Free at least {total / 2**30:.2f} GiB "
                         "on the installation drive and try again.")
    done = 0
    last = -1
    for rel, size in files:
        src, dst = source / rel, target / rel
        if size is None:
            dst.mkdir(parents=True)
            continue
        shutil.copyfile(src, dst)
        # Compare actual bytes, including files with identical timestamps and sizes.
        with src.open("rb") as original, dst.open("rb") as copied:
            while True:
                chunk = original.read(1024 * 1024)
                if chunk != copied.read(1024 * 1024):
                    raise ValueError(f"Game copy verification failed: {rel}")
                if not chunk:
                    break
        done += size
        percent = done * 100 // max(total, 1)
        if emit and percent != last:
            emit(dict(event="progress", done=done, total=total, detail=f"{percent}%"))
            last = percent


def install_runtime(package, data):
    # Preserve saves, settings and live shader caches.
    for source in package.rglob("*"):
        if not source.is_file() or source == package / "rpx.sha256":
            continue
        # A local rebuild can leave previous versioned runtimes in bin.
        # Publish only the selected game binary and leave older installs alone.
        if source.match("pmcs-v*.exe") and source != package / EXE:
            continue
        dest = data / source.relative_to(package)
        dest.parent.mkdir(parents=True, exist_ok=True)
        if dest.exists() and (dest.samefile(source) or filecmp.cmp(dest, source, shallow=False)):
            continue
        if dest.exists() and dest.name.endswith(".recipes") and dest.stat().st_size >= source.stat().st_size:
            continue
        publish(dest, source=source)


def compiler_pin(name):
    pins = json.loads(Path(__file__).with_name("toolchains.json").read_text(encoding="utf-8"))
    tc = pins["toolchains"].get(name)
    if (tc and tc["kind"] == "llvm-mingw" and tc["dir"] == name + "-ucrt-x86_64"
            and Path(tc["dir"]).name == tc["dir"]):
        return tc
    return None


def cached_compiler(data, name):
    """Recognize only the pinned Windows compiler unpacked by get_toolchain."""
    tc = compiler_pin(name)
    if not tc or os.environ.get("WWHD_TOOLCHAIN_DIR"):
        return None
    folder = data / "toolchain" / tc["dir"]
    marker = folder / ".wwhd-toolchain"
    try:
        # Reject redirected folders, including Windows junctions, and linked markers.
        if marker.resolve(strict=True) == marker and marker.read_text(encoding="ascii").strip() == tc["sha256"]:
            return folder
    except (OSError, UnicodeError, RuntimeError):
        pass
    return None


def compiler_storage(data, name, work):
    # Resume the installer's own downloads, but isolate the build if the
    # cache points elsewhere or contains an unmarked compiler.
    cache = data / "toolchain"
    tc = compiler_pin(name)
    if not tc or os.environ.get("WWHD_TOOLCHAIN_DIR") or cache.resolve() != cache:
        return work
    if not cache.exists() or cached_compiler(data, name):
        return data
    archive = Path(tc["url"]).name
    if cache.is_dir() and all(p.name in (archive, archive + ".part") and p.resolve() == p and p.is_file()
                              for p in cache.iterdir()):
        return data
    return work


def remove_cached_compiler(data, name, used_bin=None):
    folder = cached_compiler(data, name)
    if folder is None or (used_bin is not None and used_bin != folder / "bin"):
        return False
    # Never recursively delete the shared toolchain root or a path supplied by the compiler.
    shutil.rmtree(folder)
    try:
        folder.parent.rmdir()  # only if empty
    except OSError:
        pass
    return True


def install(package, data, game, title_id, version, *, digest=None, emit=None, manifest=None, compiler=None):
    """Prepare a complete private copy before switching the active installation.

    A release manifest requests a local build. A package alone installs a developer
    build. With neither, migrate an existing installation without recompiling.
    """
    data, game = data.resolve(), game.resolve()
    dest = data / GAME
    if dest.resolve() != dest or data.is_relative_to(game) or (game != dest and game.is_relative_to(dest)):
        raise ValueError("Choose separate game and installation folders without links or nested copies.")
    data.mkdir(parents=True, exist_ok=True)
    copying = game != dest
    if copying and dest.exists() and not dest.is_dir():
        raise ValueError(f"Expected a folder at {dest}.")
    steps = [("copy", "Copy and verify game files")] if copying else []
    if manifest:
        steps.extend([("compiler", "Prepare LLVM-MinGW"), ("translate", "Translate main.rpx"),
                      ("compile", "Compile game code"), ("app", "Link and verify Recolored"),
                      ("cleanup", "Clean up build files")])
    if emit:
        emit(dict(event="plan", steps=[dict(id=k, title=v) for k, v in steps]))
    warning = ""
    with tempfile.TemporaryDirectory(prefix="build-", dir=data, ignore_cleanup_errors=True) as tmp:
        work = Path(tmp)
        local = work / GAME if copying else dest
        if copying:
            if emit:
                emit(dict(event="step", id="copy"))
            copy_game(game, local, emit)
            if validate(local, digest)[1] != title_id:
                raise ValueError("The source game changed during installation. Please try again.")
        if manifest:
            name = manifest["toolchain"]
            emit(dict(event="step", id="compiler"))
            toolchain = compiler(name, compiler_storage(data, name, work))
            package = build_game(package, data, local, manifest, emit, toolchain, work)
        state = dict(version=version, exe=EXE, game_dir=GAME, title_id=title_id)
        # A previous portable copy may now be the player's only copy. Keep it
        # outside the temporary directory even after a successful region change.
        backup = None
        if copying and dest.exists():
            backup = data / ("game-backup-" + uuid.uuid4().hex)
            dest.rename(backup)
        previous_exe = work / "previous.exe"
        try:
            if copying:
                local.rename(dest)
            if package is not None:
                if (data / EXE).is_file():
                    (data / EXE).rename(previous_exe)
                install_runtime(package, data)
            publish(data / "install.json", state=state)
        except OSError:
            if previous_exe.exists():
                previous_exe.replace(data / EXE)
            if copying and not local.exists():
                dest.rename(local)
            if backup:
                backup.rename(dest)
            raise
        if backup and emit:
            emit(dict(event="log", text=f"Previous game copy retained in {backup}"))
        if manifest:
            emit(dict(event="step", id="cleanup"))
            try:
                if remove_cached_compiler(data, name, toolchain):
                    emit(dict(event="log", text="Removed the downloaded LLVM-MinGW compiler."))
            except (OSError, ValueError) as error:
                warning = f"Could not finish removing LLVM-MinGW: {error}"
    if work.exists():
        warning += f" Some temporary files remain in {work}."
    if warning and emit:
        emit(dict(event="log", text=warning))
    # The GUI needs absolute paths for Play now. Only relative paths go on disk.
    return dict(state, exe=str(data / EXE), game_dir=str(dest), cleanup_warning=warning.strip())


def build_game(pkg, data, game, manifest, emit, toolchain, work):
    emit(dict(event="step", id="translate"))
    cmd = [sys.executable, "-B", "-X", "utf8", "-u", str(pkg / "tools/build_pmcs.py"),
           "--build-game", str(game), str(work), str(toolchain)]
    scratch = work / "tmp"
    scratch.mkdir()
    env = dict(os.environ, TEMP=str(scratch), TMP=str(scratch), TMPDIR=str(scratch))
    log = data / "build.log"
    with log.open("w", encoding="utf-8") as output, subprocess.Popen(
            cmd, cwd=pkg, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
            encoding="utf-8", errors="replace", creationflags=subprocess.CREATE_NO_WINDOW) as child:
        for line in child.stdout:
            output.write(line)
            output.flush()
            if line.startswith("PMCS_COMPILE "):
                _, done, total = line.split()
                if done == "0":
                    emit(dict(event="step", id="compile"))
                emit(dict(event="progress", done=int(done), total=int(total), detail=f"{done}/{total}"))
            elif line.strip() == "PMCS_LINK":
                emit(dict(event="step", id="app"))
            else:
                emit(dict(event="log", text=line.rstrip()))
    if child.returncode:
        raise ValueError(f"Local build failed. See {log} for details.")
    # Stage only the finished binary and its runtime dependencies. Never
    # publish generated sources, object files or a failed installation.
    stage = work / "app"
    (stage / "bin").mkdir(parents=True)
    (work / EXE).replace(stage / EXE)
    # The launcher and the installed game use the same SDL build.
    shutil.copyfile(pkg / "SDL3.dll", stage / "bin/SDL3.dll")
    shutil.copyfile(pkg / "sdk/runtime/libusb-1.0.dll", stage / "bin/libusb-1.0.dll")
    shutil.copyfile(pkg / "portable.txt", stage / "bin/portable.txt")
    sci = Path("runtime/assets/sci/language.txt")
    (stage / sci).parent.mkdir(parents=True)
    shutil.copyfile(pkg / sci, stage / sci)
    result = subprocess.run([stage / EXE, "--build-identity"], cwd=stage,
                            capture_output=True, creationflags=subprocess.CREATE_NO_WINDOW)
    if result.returncode:
        raise ValueError(f"Recolored failed its startup check ({result.returncode}).")
    if json.loads(result.stdout).get("version") != manifest["version"]:
        raise ValueError("Wrong runtime version. Extract the complete release ZIP again.")
    return stage


def wizard(pkg, data, emit, compiler=None):
    pkg, data = Path(pkg).resolve(), Path(data).resolve()
    package = pkg / "sdk/pmcs"
    try:
        manifest = json.loads((pkg / "sdk/manifest.json").read_text(encoding="utf-8"))
        version = manifest["version"]
        portable_build = "regions" in manifest
        digest = None if portable_build else (package / "rpx.sha256").read_text().strip()
        if not portable_build and not (package / EXE).is_file():
            raise ValueError("Missing PMCS runtime in sdk/pmcs. Rebuild the local Windows package.")
    except (OSError, ValueError, KeyError) as error:
        emit(dict(event="fatal", message=str(error)))
        return 1
    installed = None
    try:
        state = json.loads((data / "install.json").read_text(encoding="utf-8"))
        game, tid = validate(data / state["game_dir"], digest)
        if state.get("title_id") == tid and state["exe"] == EXE and (data / EXE).is_file():
            installed = dict(state, exe=str(data / EXE), game_dir=str(game))
    except (OSError, ValueError, KeyError, TypeError, ET.ParseError):
        pass
    emit(dict(event="hello", version=version, platform="windows", portable=True,
              package=str(pkg), data_dir=str(data), installed=installed,
              external_game=bool(installed and state["game_dir"] != GAME),
              cached_compiler=bool(installed and portable_build and cached_compiler(data, manifest.get("toolchain"))),
              game_files=bool(installed), game_dir=installed["game_dir"] if installed else ""))
    for line in sys.stdin:
        req = json.loads(line)
        cmd = req.get("cmd")
        if cmd == "quit":
            break
        reply = dict(event="reply", cmd=cmd, id=req.get("id"), ok=True)
        try:
            if cmd == "remove_toolchain":
                if not installed or not portable_build or not remove_cached_compiler(data, manifest["toolchain"]):
                    raise ValueError("No installer-managed LLVM-MinGW compiler found.")
                emit(reply)
                continue
            path = req.get("path")
            migrate = req.get("source") == "portable"
            if cmd == "install" and (migrate or req.get("source") == "installed"):
                if not installed or (migrate and installed["version"] != version):
                    raise ValueError("Choose your game folder to install this release.")
                path = installed["game_dir"]
            game, tid = validate(path, digest)
            if cmd == "probe":
                reply.update(kind="folder", path=str(game), title="Paper Mario: Color Splash", in_place=game == data / GAME)
            elif cmd == "install":
                if migrate and tid != installed["title_id"]:
                    raise ValueError("The game region changed. Choose the game folder to rebuild.")
                build = portable_build and not migrate
                source = None if migrate else (pkg if build else package)
                installed = install(source, data, game, tid, version, digest=digest, emit=emit,
                                    manifest=manifest if build else None, compiler=compiler)
                reply.update(installed, data_dir=str(data))
            else:
                raise ValueError("Unsupported setup request.")
        except (OSError, ValueError, ET.ParseError) as error:
            reply.update(ok=False, problem="invalid", message=str(error))
        emit(reply)
    return 0
