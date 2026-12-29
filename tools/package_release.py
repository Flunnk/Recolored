"""Build both Windows hosts and package only inputs needed for local recompilation."""
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
from zipfile import ZIP_DEFLATED, ZipFile

ROOT = Path(__file__).resolve().parents[1]
VERSION = "v0.2.2-beta"
LAUNCHER = "Paper Mario Color Splash Recompiled.exe"
REGIONS = ("CNFE01", "CNFP01")
SUPPORT = "sdk/host/shared/sdk_support.a"
OUTPUT = ROOT / "build/release"
FILES = (
    "LICENSE", "recomplauncher.json", "runtime/assets/sci/language.txt", "tools/build_pmcs.py", "tools/rpx.py",
    "tools/shaderprep.py", "tools/shaderprep_format.py", "tools/release/guard.py",
    "sdk/runtime/libusb-1.0.dll",
    "sdk/include/ppc.h", "sdk/include/guest_addr.h", "sdk/include/recomp_table.h",
    "tools/installer/gui/setup_gui.cpp",
    *("tools/installer/" + name for name in (
        "setup.py", "pmcs_setup.py", "shader_prebuild.py", "wua.py", "toolchains.json", "build_cache.py", "code_mods.py",
        "decomp_setup.py", "decomp_platform.py")),
    *("tools/recomp/" + name for name in (
        "analyze.py", "builds.py", "crlive.py", "leaflocal.py", "ppc2c.py",
        "rawstore.py", "recomp.py", "randomizer_compat.py", "ppc_nan.h")),
)


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def host_input(arg, region):
    """Accept just the original SDK and the isolated host build's link inputs."""
    base = f"build/release-host/{region}/"
    if re.fullmatch(r"sdk/(obj/runtime_src_[\w.]+\.obj|lib/lib[\w.-]+\.a)", arg):
        return arg
    if arg in ("sdk/obj/generated_npc_recipes.cpp.obj",
               "sdk/obj/generated_story_bag_layout.cpp.obj", "sdk/obj/cmake_windows_utf8_startup.cpp.obj"):
        return arg
    if arg.startswith(base):
        rel = arg[len(base):]
        if rel in ("legacy.o", "build_info.o", "console.res", "sdk_support.a") or re.fullmatch(
                rf"obj/{region}/runtime_src_[\w.]+\.cpp\.o", rel):
            return f"sdk/host/{region}/{Path(rel).name}"
    raise ValueError(f"Unexpected link input: {arg}")


def build_hosts():
    env = dict(os.environ, PMCS_NO_DEBUG="1", PMCS_HOST_MARCH="-march=x86-64",
               PMCS_HOST_PGO="", PMCS_HOST_LTO="0", PMCS_HOST_OPT="-O3")
    for region in REGIONS:
        subprocess.run([sys.executable, "-X", "utf8", "tools/build_pmcs.py",
                        "--release-host", region, VERSION], cwd=ROOT, env=env, check=True)


def package():
    files = {name: ROOT / name for name in FILES}
    files["SDL3.dll"] = ROOT / "sdk/runtime/SDL3.dll"
    files["portable.txt"] = ROOT / "tools/release/recolored-portable.txt"
    for name in subprocess.check_output(
            ["git", "ls-files", "third-party-licenses/*.txt"], cwd=ROOT, text=True).splitlines():
        files[name] = ROOT / name
    shader_template_rel = "tools/shadercache/template.bin"
    shader_template = ROOT / shader_template_rel
    if shader_template.is_file():
        sys.path.insert(0, str(ROOT / "tools/release"))
        try:
            import guard
        finally:
            sys.path.pop(0)
        problems = []
        guard.check_entry(shader_template_rel, shader_template.read_bytes(), problems)
        if problems:
            raise ValueError("Refusing to bundle invalid shader template: " + "; ".join(problems))
        files[shader_template_rel] = shader_template
    pins = json.loads((ROOT / "tools/release/python-windows-files.json").read_text())
    for name, digest in pins["files"].items():
        src = ROOT / "tools/python" / name
        if sha256(src.read_bytes()) != digest:
            raise ValueError(f"Unexpected embedded Python file: {name}")
        files["tools/python/" + name] = src

    sdk = dict(version=VERSION, platform="windows-x86_64", regions={})
    shared = {}
    support_digest = None
    for region in REGIONS:
        folder = ROOT / "build/release-host" / region
        host = json.loads((folder / "host.json").read_text())
        if host["version"] != VERSION:
            raise ValueError(f"Stale host for {region}")
        for key in ("toolchain", "legacy_symbols"):
            if sdk.setdefault(key, host[key]) != host[key]:
                raise ValueError(f"Inconsistent {key}")
        if region == REGIONS[0]:
            files[LAUNCHER] = folder / LAUNCHER
        args = []
        for arg in host["link"]:
            if arg.startswith("-") or arg in ("{gamecode}", "{out}"):
                args.append(arg)
                continue
            dest = host_input(arg, region)
            source = ROOT / arg
            if dest.startswith("sdk/host/"):
                digest = sha256(source.read_bytes())
                if source.name == "sdk_support.a":
                    if support_digest is not None and digest != support_digest:
                        raise ValueError(f"Regional sdk_support.a differs for {region}")
                    support_digest = digest
                    dest = SUPPORT
                else:
                    dest = shared.setdefault(digest, dest)
            files.setdefault(dest, source)
            args.append(dest)
        if args.count(SUPPORT) != 1:
            raise ValueError(f"Expected one support archive for {region}")
        sdk["regions"][region] = args

    OUTPUT.mkdir(parents=True, exist_ok=True)
    target = OUTPUT / f"Recolored-{VERSION}-windows-x86_64.zip"
    with tempfile.TemporaryDirectory(dir=OUTPUT) as tmp:
        archive = Path(tmp) / target.name
        with ZipFile(archive, "w", ZIP_DEFLATED, compresslevel=9) as z:
            for name, source in sorted(files.items()):
                if source.is_symlink() or not source.resolve().is_relative_to(ROOT):
                    raise ValueError(f"Unexpected source: {source}")
                z.write(source, name)
            z.writestr("sdk/manifest.json", json.dumps(sdk, indent=2))
        with ZipFile(archive) as z:
            if z.testzip() is not None:
                raise ValueError("Corrupted release archive")
        checksum = Path(tmp) / "SHA256SUMS.txt"
        checksum.write_text(f"{sha256(archive.read_bytes())}  {target.name}\n", encoding="ascii", newline="\n")
        archive.replace(target)
        checksum.replace(OUTPUT / checksum.name)
    print(f"{target} ({target.stat().st_size / 2**20:.1f} MiB)")


if __name__ == "__main__":
    build_hosts()
    package()
