"""Test USA Vulkan profiles, or pass --ruddy-road build/ss-preview/app/bin/recolored.exe
to check visibility queries with and without the recording worker in a --state-preview build.
"""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile


def run(app, game, folder, profile, preview=None, worker=True):
    folder.mkdir()
    user, save = folder / "user", folder / "save"
    user.mkdir()
    save.mkdir()
    shutil.copytree(app / "runtime/assets/sci", folder / "runtime/assets/sci")
    settings = user / "settings.ini"
    # Performance must override the saved Safe profile for this start only.
    settings.write_text("skipIntroMovie=1\nresScale=1\n" +
                        ("pmcsHdUi=0\n" if profile == "safe" else "") +
                        ("pmcsVulkanCompatibility=safe\n" if profile != "automatic" else ""))
    log = folder / "session.log"
    log.touch()
    env = {k: v for k, v in os.environ.items() if not k.startswith(("PMCS_", "WWHD_"))}
    env.update(WWHD_HIDDEN_WINDOWS="1", WWHD_NO_HOST_INPUT="1", WWHD_NO_GAMEPAD="1",
               SDL_AUDIO_DRIVER="dummy", WWHD_VK_PIPELINE_WARMUP="0", WWHD_SETTINGS=str(settings),
               WWHD_STATE_DIR=str(user / "states"), PMCS_SESSION_LOG=str(log),
               PMCS_NATIVE_FPS="60", PMCS_FRAME_MODE="0", PMCS_HD_UI_LOG="1", WWHD_EXIT_AT_FRAME="280")
    if profile == "automatic":
        env.update(WWHD_VK_VALIDATION="1", WWHD_EXIT_AT_FRAME="2050",
                   WWHD_PRESS=",".join(f"{i}-{i+5}:8000" for i in range(30, 1320, 30)),
                   WWHD_RES_SCALE_AT="240:1.5,520:2,800:3,1550:1,1680:1.5,1800:2,1920:3")
    elif profile == "performance":
        env["PMCS_VK_COMPATIBILITY"] = profile
    if preview:
        env.pop("WWHD_RES_SCALE_AT")
        env.update(PMCS_TEST_START_FIELD="R1_Tutorial", PMCS_TEST_START_LINK="Tutorial_Entry",
                   WWHD_TEST_POST_KEYS="4000:F1", WWHD_RES_SCALE="1.5", WWHD_EXIT_AT_FRAME="1710",
                   WWHD_VK_RECORD_WORKER=str(int(worker)))
    cmd = [preview or app / "bin/recolored.exe", "--data-dir", folder, "--game", game,
           "--user-dir", user, "--save", save]
    with (folder / "output.log").open("wb") as output:
        subprocess.run(cmd, cwd=folder, env=env, stdout=output, stderr=subprocess.STDOUT,
                       check=True, timeout=240, creationflags=subprocess.CREATE_NO_WINDOW)
    text = log.read_text(errors="replace")
    match = re.search(r"Vulkan compatibility=(\w+).*selected vendor=(0x\w+), no vertex reuse=(\d), record worker=(\d)", text)
    assert match and match[1] == profile, log
    fresh = profile == "safe" or (profile == "automatic" and int(match[2], 16) == 0x10de)
    assert bool(int(match[3])) == fresh and bool(int(match[4])) == (profile != "safe" and worker), log
    assert "[vulkan validation error]" not in text and "[runtime error]" not in text, log
    if profile == "safe":
        assert "[HD UI] ready" not in text and "[HD UI] bound" not in text, log
    if profile == "automatic":
        assert "validation available=1 enabled=1" in text, "Install the Vulkan SDK validation layer"
    if preview:
        state = "enabled" if worker else "disabled"
        assert f"[vulkan record worker] {state}:" in text, log
        assert "Ladezone R1_Tutorial" in text, log
        assert re.search(r"\[pmcs\] occlusion [0-9A-F]+: [1-9]\d* samples", text), log
    elif profile == "automatic":
        assert "Ladezone TN_PortArea" in text, log
        assert re.search(r"\[HD UI\] bound [0-9a-f]+ 1024x1024", text), log
        assert "[HD UI] bound b91ac024f02a72d6 96x64" in text, log  # coin icon
        assert re.findall(r"internal resolution ([\d.]+)x", text)[-4:] == ["1", "1.5", "2", "3"], log
    print(match[0], flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ruddy-road", type=Path, metavar="PREVIEW_EXE")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[2]
    app = root / "data-pmcs"
    install = json.loads((app / "install.json").read_text(encoding="utf-8"))
    if install["title_id"] != "000500001F600A00":
        raise SystemExit("This test needs a CNFE01 installation")
    output = Path(tempfile.mkdtemp(prefix="vk-compat-", dir=root / "build/pmcs"))
    print(output, flush=True)
    if args.ruddy_road:
        for worker in (True, False):
            run(app, app / install["game_dir"], output / f"worker-{int(worker)}", "automatic",
                args.ruddy_road.resolve(), worker)
    else:
        for mode in ("automatic", "performance", "safe"):
            run(app, app / install["game_dir"], output / mode, mode)
