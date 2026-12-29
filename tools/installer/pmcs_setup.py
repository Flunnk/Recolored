"""Loadiine and .wua validation and installation for the local PMCS Windows build."""
import argparse
import errno
import filecmp
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess
import sys
import tempfile
import uuid
import xml.etree.ElementTree as ET

_INSTALLER_DIR = str(Path(__file__).resolve().parent)
if _INSTALLER_DIR not in sys.path:
    sys.path.insert(0, _INSTALLER_DIR)
_RECOMP_DIR = str(Path(__file__).resolve().parents[1] / "recomp")
if _RECOMP_DIR not in sys.path:
    sys.path.insert(0, _RECOMP_DIR)
import wua  # noqa: E402

TITLE_IDS = {"000500001F600B00", "000500001F600A00", "00050000101F6000", "00050000101F5F00"}
EXE = "bin/recolored.exe"
GAME = "game"
GAME_DIRS = ("code", "content", "meta")
PORTABLE_MARKER = "Keep saves, settings, shader caches, and game files in data-pmcs next to the launcher.\n"
INI_SETTING_KEYS = (
    "tvFullScreen",
    "resScale",
    "aspectMode",
    "pmcsHdUi",
    "pmcsFrameMode",
    "pmcsNativeFps",
    "backgroundShaders",
)
DEFAULT_SETTINGS = {
    "tvFullScreen": "0",
    "resScale": "1",
    "aspectMode": "0",
    "pmcsHdUi": "1",
    "pmcsFrameMode": "0",
    "pmcsNativeFps": "60",
    "backgroundShaders": "fast",
    "button_prompts": "auto",
}
VALID_PROMPTS = {"auto", "original", "xbox", "playstation", "gamecube", "keyboard", "nintendo"}


class StorageExistsError(ValueError):
    """Raised when migrating into a storage folder that already holds an installation."""


def portable_dir(pkg):
    return Path(pkg).resolve() / "data-pmcs"


def appdata_dir():
    if os.name == "nt":
        root = os.environ.get("LOCALAPPDATA") or os.path.expanduser("~\\AppData\\Local")
        return Path(root) / "Recolored"
    if sys.platform == "darwin":
        return Path.home() / "Library/Application Support/Recolored"
    xdg = os.environ.get("XDG_DATA_HOME") or str(Path.home() / ".local/share")
    return Path(xdg) / "Recolored"


def is_portable(pkg):
    return (Path(pkg) / "portable.txt").is_file()


def default_data_dir(pkg):
    env_data = os.environ.get("RECOMPLAUNCHER_DATA", "").strip()
    if env_data:
        return Path(env_data)
    return portable_dir(pkg) if is_portable(pkg) else appdata_dir()


def _parse_title_ids(xml_bytes, name):
    tree = ET.fromstring(xml_bytes)
    values = {(e.text or "").strip().upper().replace("-", "") for e in tree.iter()
              if e.tag.split("}")[-1] == "title_id"}
    if not values or not values <= TITLE_IDS:
        raise ValueError(f"Missing or unsupported Paper Mario: Color Splash title ID in {name}.")
    return values


def _parse_title_version(xml_bytes):
    try:
        tree = ET.fromstring(xml_bytes)
        for e in tree.iter():
            if e.tag.split("}")[-1] == "title_version":
                txt = (e.text or "").strip()
                if txt.isdigit():
                    return int(txt)
                return int(txt, 16)
    except (ET.ParseError, ValueError):
        pass
    return None


