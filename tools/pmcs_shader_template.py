#!/usr/bin/env python3
"""Maintainer helper for Paper Mario: Color Splash shader templates.

Subcommands:
  record  Launch Recolored with an isolated Vulkan cache and record shader states
          (WWHD_VK_RECIPE_RECORD), then check coverage and merge into a code-free
          WWHT0003 template without touching data-pmcs/save/ or data-pmcs/user/.
  merge   Merge any mix of raw WWHD_VK_RECIPE_RECORD .bin files, WWHT0003 templates,
          and sealed WWHS0001 templates into one guarded code-free WWHT0003 template.
  seal    Guard-validate, scan for game bytes, and seal a WWHT0003 template to
          tools/shadercache/template.bin using the game's PMCS_SEAL_KEY_FILES.
  update  Accumulate recordings or player exports directly into a guarded,
          0-game-bytes multi-region WWHT0003 template (default:
          tools/shadercache/template.bin).
  verify  Run shader_prebuild.py --runtime-prepare in a clean temporary cache folder
          and report archive resolution and Vulkan state warmup counts.
"""
import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
DEFAULT_EXE = ROOT / "data-pmcs" / "bin" / "recolored.exe"
DEFAULT_GAME = ROOT / "data-pmcs" / "game"
DEFAULT_UNSEALED = ROOT / "build" / "shadercache" / "pmcs-template-unsealed.bin"
DEFAULT_SEALED = ROOT / "tools" / "shadercache" / "template.bin"

if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))
import shaderprep  # noqa: E402
import shaderprep_format as fmt  # noqa: E402


def _is_template_bytes(head):
    return head.startswith((fmt.MAGIC, fmt.SEAL_MAGIC, b"WWHT"))


def _add_input(builder, path, game=None):
    path = Path(path)
    with path.open("rb") as stream:
        head = stream.read(8)
    before_s, before_p = len(builder.states), len(builder.pipelines)
    if _is_template_bytes(head):
        if head.startswith(fmt.SEAL_MAGIC) and game is None:
            raise ValueError(f"{path} is sealed and requires --game")
        builder.add_template(str(path), allow_legacy=False, game=str(game) if game else None)
    else:
        builder.add_cache(str(path))
    return len(builder.states) - before_s, len(builder.pipelines) - before_p


def cmd_merge(args):
    out = Path(args.out).resolve()
    game = Path(args.game).resolve() if args.game else None
    builder = shaderprep.TemplateBuilder()
    for item in args.inputs:
        p = Path(item).resolve()
        if not p.is_file():
            print(f"Missing input: {p}", file=sys.stderr)
            return 1
        ns, np_ = _add_input(builder, p, game=game)
        print(f"  {p}: +{ns} states, +{np_} pipelines")
    for line in builder.report.warnings():
        print("warning: " + line)
    doc = builder.document()
    try:
        data = shaderprep.write_template(doc, str(out), guarded=True)
    except ValueError as error:
        print(f"Not written: {error}", file=sys.stderr)
        return 1
    print(f"merged template: {len(doc['states'])} states, {len(doc['pipelines'])} pipelines, "
          f"{len(data)} bytes -> {out}")
    return 0


def cmd_seal(args):
    inp = Path(args.input).resolve()
    out = Path(args.out).resolve()
    game = Path(args.game).resolve()
    if not inp.is_file():
        print(f"Missing input template: {inp}", file=sys.stderr)
        return 1
    data = inp.read_bytes()
    try:
        shaderprep.guard_template(data)
    except ValueError as error:
        print(f"Not sealed: {error}", file=sys.stderr)
        return 1
    doc = fmt.decode(data)
    found = shaderprep.game_bytes_found([data] + list(shaderprep.template_words(doc)), str(game),
                                        shaderprep.default_jobs())
    if found:
        print(f"Not sealed: {found} windows of {shaderprep.GAME_BYTES_WINDOW} bytes of game shader "
              "programs found in the template", file=sys.stderr)
        return 1
    key = fmt.game_key(str(game))
    sealed = fmt.seal(data, key)
    out.parent.mkdir(parents=True, exist_ok=True)
    tmp = out.with_name(out.name + ".tmp")
    tmp.write_bytes(sealed)
    os.replace(tmp, out)
    print(f"sealed: {len(doc['states'])} states, {len(doc['pipelines'])} pipelines, "
          f"0 game bytes -> {out} ({len(sealed)} bytes)")
    print(f"WWHD_TEMPLATE_KEY={key.hex()}")
    return 0


