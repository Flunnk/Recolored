"""Windows CNFE01 cross-process test with a disposable profile, for the preview or normal installation."""
from pathlib import Path
import argparse
import hashlib
import json
import os
import re
import subprocess
import tempfile


def verify_masks(saved, loaded):
    def hashes(text, phase):
        return re.findall(rf"\[pmcs-ss-mask\] {phase} ([0-9A-F]{{8}}) ([0-9a-f]{{16}})", text)

    # A mask can stay queued for a later frame or be cleared before sampling.
    # Check the full set at handoff and each upload that actually took place.
    capture = saved.rsplit("[pmcs-ss-gpu] inventory save", 1)[-1]
    original = hashes(capture, "save")
    restored = hashes(loaded, "restore")
    uploads = hashes(loaded, "upload")
    count = re.search(r"Captured (\d+) character masks", saved)
    if not count or not original or len(original) != int(count[1]) or sorted(original) != sorted(restored):
        raise RuntimeError("Mask addresses or pixels changed across the restart")
    if not uploads or not set(uploads).issubset(set(original)):
        raise RuntimeError("Missing or incorrect mask upload")
    print(f"Verified {len(original)} mask hashes and {len(uploads)} uploads", flush=True)


def inherited_surfaces(saved, loaded):
    # Match guest descriptors across processes. Sequences are local to a run.
    # A render pass LOAD can be followed by a full redraw. Report differences
    # as candidates for investigation, not as proof of a visible defect.
    def last_batch(text, phase):
        batches = text.split(f"[pmcs-ss-gpu] inventory {phase} ")
        if len(batches) < 2:
            raise RuntimeError(f"Missing {phase} inventory")
        views, hashes = {}, {}
        for line in batches[-2].splitlines():
            if line.startswith(f"[pmcs-ss-gpu] {phase} addr="):
                fields = dict(item.split("=", 1) for item in line.split()[2:])
                views[fields["seq"]] = line.split(" addr=", 1)[1].split(" seq=", 1)[0]
            elif line.startswith(f"[pmcs-ss-gpu] pixels {phase} "):
                fields = dict(item.split("=", 1) for item in line.split()[3:])
                hashes[fields["seq"]] = fields["hash"]
        return views, hashes

    original, captured = last_batch(saved, "save")
    before, live = last_batch(loaded, "before-load")
    if not captured or not live:
        raise RuntimeError("No eligible GPU pixel readbacks")
    by_view = {}
    for seq, value in captured.items():
        by_view.setdefault(original[seq], []).append(value)
    for seq, op in re.findall(r"oldSeq=(\d+) op=(\S+) inherited=1", loaded):
        view = before[seq]
        matches = by_view.get(view, [])
        status = "uncompared"
        if len(matches) == 1 and seq in live:
            status = "same" if matches[0] == live[seq] else "different"
        print(f"Inherited {op} pixels={status} addr={view}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    builds = parser.add_mutually_exclusive_group()
    builds.add_argument("--installed", action="store_true", help="Test the normal build from data-pmcs/install.json")
    builds.add_argument("--cross-build", action="store_true", help="Save in preview and load in a different normal build")
    parser.add_argument("--native", action="store_true", help="60 FPS native instead of legacy 30 Hz")
    parser.add_argument("--title", action="store_true", help="Load at the title with a single shortcut and no controller input")
    parser.add_argument("--stage", default="TN_PortArea", help="CNFE01 field ID, e.g. TN_RedArea")
    parser.add_argument("--link", help="Optional named entry for the preview's initial field")
    parser.add_argument("--menu", action="store_true", help="Open and close the Plus menu before saving")
    parser.add_argument("--slot", type=int, choices=range(1,6), default=1)
    parser.add_argument("--language", type=int, choices=range(12), help="Wii U console language for both processes (5 for Spanish)")
    parser.add_argument("--trace-gpu", action="store_true", help="Verify mask hashes and log GPU surface use")
    parser.add_argument("--trace-pixels", action="store_true", help="Include GPU readbacks and compare inherited views (implies --trace-gpu)")
    args = parser.parse_args()
    args.trace_gpu |= args.trace_pixels
    stage=args.stage
    if not re.fullmatch(r"[A-Za-z0-9_]{1,128}", stage):
        parser.error("Invalid field ID")
    if args.link and not re.fullmatch(r"[A-Za-z0-9_]{1,127}", args.link):
        parser.error("Invalid entry")
    if args.installed and (args.link or stage!="TN_PortArea"):
        parser.error("Scripted starting fields are only available in the preview")
    project = Path(__file__).resolve().parents[2]
    def installed():
        app = project / "data-pmcs"
        install = json.loads((app / "install.json").read_text(encoding="utf-8"))
        if install["title_id"] != "000500001F600A00" or install["exe"] != "bin/recolored.exe":
            raise RuntimeError("Expected the normal CNFE01 installation")
        return app, app / install["exe"], str((app / install["game_dir"]).resolve())

    if args.installed:
        app, exe, game = installed()
        output = project / "build/pmcs"
    else:
        app = project / "build/ss-preview/app"
        exe = app / "bin/recolored.exe"
        game = json.loads((app / "game.json").read_text())
        output = app.parent
    output.mkdir(parents=True, exist_ok=True)
    root = Path(tempfile.mkdtemp(prefix="restart-", dir=output))
    print(exe, flush=True)
    print(root, flush=True)
    user, save = root / "user", root / "save"
    user.mkdir()
    save.mkdir()
    settings = user / "settings.ini"
    settings.write_text("skipIntroMovie=1\n", encoding="ascii")
    env = dict(os.environ, WWHD_HIDDEN_WINDOWS="1", WWHD_NO_HOST_INPUT="1",
               WWHD_NO_GAMEPAD="1", SDL_AUDIO_DRIVER="dummy",
               WWHD_VK_PIPELINE_WARMUP="0", WWHD_USER_DIR=str(user),
               WWHD_SETTINGS=str(settings), PMCS_NATIVE_FPS="60",
               PMCS_FRAME_MODE="0" if args.native else "1")
    if args.language is not None:
        env["WWHD_LANGUAGE"] = str(args.language)
    for key in ("PMCS_SS_TRACE", "PMCS_SS_TRACE_PIXELS"):
        env.pop(key, None)
    if args.trace_gpu:
        env["PMCS_SS_TRACE"] = "1"
    if args.trace_pixels:
        env["PMCS_SS_TRACE_PIXELS"] = "1"
    factor = 2 if args.native else 1
    for key in ("WWHD_KEYS", "WWHD_STICK", "WWHD_RSTICK", "WWHD_DUMP_FRAMES", "WWHD_DUMP_PRESENT",
                "PMCS_TEST_START_FIELD", "PMCS_TEST_START_LINK"):
        env.pop(key, None)
    if stage!="TN_PortArea" or args.link:
        env["PMCS_TEST_START_FIELD"]=stage
    if args.link:
        env["PMCS_TEST_START_LINK"]=args.link
    load_key = "F6" if args.slot == 1 else f"F{args.slot}"
    env["WWHD_PRESS"] = ",".join(f"{i}-{i+5}:8000" for i in range(30, 660*factor, 30))
    if args.menu:
        # Plus requests the field menu, B backs out of it.
        env["WWHD_PRESS"] += f",{765*factor}-{765*factor+5}:0008,{880*factor}-{880*factor+5}:4000"
    if args.cross_build:
        other_app, other_exe, other_game = installed()
        if not Path(game).samefile(other_game):
            raise RuntimeError("The installations must use the same game")
        hashes = [hashlib.sha256(p.read_bytes()).hexdigest() for p in (exe,other_exe)]
        if hashes[0] == hashes[1]:
            raise RuntimeError("Cross-build test requires different executables")
        print("Save and load SHA-256", *hashes, flush=True)

    def run(name, key, at, end):
        cwd, binary, source = (other_app, other_exe, other_game) if args.cross_build and name=="load" else (app, exe, game)
        cmd = [str(binary), "--game", source, "--user-dir", str(user), "--save", str(save)]
        log = root / (name + ".log")
        session = root / (name + "-session.log")
        session.touch()
        keys = f"{at*factor}:{key}"
        if name == "load" and args.title:
            env.pop("WWHD_PRESS", None)
            env.pop("PMCS_TEST_START_FIELD", None)
            env.pop("PMCS_TEST_START_LINK", None)
            settings.write_text("skipIntroMovie=0\n", encoding="ascii")
        env.update(WWHD_TEST_POST_KEYS=keys, WWHD_EXIT_AT_FRAME=str(end*factor),
                   PMCS_SESSION_LOG=str(session), WWHD_LOG_FILE=str(session))
        with log.open("wb") as stream:
            proc = subprocess.Popen(cmd, cwd=cwd, env=env, stdout=stream, stderr=subprocess.STDOUT,
                                    creationflags=subprocess.CREATE_NO_WINDOW)
            print(name, "pid", proc.pid, flush=True)
            try:
                proc.wait(timeout=240)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()
                raise
        print(name, "exit", proc.returncode, flush=True)
        text = log.read_text(errors="replace")
        for line in text.splitlines():
            if line.startswith(("[Level]", "[pmcs-ss]", "[shortcuts]", "[pmcs] ")) and "cache" not in line:
                print(line, flush=True)
        if proc.returncode or f"Ladezone {stage}" not in text:
            raise RuntimeError(f"Game did not reach {stage}, see {log}")
        return text

    at = 1020 if args.menu else 740
    first = run("save", f"Shift+F{args.slot}", at, at+200)
    if args.menu and not re.search(r"\[Plus\] Menue geoeffnet.*\[Plus\] Menue geschlossen.*\[shortcuts\] Save", first, re.S):
        raise RuntimeError("Could not exercise Plus menu before saving")
    match = re.search(rf"Committed slot={args.slot} map={stage} step=(\d+)", first)
    if not match:
        raise RuntimeError("No committed slot")
    slot = user / f"states/CNFE01/v2.2/slot{args.slot}.bin"
    legacy = args.installed and not slot.exists()
    if legacy:
        slot = user / f"states/CNFE01/v2.1/slot{args.slot}.bin"
    size = slot.stat().st_size
    marker = f"slot={args.slot} map={stage} step=" + match[1]
    end = 1300 if args.title else 1080
    second = run("load", load_key, 680 if args.title else 870, end)
    if args.trace_gpu:
        verify_masks(first, second)
        if args.trace_pixels:
            inherited_surfaces(first, second)
        if "[pmcs-ss-gpu] first " not in second:
            raise RuntimeError("Missing GPU first-use trace after restore")
    elif "[pmcs-ss-gpu]" in first + second or "[pmcs-ss-mask]" in first + second:
        raise RuntimeError("Unexpected GPU tracing without --trace-gpu")
    if args.cross_build:
        count = re.search(r"Captured (\d+) character masks", first)
        if not count or not int(count[1]) or f"Restoring {count[1]} character masks, legacy=0" not in second:
            raise RuntimeError("Paint masks did not survive the build change")
    if args.title:
        before_key = second.partition(f"[input] test key {load_key} down")[0]
        if ("title scan ready" not in before_key or "Title phase=11 " not in before_key or
                f"Ladezone {stage}" in before_key or "Test start field=" in second):
            raise RuntimeError("Shortcut was not sent at the title screen")
        events = [f"[input] test key {load_key} down", f"[shortcuts] Load{args.slot}",
                  "Title request slot=", "Title confirmed", "Title selected Opening"]
        if legacy:
            events.append("Title reached interactive Puerto Prisma")
        else:
            entry=re.search(rf"Field init map={stage} link=(.*?) cleared=([01]) ", first)
            if not entry or (args.link and entry[1]!=args.link):
                raise RuntimeError("Missing or incorrect initial field entry")
            events.extend([entry[0], f"Title reached interactive map={stage}"])
        for event in events:
            if second.count(event)!=1:
                raise RuntimeError("Expected exactly one " + event)
        if list(save.rglob("data00.bin")):
            raise RuntimeError("Unexpected normal save during title test")
    if "Discovered " + marker not in second or "Restored " + marker not in second:
        raise RuntimeError("Slot was not restored at the saved step")
    counters = re.findall(r"Guest counter (\d+) -> (\d+)", second)
    if len(counters) != 1 or counters[0][1] != match[1] or counters[0][0] == match[1]:
        raise RuntimeError("Guest counter did not change to the captured value")
    after = second.split("Restored " + marker)[-1]
    frames = re.search(r"\[pmcs\] (\d+) game frames", after)
    if f"Running map={stage} step={int(match[1])+60}" not in after:
        raise RuntimeError("No gameplay progress after restore")
    if not frames or int(frames[1]) < end*factor or "Committed slot=" in second:
        raise RuntimeError("Expected normal shutdown after loading without saving")
    print(f"PASS {marker}, {size} bytes", flush=True)
    slot.unlink()  # only this test's own disposable state


if __name__ == "__main__":
    main()