def _validate_metadata_and_rpx(meta_bytes, app_bytes, rpx_bytes, digest, *, source_is_wua=False, archive_version=None):
    ids = set(_parse_title_ids(meta_bytes, "meta/meta.xml"))
    if app_bytes is not None:
        ids.update(_parse_title_ids(app_bytes, "code/app.xml"))
    if len(ids) != 1:
        raise ValueError("The title IDs in code/app.xml and meta/meta.xml do not match.")
    actual = hashlib.sha256(rpx_bytes).hexdigest()
    meta_ver = _parse_title_version(meta_bytes)
    eff_ver = archive_version if archive_version is not None else meta_ver
    missing_v16 = source_is_wua and eff_ver is not None and eff_ver < 16
    if digest is None:
        from builds import by_sha256
        region = by_sha256(actual)
        if not region or region.name not in ("CNFE01", "CNFP01"):
            if missing_v16:
                raise ValueError(
                    f"Unsupported main.rpx (found title version v{eff_ver}). "
                    "Recolored requires Paper Mario: Color Splash with update v16 included in the .wua archive."
                )
            raise ValueError("Unsupported main.rpx. Use an unmodified USA (CNFE01) or EUR (CNFP01) dump.")
        if region.title_id not in ids:
            raise ValueError(f"The title ID does not match the {region.name} main.rpx.")
    elif actual != digest:
        if missing_v16:
            raise ValueError(
                f"This .wua archive has title version v{eff_ver}, which lacks the expected v16 update "
                "for the compiled PMCS build."
            )
        raise ValueError("This main.rpx differs from the compiled PMCS build. Use the matching dump for this executable.")
    return ids.pop()


def validate_wua(path, digest):
    if not path:
        raise ValueError("Choose a Paper Mario: Color Splash .wua archive.")
    wua_path = Path(path).resolve()
    if not wua_path.is_file():
        raise ValueError(f"The .wua archive was not found: {wua_path}")
    arc = wua.WuaArchive(wua_path)
    if not arc.has_file("code/main.rpx"):
        raise ValueError("Missing code/main.rpx inside the .wua archive.")
    for name in ("content", "meta"):
        prefix = name + "/"
        if not any(f.path.lower().startswith(prefix) for f in arc.files):
            raise ValueError(f"Missing or empty {name} folder inside the .wua archive.")
    meta_bytes = arc.read_file_bytes("meta/meta.xml")
    if meta_bytes is None:
        raise ValueError("Missing meta/meta.xml inside the .wua archive.")
    app_bytes = arc.read_file_bytes("code/app.xml")
    rpx_bytes = arc.read_file_bytes("code/main.rpx")
    tid = _validate_metadata_and_rpx(
        meta_bytes, app_bytes, rpx_bytes, digest,
        source_is_wua=True, archive_version=arc.effective_version,
    )
    return wua_path, tid, arc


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
    meta_xml = root / "meta/meta.xml"
    if not meta_xml.is_file():
        raise ValueError("Missing meta/meta.xml.")
    app_xml = root / "code/app.xml"
    app_bytes = app_xml.read_bytes() if app_xml.exists() else None
    tid = _validate_metadata_and_rpx(meta_xml.read_bytes(), app_bytes, rpx.read_bytes(), digest)
    return root, tid


def publish(dest, source=None, state=None, text=None):
    dest.parent.mkdir(parents=True, exist_ok=True)
    stage = dest.with_name(uuid.uuid4().hex + ".tmp")
    try:
        if source is not None:
            shutil.copyfile(source, stage)
        elif text is not None:
            stage.write_text(text, encoding="utf-8")
        else:
            stage.write_text(json.dumps(state, indent=2, ensure_ascii=False), encoding="utf-8")
        stage.replace(dest)
    finally:
        stage.unlink(missing_ok=True)


def read_initial_settings(data):
    data = Path(data)
    result = dict(DEFAULT_SETTINGS)
    ini = data / "user/settings.ini"
    try:
        for line in ini.read_text(encoding="utf-8", errors="replace").splitlines():
            if not line or line.startswith("#") or "=" not in line:
                continue
            key, val = line.split("=", 1)
            if key in INI_SETTING_KEYS:
                result[key] = val.strip()
    except OSError:
        pass
    controls = data / "user/controls.json"
    try:
        doc = json.loads(controls.read_text(encoding="utf-8"))
        if isinstance(doc, dict):
            opts = doc.get("options")
            if isinstance(opts, dict):
                prompt = opts.get("button_prompts")
                if isinstance(prompt, str) and prompt in VALID_PROMPTS:
                    result["button_prompts"] = prompt
    except (OSError, ValueError):
        pass
    return result