def cmd_record(args):
    exe = Path(args.exe).resolve()
    game = Path(args.game).resolve()
    out = Path(args.out).resolve()
    if not exe.is_file():
        print(f"Missing executable: {exe}", file=sys.stderr)
        return 1
    if not game.is_dir():
        print(f"Missing game folder: {game}", file=sys.stderr)
        return 1

    with tempfile.TemporaryDirectory(prefix="pmcs-record-") as tmp:
        tmp_path = Path(tmp)
        rec_file = Path(args.keep_recording).resolve() if args.keep_recording else tmp_path / "session.bin"
        rec_file.parent.mkdir(parents=True, exist_ok=True)
        env = dict(os.environ)
        env["WWHD_HEADSTART"] = "0"
        env["WWHD_VK_RECIPE_RECORD"] = str(rec_file)
        env["WWHD_VK_PIPELINE_CACHE"] = str(tmp_path / "vk.bin")
        env["WWHD_VK_SHADER_CACHE"] = str(tmp_path / "vulkan-shaders")
        # Leave saves and settings in data-pmcs/ untouched.
        print(f"Launching {exe} with isolated Vulkan shader cache...")
        print(f"Recording shader states to: {rec_file}")
        print("Play through the areas/effects you want to capture, then close the game normally.")
        proc = subprocess.run([str(exe), "--game", str(game)], env=env)
        if proc.returncode != 0:
            print(f"Game exited with status {proc.returncode}", file=sys.stderr)
        if not rec_file.is_file() or rec_file.stat().st_size == 0:
            print("No shader recording was written (did the game close normally?).", file=sys.stderr)
            return 1
        print(f"\nRecording saved ({rec_file.stat().st_size:,} bytes). Checking archive coverage...")
        shaderprep.cmd_coverage(str(game), str(rec_file))
        inputs = [str(out), str(rec_file)] if out.is_file() else [str(rec_file)]
        merge_args = argparse.Namespace(out=str(out), inputs=inputs, game=str(game))
        return cmd_merge(merge_args)


def cmd_update(args):
    out = Path(args.out).resolve()
    game = Path(args.game).resolve() if args.game else None
    builder = shaderprep.TemplateBuilder()
    before_s = before_p = 0
    if out.is_file():
        _add_input(builder, out, game=game)
        before_s, before_p = len(builder.states), len(builder.pipelines)
    for item in args.inputs:
        p = Path(item).resolve()
        if not p.is_file():
            print(f"Missing input: {p}", file=sys.stderr)
            return 1
        ns, np_ = _add_input(builder, p, game=game)
        print(f"  {p}: +{ns} states, +{np_} pipelines")
    for line in builder.report.warnings():
        print("warning: " + line)
    doc = builder.document()
    data = fmt.encode(doc)
    try:
        shaderprep.guard_template(data)
    except ValueError as error:
        print(f"Not updated: {error}", file=sys.stderr)
        return 1
    if game is not None and game.is_dir():
        found = shaderprep.game_bytes_found([data] + list(shaderprep.template_words(doc)), str(game),
                                            shaderprep.default_jobs())
        if found:
            print(f"Not updated: {found} windows of {shaderprep.GAME_BYTES_WINDOW} bytes of game shader "
                  "programs found in the template", file=sys.stderr)
            return 1
    out.parent.mkdir(parents=True, exist_ok=True)
    tmp = out.with_name(out.name + ".tmp")
    tmp.write_bytes(data)
    os.replace(tmp, out)
    after_s, after_p = len(doc["states"]), len(doc["pipelines"])
    print(f"updated template: +{after_s - before_s} states, +{after_p - before_p} pipelines -> "
          f"total {after_s} states, {after_p} pipelines ({len(data)} bytes) -> {out}")
    return 0