def write_initial_settings(data, values):
    data = Path(data)
    if not isinstance(values, dict):
        raise ValueError("Invalid settings payload.")
    user_dir = data / "user"
    user_dir.mkdir(parents=True, exist_ok=True)

    ini_updates = {}
    for key in INI_SETTING_KEYS:
        if key in values and values[key] is not None:
            ini_updates[key] = str(values[key]).strip()
    if ini_updates:
        ini = user_dir / "settings.ini"
        lines = []
        seen = set()
        if ini.is_file():
            for raw in ini.read_text(encoding="utf-8", errors="replace").splitlines():
                if raw and not raw.startswith("#") and "=" in raw:
                    k, _ = raw.split("=", 1)
                    if k in ini_updates:
                        lines.append(f"{k}={ini_updates[k]}")
                        seen.add(k)
                        continue
                lines.append(raw)
        else:
            lines.append("# Paper Mario: Color Splash Recompiled settings (settings overlay, Esc or F1)")
        for key in INI_SETTING_KEYS:
            if key in ini_updates and key not in seen:
                lines.append(f"{key}={ini_updates[key]}")
        publish(ini, text="\n".join(lines) + "\n")

    if "button_prompts" in values and values["button_prompts"] is not None:
        prompt = str(values["button_prompts"]).strip().lower()
        if prompt not in VALID_PROMPTS:
            raise ValueError(f"Unsupported button prompt style: {prompt}")
        controls = user_dir / "controls.json"
        if controls.is_file():
            try:
                doc = json.loads(controls.read_text(encoding="utf-8"))
            except (OSError, ValueError):
                doc = None
            if isinstance(doc, dict):
                opts = doc.setdefault("options", {})
                if not isinstance(opts, dict):
                    opts = {}
                    doc["options"] = opts
                if prompt == "auto":
                    opts.pop("button_prompts", None)
                else:
                    opts["button_prompts"] = prompt
                publish(controls, state=doc)
        elif prompt != "auto":
            doc = {
                "version": 2,
                "shortcuts_version": 3,
                "options": {
                    "format": 2,
                    "button_prompts": prompt,
                },
            }
            publish(controls, state=doc)


def _dir_size(path):
    total = 0
    for root, _, files in os.walk(path):
        for name in files:
            try:
                total += (Path(root) / name).lstat().st_size
            except OSError:
                pass
    return total


def _same_volume(src, dst_parent):
    if os.name == "nt":
        return bool(src.drive) and src.drive.lower() == dst_parent.drive.lower()
    try:
        return src.stat().st_dev == dst_parent.stat().st_dev
    except OSError:
        return False


def _ensure_pkg_writable(pkg):
    probe = pkg / (".storage-write-test-" + uuid.uuid4().hex[:8])
    try:
        probe.write_text("ok\n", encoding="utf-8")
        probe.unlink(missing_ok=True)
    except OSError as error:
        raise ValueError(
            f"Cannot update portable mode inside {pkg}: {error}. "
            "Move Recolored to a writable folder first."
        ) from error


def switch_storage(pkg, cur_data, want_portable, *, migrate=False, replace=False):
    pkg = Path(pkg).resolve()
    cur_data = Path(cur_data).resolve()
    target = (portable_dir(pkg) if want_portable else appdata_dir()).resolve()
    marker = pkg / "portable.txt"
    warning = ""

    _ensure_pkg_writable(pkg)

    if cur_data != target and migrate and cur_data.exists():
        if target.is_relative_to(cur_data) or cur_data.is_relative_to(target):
            raise ValueError("Source and destination storage folders must not be nested.")
        if (target / "install.json").is_file() and not replace:
            raise StorageExistsError(
                f"The destination folder already contains an installation: {target}"
            )
        target.parent.mkdir(parents=True, exist_ok=True)
        cross_volume = not _same_volume(cur_data, target.parent)
        if cross_volume:
            needed = _dir_size(cur_data)
            free = shutil.disk_usage(target.parent).free
            if free < needed:
                raise ValueError(
                    f"Not enough free space in {target.parent}. "
                    f"Free at least {needed / 2**30:.2f} GiB and try again."
                )

        backup = None
        if target.exists():
            backup = target.parent / f"{target.name}-backup-{uuid.uuid4().hex[:8]}"
            target.rename(backup)

        try:
            moved = False
            if not cross_volume:
                try:
                    os.replace(cur_data, target)
                    moved = True
                except OSError as err:
                    if getattr(err, "winerror", None) != 17 and err.errno != errno.EXDEV:
                        raise
            if not moved:
                stage = target.parent / f".migrate-{uuid.uuid4().hex[:8]}"
                try:
                    shutil.copytree(cur_data, stage, symlinks=True)
                    for rel in ("install.json", EXE):
                        if (cur_data / rel).is_file() and not (stage / rel).is_file():
                            raise ValueError(f"Migration verification failed: missing {rel}")
                    stage.rename(target)
                except Exception:
                    shutil.rmtree(stage, ignore_errors=True)
                    raise
                try:
                    shutil.rmtree(cur_data)
                except OSError as err:
                    warning = f"Files copied to {target}, but could not remove old folder {cur_data}: {err}"
        except Exception:
            if backup and backup.exists() and not target.exists():
                backup.rename(target)
            raise

        if backup:
            note = f"Previous destination backed up to {backup}"
            warning = f"{warning} {note}".strip() if warning else note

        if (target / "bin").is_dir() and not (target / "bin/portable.txt").is_file():
            publish(target / "bin/portable.txt", text=PORTABLE_MARKER)

    if want_portable:
        publish(marker, text=PORTABLE_MARKER)
    else:
        marker.unlink(missing_ok=True)
    return target, warning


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


def resolve_shader_template(pkg, explicit=None):
    """Locate an optional shader template file without failing when absent."""
    if explicit:
        return Path(explicit).expanduser().resolve()
    env = os.environ.get("WWHD_SHADER_TEMPLATE")
    if env:
        return Path(env).expanduser().resolve()
    if pkg is not None:
        return Path(pkg).resolve() / "tools/shadercache/template.bin"
    return None


def write_shader_launcher(cache_root, pkg, template=None):
    """Write user/shader-prebuild/launcher.json so in-game export and setup can locate shaderprep.py."""
    cache_root = Path(cache_root).resolve()
    pkg = Path(pkg).resolve()
    payload = {
        "schema": 1,
        "python": sys.executable,
        "package": str(pkg),
        "helper": str(pkg / "tools/installer/shader_prebuild.py"),
        "template": str(Path(template).resolve()) if template is not None else "",
    }
    try:
        cache_root.mkdir(parents=True, exist_ok=True)
        publish(cache_root / "launcher.json", state=payload)
    except OSError:
        pass


def prepare_shaders_nonfatal(game, template, executable, cache_root, pkg, *, emit=None, skip=False, cancel=None):
    """Prepare Vulkan shader caches when a template is available; never abort setup on failure."""
    try:
        import shader_prebuild
        cache_root = Path(cache_root).resolve()
        pkg = Path(pkg).resolve()
        template = Path(template).resolve()
        try:
            cache_root.mkdir(parents=True, exist_ok=True)
            shader_prebuild.atomic_json(cache_root / "launcher.json", {
                "schema": 1,
                "python": sys.executable,
                "package": str(pkg),
                "helper": str(pkg / "tools/installer/shader_prebuild.py"),
                "template": str(template),
            })
        except OSError as error:
            if emit:
                emit(dict(event="log", text=f"Shader preparation launcher unavailable: {error}"))
        last_phase = [None]

        def progress(text, fraction=None):
            if not emit:
                return
            if fraction is None:
                emit(dict(event="progress", done=0, total=0, detail=text))
            else:
                emit(dict(event="progress", done=int(round(1000 * fraction)), total=1000, detail=text))
            phase = text.split(":", 1)[0]
            if phase != last_phase[0]:
                last_phase[0] = phase
                emit(dict(event="log", text=text))

        def log(line):
            if emit and line:
                emit(dict(event="log", text=str(line)))

        return shader_prebuild.prepare(
            game, template, executable, cache_root, pkg,
            renderer="vulkan", renderers=["vulkan"],
            progress=progress, log=log,
            skip=skip, cancel=cancel,
        )
    except Exception as error:
        if emit:
            emit(dict(event="log", text=f"Shader preparation unavailable: {error}. The game can still run."))
        return dict(status="failed", message=str(error))