def cmd_verify(args):
    tpl = Path(args.template).resolve()
    game = Path(args.game).resolve()
    exe = Path(args.exe).resolve()
    if not tpl.is_file():
        print(f"Missing template: {tpl}", file=sys.stderr)
        return 1
    if not exe.is_file():
        print(f"Missing executable: {exe}", file=sys.stderr)
        return 1
    helper = ROOT / "tools" / "installer" / "shader_prebuild.py"
    with tempfile.TemporaryDirectory(prefix="pmcs-verify-cache-") as tmp:
        cache_root = Path(tmp) / "cache"
        clean_cwd = Path(tmp) / "cwd"
        clean_cwd.mkdir(parents=True)
        cmd = [
            sys.executable, "-X", "utf8", str(helper),
            "--runtime-prepare",
            "--game", str(game),
            "--template", str(tpl),
            "--executable", str(exe),
            "--cache-root", str(cache_root),
            "--package", str(ROOT),
            "--renderer", "vulkan",
        ]
        env = dict(os.environ, WWHD_HIDDEN_WINDOWS="1", WWHD_NO_AUDIO="1")
        proc = subprocess.run(cmd, cwd=clean_cwd, env=env, stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, encoding="utf-8", errors="replace")
        summary_lines = []
        for line in proc.stdout.splitlines():
            if re.search(r"archive shaders|vulkan state warmup|vulkan headstart|\"status\":|error|fatal", line, re.I):
                summary_lines.append(line)
        print("\n".join(summary_lines) if summary_lines else proc.stdout[-2000:])
        return proc.returncode


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)

    p_rec = sub.add_parser("record", help="Play with isolated Vulkan cache, record states, and merge into template.")
    p_rec.add_argument("--out", default=str(DEFAULT_UNSEALED), help="Output WWHT0003 template (merged if it exists).")
    p_rec.add_argument("--exe", default=str(DEFAULT_EXE), help="Path to recolored.exe.")
    p_rec.add_argument("--game", default=str(DEFAULT_GAME), help="Path to game folder (code/content/meta).")
    p_rec.add_argument("--keep-recording", default="", help="Optional path to keep the raw session .bin recording.")
    p_rec.set_defaults(func=cmd_record)

    p_merge = sub.add_parser("merge", help="Merge recordings and/or templates into one guarded WWHT0003 template.")
    p_merge.add_argument("out", help="Output WWHT0003 template path.")
    p_merge.add_argument("inputs", nargs="+", help="Raw recording .bin and/or WWHT0003/WWHS0001 template files.")
    p_merge.add_argument("--game", default=str(DEFAULT_GAME), help="Game folder (required if an input is sealed).")
    p_merge.set_defaults(func=cmd_merge)

    p_seal = sub.add_parser("seal", help="Validate and seal a WWHT0003 template against Color Splash key files.")
    p_seal.add_argument("input", help="Input code-free WWHT0003 template.")
    p_seal.add_argument("--out", default=str(DEFAULT_SEALED), help="Output sealed template path.")
    p_seal.add_argument("--game", default=str(DEFAULT_GAME), help="Game folder (or content folder).")
    p_seal.set_defaults(func=cmd_seal)

    p_upd = sub.add_parser("update", help="Accumulate recordings/exports into a guarded WWHT0003 release template.")
    p_upd.add_argument("inputs", nargs="+", help="Raw recording .bin and/or WWHT0003/WWHS0001 template files.")
    p_upd.add_argument("--out", default=str(DEFAULT_SEALED), help="Output WWHT0003 template (merged if it exists).")
    p_upd.add_argument("--game", default=str(DEFAULT_GAME), help="Game folder for game-bytes check and sealed inputs.")
    p_upd.set_defaults(func=cmd_update)

    p_ver = sub.add_parser("verify", help="Verify template warmup end-to-end in a clean temporary cache.")
    p_ver.add_argument("template", help="WWHT0003 or WWHS0001 template to test.")
    p_ver.add_argument("--game", default=str(DEFAULT_GAME), help="Game folder.")
    p_ver.add_argument("--exe", default=str(DEFAULT_EXE), help="Path to recolored.exe.")
    p_ver.set_defaults(func=cmd_verify)

    args = parser.parse_args(argv)
    return args.func(args)


if __name__ == "__main__":
    sys.exit(main())