def install(package, data, game, title_id, version, *, digest=None, emit=None, manifest=None, compiler=None,
            shader_pkg=None, shader_template=None, skip_shader_prebuild=False, shader_prebuild_cancel=None):
    """Prepare a complete private copy before switching the active installation.

    A release manifest requests a local build. A package alone installs a developer
    build. With neither, migrate an existing installation without recompiling.
    """
    data, game = data.resolve(), game.resolve()
    dest = data / GAME
    is_wua = game.is_file() and wua.is_wua_file(game)
    if dest.resolve() != dest or data.is_relative_to(game) or (not is_wua and game != dest and game.is_relative_to(dest)):
        raise ValueError("Choose separate game and installation folders without links or nested copies.")
    data.mkdir(parents=True, exist_ok=True)
    copying = is_wua or game != dest
    if copying and dest.exists() and not dest.is_dir():
        raise ValueError(f"Expected a folder at {dest}.")
    if is_wua:
        steps = [("extract", "Extract and verify .wua archive")]
    elif copying:
        steps = [("copy", "Copy and verify game files")]
    else:
        steps = []
    if manifest:
        steps.extend([("compiler", "Prepare LLVM-MinGW"), ("translate", "Translate main.rpx"),
                      ("compile", "Compile game code"), ("app", "Link and verify Recolored"),
                      ("cleanup", "Clean up build files")])
    effective_pkg = Path(shader_pkg).resolve() if shader_pkg is not None else (
        Path(package).resolve() if manifest and package is not None else None
    )
    tpl = resolve_shader_template(effective_pkg, shader_template)
    has_template = bool(effective_pkg is not None and tpl is not None and tpl.is_file())
    want_shaders = bool(has_template and not skip_shader_prebuild)
    if want_shaders:
        steps.append(("shaders", "Prepare shaders"))
    if emit:
        emit(dict(event="plan", steps=[dict(id=k, title=v) for k, v in steps]))
    warning = ""
    with tempfile.TemporaryDirectory(prefix="build-", dir=data, ignore_cleanup_errors=True) as tmp:
        work = Path(tmp)
        local = work / GAME if copying else dest
        if is_wua:
            if emit:
                emit(dict(event="step", id="extract"))
            arc = wua.WuaArchive(game)
            arc.extract(local, emit=emit)
            if validate(local, digest)[1] != title_id:
                raise ValueError("The .wua archive changed during extraction. Please try again.")
        elif copying:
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
    result = dict(state, exe=str(data / EXE), game_dir=str(dest), cleanup_warning=warning.strip())
    if effective_pkg is not None and (effective_pkg / "tools/shaderprep.py").is_file():
        write_shader_launcher(data / "user/shader-prebuild", effective_pkg, tpl if has_template else None)
    if has_template and (data / EXE).is_file() and dest.is_dir():
        if want_shaders and emit:
            emit(dict(event="step", id="shaders"))
        cancel_fn = (lambda: bool(shader_prebuild_cancel and Path(shader_prebuild_cancel).exists()))
        result["shader_prebuild"] = prepare_shaders_nonfatal(
            dest, tpl, data / EXE, data / "user/shader-prebuild", effective_pkg,
            emit=emit, skip=skip_shader_prebuild, cancel=cancel_fn,
        )
    # The GUI needs absolute paths for Play now. Only relative paths go on disk.
    return result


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
    marker_src = pkg / "portable.txt"
    if marker_src.is_file():
        shutil.copyfile(marker_src, stage / "bin/portable.txt")
    else:
        (stage / "bin/portable.txt").write_text(PORTABLE_MARKER, encoding="utf-8")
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


def wizard(pkg, data, emit, compiler=None, storage_locked=False):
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

    def _wizard_state(cur_data):
        cur_data = Path(cur_data).resolve()
        inst = None
        state_obj = None
        try:
            state_obj = json.loads((cur_data / "install.json").read_text(encoding="utf-8"))
            game, tid = validate(cur_data / state_obj["game_dir"], digest)
            if state_obj.get("title_id") == tid and state_obj["exe"] == EXE and (cur_data / EXE).is_file():
                inst = dict(state_obj, exe=str(cur_data / EXE), game_dir=str(game))
        except (OSError, ValueError, KeyError, TypeError, ET.ParseError):
            pass
        pdir = portable_dir(pkg)
        adir = appdata_dir().resolve()
        port_flag = is_portable(pkg) or cur_data == pdir
        other = adir if port_flag else pdir
        return dict(
            portable=port_flag,
            storage_locked=bool(storage_locked),
            data_dir=str(cur_data),
            portable_dir=str(pdir),
            appdata_dir=str(adir),
            other_has_install=(other / "install.json").is_file(),
            installed=inst,
            external_game=bool(inst and state_obj and state_obj["game_dir"] != GAME),
            cached_compiler=bool(inst and portable_build and cached_compiler(cur_data, manifest.get("toolchain"))),
            game_files=bool(inst),
            game_dir=inst["game_dir"] if inst else "",
            settings=read_initial_settings(cur_data),
        ), inst

    st, installed = _wizard_state(data)
    emit(dict(event="hello", version=version, platform="windows", package=str(pkg), **st))
    for line in sys.stdin:
        req = json.loads(line)
        cmd = req.get("cmd")
        if cmd == "quit":
            break
        reply = dict(event="reply", cmd=cmd, id=req.get("id"), ok=True)
        try:
            if cmd == "save_settings":
                write_initial_settings(data, req.get("settings") or {})
                reply.update(settings=read_initial_settings(data))
                emit(reply)
                continue
            if cmd == "set_storage":
                if storage_locked:
                    raise ValueError("Storage location is managed by the launcher.")
                want_portable = bool(req.get("portable"))
                migrate = bool(req.get("migrate"))
                replace = bool(req.get("replace"))
                data, warning = switch_storage(pkg, data, want_portable, migrate=migrate, replace=replace)
                st, installed = _wizard_state(data)
                reply.update(st)
                if warning:
                    reply["warning"] = warning
                emit(reply)
                continue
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
            use_wua = (not migrate and req.get("source") != "installed" and path and
                       (req.get("source") == "archive" or wua.is_wua_file(path)))
            if use_wua:
                game, tid, arc = validate_wua(path, digest)
            else:
                game, tid = validate(path, digest)
                arc = None
            if cmd == "probe":
                if use_wua:
                    ver = arc.effective_version
                    upd_note = f" + update {arc.update_folder}" if arc.update_folder else ""
                    reply.update(
                        kind="archive",
                        path=str(game),
                        title="Paper Mario: Color Splash",
                        bytes=arc.uncompressed_bytes,
                        message=(
                            f"Cemu .wua archive: Paper Mario: Color Splash ({arc.title_folder}{upd_note}, v{ver}, "
                            f"{arc.uncompressed_bytes / 2**30:.2f} GiB uncompressed). No keys required."
                        ),
                    )
                else:
                    reply.update(kind="folder", path=str(game), title="Paper Mario: Color Splash", in_place=game == data / GAME)
            elif cmd == "install":
                if migrate and tid != installed["title_id"]:
                    raise ValueError("The game region changed. Choose the game folder to rebuild.")
                build = portable_build and not migrate
                source = None if migrate else (pkg if build else package)
                installed = install(
                    source, data, game, tid, version, digest=digest, emit=emit,
                    manifest=manifest if build else None, compiler=compiler,
                    shader_pkg=pkg,
                    shader_template=req.get("shader_template"),
                    skip_shader_prebuild=bool(req.get("skip_shader_prebuild", False)),
                    shader_prebuild_cancel=req.get("shader_prebuild_cancel"),
                )
                reply.update(installed, data_dir=str(data), settings=read_initial_settings(data))
            else:
                raise ValueError("Unsupported setup request.")
        except StorageExistsError as error:
            reply.update(ok=False, problem="exists", message=str(error))
        except (OSError, ValueError, ET.ParseError) as error:
            reply.update(ok=False, problem="invalid", message=str(error))
        emit(reply)
    return 0


def lock(path):
    """Hold an OS-enforced non-blocking lock on path until this process exits."""
    file = open(path, "a+b")
    try:
        if os.name == "nt":
            import msvcrt
            file.seek(0)
            msvcrt.locking(file.fileno(), msvcrt.LK_NBLCK, 1)
        else:
            import fcntl
            fcntl.flock(file, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except OSError:
        file.close()
        return None
    return file


def remove_leftovers(data):
    """Remove unfinished *.tmp files and build-* directories left by cancelled runs."""
    for folder in (data, data / "bin"):
        if not folder.is_dir():
            continue
        for path in folder.glob("*.tmp"):
            if re.fullmatch(r"[0-9a-f]{32}\.tmp", path.name):
                try:
                    path.unlink(missing_ok=True)
                except OSError:
                    pass
    if data.is_dir():
        for entry in data.glob("build-*"):
            if entry.is_dir() and not entry.is_symlink():
                shutil.rmtree(entry, ignore_errors=True)


def _source_matches_installed(game, installed_rpx, use_wua, arc):
    if not installed_rpx.is_file():
        return False
    if game == installed_rpx.parent.parent:
        return True
    if use_wua and arc is not None:
        rpx_bytes = arc.read_file_bytes("code/main.rpx")
        if rpx_bytes is None:
            return False
        return hashlib.sha256(rpx_bytes).hexdigest() == hashlib.sha256(installed_rpx.read_bytes()).hexdigest()
    src_rpx = game / "code/main.rpx"
    return src_rpx.is_file() and filecmp.cmp(src_rpx, installed_rpx, shallow=False)


def prepare(pkg, data, game_path=None, *, say=print, compiler=None):
    """Windowless setup entry point for RecompLauncher (recomplauncher.json).

    Prints UTF-8 ``progress <0-1> <text>`` lines (or ``wrong-input game <reason>`` on bad input)
    and returns 0 when the game is ready.
    """
    pkg, data = Path(pkg).resolve(), Path(data).resolve()
    package = pkg / "sdk/pmcs"
    held = None
    last_progress = [0.0]

    def progress(value, text):
        p = max(last_progress[0], min(0.99, float(value)))
        last_progress[0] = p
        say(f"progress {p:.2f} {text}")

    try:
        manifest = json.loads((pkg / "sdk/manifest.json").read_text(encoding="utf-8"))
        version = manifest["version"]
        portable_build = "regions" in manifest
        digest = None if portable_build else (package / "rpx.sha256").read_text(encoding="utf-8").strip()
        if not portable_build and not (package / EXE).is_file():
            raise ValueError(f"Missing {EXE} in sdk/pmcs. Unzip the release again.")
    except (OSError, ValueError, KeyError) as error:
        say(str(error))
        return 1

    try:
        data.mkdir(parents=True, exist_ok=True)
        held = lock(data / "prepare.lock")
        if held is None:
            say("Another setup is already running in this folder.")
            return 1
        remove_leftovers(data)
        progress(0.02, "Checking your game copy")

        arc = None
        use_wua = False
        rebuilding_kept_copy = not game_path
        if rebuilding_kept_copy:
            kept = data / GAME
            if not kept.is_dir():
                say("wrong-input game Could not find your previously copied game files. "
                    "Pick your .wua archive or extracted Paper Mario: Color Splash folder again.")
                return 1
            try:
                game, tid = validate(kept, digest)
            except (OSError, ValueError, ET.ParseError) as error:
                say(f"wrong-input game {error}")
                return 1
        else:
            use_wua = wua.is_wua_file(game_path)
            try:
                if use_wua:
                    game, tid, arc = validate_wua(game_path, digest)
                else:
                    game, tid = validate(game_path, digest)
            except ET.ParseError:
                say("wrong-input game The game's meta.xml or app.xml cannot be read. Dump the game again.")
                return 1
            except (OSError, ValueError) as error:
                say(f"wrong-input game {error}")
                return 1

        installed_exe = data / EXE
        installed_rpx = data / GAME / "code/main.rpx"
        try:
            current = json.loads((data / "install.json").read_text(encoding="utf-8"))
        except (OSError, ValueError):
            current = None

        if (isinstance(current, dict) and current.get("version") == version and current.get("exe") == EXE
                and current.get("game_dir") == GAME and current.get("title_id") == tid
                and installed_exe.is_file() and _source_matches_installed(game, installed_rpx, use_wua, arc)):
            tpl = resolve_shader_template(pkg)
            if tpl is not None and tpl.is_file() and (pkg / "tools/installer/shader_prebuild.py").is_file():
                def fast_emit(event):
                    if event.get("event") == "progress":
                        total = int(event.get("total", 0) or 0)
                        frac = max(0.0, min(1.0, float(event.get("done", 0)) / total)) if total > 0 else 0.0
                        detail = event.get("detail") or "Preparing shaders"
                        progress(0.05 + 0.94 * frac, detail)
                prepare_shaders_nonfatal(
                    data / GAME, tpl, installed_exe, data / "user/shader-prebuild", pkg, emit=fast_emit
                )
            say("progress 1 Already built")
            return 0

        # Remove install.json before writing so a cancelled build never looks finished.
        (data / "install.json").unlink(missing_ok=True)

        ranges = {
            "extract": (0.05, 0.30, "Extracting and verifying .wua archive"),
            "copy": (0.05, 0.30, "Copying and verifying game files"),
            "compiler": (0.30, 0.45, "Preparing LLVM-MinGW compiler"),
            "translate": (0.45, 0.55, "Translating main.rpx"),
            "compile": (0.55, 0.90, "Compiling game code"),
            "app": (0.90, 0.92, "Linking and verifying Recolored"),
            "cleanup": (0.92, 0.95, "Cleaning up build files"),
            "shaders": (0.95, 0.99, "Preparing shaders"),
        }
        active_step = ["extract" if use_wua else "copy"]

        def emit(event):
            kind = event.get("event")
            if kind == "step":
                sid = event.get("id", "")
                active_step[0] = sid
                if sid in ranges:
                    progress(ranges[sid][0], ranges[sid][2])
            elif kind == "progress":
                sid = active_step[0]
                lo, hi, label = ranges.get(sid, (last_progress[0], 0.99, "Working"))
                total = max(int(event.get("total", 1)), 1)
                frac = max(0.0, min(1.0, float(event.get("done", 0)) / total))
                detail = event.get("detail") or f"{int(frac * 100)}%"
                progress(lo + (hi - lo) * frac, f"{label} ({detail})")

        if compiler is None and portable_build:
            import setup as main_setup

            class _GuiBridge:
                def emit(self, event):
                    kind = event.get("event")
                    if kind == "progress":
                        total = max(int(event.get("total", 1)), 1)
                        frac = max(0.0, min(1.0, float(event.get("done", 0)) / total))
                        detail = event.get("detail") or f"{int(frac * 100)}%"
                        label = event.get("label") or "Preparing LLVM-MinGW compiler"
                        progress(0.30 + 0.15 * frac, f"{label} ({detail})")
                    elif kind == "log" and event.get("text"):
                        progress(max(last_progress[0], 0.30), str(event["text"]))

            def compiler(name, target):
                prev_gui = main_setup.GUI
                main_setup.GUI = _GuiBridge()
                try:
                    return Path(main_setup.get_toolchain(name, str(target), main_setup.UI(False)).cc[0]).parent
                except main_setup.SetupError as error:
                    raise ValueError(str(error).replace("Wind Waker HD", "Recolored")) from error
                finally:
                    main_setup.GUI = prev_gui

        install(
            pkg if portable_build else package,
            data,
            game,
            tid,
            version,
            digest=digest,
            emit=emit,
            manifest=manifest if portable_build else None,
            compiler=compiler,
            shader_pkg=pkg,
        )
        say("progress 1 Ready to play")
        return 0
    except (OSError, ValueError, ET.ParseError) as error:
        say(str(error))
        return 1
    finally:
        if held is not None:
            held.close()


def _cli_main(argv=None):
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(encoding="utf-8", line_buffering=True)
    parser = argparse.ArgumentParser(description="Prepare Paper Mario: Color Splash Recompiled.")
    parser.add_argument("--prepare", action="store_true", help="Run windowless setup for RecompLauncher.")
    parser.add_argument("--game", default="", help="Path to a .wua archive or extracted Loadiine folder.")
    parser.add_argument("--data-dir", default="", help="Destination data folder.")
    args, _ = parser.parse_known_args(argv)
    if not args.prepare:
        parser.print_help()
        return 2
    pkg = Path(__file__).resolve().parents[2]
    data = Path(args.data_dir) if args.data_dir else default_data_dir(pkg)
    return prepare(pkg, data, args.game or None)


if __name__ == "__main__":
    sys.exit(_cli_main())
