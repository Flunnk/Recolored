"""Build the Paper Mario: Color Splash (CNFP01 EUR / CNFE01 USA) port and setup GUI using the Windows release SDK."""
import concurrent.futures
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess as sp
import sys

os.chdir(Path(__file__).resolve().parents[1])
title = "Paper Mario Color Splash Recompiled"
exe = title + ".exe"
# Use distinct Windows application names for the GUI and Vulkan process.
sys.path.insert(0, str(Path("tools").resolve()))
from installer import pmcs_setup
game_exe = Path(pmcs_setup.EXE).name
preview = "--state-preview" in sys.argv
preview_dir = Path("build/ss-preview")
out = preview_dir / "app" if preview else Path("sdk/pmcs")
bin_dir = out / "bin"
build = preview_dir / "work" if preview else Path("build/pmcs")
gen = preview_dir / "gen" if preview else Path("build/gen")
sdk = json.loads(Path("sdk/manifest.json").read_text())
release_host = "--release-host" in sys.argv
player = "--build-game" in sys.argv
if release_host:
    # The packaging pass never reads an RPX or the developer's installation.
    BUILD_NAME, sdk["version"] = sys.argv[2:]
    if BUILD_NAME not in ("CNFE01", "CNFP01"):
        sys.exit("Unsupported host region")
    build = Path("build/release-host") / BUILD_NAME
    gen = build / "include"
    out = build
    bin_dir = build / "bin"
    exe = (build / exe).as_posix()
elif player:
    game, build, toolchain = map(Path, sys.argv[2:])
    gen, bin_dir = build / "gen", build / "bin"
else:
    game = next((p for p in Path(".").iterdir()
             if (p / "code/main.rpx").is_file() and (p / "meta/meta.xml").is_file()
             and (p / "content").is_dir() and p.name.lower().startswith("paper mario color splash")), None)
    if os.getenv("PMCS_GAME_DIR") and Path(os.environ["PMCS_GAME_DIR"]).is_dir():
        game = Path(os.environ["PMCS_GAME_DIR"])
    if not game and Path("data-pmcs/install.json").is_file():
        game = Path("data-pmcs") / json.loads(Path("data-pmcs/install.json").read_text())["game_dir"]
    if not game or not (game / "code/main.rpx").is_file():
        sys.exit("Set PMCS_GAME_DIR to the extracted game folder containing code/main.rpx, content and meta.")
if not player:
    toolchain = Path("data/toolchain") / (sdk["toolchain"]+"-ucrt-x86_64") / "bin"
os.environ["PATH"] = str(toolchain.resolve()) + os.pathsep + os.environ["PATH"]
cc = "x86_64-w64-mingw32-clang"
cxx = cc + "++"
if player:
    cc, cxx = (toolchain / (name + ".exe") for name in (cc, cxx))
headers = Path(os.environ.get("SDL3_INCLUDE", "sdk/include"))
vk_headers = Path(os.environ.get("VULKAN_INCLUDE", Path(os.environ.get("VULKAN_SDK","sdk")) / "Include"))
if not player and not (vk_headers / "vulkan/vulkan.h").is_file():
    sys.exit("Set VULKAN_INCLUDE to the directory containing vulkan/vulkan.h")
if not player and not (headers / "SDL3/SDL.h").exists():
    sys.exit("Set SDL3_INCLUDE to the directory containing SDL3/SDL.h")
for directory in (bin_dir, build, gen):
    directory.mkdir(parents=True,exist_ok=True)

def run(*cmd):
    sp.run(cmd,check=True)

if not release_host:
    BUILD_NAME = "CNFP01"

# Exact CNFE01 (USA) <-> CNFP01 (EUR) code mapping derived from
# SomeComputerGuy/paintsplash tools/recomp/release_cs_eur.txt (MPL-2.0).
# Each range tuple is (usa_lo, usa_hi, delta) where eur_addr = usa_addr + delta.
_CS_EUR_CODE_RANGES = (
    (0x02000020, 0x0215D1F0, 0x00),
    (0x0215D6E4, 0x021990B8, 0x14),
    (0x0219A32C, 0x0219A5C8, 0x20),
    (0x0219C428, 0x0219C51C, 0x2C),
    (0x0219CAFC, 0x021A5B54, 0x38),
    (0x021A5D34, 0x021A62E8, 0x6C),
    (0x021A675C, 0x021A7480, 0x74),
    (0x021A7704, 0x021D1D20, 0x8C),
    (0x021D4414, 0x022D9AF4, 0x8C),
    (0x022D9BF0, 0x022D9CDC, 0xB8),
    (0x022D9D2C, 0x0274F810, 0xDC),
)
# Entries of functions whose internal instructions differ between USA and EUR.
_CS_EUR_FUNC_ENTRIES = (
    (0x0215D1F0, 0x0215D1F0),
    (0x021990B8, 0x021990CC),
    (0x0219A5C8, 0x0219A5E8),
    (0x0219C51C, 0x0219C548),
    (0x021A5B54, 0x021A5B8C),
    (0x021A5B58, 0x021A5BC0),
    (0x021A62E8, 0x021A6354),
    (0x021A7480, 0x021A74F4),
    (0x021A75E4, 0x021A7664),
    (0x021D1D20, 0x021D1DAC),
    (0x022D9AF4, 0x022D9B80),
    (0x022D9CDC, 0x022D9D94),
)
# Aligned patch sites inside functions that differ internally between USA and EUR.
_CS_EUR_SITE_OVERRIDES = {
    0x0219BC88: 0x0219BCB4,  # paint accel 1: USA f13=f11+f13 vs EUR f6=f12+f13
}
_CS_USA_TO_EUR_FUNC = dict(_CS_EUR_FUNC_ENTRIES)
_CS_EUR_TO_USA_FUNC = {e: u for u, e in _CS_EUR_FUNC_ENTRIES}
_CS_EUR_TO_USA_SITE = {e: u for u, e in _CS_EUR_SITE_OVERRIDES.items()}

def usa_to_eur(usa_addr):
    if usa_addr in _CS_EUR_SITE_OVERRIDES:
        return _CS_EUR_SITE_OVERRIDES[usa_addr]
    if usa_addr in _CS_USA_TO_EUR_FUNC:
        return _CS_USA_TO_EUR_FUNC[usa_addr]
    for lo, hi, delta in _CS_EUR_CODE_RANGES:
        if lo <= usa_addr < hi:
            return usa_addr + delta
    raise ValueError(f"Unmapped PMCS code address (USA): 0x{usa_addr:08X}")

def eur_to_usa(eur_addr):
    if eur_addr in _CS_EUR_TO_USA_SITE:
        return _CS_EUR_TO_USA_SITE[eur_addr]
    if eur_addr in _CS_EUR_TO_USA_FUNC:
        return _CS_EUR_TO_USA_FUNC[eur_addr]
    for lo, hi, delta in _CS_EUR_CODE_RANGES:
        if lo + delta <= eur_addr < hi + delta:
            return eur_addr - delta
    raise ValueError(f"Unmapped PMCS code address (EUR): 0x{eur_addr:08X}")

def pmcs_delta(addr):
    if BUILD_NAME != "CNFE01":
        return 0
    return eur_to_usa(addr) - addr

def A(eur_addr):
    return eur_addr + pmcs_delta(eur_addr)

def H(eur_addr):
    return f"{A(eur_addr):08X}"

_GEN_CACHE = {}
_GEN_ORIG = {}

def gen_text(path):
    if path not in _GEN_CACHE:
        txt = path.read_text()
        _GEN_CACHE[path] = txt
        _GEN_ORIG[path] = txt
    return _GEN_CACHE[path]

def set_gen_text(path, text):
    _GEN_CACHE[path] = text

def flush_gen(paths):
    written = []
    for p in dict.fromkeys(paths):
        if _GEN_CACHE[p] != _GEN_ORIG.get(p):
            p.write_text(_GEN_CACHE[p])
            _GEN_ORIG[p] = _GEN_CACHE[p]
            written.append(p)
    return written

def find_code_file(needle, label=""):
    matches = []
    for path in sorted(gen.glob("code_*.c")):
        if needle in gen_text(path):
            matches.append(path)
    if len(matches) != 1:
        sys.exit(f"Expected 1 code_*.c containing {label or needle!r}, found {len(matches)}")
    return matches[0]

def find_code_file_any(needles, label=""):
    matches = []
    for path in sorted(gen.glob("code_*.c")):
        txt = gen_text(path)
        if any(n in txt for n in needles):
            matches.append(path)
    if len(matches) != 1:
        sys.exit(f"Expected 1 code_*.c containing {label or needles[0]!r}, found {len(matches)}")
    return matches[0]

def find_code_file_re(pattern, label="", hint=None, alternate=None):
    rx = re.compile(pattern, re.M)
    matches = []
    for path in sorted(gen.glob("code_*.c")):
        txt = gen_text(path)
        if hint and hint not in txt and (not alternate or alternate not in txt):
            continue
        if rx.search(txt):
            matches.append(path)
    if len(matches) != 1:
        sys.exit(f"Expected 1 code_*.c matching {label or pattern!r}, found {len(matches)}")
    return matches[0]

def replace_exact_gen(old, new, touched, label=""):
    path = find_code_file_any((new, old), label or old)
    body = gen_text(path)
    if body.count(new) == 1:
        return path
    if body.count(old) != 1:
        sys.exit(f"Unexpected {BUILD_NAME} guest code ({label}): " + old)
    set_gen_text(path, body.replace(old, new))
    touched.append(path)
    return path

def resource(kind):
    text = Path("cmake/windows/app.rc.in").read_text()
    text = text.replace("Wind Waker HD Recomp",title).replace(
        "Native PC port; contains no game files or game code.", f"{BUILD_NAME} local build.")
    if release_host:
        text = text.replace("https://github.com/ZeldaWWHDRecomp/ZeldaWWHDRecomp", "https://github.com/Flunnk/Recolored")
        text = text.replace(f"{BUILD_NAME} local build.", "Recolored for Windows x64.")
    fields = dict(ORIGINAL=Path(exe).name if kind == "gui" else game_exe, INTERNAL=title, DESCRIPTION=title,
                  VERSION_STRING=sdk["version"], VERSION_COMMAS=",".join(re.findall(r"\d+", sdk["version"])[:3] + ["0"]),
                  MANIFEST_LINE=f'1 24 "cmake/windows/{kind}.manifest"')
    for key, value in fields.items():
        text = text.replace("@WWHD_RC_"+key+"@",value)
    if Path("cmake/windows/recolored.ico").is_file():
        text += '\n1 ICON "cmake/windows/recolored.ico"\n'
    rc = build / (kind+".rc")
    rc.write_text(text)
    obj = rc.with_suffix(".res")
    run("x86_64-w64-mingw32-windres","-I.",rc,"-O","coff","-o",obj)
    return obj.as_posix()

def patch_things():
    # PMCS script bindings, TwistShop update, effect creation and random RGB paths.
    edits = [
        (f"c->r[7] = ld32(c->r[31] + 0x00000038u); /* {H(0x026299D4)}: 80FF0038 */",
         "shop", "c->r[31]"),
        (f"c->lr = 0x{H(0x0254BAC4)}u; f_{H(0x0226DC58)}(c);", "track", "c->r[3]"),
        (f"c->lr = 0x{H(0x0254A31C)}u; f_{H(0x0226DC58)}(c);", "delete", "c->r[3]"),
        (f"c->r[4] = ld32(c->r[28] + 0x00000010u); /* {H(0x0222A99C)}: 809C0010 */",
         "effect", "ld32(ld32(c->r[28]+0x10))"),
        (f"c->r[9] = ld32(c->r[31] + 0x0000064Cu); /* {H(0x026BDE3C)}: 813F064C */",
         "drop", "c->r[31]"),
        (f"c->r[9] = ld32(c->r[31] + 0x0000064Cu); /* {H(0x026BDEEC)}: 813F064C */",
         "drop", "c->r[31]"),
    ]
    touched = []
    for original, event, arg in edits:
        path = find_code_file(original, f"thing:{event}")
        body = gen_text(path)
        name = "pmcs_twist_" + event
        call = f"{{ extern void {name}(Cpu*, unsigned); {name}(c, {arg}); }} "
        if body.count(original) != 1:
            sys.exit(f"Unexpected {BUILD_NAME} Thing code at " + original)
        if call + original not in body:
            set_gen_text(path, body.replace(original, call + original))
        touched.append(path)
    return touched

def patch_events():
    # Insert before the indicated instruction, including on incremental builds.
    hooks = {
        0x0212E89C: "battle_start(c, c->r[31])",
        0x0212DA80: "battle_end(c, c->r[31])",
        0x0212FBD8: "perfect(c, c->r[3])",
        0x0212FBFC: "perfect(c, c->r[3])",
        0x0212FFF0: "bonus_begin(c, c->r[4])",
        0x0212FFF4: "bonus_end(c, c->r[31])",
        0x0262FF84: "manual_resource(c, c->r[3])",
        0x022122B8: "wallet_change(c, c->r[11])",
        0x0221231C: "wallet_change(c, c->r[8])",
        0x02211E94: "wallet_snapshot(c, c->r[30])",
        0x022120D4: "wallet_snapshot(c, c->r[31])",
        0x0265D938: "world_request(c, c->r[29])",
        0x0265D980: "world_open(c, c->r[3])",
        0x022C4668: "card_step(c, c->r[31])",
        0x022C4014: "item(c, c->r[30])",
        0x022B4198: "field_return(c, 0)",
        0x025E3194: "frame_delta(c, c->r[29])",
        0x0260A064: "field_hud(c, c->r[31])",
        0x024BB3D4: "door_animation(c, c->r[3])",
        0x024BC5A4: "door_material(c, c->r[29])",
        0x02384BA0: "door_swap(c, 0)",
        0x02382C88: "swap_interval(c, c->r[3])",
        0x0238583C: "swap_interval(c, c->r[3])",
        0x025A2F88: "twist_jingle(c, c->r[3])",
        0x0241D518: "manual_tick(c, c->r[30])",
        0x0241DE2C: "hint(c, c->r[6])",
        0x0241DEB0: "hint(c, c->r[8])",
        0x0241DF68: "controls(c, c->r[6])",
        0x0241E01C: "controls(c, c->r[7])",
        0x0241E0D4: "controls(c, c->r[0])",
        0x0254BAC4: "twist_resolved(c, c->r[3])",
        0x0254BAD0: "twist_model(c, c->r[3])",
        0x02261C1C: "twist_hidden(c, c->r[3])",
    }
    touched = []

    def replace_exact(old, new, label=""):
        return replace_exact_gen(old, new, touched, label)

    # Normal victory perfect-bonus gate
    replace_exact(
        f"if (!c->cr[2]) {{ goto L_{H(0x02130004)}; }} /* {H(0x0212FBCC)}: 40820438 */",
        f"{{ extern int pmcs_bonus_paid(unsigned); if (pmcs_bonus_paid(c->r[30])) goto L_{H(0x02130004)}; }} /* {H(0x0212FBCC)}: once */",
        "battle_bonus_once",
    )
    replace_exact(
        f"if (!c->cr[2]) {{ goto L_{H(0x0212FBF0)}; }} /* {H(0x0212FBDC)}: 40820014 */",
        f"if (!c->cr[2]) {{ goto L_{H(0x0212FBF0)}; }} if (ld8(c->r[30]+0x3D)) goto L_{H(0x02130004)}; /* {H(0x0212FBDC)}: perfect only */",
        "battle_perfect_only",
    )

    # Native C++ LZ unpacker hook
    unpack_old = f"c->r[10] = 0u + 0x100B0000u; /* {H(0x0233C76C)}: 3D40100B */"
    unpack_inj = f"{{ extern int pmcs_unpack(unsigned,unsigned,unsigned,unsigned); if (pmcs_unpack(c->r[4],c->r[7],c->r[29],c->r[31])) goto L_{H(0x0233CB44)}; }}"
    unpack_path = find_code_file(unpack_old, "pmcs_unpack")
    body = gen_text(unpack_path)
    if unpack_inj not in body:
        set_gen_text(unpack_path, body.replace(unpack_old, unpack_inj + "\n    " + unpack_old))
    touched.append(unpack_path)

    # Expired item handle guard (bl opcode varies between regions)
    exp_pat = rf"c->lr = 0x{H(0x0251686C)}u; f_{H(0x02262F24)}\(c\); /\* {H(0x02516868)}: [0-9A-F]{{8}} \*/"
    exp_new = (f"if (c->r[3]) {{ c->lr = 0x{H(0x0251686C)}u; f_{H(0x02262F24)}(c); }} "
               f"else {{ extern void pmcs_expired_item(Cpu*, unsigned); pmcs_expired_item(c,c->r[1]+0x18); }} "
               f"/* {H(0x02516868)}: checked handle */")
    exp_path = find_code_file_re(exp_pat + "|" + re.escape(exp_new), "expired_item", hint=f"/* {H(0x02516868)}:")
    body = gen_text(exp_path)
    if exp_new not in body:
        body, n = re.subn(exp_pat, exp_new, body)
        if n != 1:
            sys.exit(f"Unexpected {BUILD_NAME} expired item call at {H(0x02516868)}")
        set_gen_text(exp_path, body)
    touched.append(exp_path)

    # Skip only the tracked model, even in passes that ignore the hidden flag.
    for pc, reg, end in [
        (0x0238D230, 31, 0x0238D364),
        (0x0238A4E4, 31, 0x0238A5BC),
        (0x0239A1EC, 31, 0x0239A370),
        (0x023BA328, 26, 0x023BA540),
    ]:
        h_pc, h_end = H(pc), H(end)
        pat = rf"^    [^\n]+/\* {h_pc}: [A-F0-9]{{8}} \*/$"
        path = find_code_file_re(pat, f"twist_cull:{h_pc}", hint=f"/* {h_pc}:")
        body = gen_text(path)
        guard = f"    {{ extern int pmcs_twist_cull(unsigned); if (pmcs_twist_cull(c->r[{reg}])) goto L_{h_end}; }}"
        if guard not in body:
            lines = re.findall(pat, body, re.M)
            if len(lines) != 1 or f"L_{h_end}:" not in body:
                sys.exit(f"Unexpected {BUILD_NAME} renderer at {h_pc}")
            set_gen_text(path, body.replace(lines[0], guard + "\n" + lines[0]))
        touched.append(path)

    # Ignore footer Config/Manual/Display actions in Plus menu
    replace_exact(
        f"if (c->cr[2]) {{ goto L_{H(0x0241D924)}; }} /* {H(0x0241D8A4)}: 41820080 */",
        f"goto L_{H(0x0241D924)}; /* {H(0x0241D8A4)}: skip Config for all input sources */",
        "skip_config",
    )
    replace_exact(
        f"c->r[0] = c->r[0] & 0x00000002u; cr0_rc(c, c->r[0]); /* {H(0x0241D924)}: 540007BD */",
        f"goto L_{H(0x0241E228)}; /* {H(0x0241D924)}: no electronic manual */",
        "skip_manual",
    )
    replace_exact(
        f"c->r[8] = c->r[0] & 0x00000004u; cr0_rc(c, c->r[8]); /* {H(0x0241DDE0)}: 5408077B */",
        f"goto L_{H(0x0241DF1C)}; /* {H(0x0241DDE0)}: fixed display */",
        "fixed_display",
    )

    # Keep IconTvDrc hidden from initialization. Bypass its touch and Minus handler.
    replace_exact(
        f"{{ uint32_t ea = c->r[1] + 0xFFFFFFD8u; st32(ea, c->r[1]); c->r[1] = ea; }} /* {H(0x0243F9DC)}: 9421FFD8 */",
        f"return; /* {H(0x0243F9DC)}: no IconTvDrc */",
        "no_icon_tvdrc",
    )
    replace_exact(
        f"c->r[9] = ld32(c->r[30] + 0x0000012Cu); /* {H(0x0243FF44)}: 813E012C */",
        f"goto L_{H(0x02440064)}; /* {H(0x0243FF44)}: no screen toggle */",
        "no_screen_toggle",
    )
    replace_exact(
        f"c->r[11] = ld8(c->r[12] + 0x00000004u); /* {H(0x024404F8)}: 896C0004 */",
        f"st8(c->r[12]+4,1); c->r[11]=1; /* {H(0x024404F8)}: GamePad */",
        "force_gamepad",
    )

    # Insert all PC-level event hooks
    for pc, expr in hooks.items():
        h_pc = H(pc)
        pat = rf"^    [^\n]+/\* {h_pc}: [A-F0-9]{{8}} \*/$"
        path = find_code_file_re(pat, f"event:{h_pc}", hint=f"/* {h_pc}:")
        body = gen_text(path)
        name = "pmcs_" + expr.split("(")[0]
        check = name == "pmcs_twist_hidden"
        call = f"pmcs_{expr}"
        stmt = f"if ({call}) return;" if check else call + ";"
        hook = f"    {{ extern {'int' if check else 'void'} {name}(Cpu*, unsigned); {stmt} }} /* event {h_pc} */\n"
        matches = re.findall(pat, body, re.M)
        if len(matches) != 1:
            sys.exit(f"Unexpected {BUILD_NAME} event code at {h_pc}")
        if hook + matches[0] not in body:
            set_gen_text(path, body.replace(matches[0], hook + matches[0]))
        touched.append(path)

    return touched

def patch_wheel_dispatch(touched):
    # Script scheduler: r4 is the context before register localization.
    entry = f"PPC_ENTER(0x{H(0x02116B84)}u);"
    return replace_exact_gen(entry, entry + " { extern void pmcs_wheel_dispatch(Cpu*); pmcs_wheel_dispatch(c); }",
                             touched, "R2 wheel script dispatch")

def patch_wheel_wait(touched):
    # waitframe's decrement. Support both localized registers and the
    # --preserve-registers output, including existing generated caches.
    marker = f"/* {H(0x024576B8)}: EDADF828 */"
    path = find_code_file(marker, "water wheel waitframe")
    body = gen_text(path)
    line = next(s for s in body.splitlines() if s.endswith(marker))
    if "pmcs_wheel_wait(" in line:
        return path
    for ctx, left, delta in (("r30", "f13_0", "f31_0"),
                             ("c->r[30]", "c->f[13].ps0", "c->f[31].ps0")):
        expr = f"to_single({left} - {delta})"
        if expr in line:
            hook = f"to_single(pmcs_wheel_wait({ctx}, {left}, {delta}))"
            op = line.removesuffix(marker).strip().replace(expr, hook)
            patched = f"    {{ extern double pmcs_wheel_wait(unsigned, double, double); {op} }} {marker}"
            set_gen_text(path, body.replace(line, patched))
            touched.append(path)
            return path
    sys.exit(f"Unexpected {BUILD_NAME} waitframe decrement at {marker}")

def patch_state_tick(touched):
    # CNFE01 outer loop calls this with LR 025DD644. Enter before the
    # callee copies Cpu registers into locals or creates its stack frame.
    entry = "PPC_ENTER(0x025E0CE0u);"
    return replace_exact_gen(entry, entry + " { extern void pmcs_savestate_tick(Cpu*); pmcs_savestate_tick(c); }",
                             touched, "CNFE01 full-state boundary")

def patch_state_title(touched):
    # Keep the title's own readiness checks, fade, cleanup and scene loader.
    entry = "PPC_ENTER(0x0244025Cu);"
    unit = replace_exact_gen(entry, entry + " { extern void pmcs_ss_title(Cpu*); pmcs_ss_title(c); }",
                             touched, "CNFE01 title update")
    confirm = "c->r[5] = c->r[3] & 0x00000100u; cr0_rc(c, c->r[5]); /* 0243FBA4: 546505EF */"
    opening = "if (c->cr[2]) { goto L_024401F0; } /* 02440134: 418200BC */"
    for insn, hook in (
        (confirm, "{ extern unsigned pmcs_ss_confirm(unsigned); c->r[3] = pmcs_ss_confirm(c->r[3]); }"),
        (opening, "{ extern int pmcs_ss_opening(void); if (pmcs_ss_opening()) goto L_024401F0; }"),
    ):
        if replace_exact_gen(insn, hook + "\n    " + insn, touched, "CNFE01 title resume") != unit:
            sys.exit("Unexpected split of CNFE01 title code")
    # Opening uses the map ID both to prepare its resources and to create
    # GamePlay. Redirect only these argument loads, never shared RPX text.
    for pc, reg, base, suffix, kind in [
        *((pc, 4, 31, "86D0", 0) for pc in ("02442F8C","02442FD0","02442FE8",
                                             "02442FF8","02443034","02443040")),
        ("024435E4", 5, 5, "86EC", 0), ("02443610", 5, 5, "8714", 1),
    ]:
        word = (14 << 26) | (reg << 21) | (base << 16) | int(suffix, 16)
        marker = f"/* {pc}: {word:08X} */"
        body = gen_text(unit)
        dest = f"r{reg}" if f"r{reg} = r{base} + 0xFFFF{suffix}u; {marker}" in body else f"c->r[{reg}]"
        hook = f" {{ extern unsigned pmcs_ss_arg(unsigned,unsigned); {dest} = pmcs_ss_arg({kind}, {dest}); }}"
        if replace_exact_gen(marker, marker + hook, touched, "CNFE01 field arguments") != unit:
            sys.exit("Unexpected split of CNFE01 Opening code")
    entry = "PPC_ENTER(0x022B54DCu);"
    field = replace_exact_gen(entry, entry + " { extern void pmcs_ss_field(Cpu*); pmcs_ss_field(c); }",
                              touched, "CNFE01 field initialization")
    return unit, field

def patch_guest():
    touched = []
    patch_wheel_dispatch(touched)
    patch_wheel_wait(touched)
    if BUILD_NAME == "CNFE01":
        patch_state_tick(touched)
        patch_state_title(touched)

    def replace_exact(old, new, label=""):
        return replace_exact_gen(old, new, touched, label)

    # Movie EOF audio wait fix
    replace_exact(
        f"c->r[10] = ld8(c->r[30] + 0x000000B5u); /* {H(0x024350F0)}: 895E00B5 */",
        (f"{{ uint32_t ax=ld32(c->r[30]+176); c->r[10] = ld8(c->r[30]+181) || "
         f"(ld8(ax+64)==4 && !ld32(ax+44) && !ld32(ax+48)); }} /* {H(0x024350F0)}: movie EOF */"),
        "movie_eof",
    )

    # Paperyze hand & card selection (+ native card scrolling in Pause Cards tab)
    paperyze_orig = f"c->r[0] = ld32(c->r[29] + 0x00000068u); /* {H(0x0242C1E0)}: 801D0068 */"
    paperyze_prev1 = f"c->r[0] = ld32(c->r[29]+0x68); if (c->lr==0x{H(0x02430310)}u && c->r[0]==4) c->r[0]=1; /* {H(0x0242C1E0)}: Paperyze */"
    paperyze_prev2 = (
        f"c->r[0] = ld32(c->r[29]+0x68); "
        f"if ((c->lr==0x{H(0x02430310)}u && c->r[0]==4) || (c->lr==0x{H(0x0241F58C)}u && c->r[0]==0)) c->r[0]=1; "
        f"/* {H(0x0242C1E0)}: Paperyze + Pause Cards */"
    )
    paperyze_prev3 = (
        f"c->r[0] = ld32(c->r[29]+0x68); "
        f"if ((c->lr==0x{H(0x02430310)}u && c->r[0]==4) || (c->lr==0x{H(0x0241F58C)}u && (c->r[0]==0 || c->r[0]==3))) c->r[0]=1; "
        f"/* {H(0x0242C1E0)}: Paperyze + Pause Cards v2 */"
    )
    paperyze_new = (
        f"c->r[0] = ld32(c->r[29]+0x68); "
        f"if ((c->lr==0x{H(0x02430310)}u && c->r[0]==4) || "
        f"(c->lr==0x{H(0x0241F58C)}u && (c->r[0]==0 || c->r[0]==3)) || "
        f"c->lr==0x{H(0x02623AB4)}u) c->r[0]=1; "
        f"/* {H(0x0242C1E0)}: Paperyze + Pause Cards + Card Shop Sell */"
    )
    paperyze_src = find_code_file_any((paperyze_new, paperyze_prev3, paperyze_prev2, paperyze_prev1, paperyze_orig), "paperyze_layout")
    paperyze_txt = gen_text(paperyze_src)
    paperyze_old = (paperyze_prev3 if paperyze_prev3 in paperyze_txt else
                    paperyze_prev2 if paperyze_prev2 in paperyze_txt else
                    paperyze_prev1 if paperyze_prev1 in paperyze_txt else paperyze_orig)
    replace_exact(paperyze_old, paperyze_new, "paperyze_layout")
    replace_exact(
        f"c->r[0] = ld32(c->r[31] + 0x00000150u); /* {H(0x024304BC)}: 801F0150 */",
        f"""{{ /* {H(0x024304BC)}: Paperyze */
        uint32_t hand = c->r[31]+0x18, accepted = ld32(hand+0x58);
        uint32_t begin = ld32(hand+4), end = ld32(hand+8);
        c->r[0] = ld32(hand+0x138);
        if (c->r[0]==0xffffffffu && (c->r[27]&0x300u)==0x100u &&
            begin && end>begin && accepted<(end-begin)/4 && accepted==ld32(hand+0x5c)) {{
            st8(ld32(begin+4*accepted)+0x11f,1);
            st32(hand+0x138,accepted);
            c->r[0]=accepted;
        }}
    }}""",
        "paperyze_accept",
    )

    # Paperyze paint state 6 inputs
    replace_exact(
        f"if (c->cr[2]) {{ goto L_{H(0x02430164)}; }} /* {H(0x0243015C)}: 41820008 */",
        f"if (c->cr[2] || ld32(c->r[31])==6) {{ goto L_{H(0x02430164)}; }} /* {H(0x0243015C)}: pad */",
        "paint_pad",
    )
    replace_exact(
        f"c->r[0] = 0u + 0x00000006u; /* {H(0x024308F4)}: 38000006 */",
        f"st8(c->r[31]+0x990,0); c->r[0]=6; /* {H(0x024308F4)}: paint entry */",
        "paint_entry",
    )
    replace_exact(
        f"c->r[0] = c->r[5] & 0x00000001u; cr0_rc(c, c->r[0]); /* {H(0x0243092C)}: 54A007FF */",
        f"c->r[0]=0; cr0_rc(c,0); /* {H(0x0243092C)}: ignore touch Back */",
        "paint_ignore_back",
    )

    # Replace touch hit tests in paint state
    start = f"L_{H(0x02430AAC)}: ;"
    end = f"    c->r[5] = ld32(c->r[27] + 0x00000000u); /* {H(0x02430BB4)}: 80BB0000 */"
    paint_path = find_code_file(start, "paint_block")
    movie = gen_text(paint_path)
    if movie.count(start) != 1 or movie.count(end) != 1:
        sys.exit(f"Unexpected {BUILD_NAME} paint block")
    first = movie.index(start) + len(start)
    last = movie.index(end)
    stroke = f"""
    {{ /* Paperyze paint stroke */
        uint32_t panel=c->r[31], pressed=c->r[27];
        c->r[27]=panel+0x980;
        if (!ld8(panel+0x990)) {{
            if (!(pressed & 0x100u)) goto L_{H(0x024311E8)};
            st8(panel+0x990,1);
        }}
    }}
"""
    if movie[first:last] != stroke and f"/* {H(0x02430BB0)}: 41820638 */" not in movie[first:last]:
        sys.exit(f"Unexpected {BUILD_NAME} paint touch tests")
    movie = movie[:first] + stroke + movie[last:]
    for eur_lr, axis in ((0x02430CC0, "x"), (0x02430CD4, "y"), (0x02431098, "x"), (0x024310AC, "y")):
        getter = H(0x0243BF68 if axis == "x" else 0x0243BF70)
        old = f"c->lr = 0x{H(eur_lr)}u; f_{getter}(c);"
        pos = ("ldf32(0x10046990u)+ldf32(c->r[31]+0x290)" if axis == "x" else
               "ldf32(0x10046994u)-ldf32(c->r[31]+0x294)")
        new = f"c->lr = 0x{H(eur_lr)}u; c->f[1].ps0 = {pos};"
        if movie.count(old) + movie.count(new) != 1:
            sys.exit(f"Unexpected {BUILD_NAME} paint effect at {H(eur_lr)}")
        movie = movie.replace(old, new)
    set_gen_text(paint_path, movie)
    touched.append(paint_path)

    # cf.bin: default to buttons
    replace_exact(
        f"st32(c->r[31] + 0x00000008u, c->r[0]); /* {H(0x021EF104)}: 901F0008 */",
        f"st32(c->r[31] + 8, 1); /* {H(0x021EF104)}: default buttons */",
        "cf_default",
    )
    replace_exact(
        f"c->r[0] = ld32(c->r[12] + 0x00000008u); /* {H(0x021EF37C)}: 800C0008 */",
        f"if (!ld32(c->r[12]+8)) st32(c->r[12]+8,1); c->r[0]=ld32(c->r[12]+8); /* {H(0x021EF37C)}: cf.bin */",
        "cf_load",
    )

    # Tutorial battle: keep Basic + Buttons (1)
    tut_old = f"st32(c->r[7] + 0x00000008u, c->r[29]); /* {H(0x02186950)}: 93A70008 */"
    tut_new = f"(void)0; /* {H(0x02186950)}: {BUILD_NAME} keep button controls */"
    tut_path = replace_exact(tut_old, tut_new, "tutorial_reset")
    if f"/* {H(0x02186944)}:" not in gen_text(tut_path):
        sys.exit(f"Unexpected {BUILD_NAME} tutorial code")
    replace_exact(
        f"c->r[8] = ld32(c->r[5] + 0x00000008u); /* {H(0x02186940)}: 81050008 */",
        f"st32(c->r[5]+8,1); c->r[8]=1; /* {H(0x02186940)}: TN_YA_EVT_01_02 buttons */",
        "tutorial_mode",
    )

    # Pause / Field Menu hooks: Cartas, Estado, Objetos
    replace_exact(
        f"PPC_ENTER(0x{H(0x0241F268)}u);",
        f"PPC_ENTER(0x{H(0x0241F268)}u); {{ extern void pmcs_pause_cards_enter(unsigned); pmcs_pause_cards_enter(c->r[3]); }}",
        "pause_cards_enter",
    )
    inv_call = f"c->lr = 0x{H(0x0241F58C)}u; f_{H(0x0242C198)}(c); /* {H(0x0241F588)}: 4800CC11 */"
    inv_prev = f"""c->lr = 0x{H(0x0241F58C)}u; f_{H(0x0242C198)}(c); /* {H(0x0241F588)}: menu cards */
    {{ extern int pmcs_menu_scroll(void);
      int step = pmcs_menu_scroll();
      uint32_t hand = c->r[31]+0x18, begin = ld32(hand+4);
      if (step && begin && ld32(hand+8)>begin && ld32(hand+0x130)==0 &&
          ld32(hand+0x138)==0xffffffffu && ld32(hand+0x134)==0xffffffffu) {{
          c->r[3]=hand; c->r[4]=ld32(hand+0x5c)+step; c->r[5]=1;
          c->lr=0x{H(0x0241F58C)}u; f_{H(0x024274C0)}(c);
      }}
    }}"""
    inv_new = f"""c->lr = 0x{H(0x0241F58C)}u; f_{H(0x0242C198)}(c); /* {H(0x0241F588)}: menu cards */
    {{ extern int pmcs_pause_cards_tick(unsigned);
      int trashIdx = pmcs_pause_cards_tick(c->r[31]);
      if (trashIdx >= 0) {{
          extern void f_{H(0x0242F63C)}(Cpu*);
          extern void f_{H(0x0242F7DC)}(Cpu*);
          extern void f_{H(0x02426CB8)}(Cpu*);
          uint32_t hand = c->r[31] + 0x18u;
          uint32_t begin = ld32(hand + 4u);
          uint32_t end = ld32(hand + 8u);
          if (begin && end > begin && (uint32_t)trashIdx < (end - begin) / 4u) {{
              uint32_t elem = begin + (uint32_t)trashIdx * 4u;
              c->r[3] = hand + 0x10u; c->r[4] = elem;
              c->lr = 0x{H(0x0241F58C)}u; f_{H(0x0242F63C)}(c);
              c->r[1] -= 0x10u;
              st32(c->r[1] + 8u, elem);
              c->r[3] = hand; c->r[4] = c->r[1] + 8u;
              c->lr = 0x{H(0x0241F58C)}u; f_{H(0x0242F7DC)}(c);
              c->r[1] += 0x10u;
              c->r[3] = hand; c->r[4] = 0u; c->r[5] = 1u;
              c->lr = 0x{H(0x0241F58C)}u; f_{H(0x02426CB8)}(c);
              stf32(hand + 0xBCu, 0.0f);
              st32(hand + 0x15Cu, 0xFFFFFFFFu);
              st32(hand + 0x158u, 0xFFFFFFFFu);
              st32(hand + 0x138u, 0xFFFFFFFFu);
              st32(hand + 0x13Cu, 0u);
              st32(c->r[31] + 0x434u, 0u);
          }}
      }}
    }}"""
    inv_src = find_code_file_any((inv_new, inv_prev, inv_call), "inventory_hand")
    replace_exact(inv_prev if inv_prev in gen_text(inv_src) else inv_call,
                  inv_new, "inventory_hand")

    # Extract .data rowHeight addresses dynamically for Estado & Objetos (EUR + USA safe).
    status_scroll_txt = gen_text(find_code_file(f"void f_{H(0x02422B20)}(", "status_scroll"))
    m_s_hi = re.search(rf"r29 = 0u \+ 0x([0-9A-F]{{8}})u; /\* {H(0x02422BEC)}:", status_scroll_txt)
    m_s_lo = re.search(rf"r29 = r29 \+ 0x([0-9A-F]{{8}})u; /\* {H(0x02422BF0)}:", status_scroll_txt)
    if not m_s_hi or not m_s_lo:
        sys.exit(f"Failed to extract {BUILD_NAME} status rowHeight address")
    status_row_h_addr = (int(m_s_hi.group(1), 16) + int(m_s_lo.group(1), 16)) & 0xFFFFFFFF

    items_scroll_txt = gen_text(find_code_file(f"void f_{H(0x0241A1F4)}(", "items_scroll"))
    m_i_hi = re.search(rf"r4 = 0u \+ 0x([0-9A-F]{{8}})u; /\* {H(0x0241A2A8)}:", items_scroll_txt)
    m_i_lo = re.search(rf"r4 = r4 \+ 0x([0-9A-F]{{8}})u; /\* {H(0x0241A2B4)}:", items_scroll_txt)
    if not m_i_hi or not m_i_lo:
        sys.exit(f"Failed to extract {BUILD_NAME} items rowHeight address")
    items_row_h_addr = (int(m_i_hi.group(1), 16) + int(m_i_lo.group(1), 16)) & 0xFFFFFFFF

    replace_exact(
        f"PPC_ENTER(0x{H(0x02422F98)}u);",
        f"PPC_ENTER(0x{H(0x02422F98)}u); {{ extern void pmcs_pause_status_tick(unsigned, int, float); extern void f_{H(0x02420174)}(Cpu*); uint32_t _p = c->r[3], _lr = c->lr; f_{H(0x02420174)}(c); int _maxRows = (int)c->r[3]; c->r[3] = _p; c->lr = _lr; pmcs_pause_status_tick(_p, _maxRows, ldf32(0x{status_row_h_addr:08X}u)); }}",
        "pause_status_tick",
    )
    items_enter_orig = f"PPC_ENTER(0x{H(0x0241BB84)}u);"
    items_enter_prev = (
        f"PPC_ENTER(0x{H(0x0241BB84)}u); {{ extern unsigned pmcs_pause_items_tick(unsigned, float); "
        f"extern void pmcs_pause_items_set_pane(unsigned); extern void f_{H(0x02414B1C)}(Cpu*); "
        f"uint32_t _p = c->r[3], _lr = c->lr; uint32_t _slot = pmcs_pause_items_tick(_p, ldf32(0x{items_row_h_addr:08X}u)); "
        f"if (_slot) {{ c->r[3] = _slot + 0x20u; f_{H(0x02414B1C)}(c); pmcs_pause_items_set_pane(c->r[3]); }} "
        f"c->r[3] = _p; c->lr = _lr; }}"
    )
    items_enter_new = (
        f"PPC_ENTER(0x{H(0x0241BB84)}u); {{ extern unsigned pmcs_pause_items_tick(unsigned, float, int*, unsigned*); "
        f"extern void pmcs_pause_items_set_pane(unsigned); extern void f_{H(0x02414B1C)}(Cpu*); extern void f_{H(0x0241C370)}(Cpu*); "
        f"uint32_t _p = c->r[3], _lr = c->lr; int _subTab = -1; uint32_t _subLayout = 0u; "
        f"uint32_t _slot = pmcs_pause_items_tick(_p, ldf32(0x{items_row_h_addr:08X}u), &_subTab, &_subLayout); "
        f"if (_subTab >= 0 && _subLayout) {{ "
        f"c->r[3] = _p; c->r[4] = (uint32_t)_subTab; c->r[5] = _subLayout; c->r[6] = 0x02u; f_{H(0x0241C370)}(c); "
        f"c->r[3] = _p; c->r[4] = (uint32_t)_subTab; c->r[5] = _subLayout; c->r[6] = 0x10u; f_{H(0x0241C370)}(c); }} "
        f"if (_slot) {{ c->r[3] = _slot + 0x20u; f_{H(0x02414B1C)}(c); pmcs_pause_items_set_pane(c->r[3]); }} "
        f"c->r[3] = _p; c->lr = _lr; }}"
    )
    items_enter_src = find_code_file_any((items_enter_new, items_enter_prev, items_enter_orig), "pause_items_tick")
    replace_exact(items_enter_prev if items_enter_prev in gen_text(items_enter_src) else items_enter_orig,
                  items_enter_new, "pause_items_tick")

    # Unlock control settings options in Setting.bfres
    for eur_lr in (0x0241D5E8, 0x0241DBDC, 0x0241DC14):
        replace_exact(
            f"c->lr = 0x{H(eur_lr)}u; f_{H(0x02416A4C)}(c);",
            f"c->lr = 0x{H(eur_lr)}u; c->r[3] = 0; /* {BUILD_NAME} control settings */",
            f"setting_chk_{H(eur_lr)}",
        )

    # Field menu button trigger & TraceMain scissors tick
    replace_exact(
        f"c->lr = 0x{H(0x022B37CC)}u; f_{H(0x022B26E4)}(c);",
        f"{{ extern int pmcs_menu_request(void); c->lr = 0x{H(0x022B37CC)}u; c->r[3] = pmcs_menu_request(); }}",
        "field_menu_request",
    )
    replace_exact(
        f"PPC_ENTER(0x{H(0x0231348C)}u);",
        f"PPC_ENTER(0x{H(0x0231348C)}u); {{ extern void pmcs_trace_tick(unsigned); pmcs_trace_tick(c->r[3]); }}",
        "trace_main_tick",
    )
    paperyze_tick_orig = f"PPC_ENTER(0x{H(0x024300D4)}u);"
    paperyze_tick_prev = f"PPC_ENTER(0x{H(0x024300D4)}u); {{ extern void pmcs_paperyze_tick(unsigned); pmcs_paperyze_tick(c->r[3]); }}"
    paperyze_tick_new = (
        f"PPC_ENTER(0x{H(0x024300D4)}u); {{ extern int pmcs_paperyze_tick(unsigned); "
        f"extern void pmcs_paperyze_write_anim_names(unsigned, int); "
        f"extern void f_{H(0x02630A70)}(Cpu*); "
        f"int _pz = pmcs_paperyze_tick(c->r[3]); "
        f"if (_pz) {{ uint32_t _p = c->r[3], _lr = c->lr, _sp = c->r[1]; "
        f"c->r[1] = _sp - 0x40u; pmcs_paperyze_write_anim_names(c->r[1] + 0x10u, _pz); "
        f"c->r[3] = _p + 0x2D0u; c->r[4] = c->r[1] + 0x10u; c->r[5] = c->r[1] + 0x20u; c->r[6] = 0u; "
        f"c->lr = 0x{H(0x024300D4)}u; f_{H(0x02630A70)}(c); "
        f"c->r[1] = _sp; c->r[3] = _p; c->lr = _lr; }} }}"
    )
    paperyze_tick_src = find_code_file_any((paperyze_tick_new, paperyze_tick_prev, paperyze_tick_orig), "paperyze_hud_tick")
    replace_exact(paperyze_tick_prev if paperyze_tick_prev in gen_text(paperyze_tick_src) else paperyze_tick_orig,
                  paperyze_tick_new, "paperyze_hud_tick")

    # Hide yellow BtnMenuDrc banner
    for eur_addr in (0x02416058, 0x024160B0):
        replace_exact(
            f"st32(ea, fw0); }} /* {H(eur_addr)}:",
            f"stf32(ea, -4096.0f); }} /* {H(eur_addr)}:",
            f"btn_menu_drc_{H(eur_addr)}",
        )

    # --- High-FPS authentic gameplay/UI speed patches ---
    # 1. Vertical physics integrator (f_0224FCB4 USA / f_0224FD40 EUR):
    #    Replace ceil(delta60) discrete stepping with smooth fractional 60 Hz integration
    #    so 40/90/120/180/240/Unlocked FPS preserve exact jump arcs & terminal velocity.
    replace_exact(
        f"PPC_ENTER(0x{H(0x0224FD40)}u);",
        f"PPC_ENTER(0x{H(0x0224FD40)}u); {{ extern void pmcs_grav_step(Cpu*); pmcs_grav_step(c); return; }}",
        "grav_integrator",
    )

    # 2. Battle card painting acceleration (f_0219A5C8 & f_0219CCA4 USA):
    #    Scale the fixed +0.25f/frame paint fill acceleration by delta30.
    #    EUR 0x0219BCB4 lies in a function with internal changes (f6 = f12 + f13
    #    vs USA 0x0219BC88 f13 = f11 + f13), mapped via _CS_EUR_SITE_OVERRIDES (MPL-2.0).
    if BUILD_NAME == "CNFE01":
        replace_exact(
            f"{{ double v = to_single(c->f[11].ps0 + c->f[13].ps0); c->f[13].ps0 = v; c->f[13].ps1 = v; }} /* {H(0x0219BCB4)}: EDAB682A */",
            f"{{ extern float pmcs_delta30(void); double v = to_single(c->f[11].ps0 + c->f[13].ps0 * (double)pmcs_delta30()); c->f[13].ps0 = v; c->f[13].ps1 = v; }} /* {H(0x0219BCB4)}: paint accel 30hz */",
            "paint_accel_1",
        )
    else:
        replace_exact(
            "{ double v = to_single(c->f[12].ps0 + c->f[13].ps0); c->f[6].ps0 = v; c->f[6].ps1 = v; } /* 0219BCB4: ECCC682A */",
            "{ extern float pmcs_delta30(void); double v = to_single(c->f[12].ps0 + c->f[13].ps0 * (double)pmcs_delta30()); c->f[6].ps0 = v; c->f[6].ps1 = v; } /* 0219BCB4: paint accel 30hz */",
            "paint_accel_1",
        )
    replace_exact(
        f"{{ double v = to_single(c->f[11].ps0 + c->f[8].ps0); c->f[0].ps0 = v; c->f[0].ps1 = v; }} /* {H(0x0219D750)}: EC0B402A */",
        f"{{ extern float pmcs_delta30(void); double v = to_single(c->f[11].ps0 + c->f[8].ps0 * (double)pmcs_delta30()); c->f[0].ps0 = v; c->f[0].ps1 = v; }} /* {H(0x0219D750)}: paint accel 30hz */",
        "paint_accel_2",
    )
    # 2b. Paperyze Thing-card painting fill & acceleration (f_0242FFF8 state 6 USA):
    #     Both fill += 2*rate (0x02430D50 USA) and rate += 0.25f (0x02430D54 USA) are
    #     unscaled per-frame increments (~16x faster at 120 FPS). Scale both by delta30.
    replace_exact(
        f"{{ double v = to_single(c->f[10].ps0 + c->f[7].ps0); c->f[10].ps0 = v; c->f[10].ps1 = v; }} /* {H(0x02430E2C)}: ED4A382A */",
        f"{{ extern float pmcs_delta30(void); double v = to_single(c->f[10].ps0 + c->f[7].ps0 * (double)pmcs_delta30()); c->f[10].ps0 = v; c->f[10].ps1 = v; }} /* {H(0x02430E2C)}: paperyze paint fill 30hz */",
        "paperyze_paint_fill",
    )
    replace_exact(
        f"{{ double v = to_single(c->f[8].ps0 + c->f[13].ps0); c->f[6].ps0 = v; c->f[6].ps1 = v; }} /* {H(0x02430E30)}: ECC8682A */",
        f"{{ extern float pmcs_delta30(void); double v = to_single(c->f[8].ps0 + c->f[13].ps0 * (double)pmcs_delta30()); c->f[6].ps0 = v; c->f[6].ps1 = v; }} /* {H(0x02430E30)}: paperyze paint accel 30hz */",
        "paperyze_paint_accel",
    )

    # 3. Battle card hand D-pad auto-repeat (f_0242C0BC USA):
    #    Pace the integer countdown (+0x2A4: 8 -> 4 -> 3 -> 2 -> 1) at 30 Hz.
    replace_exact(
        f"c->r[8] = ld32(c->r[29] + 0x000002A4u); /* {H(0x0242C2BC)}: 811D02A4 */",
        f"{{ extern int pmcs_card_repeat_tick(unsigned); if (!pmcs_card_repeat_tick(c->r[29])) goto L_{H(0x0242C300)}; }} c->r[8] = ld32(c->r[29] + 0x000002A4u); /* {H(0x0242C2BC)}: card repeat 30hz */",
        "card_repeat_dec",
    )
    replace_exact(
        f"c->r[9] = 0u + 0x00000008u; /* {H(0x0242C2F0)}: 39200008 */",
        f"{{ extern void pmcs_card_repeat_reset(unsigned); pmcs_card_repeat_reset(c->r[29]); }} c->r[9] = 0u + 0x00000008u; /* {H(0x0242C2F0)}: card repeat reset */",
        "card_repeat_reset",
    )

    # 4. Battle card position/scale/rotation/alpha 8-channel tween (f_024243DC USA):
    #    Scale the 8 elapsed += 1.0f increments by delta30 while keeping f31 == 1.0f intact.
    for eur_addr, opc, src_f, dst_f in (
        (0x024244FC, "EC69F82A", 9, 3),
        (0x0242455C, "ED0BF82A", 11, 8),
        (0x024245F4, "ED87F82A", 7, 12),
        (0x02424694, "EC08F82A", 8, 0),
        (0x024246EC, "EDAAF82A", 10, 13),
        (0x02424744, "ECECF82A", 12, 7),
        (0x0242479C, "ED87F82A", 7, 12),
        (0x024247F4, "EC69F82A", 9, 3),
    ):
        replace_exact(
            f"{{ double v = to_single(c->f[{src_f}].ps0 + c->f[31].ps0); c->f[{dst_f}].ps0 = v; c->f[{dst_f}].ps1 = v; }} /* {H(eur_addr)}: {opc} */",
            f"{{ extern float pmcs_delta30(void); double v = to_single(c->f[{src_f}].ps0 + c->f[31].ps0 * (double)pmcs_delta30()); c->f[{dst_f}].ps0 = v; c->f[{dst_f}].ps1 = v; }} /* {H(eur_addr)}: card tween 30hz */",
            f"card_tween_{H(eur_addr)}",
        )

    # 4b. Battle card menu state-transition wait counter (f_0242FFF8):
    #     Scale +1/frame wait (> 8) by fastBattleMenu QoL toggle at all framerates.
    replace_exact(
        f"c->r[5] = c->r[5] + 0x00000001u; /* {H(0x02430770)}: 38A50001 */",
        f"{{ extern uint32_t pmcs_battle_menu_wait_inc(unsigned, uint32_t); c->r[5] = pmcs_battle_menu_wait_inc(c->r[31] ^ 0x430694u, c->r[5]); }} /* {H(0x02430770)}: card menu wait qol */",
        "card_menu_wait_qol",
    )

    # 4c. Battle card menu & Battle Spin .bflyt layout animation playback speed (f_02630994, f_02631F64, f_0263243C):
    #     Apply fastBattleMenu QoL scale inside battle card menu (mode 1); normalize clockless
    #     animations by delta30 inside Battle Spin (mode 2).
    btl_caller = (
        f"((_lr >= 0x{H(0x0242B68C)}u && _lr <= 0x{H(0x024315DC)}u) || "
        f"(_lr >= 0x{H(0x0243F9DC)}u && _lr <= 0x{H(0x024407DC)}u))"
    )
    slot_caller = f"(_lr >= 0x{H(0x021A0838)}u && _lr <= 0x{H(0x021A5B88)}u)"
    anim_mode = f"({btl_caller} ? 1 : ({slot_caller} ? 2 : 0))"
    for eur_addr, lr_off, arr_reg, slot_reg, name in (
        (0x02630ADC, "0x2Cu", 29, 31, "card_menu_anim_02630ADC"),
        (0x02632100, "0x34u", 27, 30, "card_menu_anim_02632100"),
    ):
        a_orig = f"{{ uint32_t ea = c->r[12] + 0x00006084u; {{ double v = ldf32(ea); c->f[1].ps0 = v; c->f[1].ps1 = v; }} }} /* {H(eur_addr)}: C02C6084 */"
        a_prev = f"{{ extern float pmcs_battle_menu_anim_speed(int, unsigned, unsigned, float); uint32_t ea = c->r[12] + 0x00006084u; uint32_t _lr = ld32(c->r[1] + {lr_off}); double v = to_single(pmcs_battle_menu_anim_speed({btl_caller}, c->r[{arr_reg}], c->r[{slot_reg}], ldf32(ea))); c->f[1].ps0 = v; c->f[1].ps1 = v; }} /* {H(eur_addr)}: card menu anim qol */"
        a_new = f"{{ extern float pmcs_battle_menu_anim_speed(int, unsigned, unsigned, float); uint32_t ea = c->r[12] + 0x00006084u; uint32_t _lr = ld32(c->r[1] + {lr_off}); double v = to_single(pmcs_battle_menu_anim_speed({anim_mode}, c->r[{arr_reg}], c->r[{slot_reg}], ldf32(ea))); c->f[1].ps0 = v; c->f[1].ps1 = v; }} /* {H(eur_addr)}: card menu anim qol */"
        a_src = find_code_file_any((a_new, a_prev, a_orig), name)
        replace_exact(a_prev if a_prev in gen_text(a_src) else a_orig, a_new, name)

    s2550_orig_p = f"{{ uint32_t ea = c->r[12] + 0x00006084u; {{ double v = ldf32(ea); c->f[0].ps0 = v; c->f[0].ps1 = v; }} }} /* {H(0x02632550)}: C00C6084 */"
    s2550_new_p = f"{{ extern float pmcs_battle_menu_anim_speed(int, unsigned, unsigned, float); uint32_t ea = c->r[12] + 0x00006084u; uint32_t _lr = ld32(c->r[1] + 0x24u); double v = to_single(pmcs_battle_menu_anim_speed(({slot_caller} ? 2 : 0), c->r[11], c->r[31], ldf32(ea))); c->f[0].ps0 = v; c->f[0].ps1 = v; }} /* {H(0x02632550)}: slot anim speed 30hz */"
    s2550_orig_l = f"{{ uint32_t ea = r12 + 0x00006084u; {{ double v = ldf32(ea); f0_0 = v; f0_1 = v; }} }} /* {H(0x02632550)}: C00C6084 */"
    s2550_new_l = f"{{ extern float pmcs_battle_menu_anim_speed(int, unsigned, unsigned, float); uint32_t ea = r12 + 0x00006084u; uint32_t _lr = ld32(r1 + 0x24u); double v = to_single(pmcs_battle_menu_anim_speed(({slot_caller} ? 2 : 0), r11, r31, ldf32(ea))); f0_0 = v; f0_1 = v; }} /* {H(0x02632550)}: slot anim speed 30hz */"
    s2550_txt = gen_text(find_code_file_any((s2550_new_p, s2550_new_l, s2550_orig_p, s2550_orig_l), "slot_anim_02632550"))
    if s2550_orig_l in s2550_txt or s2550_new_l in s2550_txt:
        replace_exact(s2550_orig_l, s2550_new_l, "slot_anim_02632550")
    else:
        replace_exact(s2550_orig_p, s2550_new_p, "slot_anim_02632550")

    # 4d. Battle Spin ("Tómbola de Cartas") 30 Hz card easing tweens, phase waits, and coin counter roll:
    #     Scale the 6 elapsed += 1.0f increments in f_021A4948 by delta30 while keeping f31 == 1.0f intact.
    for eur_addr, opc, src_f, dst_f in (
        (0x021A4A48, "ECE8F82A", 8, 7),
        (0x021A4A9C, "EDA9F82A", 9, 13),
        (0x021A4AF4, "ED60F82A", 0, 11),
        (0x021A4B48, "ED46F82A", 6, 10),
        (0x021A4B9C, "ED47F82A", 7, 10),
        (0x021A4BF0, "ED28F82A", 8, 9),
    ):
        name = f"slot_card_tween_{H(eur_addr)}"
        t_orig_p = f"{{ double v = to_single(c->f[{src_f}].ps0 + c->f[31].ps0); c->f[{dst_f}].ps0 = v; c->f[{dst_f}].ps1 = v; }} /* {H(eur_addr)}: {opc} */"
        t_new_p = f"{{ extern float pmcs_delta30(void); double v = to_single(c->f[{src_f}].ps0 + c->f[31].ps0 * (double)pmcs_delta30()); c->f[{dst_f}].ps0 = v; c->f[{dst_f}].ps1 = v; }} /* {H(eur_addr)}: slot card tween 30hz */"
        t_orig_l = f"{{ double v = to_single(f{src_f}_0 + f31_0); f{dst_f}_0 = v; f{dst_f}_1 = v; }} /* {H(eur_addr)}: {opc} */"
        t_new_l = f"{{ extern float pmcs_delta30(void); double v = to_single(f{src_f}_0 + f31_0 * (double)pmcs_delta30()); f{dst_f}_0 = v; f{dst_f}_1 = v; }} /* {H(eur_addr)}: slot card tween 30hz */"
        t_txt = gen_text(find_code_file_any((t_new_p, t_new_l, t_orig_p, t_orig_l), name))
        if t_orig_l in t_txt or t_new_l in t_txt:
            replace_exact(t_orig_l, t_new_l, name)
        else:
            replace_exact(t_orig_p, t_new_p, name)

    # Pace all 7 unscaled integer frame-wait counters on r30 + 0x1010 in f_021A2D5C at 30 Hz.
    for eur_addr, opc, reg_n, tag in (
        (0x021A2FC8, "38E70001", 7,  "0x1A2F90u"),
        (0x021A3214, "3B9C0001", 28, "0x1A31DCu"),
        (0x021A3314, "398C0001", 12, "0x1A32DCu"),
        (0x021A4178, "38C60001", 6,  "0x1A4140u"),
        (0x021A42AC, "39290001", 9,  "0x1A4274u"),
        (0x021A4578, "396B0001", 11, "0x1A4540u"),
        (0x021A4728, "38C60001", 6,  "0x1A46F0u"),
    ):
        name = f"slot_wait_{H(eur_addr)}"
        w_orig_p = f"c->r[{reg_n}] = c->r[{reg_n}] + 0x00000001u; /* {H(eur_addr)}: {opc} */"
        w_new_p = f"{{ extern uint32_t pmcs_countup_30hz(unsigned, uint32_t); c->r[{reg_n}] = pmcs_countup_30hz(c->r[30] ^ {tag}, c->r[{reg_n}]); }} /* {H(eur_addr)}: slot wait 30hz */"
        w_orig_l = f"r{reg_n} = r{reg_n} + 0x00000001u; /* {H(eur_addr)}: {opc} */"
        w_new_l = f"{{ extern uint32_t pmcs_countup_30hz(unsigned, uint32_t); r{reg_n} = pmcs_countup_30hz(r30 ^ {tag}, r{reg_n}); }} /* {H(eur_addr)}: slot wait 30hz */"
        w_txt = gen_text(find_code_file_any((w_new_p, w_new_l, w_orig_p, w_orig_l), name))
        if w_orig_l in w_txt or w_new_l in w_txt:
            replace_exact(w_orig_l, w_new_l, name)
        else:
            replace_exact(w_orig_p, w_new_p, name)

    # Gate coin counter roll & highlight timer in f_021A57D4 at 30 Hz.
    replace_exact(
        f"c->r[10] = 0u + 0x100B0000u; /* {H(0x021A58A4)}: 3D40100B */",
        f"{{ extern int pmcs_tick_30hz_immediate(unsigned); if (!pmcs_tick_30hz_immediate(c->r[29] ^ 0x1A586Cu)) {{ c->r[12] = ld32(c->r[29] + 0x0000102Cu); goto L_{H(0x021A58F4)}; }} }} c->r[10] = 0u + 0x100B0000u; /* {H(0x021A58A4)}: slot coin roll 30hz */",
        "slot_coin_roll_30hz",
    )

    # 5. Dialogue typewriter, line scroll, and wait/close timers (f_025E93EC USA):
    #    Keep A/B instant-skip polling at native FPS while pacing text printing & waits at 30 Hz.
    #    Composed cleanly with optional instant dialogue text QoL (pmcs_qol_text_starts sets +0x1934=1).
    talk_orig = f"c->r[10] = ld32(c->r[29] + 0x00001928u); /* {H(0x025E97E0)}: 815D1928 */"
    talk_prev = (
        f"{{ extern int pmcs_talk_tick(unsigned, int); "
        f"uint32_t _mgr = ld32(0x100B5F7Cu); "
        f"if (!ld8(c->r[29] + 0x1934u) && _mgr && !ld8(_mgr + 0x28u)) {{ "
        f"Cpu _t = *c; _t.r[1] -= 0x40; _t.r[3] = c->r[29]; _t.lr = 0x{H(0x025E97E0)}u; f_{H(0x025E8510)}(&_t); "
        f"if (_t.r[3]) st8(c->r[29] + 0x1934u, 1); }} "
        f"if (!ld8(c->r[29] + 0x1934u) && !pmcs_talk_tick(c->r[29], 0)) goto L_{H(0x025E9EF0)}; }} "
        f"c->r[10] = ld32(c->r[29] + 0x00001928u); /* {H(0x025E97E0)}: talk typewriter 30hz */"
    )
    talk_new = (
        f"{{ extern int pmcs_talk_tick(unsigned, int); extern void pmcs_qol_text_starts(Cpu*); "
        f"uint32_t _mgr = ld32(0x100B5F7Cu); "
        f"if (!ld8(c->r[29] + 0x1934u) && _mgr && !ld8(_mgr + 0x28u)) {{ "
        f"Cpu _t = *c; _t.r[1] -= 0x40; _t.r[3] = c->r[29]; _t.lr = 0x{H(0x025E97E0)}u; f_{H(0x025E8510)}(&_t); "
        f"if (_t.r[3]) st8(c->r[29] + 0x1934u, 1); }} "
        f"pmcs_qol_text_starts(c); "
        f"if (!ld8(c->r[29] + 0x1934u) && !pmcs_talk_tick(c->r[29], 0)) goto L_{H(0x025E9EF0)}; }} "
        f"c->r[10] = ld32(c->r[29] + 0x00001928u); /* {H(0x025E97E0)}: talk typewriter 30hz + instant text qol */"
    )
    talk_src = find_code_file_any((talk_new, talk_prev, talk_orig), "talk_typewriter")
    replace_exact(talk_prev if talk_prev in gen_text(talk_src) else talk_orig, talk_new, "talk_typewriter")
    replace_exact(
        f"{{ double v = to_single(c->f[11].ps0 + c->f[0].ps0); c->f[11].ps0 = v; c->f[11].ps1 = v; }} /* {H(0x025E9B94)}: ED6B002A */",
        f"{{ extern float pmcs_delta30(void); double v = to_single(c->f[11].ps0 + c->f[0].ps0 * (double)pmcs_delta30()); c->f[11].ps0 = v; c->f[11].ps1 = v; }} /* {H(0x025E9B94)}: talk scroll 30hz */",
        "talk_scroll",
    )
    replace_exact(
        f"c->r[8] = c->r[6] + 0xFFFFFFFFu; /* {H(0x025E9C5C)}: 3906FFFF */",
        f"{{ extern int pmcs_talk_tick(unsigned, int); c->r[8] = pmcs_talk_tick(c->r[29], 1) ? (c->r[6] + 0xFFFFFFFFu) : c->r[6]; }} /* {H(0x025E9C5C)}: talk wait8 30hz */",
        "talk_wait8",
    )
    replace_exact(
        f"c->r[12] = ld32(c->r[29] + 0x000019F4u); /* {H(0x025E9EA8)}: 819D19F4 */",
        f"{{ extern int pmcs_talk_tick(unsigned, int); if (!pmcs_talk_tick(c->r[29], 1)) goto L_{H(0x025E9EF0)}; }} c->r[12] = ld32(c->r[29] + 0x000019F4u); /* {H(0x025E9EA8)}: talk wait12 30hz */",
        "talk_wait12",
    )
    replace_exact(
        f"c->r[7] = ld32(c->r[29] + 0x000019F4u); /* {H(0x025E9ED8)}: 80FD19F4 */",
        f"{{ extern int pmcs_talk_tick(unsigned, int); if (!pmcs_talk_tick(c->r[29], 1)) goto L_{H(0x025E9EF0)}; }} c->r[7] = ld32(c->r[29] + 0x000019F4u); /* {H(0x025E9ED8)}: talk wait13 30hz */",
        "talk_wait13",
    )

    # 6. Party followers (Peach & Toad) high-FPS navigation, pushback, breadcrumb trail & timers:
    #    a) Breadcrumb ring buffer (f_02313B04 USA): pace 3-frame recording interval at 30 Hz
    #       so the 32-slot trail covers the same distance/time up stairs at 60/90/120+ FPS.
    replace_exact(
        f"c->r[11] = ld32(c->r[3] + 0x00000318u); /* {H(0x02313C28)}: 81630318 */",
        f"{{ extern int pmcs_party_tick(unsigned, int); if (!pmcs_party_tick(c->r[3], 0)) goto L_{H(0x02313CAC)}; }} c->r[11] = ld32(c->r[3] + 0x00000318u); /* {H(0x02313C28)}: party breadcrumb 30hz */",
        "party_breadcrumb_30hz",
    )
    #    b) Stuck detector & per-frame move threshold (f_02314F18 USA): scale 0.001f threshold
    #       by delta30 and pace the 50-frame stuck-to-warp counter (+0x1034) at 30 Hz.
    replace_exact(
        f"{{ uint32_t ea = c->r[11] + 0x00006ED0u; {{ double v = ldf32(ea); c->f[13].ps0 = v; c->f[13].ps1 = v; }} }} /* {H(0x023152C4)}: C1AB6ED0 */",
        f"{{ extern float pmcs_delta30(void); uint32_t ea = c->r[11] + 0x00006ED0u; double v = to_single(ldf32(ea) * (double)pmcs_delta30()); c->f[13].ps0 = v; c->f[13].ps1 = v; }} /* {H(0x023152C4)}: party move thr 30hz */",
        "party_stuck_move_thr",
    )
    replace_exact(
        f"c->r[0] = c->r[8] + 0x00000001u; /* {H(0x023156B8)}: 38080001 */",
        f"{{ extern int pmcs_party_tick(unsigned, int); c->r[0] = c->r[8] + (uint32_t)pmcs_party_tick(c->r[29], 1); }} /* {H(0x023156B8)}: party stuck 30hz */",
        "party_stuck_counter",
    )
    #    c) Sibling/leader overlap pushback (f_02316220 USA): scale 0.25f/frame pushback by delta30
    #       so Peach & Toad don't overpower their forward step and pin each other on stairs.
    replace_exact(
        f"{{ uint32_t ea = c->r[4] + 0x00006F00u; {{ double v = ldf32(ea); c->f[29].ps0 = v; c->f[29].ps1 = v; }} }} /* {H(0x023163B8)}: C3A46F00 */",
        f"{{ extern float pmcs_delta30(void); uint32_t ea = c->r[4] + 0x00006F00u; double v = to_single(ldf32(ea) * (double)pmcs_delta30()); c->f[29].ps0 = v; c->f[29].ps1 = v; }} /* {H(0x023163B8)}: party pushback 30hz */",
        "party_pushback_sib",
    )
    #    d) Leader-proximity offset damping (f_02316788 USA): make 0.25f/frame lerp framerate-invariant.
    replace_exact(
        f"{{ uint32_t ea = c->r[12] + 0x00006F00u; {{ double v = ldf32(ea); c->f[13].ps0 = v; c->f[13].ps1 = v; }} }} /* {H(0x0231699C)}: C1AC6F00 */",
        f"{{ extern float pmcs_exp_lerp(float); uint32_t ea = c->r[12] + 0x00006F00u; double v = (double)pmcs_exp_lerp(ldf32(ea)); c->f[13].ps0 = v; c->f[13].ps1 = v; }} /* {H(0x0231699C)}: party offset lerp 30hz */",
        "party_pushback_leader",
    )
    #    e) Wall-blocked ledge-jump counter (+0xD24 in f_0231754C USA): pace at 30 Hz.
    replace_exact(
        f"c->r[0] = c->r[12] + 0x00000001u; /* {H(0x023176A8)}: 380C0001 */",
        f"{{ extern int pmcs_party_tick(unsigned, int); c->r[0] = c->r[12] + (uint32_t)pmcs_party_tick(c->r[31], 2); }} /* {H(0x023176A8)}: party wall jump 30hz */",
        "party_wall_jump_cnt",
    )
    #    f) Follow-distance threshold slowdown adjuster (f_02319110 USA): clamp (delta30 - 1.0) >= 0
    #       so high FPS never makes the adjustment negative and inverts Walk/Run/Dash thresholds.
    replace_exact(
        f"{{ double v = to_single(c->f[11].ps0 * round25(c->f[12].ps0) - c->f[0].ps0); c->f[11].ps0 = v; c->f[11].ps1 = v; }} /* {H(0x02319214)}: ED6B0338 */",
        f"{{ double v = to_single(c->f[11].ps0 * round25(c->f[12].ps0) - c->f[0].ps0); if (v < 0.0) v = 0.0; c->f[11].ps0 = v; c->f[11].ps1 = v; }} /* {H(0x02319214)}: party dist thr clamp */",
        "party_dist_thr_adj",
    )
    #    g) Leader-overlap sidestep timer (f_023191F0 USA): pace +1/frame counter at 30 Hz.
    replace_exact(
        f"c->r[10] = c->r[10] + 0x00000001u; /* {H(0x02319320)}: 394A0001 */",
        f"{{ extern int pmcs_party_tick(unsigned, int); c->r[10] = c->r[10] + (uint32_t)pmcs_party_tick(c->r[31], 3); }} /* {H(0x02319320)}: party overlap 30hz */",
        "party_overlap_cnt",
    )
    #    h) Sidestep movement speed (f_02319ECC USA): scale run step by delta30.
    replace_exact(
        f"c->f[30].ps0 = c->f[1].ps0; /* {H(0x0231A02C)}: FFC00890 */",
        f"{{ extern float pmcs_delta30(void); double v = to_single(c->f[1].ps0 * (double)pmcs_delta30()); c->f[30].ps0 = v; c->f[30].ps1 = v; }} /* {H(0x0231A02C)}: party sidestep 30hz */",
        "party_sidestep_spd",
    )
    #    i) Chr/Party timed-action countdown (f_0224BB88 USA): pace -1/frame decrement at 30 Hz.
    replace_exact(
        f"c->r[12] = ld32(c->r[30] + 0x0000000Cu); /* {H(0x0224BC3C)}: 819E000C */",
        f"{{ extern int pmcs_party_tick(unsigned, int); if (!pmcs_party_tick(c->r[30], 4)) goto L_{H(0x0224BC74)}; }} c->r[12] = ld32(c->r[30] + 0x0000000Cu); /* {H(0x0224BC3C)}: chr timer 30hz */",
        "chr_timer_30hz",
    )

    # Sprint 2.6: scope the moving flag to each collision call. Both paths in
    # f_0227C5F4 (USA) keep the actor in r29 and the collider in r30.
    for site in (0x0227C7E4, 0x0227C820):
        call = f"c->lr = 0x{H(site + 4)}u; f_{H(0x021D1DAC)}(c);"
        replace_exact(
            call,
            f"""{{ /* {H(site)}: party uphill step */
        extern int pmcs_party_step_assist(unsigned, unsigned);
        const uint32_t col = c->r[30];
        const int assist = pmcs_party_step_assist(c->r[29], col);
        if (assist) st8(col + 0x44DFu, 1);
        {call}
        if (assist) st8(col + 0x44DFu, 0);
    }}""",
            f"party_step_{H(site)}",
        )

    # Sprint 2.7: f_02284118 (USA) stores the XZ contact response at sp+8.
    # Its direct and wall-projected paths are mutually exclusive.
    for site, anchor in (
        (0x022844B0, f"c->r[3] = c->r[30]; /* {H(0x022844B0)}: 7FC3F378 */"),
        (0x02284588, f"c->lr = 0x{H(0x0228458C)}u; f_{H(0x02412A24)}(c);"),
    ):
        replace_exact(
            anchor,
            "{ extern void pmcs_party_contact(unsigned, unsigned, unsigned); "
            "pmcs_party_contact(c->r[30], c->r[31], c->r[1] + 8u); } " + anchor,
            f"party_contact_{H(site)}",
        )

    # --- Sprint 3: High-FPS combat, scripted NPC movement, battle loot & global timers ---
    # 1. BtlActionCommandMgr::Update (f_02121D80, code_009.c, EUR == USA):
    #    Pace the 60 Hz input ring buffer at high FPS and latch trigger edges + instant taps
    #    so Jump repeated-A and Hammer hold/release are never dropped at 120/240 FPS.
    replace_exact(
        f"    c->f[0].ps0 = u64_as_f64(ppc_fctiwz(c->f[1].ps0)); /* {H(0x02121E44)}: FC00081E */\n"
        f"    c->r[0] = c->r[1] + 0x00000008u; /* {H(0x02121E48)}: 38010008 */\n"
        f"    st32(0u + c->r[0], (uint32_t)f64_as_u64(c->f[0].ps0)); /* {H(0x02121E4C)}: 7C0007AE */\n"
        f"    c->r[0] = ld32(c->r[1] + 0x00000008u); /* {H(0x02121E50)}: 80010008 */",
        f"    {{ extern int pmcs_btl_ac_step(unsigned, float, unsigned*, unsigned*); "
        f"c->r[0] = (uint32_t)pmcs_btl_ac_step(c->r[31], (float)c->f[1].ps0, &c->r[28], &c->r[29]); }} /* {H(0x02121E44)}: btl ac ring 60hz */",
        "btl_ac_ring",
    )

    # 2. HammerWait (f_02493374), FlowerWait (f_0249386C), TimingWait (f_02493E64) (code_039.c):
    #    Avoid (int)(cur - delta60) truncating 0.5 -> 1 full tick per frame (2x speed @ 120 FPS).
    for eur_addr, opc, dst_f, tag in (
        (0x02493548, "EDBF0828", 13, "0x493374u"),
        (0x02493A40, "EDBF0828", 13, "0x49386Cu"),
        (0x02494000, "EC1F0828", 0,  "0x493E64u"),
    ):
        replace_exact(
            f"{{ double v = to_single(c->f[31].ps0 - c->f[1].ps0); c->f[{dst_f}].ps0 = v; c->f[{dst_f}].ps1 = v; }} /* {H(eur_addr)}: {opc} */",
            f"{{ extern float pmcs_frac_sub_i(unsigned, float, float); "
            f"double v = (double)pmcs_frac_sub_i(ld32(c->r[29]) ^ {tag}, (float)c->f[31].ps0, (float)c->f[1].ps0); "
            f"c->f[{dst_f}].ps0 = v; c->f[{dst_f}].ps1 = v; }} /* {H(eur_addr)}: btl wait 60hz */",
            f"btl_wait_{H(eur_addr)}",
        )

    # 3. _MovePosition(UnitHandle) (f_024CE91C, code_041.c):
    #    Swap operands so it computes min(rem, 1.0f) instead of max(1.0f, rem) (fixes 2x battle approach).
    replace_exact(
        f"cr_set_f(c, 0, c->f[31].ps0, c->f[19].ps0); /* {H(0x024CECE4)}: FC1F9800 */",
        f"cr_set_f(c, 0, c->f[19].ps0, c->f[31].ps0); /* {H(0x024CECE4)}: min(rem, 1.0f) */",
        "btl_move_pos_min",
    )

    # 4. Scripted NPC movement loops in code_043.c (WalkTo/WalkDistance/TableMove, Chase, RunAway, ChaseHeight):
    #    All 4 use unconditional do { full_60hz_step(); rem -= 1.0f; } while (rem > 0.0f).
    #    Pace rem at 60 Hz AND skip the loop body when rem <= 0.0f.
    for eur_addr, f_reg, chr_reg, tag in (
        (0x02511208, 22, 27, "0x510B9Cu"),
        (0x02511278, 22, 27, "0x510B9Cu"),
        (0x025143E8, 27, 30, "0x5141D0u"),
        (0x025150E4, 28, 29, "0x5149B0u"),
        (0x02515314, 25, 30, "0x5150BCu"),
    ):
        opc = {22: "C2C30010", 27: "C3630010", 28: "C3830010", 25: "C3230010"}[f_reg]
        replace_exact(
            f"{{ uint32_t ea = c->r[3] + 0x00000010u; {{ double v = ldf32(ea); c->f[{f_reg}].ps0 = v; c->f[{f_reg}].ps1 = v; }} }} /* {H(eur_addr)}: {opc} */",
            f"{{ extern float pmcs_frac_loop60(unsigned, float); uint32_t ea = c->r[3] + 0x00000010u; "
            f"double v = (double)pmcs_frac_loop60(c->r[{chr_reg}] ^ {tag}, ldf32(ea)); "
            f"c->f[{f_reg}].ps0 = v; c->f[{f_reg}].ps1 = v; }} /* {H(eur_addr)}: npc move 60hz */",
            f"npc_move_load_{H(eur_addr)}",
        )
    for eur_loop, f_reg, eur_exit, exit_anchor in (
        (0x025112A8, 22, 0x025121C4, f"c->r[3] = ld32(c->r[28] + 0x00000000u); /* {H(0x025121C4)}: 807C0000 */"),
        (0x0251441C, 27, 0x02514A18, f"c->r[3] = 0u + 0x00000001u; /* {H(0x02514A18)}: 38600001 */"),
        (0x025150F0, 28, 0x02515154, f"c->r[3] = 0u + 0x00000001u; /* {H(0x02515154)}: 38600001 */"),
        (0x02515348, 25, 0x02515998, f"c->r[3] = 0u + 0x00000001u; /* {H(0x02515998)}: 38600001 */"),
    ):
        lbl = f"pmcs_skip_{H(eur_loop)}"
        replace_exact(
            f"L_{H(eur_loop)}: ;",
            f"if (c->f[{f_reg}].ps0 <= 0.0) goto {lbl};\nL_{H(eur_loop)}: ;",
            f"npc_move_guard_{H(eur_loop)}",
        )
        replace_exact(
            f"    {exit_anchor}",
            f"{lbl}: ;\n    {exit_anchor}",
            f"npc_move_exit_{H(eur_exit)}",
        )

    # 4b. f_02510B9C frame-0 branch jumps directly to loop label, bypassing the <= 0.0 guard.
    replace_exact(
        f"goto L_{H(0x025112A8)}; /* {H(0x0251121C)}: 4800008C */",
        f"if (c->f[22].ps0 <= 0.0) goto pmcs_skip_{H(0x025112A8)}; goto L_{H(0x025112A8)}; /* {H(0x0251121C)}: npc move frame0 guard */",
        "npc_move_frame0_guard",
    )

    # 4c. NPC RunAway / RunAwayLoop interval_cnt countdown paced at 30 Hz (prevents 4x erratic turning @ 120 FPS).
    replace_exact(
        f"{{ uint64_t t = (uint64_t)c->r[12] + 0xFFFFFFFFu; c->r[31] = (uint32_t)t; c->xer_ca = (uint8_t)(t >> 32); }} cr0_rc(c, c->r[31]); /* {H(0x02521AB0)}: 37ECFFFF */",
        f"{{ extern uint32_t pmcs_countdown_30hz(unsigned, uint32_t); c->r[31] = pmcs_countdown_30hz(c->r[28] ^ 0x521858u, c->r[12]); }} cr0_rc(c, c->r[31]); /* {H(0x02521AB0)}: runaway interval 30hz */",
        "runaway_interval_30hz",
    )
    replace_exact(
        f"{{ uint64_t t = (uint64_t)c->r[31] + 0xFFFFFFFFu; c->r[31] = (uint32_t)t; c->xer_ca = (uint8_t)(t >> 32); }} cr0_rc(c, c->r[31]); /* {H(0x02521C8C)}: 37FFFFFF */",
        f"{{ extern uint32_t pmcs_countdown_30hz(unsigned, uint32_t); c->r[31] = pmcs_countdown_30hz(c->r[27] ^ 0x521AE0u, c->r[31]); }} cr0_rc(c, c->r[31]); /* {H(0x02521C8C)}: runaway loop interval 30hz */",
        "runaway_loop_interval_30hz",
    )

    # 5. Battle loot drop physics (code_011.c, EUR == USA for all 8 managers, 10 loops + 2 delay==0 bugs):
    replace_exact(
        f"    cr_set_f(c, 0, c->f[13].ps0, c->f[29].ps0); /* {H(0x0214C66C)}: FC0DE800 */\n"
        f"    if (c->cr[2]) {{ goto L_{H(0x0214C6C4)}; }} /* {H(0x0214C670)}: 41820054 */",
        f"    cr_set_f(c, 0, c->f[13].ps0, c->f[29].ps0); /* {H(0x0214C66C)}: FC0DE800 */\n"
        f"    if (!c->cr[1]) {{ goto L_{H(0x0214C6C4)}; }} /* {H(0x0214C670)}: delay <= 0 */",
        "loot_delay_exp",
    )
    replace_exact(
        f"    cr_set_f(c, 0, c->f[8].ps0, c->f[31].ps0); /* {H(0x0214D324)}: FC08F800 */\n"
        f"    if (c->cr[2]) {{ goto L_{H(0x0214D374)}; }} /* {H(0x0214D328)}: 4182004C */",
        f"    cr_set_f(c, 0, c->f[8].ps0, c->f[31].ps0); /* {H(0x0214D324)}: FC08F800 */\n"
        f"    if (!c->cr[1]) {{ goto L_{H(0x0214D374)}; }} /* {H(0x0214D328)}: delay <= 0 */",
        "loot_delay_ink",
    )
    for eur_addr, f_rem, f_zero, opc in (
        (0x02146D3C, 30, 29, "FC1EE800"),
        (0x0214704C, 31, 29, "FC1FE800"),
        (0x02147100, 31, 29, "FC1FE800"),
        (0x0214745C, 28, 29, "FC1CE800"),
        (0x0214C74C, 28, 29, "FC1CE800"),
        (0x0214D420, 29, 31, "FC1DF800"),
        (0x021512E8, 29, 31, "FC1DF800"),
        (0x02151614, 31, 29, "FC1FE800"),
        (0x021516BC, 31, 29, "FC1FE800"),
        (0x021519EC, 29, 30, "FC1DF000"),
    ):
        old_cmp = f"cr_set_f(c, 0, c->f[{f_rem}].ps0, c->f[{f_zero}].ps0); /* {H(eur_addr)}: {opc} */"
        replace_exact(
            old_cmp,
            f"{{ extern float pmcs_frac_loop60(unsigned, float); "
            f"double _rem = (double)pmcs_frac_loop60(c->r[31] ^ 0x{eur_addr:X}u, (float)c->f[{f_rem}].ps0); "
            f"c->f[{f_rem}].ps0 = _rem; c->f[{f_rem}].ps1 = _rem; }} {old_cmp}",
            f"loot_loop_{H(eur_addr)}",
        )

    # 6. Battle Spin/Slot integer countdown (f_021714AC USA / f_021714C0 EUR, code_012.c):
    replace_exact(
        f"{{ double v = to_single(c->f[10].ps0 - c->f[31].ps0); c->f[12].ps0 = v; c->f[12].ps1 = v; }} /* {H(0x02171878)}: ED8AF828 */",
        f"{{ extern float pmcs_frac_sub_i(unsigned, float, float); "
        f"double v = (double)pmcs_frac_sub_i(c->r[30] ^ 0x714ACu, (float)c->f[10].ps0, (float)c->f[31].ps0); "
        f"c->f[12].ps0 = v; c->f[12].ps1 = v; }} /* {H(0x02171878)}: btl slot 60hz */",
        "btl_slot_timer",
    )

    # 7. Battle spinning angle integer increment (f_021BD42C USA, code_015.c):
    replace_exact(
        f"{{ double v = to_single(c->f[13].ps0 + c->f[7].ps0); c->f[8].ps0 = v; c->f[8].ps1 = v; }} /* {H(0x021BDC9C)}: ED0D382A */",
        f"{{ extern float pmcs_frac_add_i(unsigned, float, float); "
        f"double v = (double)pmcs_frac_add_i(c->r[30] ^ 0xBD42Cu, (float)c->f[13].ps0, (float)c->f[7].ps0); "
        f"c->f[8].ps0 = v; c->f[8].ps1 = v; }} /* {H(0x021BDC9C)}: btl angle 60hz */",
        "btl_spin_angle",
    )

    # 8. Starman timer integer increment (f_0231C568, code_026.c):
    replace_exact(
        f"{{ double v = to_single(c->f[11].ps0 + c->f[30].ps0); c->f[10].ps0 = v; c->f[10].ps1 = v; }} /* {H(0x0231C7D0)}: ED4BF02A */",
        f"{{ extern float pmcs_frac_add_i(unsigned, float, float); "
        f"double v = (double)pmcs_frac_add_i(c->r[30] ^ 0x31C568u, (float)c->f[11].ps0, (float)c->f[30].ps0); "
        f"c->f[10].ps0 = v; c->f[10].ps1 = v; }} /* {H(0x0231C7D0)}: starman 60hz */",
        "starman_timer",
    )

    # 9. WaitSE integer step (f_02504488, code_043.c):
    replace_exact(
        f"    c->f[12].ps0 = u64_as_f64(ppc_fctiwz(c->f[10].ps0)); /* {H(0x02504748)}: FD80501E */\n"
        f"    c->r[0] = c->r[1] + 0x00000008u; /* {H(0x0250474C)}: 38010008 */\n"
        f"    st32(0u + c->r[0], (uint32_t)f64_as_u64(c->f[12].ps0)); /* {H(0x02504750)}: 7D8007AE */\n"
        f"    c->r[6] = ld32(c->r[1] + 0x00000008u); /* {H(0x02504754)}: 80C10008 */",
        f"    {{ extern int pmcs_frac_steps(unsigned, float); "
        f"c->r[6] = (uint32_t)pmcs_frac_steps(ld32(c->r[29]) ^ 0x504488u, (float)c->f[10].ps0); }} /* {H(0x02504748)}: waitse 60hz */",
        "wait_se_timer",
    )

    # 10. Ride velocity damping loop (f_022A7C6C, code_023.c): analytical vel *= pow(damping, rem).
    replace_exact(
        f"L_{H(0x022A7E60)}: ;\n"
        f"    {{ double v = to_single(c->f[8].ps0 - c->f[11].ps0); c->f[8].ps0 = v; c->f[8].ps1 = v; }} /* {H(0x022A7E60)}: ED085828 */\n"
        f"    cr_set_f(c, 0, c->f[8].ps0, c->f[7].ps0); /* {H(0x022A7E64)}: FC083800 */\n"
        f"    {{ double v = to_single(c->f[9].ps0 * round25(c->f[10].ps0)); c->f[9].ps0 = v; c->f[9].ps1 = v; }} /* {H(0x022A7E68)}: ED2902B2 */\n"
        f"    if (c->cr[1]) {{ PPC_LOOP(); goto L_{H(0x022A7E60)}; }} /* {H(0x022A7E6C)}: 4181FFF4 */",
        f"L_{H(0x022A7E60)}: ;\n"
        f"    if (c->f[8].ps0 > c->f[7].ps0 && c->f[10].ps0 >= 0.0) {{ "
        f"double v = to_single(c->f[9].ps0 * pow(c->f[10].ps0, c->f[8].ps0)); c->f[9].ps0 = v; c->f[9].ps1 = v; }} /* {H(0x022A7E60)}: analytical damping */",
        "ride_damping",
    )

    # 11. f_0259E804 runs twice per frame, once per repeat table in r4.
    # A shared budget starves the first table at 120 Hz and doubles the second.
    repeat_load = f"{{ uint32_t ea = c->r[12] + 0x00000028u; {{ double v = ldf32(ea); c->f[24].ps0 = v; c->f[24].ps1 = v; }} }} /* {H(0x0259E970)}: C30C0028 */"
    # Also upgrade --runtime-only builds with the original shared clock.
    old_repeat = (
        f"{{ extern float pmcs_frac_loop60(unsigned, float); uint32_t ea = c->r[12] + 0x00000028u; "
        f"double v = (double)pmcs_frac_loop60(0x59E804u, ldf32(ea)); c->f[24].ps0 = v; c->f[24].ps1 = v; }} /* {H(0x0259E970)}: input repeat 60hz */"
    )
    repeat_step = (
        f"{{ extern float pmcs_repeat_step(unsigned, float, unsigned*, unsigned*); uint32_t ea = c->r[12] + 0x00000028u; "
        f"double v = pmcs_repeat_step(c->r[4], ldf32(ea), &c->r[28], &c->r[29]); "
        f"c->f[24].ps0 = v; c->f[24].ps1 = v; }} /* {H(0x0259E970)}: input repeat per table */"
    )
    repeat_src = find_code_file_any((repeat_load, old_repeat, repeat_step), "input_repeat_loop")
    replace_exact(old_repeat if old_repeat in gen_text(repeat_src) else repeat_load,
                  repeat_step, "input_repeat_loop")

    # 12. Chr::Update unscaled -2 countdown (f_0225FB58, code_020.c): pace at 30 Hz.
    replace_exact(
        f"c->r[0] = c->r[12] + 0xFFFFFFFEu; /* {H(0x0225FBF0)}: 380CFFFE */",
        f"{{ extern int pmcs_chr_blink_tick(unsigned); c->r[0] = pmcs_chr_blink_tick(c->r[3]) ? (c->r[12] + 0xFFFFFFFEu) : c->r[12]; }} /* {H(0x0225FBF0)}: chr blink 30hz */",
        "chr_blink_30hz",
    )

    # 13. Overworld & battle-drop item reveal delay (f_022C4614 USA / 0x022C46A0 EUR, code_023.c):
    #     Pace unscaled -1/frame countdown on item+0x988 at 30 Hz so loot waits for enemy death smoke.
    replace_exact(
        f"c->r[12] = c->r[12] + 0xFFFFFFFFu; /* {H(0x022C46CC)}: 398CFFFF */",
        f"{{ extern uint32_t pmcs_countdown_30hz(unsigned, uint32_t); c->r[12] = pmcs_countdown_30hz(c->r[31] ^ 0x2C4614u, c->r[12]); }} /* {H(0x022C46CC)}: item reveal delay 30hz */",
        "item_reveal_delay_30hz",
    )

    # 14. Item post-spawn timer (f_022C4218 USA / 0x022C42A4 EUR, code_023.c):
    #     Pace unscaled -1/frame countdown on item+0xA48 at 30 Hz and keep cr0_rc zero-flag intact.
    replace_exact(
        f"{{ uint64_t t = (uint64_t)c->r[11] + 0xFFFFFFFFu; c->r[11] = (uint32_t)t; c->xer_ca = (uint8_t)(t >> 32); }} cr0_rc(c, c->r[11]); /* {H(0x022C42BC)}: 356BFFFF */",
        f"{{ extern uint32_t pmcs_countdown_30hz(unsigned, uint32_t); c->r[11] = pmcs_countdown_30hz(c->r[3] ^ 0x2C4218u, c->r[11]); }} cr0_rc(c, c->r[11]); /* {H(0x022C42BC)}: item post-spawn timer 30hz */",
        "item_post_spawn_timer_30hz",
    )

    # 15. Item horizontal scatter damping (f_022C44C8 USA / 0x022C4554 EUR, code_023.c):
    #     Scale per-frame 0.75f decay analytically by delta30 so scatter speed matches 30 FPS.
    replace_exact(
        f"{{ double v = to_single(c->f[11].ps0 * round25(c->f[0].ps0)); c->f[11].ps0 = v; c->f[11].ps1 = v; }} /* {H(0x022C45A4)}: ED6B0032 */",
        f"{{ extern float pmcs_delta30(void); double v = to_single(c->f[11].ps0 * pow(c->f[0].ps0, (double)pmcs_delta30())); c->f[11].ps0 = v; c->f[11].ps1 = v; }} /* {H(0x022C45A4)}: item damp 30hz */",
        "item_scatter_damp_30hz",
    )

    # 16. Hammer / Max Paint Capacity level-up & PMeterLayout HUD (code_012.c, EUR = USA + 0x14):
    #     a) f_0217D40C: Max paint number roll-up (+0x4EC) and highlight bounce hold (+0x4F4) at 30 Hz.
    replace_exact(
        f"c->r[0] = c->r[4] + c->r[3]; /* {H(0x0217D468)}: 7C041A14 */",
        f"{{ extern int pmcs_chr_blink_tick(unsigned); c->r[0] = (c->r[3] && pmcs_chr_blink_tick(c->r[31] ^ 0x17D454u)) ? (c->r[4] + c->r[3]) : c->r[4]; }} /* {H(0x0217D468)}: max paint rollup 30hz */",
        "pmeter_max_rollup_30hz",
    )
    replace_exact(
        f"c->r[0] = c->r[6] + 0xFFFFFFFFu; /* {H(0x0217D5A4)}: 3806FFFF */",
        f"{{ extern uint32_t pmcs_countdown_30hz(unsigned, uint32_t); c->r[0] = pmcs_countdown_30hz(c->r[31] ^ 0x17D590u, c->r[6]); }} /* {H(0x0217D5A4)}: max paint bounce 30hz */",
        "pmeter_max_bounce_30hz",
    )
    #     b) f_0217D604: Hammer exp/level-up/drain float tweens (+1.0f -> +delta30) & 4 integer holds (+0x4E8).
    for eur_addr, opc, dst_f in (
        (0x0217D9BC, "ED48F02A", 10),
        (0x0217DD90, "ED48F02A", 10),
        (0x0217E304, "EDA8F02A", 13),
    ):
        replace_exact(
            f"{{ double v = to_single(c->f[8].ps0 + c->f[30].ps0); c->f[{dst_f}].ps0 = v; c->f[{dst_f}].ps1 = v; }} /* {H(eur_addr)}: {opc} */",
            f"{{ extern float pmcs_delta30(void); double v = to_single(c->f[8].ps0 + c->f[30].ps0 * (double)pmcs_delta30()); c->f[{dst_f}].ps0 = v; c->f[{dst_f}].ps1 = v; }} /* {H(eur_addr)}: pmeter tween 30hz */",
            f"pmeter_tween_{H(eur_addr)}",
        )
    for eur_addr, opc, dst_r, src_r in (
        (0x0217DBEC, "38A50001", 5, 5),
        (0x0217E184, "38C60001", 6, 6),
        (0x0217E278, "38090001", 0, 9),
        (0x0217E4E0, "39290001", 9, 9),
    ):
        replace_exact(
            f"c->r[{dst_r}] = c->r[{src_r}] + 0x00000001u; /* {H(eur_addr)}: {opc} */",
            f"{{ extern uint32_t pmcs_countup_30hz(unsigned, uint32_t); c->r[{dst_r}] = pmcs_countup_30hz(c->r[29] ^ 0x{eur_to_usa(eur_addr) & 0xFFFFFF:X}u, c->r[{src_r}]); }} /* {H(eur_addr)}: pmeter hold 30hz */",
            f"pmeter_hold_{H(eur_addr)}",
        )
    #     c) f_0217E6E0: Per-color paint meter fill tween (l_MeterR/B/Y, +1.0f -> +delta30).
    replace_exact(
        f"{{ double v = to_single(c->f[9].ps0 + c->f[10].ps0); c->f[12].ps0 = v; c->f[12].ps1 = v; }} /* {H(0x0217EA38)}: ED89502A */",
        f"{{ extern float pmcs_delta30(void); double v = to_single(c->f[9].ps0 + c->f[10].ps0 * (double)pmcs_delta30()); c->f[12].ps0 = v; c->f[12].ps1 = v; }} /* {H(0x0217EA38)}: pmeter color tween 30hz */",
        "pmeter_color_tween_30hz",
    )
    #     d) f_0217F084: Flying hammer-scrap orb delay (+0x24) and flight frame counter (+0x18) at 30 Hz.
    replace_exact(
        f"{{ uint64_t t = (uint64_t)c->r[10] + 0xFFFFFFFFu; c->r[10] = (uint32_t)t; c->xer_ca = (uint8_t)(t >> 32); }} cr0_rc(c, c->r[10]); /* {H(0x0217F0D4)}: 354AFFFF */",
        f"{{ extern uint32_t pmcs_countdown_30hz(unsigned, uint32_t); c->r[10] = ((int32_t)c->r[10] > 0) ? pmcs_countdown_30hz(c->r[31] ^ 0x17F0C0u, c->r[10]) : 0u; }} cr0_rc(c, c->r[10]); /* {H(0x0217F0D4)}: pmeter orb delay 30hz */",
        "pmeter_orb_delay_30hz",
    )
    for eur_addr in (0x0217F158, 0x0217F208):
        replace_exact(
            f"c->r[0] = c->r[12] + 0x00000001u; /* {H(eur_addr)}: 380C0001 */",
            f"{{ extern uint32_t pmcs_countup_30hz(unsigned, uint32_t); c->r[0] = pmcs_countup_30hz(c->r[31] ^ 0x17F084u, c->r[12]); }} /* {H(eur_addr)}: pmeter orb flight 30hz */",
            f"pmeter_orb_flight_{H(eur_addr)}",
        )

    # 17. Single-screen battle UI phase tracking (Select/Paint/Throw) & TalkWindow enemy dialogue capture.
    for eur_addr, phase in (
        (0x021990CC, 1),  # SelectAdvanced
        (0x0219A5E8, 2),  # SelectBasic
        (0x0219CCDC, 3),  # Paint
        (0x0219E264, 4),  # Throw
    ):
        replace_exact(
            f"PPC_ENTER(0x{H(eur_addr)}u);",
            f"PPC_ENTER(0x{H(eur_addr)}u); {{ extern void pmcs_battle_phase_tick(unsigned, int); pmcs_battle_phase_tick(c->r[3], {phase}); }}",
            f"battle_phase_{H(eur_addr)}",
        )
    replace_exact(
        f"PPC_ENTER(0x{H(0x025E94C8)}u);",
        f"PPC_ENTER(0x{H(0x025E94C8)}u); {{ extern void pmcs_battle_talk_tick(unsigned); pmcs_battle_talk_tick(c->r[3]); }}",
        "battle_talk_tick",
    )

    # 18. fld::player::UpdateMove(int frame) (EUR 0x0257EB58 / USA 0x0257EA7C, code_047.c):
    #     Scale the unscaled 30 Hz stride and countdown so zone-entry/stair walks keep
    #     authentic 30 FPS speed and exact total distance at 60/90/120+ FPS.
    replace_exact(
        f"st32(c->r[3] + 0x00000000u, c->r[31]); /* {H(0x0257EBC0)}: 93E30000 */",
        f"{{ extern void pmcs_update_move_init(unsigned, int); pmcs_update_move_init(c->r[29], (int32_t)c->r[31]); }} st32(c->r[3] + 0x00000000u, c->r[31]); /* {H(0x0257EBC0)}: update move init */",
        "update_move_init",
    )
    replace_exact(
        f"c->f[1].ps0 = c->f[30].ps0; /* {H(0x0257EC14)}: FC20F090 */",
        f"{{ extern float pmcs_update_move_scale(unsigned); double v = to_single(c->f[30].ps0 * (double)pmcs_update_move_scale(c->r[29])); c->f[1].ps0 = v; c->f[1].ps1 = v; }} /* {H(0x0257EC14)}: update move stride 30hz */",
        "update_move_stride",
    )
    replace_exact(
        f"c->r[31] = c->r[3] + 0xFFFFFFFFu; /* {H(0x0257EC48)}: 3BE3FFFF */",
        f"{{ extern uint32_t pmcs_update_move_finish(unsigned, int); c->r[31] = pmcs_update_move_finish(c->r[29], (int32_t)c->r[3]); }} /* {H(0x0257EC48)}: update move timer 30hz */",
        "update_move_timer",
    )

    # 19. World Map node-arrival input cooldown timer (EUR 0x02672C24 / USA 0x02672B48, code_055.c):
    #     Arriving at a level disables world-map input (f_02671F98(player, 0)) and sets int16
    #     timer +0x96 = 0, then increments it each frame via (int16_t)(float(timer) + delta60)
    #     until >= 5.0f. Above 60 FPS (delta60 < 1.0f), fctiwz truncates 0 + delta60 back to 0
    #     every frame, locking world-map controls until a frame hitch or touch reset.
    replace_exact(
        f"{{ double v = to_single(c->f[13].ps0 + c->f[31].ps0); c->f[9].ps0 = v; c->f[9].ps1 = v; }} /* {H(0x02672D54)}: ED2DF82A */",
        f"{{ extern float pmcs_frac_add_i(unsigned, float, float); "
        f"double v = (double)pmcs_frac_add_i(c->r[30] ^ 0x672C24u, (float)c->f[13].ps0, (float)c->f[31].ps0); "
        f"c->f[9].ps0 = v; c->f[9].ps1 = v; }} /* {H(0x02672D54)}: wmap arrival timer 60hz */",
        "wmap_arrival_timer",
    )

    # 20. Overworld dropped-item despawn lifetime & blink timer (EUR 0x022C1F88 / USA 0x022C1EFC, code_023.c):
    #     Dropped cards, coins, hearts, and paint blobs (item+0xA50 == 1) count 340 solid + 150 blink
    #     frames (16.33 s at 30 Hz) and a 2-frame blink cycle using unscaled +1/frame increments.
    #     Pace both counters at 30 Hz so dropped loot keeps its authentic 30 FPS duration and blink rate.
    replace_exact(
        f"c->r[11] = c->r[11] + 0x00000001u; /* {H(0x022C1FD8)}: 396B0001 */",
        f"{{ extern uint32_t pmcs_countup_30hz(unsigned, uint32_t); "
        f"c->r[11] = pmcs_countup_30hz(c->r[31] ^ 0x2C1F4Cu, c->r[11]); }} /* {H(0x022C1FD8)}: item despawn lifetime 30hz */",
        "item_despawn_lifetime_30hz",
    )
    replace_exact(
        f"c->r[10] = c->r[10] + 0x00000001u; /* {H(0x022C2080)}: 394A0001 */",
        f"{{ extern uint32_t pmcs_countup_30hz(unsigned, uint32_t); "
        f"c->r[10] = pmcs_countup_30hz(c->r[31] ^ 0x2C1FF4u, c->r[10]); }} /* {H(0x022C2080)}: item despawn blink 30hz */",
        "item_despawn_blink_30hz",
    )

    # 21. Pad::Update auto-repeat countdown (EUR 0x0243BCFC / USA 0x0243BC20, code_036.c):
    #     Initial repeat delay (+0x30 = 8) and interval (+0x2C = 4) are 30 Hz counts.
    #     Pace the integer countdown at 30 Hz while preserving 0 -> 0xFFFFFFFF wrap semantics.
    replace_exact(
        f"{{ uint64_t t = (uint64_t)c->r[6] + 0xFFFFFFFFu; c->r[6] = (uint32_t)t; c->xer_ca = (uint8_t)(t >> 32); }} cr0_rc(c, c->r[6]); /* {H(0x0243BCFC)}: 34C6FFFF */",
        f"{{ extern uint32_t pmcs_countdown_30hz(unsigned, uint32_t); uint32_t _old = c->r[6]; c->r[6] = _old ? pmcs_countdown_30hz(c->r[30] ^ 0x43B648u, _old) : 0xFFFFFFFFu; c->xer_ca = _old ? 1u : 0u; }} cr0_rc(c, c->r[6]); /* {H(0x0243BCFC)}: pad repeat 30hz */",
        "pad_repeat_30hz",
    )

    # 22. Card Shop main update hook & unscaled +1.0f/frame UI tweens (code_052.c):
    #     Publish Buy/Sell HUD state and dispatch controller shortcuts (Y/X/R/+), and scale
    #     Buy shelf scroll, Sell panel tween, and Buy button slide tween by delta30.
    replace_exact(
        f"PPC_ENTER(0x{H(0x02622010)}u);",
        f"PPC_ENTER(0x{H(0x02622010)}u); {{ extern void pmcs_card_shop_tick(unsigned); pmcs_card_shop_tick(c->r[3]); }}",
        "card_shop_tick",
    )
    for eur_addr, opc, src_f, dst_f in (
        (0x0262473C, "ED86F82A", 6, 12),   # Buy shelf vertical scroll
        (0x026247B4, "EC67F82A", 7, 3),    # Sell panel tween
        (0x02621394, "EC0CF82A", 12, 0),   # Buy floating Comprar button slide X
        (0x026213EC, "EC60F82A", 0, 3),    # Buy floating Comprar button slide Y
    ):
        replace_exact(
            f"{{ double v = to_single(c->f[{src_f}].ps0 + c->f[31].ps0); c->f[{dst_f}].ps0 = v; c->f[{dst_f}].ps1 = v; }} /* {H(eur_addr)}: {opc} */",
            f"{{ extern float pmcs_delta30(void); double v = to_single(c->f[{src_f}].ps0 + c->f[31].ps0 * (double)pmcs_delta30()); c->f[{dst_f}].ps0 = v; c->f[{dst_f}].ps1 = v; }} /* {H(eur_addr)}: card shop tween 30hz */",
            f"card_shop_tween_{H(eur_addr)}",
        )

    # 23. Dialogue choice cursor slide tween (EUR 0x025E42D0 / USA 0x025E41F4, code_050.c):
    #     Scale +1.0f/frame progress step by delta30 so WdwSelect highlight glides smoothly at >= 60 FPS.
    replace_exact(
        f"{{ double v = to_single(c->f[10].ps0 + c->f[13].ps0); c->f[12].ps0 = v; c->f[12].ps1 = v; }} /* {H(0x025E42D0)}: ED8A682A */",
        f"{{ extern float pmcs_delta30(void); double v = to_single(c->f[10].ps0 + c->f[13].ps0 * (double)pmcs_delta30()); c->f[12].ps0 = v; c->f[12].ps1 = v; }} /* {H(0x025E42D0)}: select cursor tween 30hz */",
        "select_cursor_tween_30hz",
    )

    # 24. Card Shop Sell hand pad getters (f_0242C0BC, EUR 0x0242C228..0x0242C23C, code_036.c):
    #     f_0242BCF0/f_0242BD98/f_0242BE40 return 0 when hand+0x68 == 5 (Card Shop Sell).
    #     Temporarily map 5 -> 1 across those three input-getter calls and restore 5 immediately.
    replace_exact(
        f"c->lr = 0x{H(0x0242C22C)}u; f_{H(0x0242BDCC)}(c); /* {H(0x0242C228)}: 4BFFFBA5 */",
        f"{{ uint32_t _sell_mode = ld32(c->r[29] + 0x68u); if (_sell_mode == 5u) st32(c->r[29] + 0x68u, 1u); c->lr = 0x{H(0x0242C22C)}u; f_{H(0x0242BDCC)}(c); /* {H(0x0242C228)}: sell hand pad enter */",
        "sell_hand_pad_enter",
    )
    replace_exact(
        f"c->lr = 0x{H(0x0242C240)}u; f_{H(0x0242BF1C)}(c); /* {H(0x0242C23C)}: 4BFFFCE1 */",
        f"c->lr = 0x{H(0x0242C240)}u; f_{H(0x0242BF1C)}(c); if (_sell_mode == 5u) st32(c->r[29] + 0x68u, 5u); }} /* {H(0x0242C23C)}: sell hand pad exit */",
        "sell_hand_pad_exit",
    )

    # --- Sprint 4 (Bloque 1): Continuous high-FPS physics/timers ported from
    # SomeComputerGuy/paintsplash (MPL-2.0) onto pmcs_delta30() / TickBudget ---

    # 25. Wind and flower pot push (ddf51f91, MPL-2.0).
    #     Note: USA 0x022A7DDC (f_022A7C6C) already uses analytical pow() damping in patch #10.
    replace_exact(
        f"{{ double v = to_single(c->f[11].ps0 * round25(c->f[11].ps0) + c->f[0].ps0); c->f[10].ps0 = v; c->f[10].ps1 = v; }} /* {H(0x022A8F60)}: ED4B02FA */",
        f"{{ extern float pmcs_delta30(void); double _d30 = (double)pmcs_delta30(); double v = to_single((c->f[11].ps0 * round25(c->f[11].ps0) + c->f[0].ps0) / (_d30 * _d30)); c->f[10].ps0 = v; c->f[10].ps1 = v; }} /* {H(0x022A8F60)}: pot push way 30hz */",
        "pot_push_way_30hz",
    )
    replace_exact(
        f"c->f[10].ps0 = ppc_fsel(c->f[11].ps0, c->f[0].ps0, c->f[10].ps0); /* {H(0x022ADA70)}: FD4B02AE */",
        f"{{ extern float pmcs_delta30(void); double v = ppc_fsel(c->f[11].ps0, c->f[0].ps0, to_single(c->f[10].ps0 * (double)pmcs_delta30())); c->f[10].ps0 = v; c->f[10].ps1 = v; }} /* {H(0x022ADA70)}: wind push 30hz */",
        "wind_push_30hz",
    )
    replace_exact(
        f"c->r[10] = c->r[10] + 0xFFFFFFFFu; /* {H(0x022AF4F4)}: 394AFFFF */",
        f"{{ extern uint32_t pmcs_countdown_30hz(unsigned, uint32_t); c->r[10] = ((int32_t)c->r[10] > 0) ? pmcs_countdown_30hz(c->r[6] ^ 0x2AF468u, c->r[10]) : 0u; }} /* {H(0x022AF4F4)}: wind gust timer 30hz */",
        "wind_gust_timer_30hz",
    )
    replace_exact(
        f"{{ double v = to_single(c->f[13].ps0 + c->f[0].ps0); c->f[13].ps0 = v; c->f[13].ps1 = v; }} /* {H(0x022AF558)}: EDAD002A */",
        f"{{ extern float pmcs_delta30(void); double v = to_single(c->f[13].ps0 + c->f[0].ps0 * (double)pmcs_delta30()); c->f[13].ps0 = v; c->f[13].ps1 = v; }} /* {H(0x022AF558)}: wind gust travel 30hz */",
        "wind_gust_travel_30hz",
    )
    # Wind sway table phase step (f_022ADD6C USA / 0x022ADDF8 EUR): scale by pmcs_delta30().
    # Supports both localized registers (cached build/gen) and plain-site registers (fresh recomp).
    _ws_pc = H(0x022ADE98)
    _ws_path = find_code_file(f"/* {_ws_pc}:", "wind_sway_phase_30hz")
    _ws_body = gen_text(_ws_path)
    if f"/* {_ws_pc}: wind sway phase 30hz */" not in _ws_body:
        _ws_done = False
        for _old, _new in (
            (
                f"{{ double v = to_single(c->f[12].ps0 + c->f[11].ps0); c->f[12].ps0 = v; c->f[12].ps1 = v; }} /* {_ws_pc}: ED8C582A */",
                f"{{ extern float pmcs_delta30(void); double v = to_single(c->f[12].ps0 + c->f[11].ps0 * (double)pmcs_delta30()); c->f[12].ps0 = v; c->f[12].ps1 = v; }} /* {_ws_pc}: wind sway phase 30hz */",
            ),
            (
                f"{{ double v = to_single(f12_0 + f11_0); f12_0 = v; f12_1 = v; }} /* {_ws_pc}: ED8C582A */",
                f"{{ extern float pmcs_delta30(void); double v = to_single(f12_0 + f11_0 * (double)pmcs_delta30()); f12_0 = v; f12_1 = v; }} /* {_ws_pc}: wind sway phase 30hz */",
            ),
        ):
            if _old in _ws_body:
                set_gen_text(_ws_path, _ws_body.replace(_old, _new, 1))
                touched.append(_ws_path)
                _ws_done = True
                break
        if not _ws_done:
            sys.exit(f"Unexpected {BUILD_NAME} wind sway phase code at {_ws_pc}")
    # WindRotTbl lookup (f_022ADD0C USA / 0x022ADD98 EUR): linear interpolation in native high-FPS mode.
    _wt_enter = f"PPC_ENTER(0x{H(0x022ADD98)}u);"
    replace_exact_gen(
        _wt_enter,
        _wt_enter + " { extern int pmcs_wind_sample(uint32_t, uint32_t, uint32_t); if (pmcs_wind_sample(c->r[3], c->r[4], c->r[5])) return; }",
        touched,
        "wind_rot_tbl_sample",
    )

    # 26. Mario slowdown in poison (e2913c98, MPL-2.0): direction ring at 30 Hz + scaled drag.
    replace_exact(
        f"c->r[12] = c->r[12] + 0x00000001u; /* {H(0x022ABCD4)}: 398C0001 */",
        f"{{ extern int pmcs_chr_blink_tick(unsigned); c->r[12] = c->r[12] + (uint32_t)pmcs_chr_blink_tick(c->r[31] ^ 0x2ABC48u); }} /* {H(0x022ABCD4)}: poison dir ring 30hz */",
        "poison_dir_ring_30hz",
    )
    replace_exact(
        f"c->r[12] = c->r[12] + 0x00000001u; /* {H(0x022ABCFC)}: 398C0001 */",
        f"{{ uint32_t _k = (c->r[5] - c->r[31]) / 12u; if (_k > c->r[12]) c->r[12] = _k; }} /* {H(0x022ABCFC)}: poison dir count */",
        "poison_dir_count",
    )
    for eur_addr in (0x022AC7D8, 0x022AC848, 0x022AC8A4):
        replace_exact(
            f"{{ double v = to_single(c->f[1].ps0 * round25(c->f[30].ps0)); c->f[9].ps0 = v; c->f[9].ps1 = v; }} /* {H(eur_addr)}: ED2107B2 */",
            f"{{ extern float pmcs_delta30(void); double v = to_single(c->f[1].ps0 * round25(c->f[30].ps0) * (double)pmcs_delta30()); c->f[9].ps0 = v; c->f[9].ps1 = v; }} /* {H(eur_addr)}: poison drag 30hz */",
            f"poison_drag_{H(eur_addr)}",
        )
    replace_exact(
        f"{{ double v = to_single(c->f[8].ps0 * round25(c->f[10].ps0)); c->f[9].ps0 = v; c->f[9].ps1 = v; }} /* {H(0x022AC9D4)}: ED2802B2 */",
        f"{{ extern float pmcs_delta30(void); double v = to_single(c->f[8].ps0 * round25(c->f[10].ps0) * (double)pmcs_delta30()); c->f[9].ps0 = v; c->f[9].ps1 = v; }} /* {H(0x022AC9D4)}: poison drag 30hz */",
        "poison_drag_022AC9D4",
    )

    # 27. Cutout entry/exit speed (918ad4af, MPL-2.0): continuous delta30 scaling (no g_rounds).
    for eur_addr, opc, f_dst, f_a, f_b, op in (
        (0x0230DCA4, "EFBD5828", 29, 29, 11, "-"),  # f_0230DB48 USA 0x0230DBC8 (Mode2d Huey/Flag descent)
        (0x0231048C, "EC40682A", 2,  0,  13, "+"),  # f_02310368 USA 0x023103B0 (PlayerEnter DRC descent)
        (0x02310710, "EC420028", 2,  2,  0,  "-"),  # f_023105B4 USA 0x02310634 (PlayerEscape DRC ascent)
        (0x02311230, "EC21602A", 1,  1,  12, "+"),  # f_02311034 USA 0x02311154
        (0x0231129C, "EC21582A", 1,  1,  11, "+"),  # f_02311034 USA 0x023111C0
        (0x02311A0C, "EC01F028", 0,  1,  30, "-"),  # f_02311864 USA 0x02311930
        (0x02311A20, "EC21F028", 1,  1,  30, "-"),  # f_02311864 USA 0x02311944
        (0x02311A44, "EC21F028", 1,  1,  30, "-"),  # f_02311864 USA 0x02311968
        (0x0230F27C, "ED8C682A", 12, 12, 13, "+"),  # f_0230F158 USA 0x0230F1A0
        (0x0230F290, "EC216828", 1,  1,  13, "-"),  # f_0230F158 USA 0x0230F1B4
        (0x0230F2B8, "EFFF0028", 31, 31, 0,  "-"),  # f_0230F158 USA 0x0230F1DC
    ):
        replace_exact(
            f"{{ double v = to_single(c->f[{f_a}].ps0 {op} c->f[{f_b}].ps0); c->f[{f_dst}].ps0 = v; c->f[{f_dst}].ps1 = v; }} /* {H(eur_addr)}: {opc} */",
            f"{{ extern float pmcs_delta30(void); double v = to_single(c->f[{f_a}].ps0 {op} c->f[{f_b}].ps0 * (double)pmcs_delta30()); c->f[{f_dst}].ps0 = v; c->f[{f_dst}].ps1 = v; }} /* {H(eur_addr)}: cutout 30hz */",
            f"cutout_{H(eur_addr)}",
        )

    # 28. Rumble, damage blink, pull lerp, and burn/sink state machine (8c0b3c61, MPL-2.0).
    replace_exact(
        f"c->r[12] = c->r[7] + 0xFFFFFFFFu; /* {H(0x0243B604)}: 3987FFFF */",
        f"{{ extern uint32_t pmcs_countdown_30hz(unsigned, uint32_t); c->r[12] = pmcs_countdown_30hz(c->r[30] ^ 0x43B528u, c->r[7]); }} /* {H(0x0243B604)}: rumble timer 30hz */",
        "rumble_timer_30hz",
    )
    replace_exact(
        f"c->r[12] = ld32(c->r[31] + 0x00000CB4u); /* {H(0x0231BFB4)}: 819F0CB4 */",
        f"{{ extern int pmcs_tick_30hz_immediate(unsigned); if (!pmcs_tick_30hz_immediate(c->r[31] ^ 0x31BEB8u)) goto L_{H(0x0231C0B0)}; }} c->r[12] = ld32(c->r[31] + 0x00000CB4u); /* {H(0x0231BFB4)}: mario blink 30hz */",
        "mario_blink_30hz",
    )
    replace_exact(
        f"{{ uint32_t ea = c->r[12] + 0x0000777Cu; {{ double v = ldf32(ea); c->f[13].ps0 = v; c->f[13].ps1 = v; }} }} /* {H(0x0231D34C)}: C1AC777C */",
        f"{{ extern float pmcs_delta30(void); uint32_t ea = c->r[12] + 0x0000777Cu; double v = to_single(ldf32(ea) * (double)pmcs_delta30()); c->f[13].ps0 = v; c->f[13].ps1 = v; }} /* {H(0x0231D34C)}: pull lerp 30hz */",
        "pull_lerp_30hz",
    )
    #     f_0232EB40: pace only duration counters and vertical sink/rise steps (do not freeze movement).
    replace_exact(
        f"c->r[10] = c->r[10] + 0x00000001u; /* {H(0x0232EC7C)}: 394A0001 */",
        f"{{ extern uint32_t pmcs_countup_30hz(unsigned, uint32_t); c->r[10] = pmcs_countup_30hz(c->r[28] ^ 0x32EBA0u, c->r[10]); }} /* {H(0x0232EC7C)}: burn state timer 30hz */",
        "burn_state_timer_30hz",
    )
    replace_exact(
        f"c->r[9] = c->r[9] + 0x00000001u; /* {H(0x0232F128)}: 39290001 */",
        f"{{ extern uint32_t pmcs_countup_30hz(unsigned, uint32_t); c->r[9] = pmcs_countup_30hz(c->r[28] ^ 0x32F04Cu, c->r[9]); }} /* {H(0x0232F128)}: burn sub timer 30hz */",
        "burn_sub_timer_30hz",
    )
    for eur_addr, opc, f_dst, f_a, f_b, op in (
        (0x0232F2E8, "EFFF6828", 31, 31, 13, "-"),  # USA 0x0232F20C
        (0x0232F308, "EDAD4828", 13, 13, 9,  "-"),  # USA 0x0232F22C
        (0x0232F31C, "EFFF6828", 31, 31, 13, "-"),  # USA 0x0232F240
        (0x0232F340, "EFFF5828", 31, 31, 11, "-"),  # USA 0x0232F264
        (0x0232F3AC, "EDAD602A", 13, 13, 12, "+"),  # USA 0x0232F2D0
        (0x0232F3CC, "ED4A6828", 10, 10, 13, "-"),  # USA 0x0232F2F0
    ):
        replace_exact(
            f"{{ double v = to_single(c->f[{f_a}].ps0 {op} c->f[{f_b}].ps0); c->f[{f_dst}].ps0 = v; c->f[{f_dst}].ps1 = v; }} /* {H(eur_addr)}: {opc} */",
            f"{{ extern float pmcs_delta30(void); double v = to_single(c->f[{f_a}].ps0 {op} c->f[{f_b}].ps0 * (double)pmcs_delta30()); c->f[{f_dst}].ps0 = v; c->f[{f_dst}].ps1 = v; }} /* {H(eur_addr)}: burn step 30hz */",
            f"burn_step_{H(eur_addr)}",
        )

    # 29. Scene/Roshambo fades (8e3511f7), card message hold (6fa76490), slow card flick (a794c627), MPL-2.0.
    replace_exact(
        f"c->r[12] = c->r[12] + 0x00000001u; /* {H(0x0223A260)}: 398C0001 */",
        f"{{ extern uint32_t pmcs_countup_30hz(unsigned, uint32_t); c->r[12] = pmcs_countup_30hz(c->r[30] ^ 0x23A1D4u, c->r[12]); }} /* {H(0x0223A260)}: scene fade 30hz */",
        "scene_fade_30hz",
    )
    replace_exact(
        f"c->r[7] = c->r[7] + 0x00000001u; /* {H(0x02602D70)}: 38E70001 */",
        f"{{ extern uint32_t pmcs_countup_30hz(unsigned, uint32_t); c->r[7] = pmcs_countup_30hz(c->r[30] ^ 0x602C94u, c->r[7]); }} /* {H(0x02602D70)}: card msg hold 30hz */",
        "card_msg_hold_30hz",
    )
    replace_exact(
        f"c->r[0] = ld32(c->r[31] + 0x00000118u); /* {H(0x02425D4C)}: 801F0118 */",
        f"{{ extern uint32_t pmcs_card_flick_count(uint32_t); c->r[0] = pmcs_card_flick_count(ld32(c->r[31] + 0x00000118u)); }} /* {H(0x02425D4C)}: card flick window 30hz */",
        "card_flick_window_30hz",
    )

    # 30. Falling enemies/objects (74f38478, MPL-2.0): f_022E2748 hardcodes dt = 1/30 per frame.
    #     Scale acceleration and position integration continuously by delta30.
    replace_exact(
        f"{{ double v = to_single(c->f[0].ps0 + c->f[13].ps0); c->f[11].ps0 = v; c->f[11].ps1 = v; }} /* {H(0x022E28F4)}: ED60682A */",
        f"{{ extern float pmcs_delta30(void); double v = to_single(c->f[0].ps0 + c->f[13].ps0 * (double)pmcs_delta30()); c->f[11].ps0 = v; c->f[11].ps1 = v; }} /* {H(0x022E28F4)}: enemy fall accel 30hz */",
        "enemy_fall_accel_30hz",
    )
    replace_exact(
        f"{{ double v = to_single(c->f[11].ps0 + c->f[12].ps0); c->f[30].ps0 = v; c->f[30].ps1 = v; }} /* {H(0x022E2904)}: EFCB602A */",
        f"{{ extern float pmcs_delta30(void); double v = to_single(c->f[11].ps0 + c->f[12].ps0 * (double)pmcs_delta30()); c->f[30].ps0 = v; c->f[30].ps1 = v; }} /* {H(0x022E2904)}: enemy fall mid 30hz */",
        "enemy_fall_mid_30hz",
    )
    replace_exact(
        f"{{ double v = to_single(c->f[30].ps0 * round25(c->f[31].ps0) + c->f[1].ps0); c->f[1].ps0 = v; c->f[1].ps1 = v; }} /* {H(0x022E2914)}: EC3E0FFA */",
        f"{{ extern float pmcs_delta30(void); double v = to_single((c->f[30].ps0 * round25(c->f[31].ps0)) * (double)pmcs_delta30() + c->f[1].ps0); c->f[1].ps0 = v; c->f[1].ps1 = v; }} /* {H(0x022E2914)}: enemy fall pos 30hz */",
        "enemy_fall_pos_30hz",
    )

    # --- Bloque 2 (Parte A): Optional QoL mods & cheats ported from SomeComputerGuy/paintsplash (MPL-2.0) ---
    def inject_before_marker(eur_pc, snippet, label):
        h_pc = H(eur_pc)
        pat = rf"^    [^\n]+/\* {h_pc}: [A-F0-9]{{8}} \*/$"
        path = find_code_file_re(pat, label, hint=f"/* {h_pc}:")
        body = gen_text(path)
        if snippet in body:
            touched.append(path)
            return path
        matches = re.findall(pat, body, re.M)
        if len(matches) != 1:
            sys.exit(f"Unexpected {BUILD_NAME} QoL code at {h_pc} ({label})")
        set_gen_text(path, body.replace(matches[0], snippet + "\n" + matches[0]))
        touched.append(path)
        return path

    def wrap_line_marker(eur_pc, replacement_fn, label, done_tag):
        h_pc = H(eur_pc)
        pat = rf"^    [^\n]+/\* {h_pc}: [A-F0-9]{{8}} \*/$"
        path = find_code_file_re(pat + "|" + re.escape(done_tag), label, hint=f"/* {h_pc}:", alternate=done_tag)
        body = gen_text(path)
        if done_tag in body:
            touched.append(path)
            return path
        matches = re.findall(pat, body, re.M)
        if len(matches) != 1:
            sys.exit(f"Unexpected {BUILD_NAME} QoL code at {h_pc} ({label})")
        set_gen_text(path, body.replace(matches[0], replacement_fn(matches[0].strip())))
        touched.append(path)
        return path

    # Paint Splash v0.7.2 (MPL-2.0), adapted to Recolored's variable timestep.
    # Keep original calls inside the recompiler's spill/reload sequence. This
    # also upgrades an existing --runtime-only cache with localized registers.
    def card_call(pc, target, code):
        function = f"f_{H(target)}(c);"
        tag = f"/* card_call_{H(pc)} */"
        def wrap(line):
            if line.count(function) != 1:
                sys.exit(f"Unexpected original call at {H(pc)}")
            body = code.replace("ORIGINAL", function)
            if "r31 =" in line:
                body = body.replace("c->r[31]", "r31")
            return "    " + line.replace(function, "{ " + body + " }") + " " + tag
        wrap_line_marker(pc, wrap, tag, tag)

    card_call(0x022B3AB4, 0x02228A04, "extern int pmcs_qol_first_strike(Cpu*); if (pmcs_qol_first_strike(c)) c->r[3]=1; else { ORIGINAL }")
    inject_before_marker(0x022B3B94, "    { extern void pmcs_qol_skip_battle(Cpu*); pmcs_qol_skip_battle(c); }", "qol_skip_battle")
    card_call(0x0261F3D8, 0x0261EBE8, "extern int pmcs_qol_stock(void); if (pmcs_qol_stock()) c->r[3]=1; else { ORIGINAL }")
    card_call(0x022FD1C0, 0x024315B4, "extern void pmcs_qol_cutout_card(Cpu*); ORIGINAL pmcs_qol_cutout_card(c);")
    card_call(0x021A2A8C, 0x02203398, "extern unsigned pmcs_qol_spin_card(Cpu*,unsigned); ORIGINAL c->r[3]=pmcs_qol_spin_card(c,c->r[3]);")
    for pc, target, reg, flag in [(0x02482A80, 0x02221A28, 4, 1), (0x0254AA0C, 0x022C821C, 3, 0)]:
        card_call(pc, target, "extern void pmcs_qol_thing_query(Cpu*,unsigned,int); "
                  f"unsigned key=c->r[{reg}]; ORIGINAL pmcs_qol_thing_query(c,key,{flag});")
    card_call(0x022C7E1C, 0x02221AA8, "extern void pmcs_qol_squeezed(unsigned); pmcs_qol_squeezed(c->r[4]); ORIGINAL")
    card_call(0x022B568C, 0x022B53E4, "extern void pmcs_qol_room_changed(void); pmcs_qol_room_changed(); ORIGINAL")
    for pc in (0x02628168, 0x02628B08, 0x02628BF8, 0x0262818C):
        card_call(pc, 0x0221253C if pc == 0x0262818C else 0x02221A28,
                  "extern int pmcs_qol_copies(void); if (pmcs_qol_copies()) c->r[3]=0; else { ORIGINAL }")
    for pc in (0x02203ED0, 0x02203F48):
        card_call(pc, 0x02221A28, "extern void pmcs_qol_replica_taken(Cpu*,unsigned); "
                  "ORIGINAL pmcs_qol_replica_taken(c,c->r[31]);")

    def field_op(pc, operation):
        tag = f"/* field_op_{H(pc)} */"
        def wrap(line):
            localized = re.search(r"\b(?:r\d+|f\d+_0)\b", line) is not None
            op = operation
            if not localized:
                op = re.sub(r"\br(\d+)\b", r"c->r[\1]", op)
                op = re.sub(r"\bf(\d+)_([01])\b", r"c->f[\1].ps\2", op)
            return "    { " + op.replace("ORIGINAL", line) + " } " + tag
        wrap_line_marker(pc, wrap, tag, tag)

    field_op(0x021EC66C, "extern unsigned pmcs_qol_weapon(unsigned); ORIGINAL r31=pmcs_qol_weapon(r31);")
    field_op(0x02430760, "extern unsigned pmcs_qol_cutout_marks(unsigned); ORIGINAL r0=pmcs_qol_cutout_marks(r0);")
    field_op(0x022C7D20, "extern int pmcs_qol_copies(void); ORIGINAL if (pmcs_qol_copies()) r0=1;")
    field_op(0x021A26A4, "extern int pmcs_qol_skip_replica(Cpu*,unsigned); ORIGINAL r17=pmcs_qol_skip_replica(c,r22);")
    field_op(0x022802B0, "extern int pmcs_ignore_floor(unsigned); if (r3 && pmcs_ignore_floor(r25)) r3=0; ORIGINAL")
    field_op(0x0253D11C, "extern void pmcs_field_speed(unsigned); pmcs_field_speed(r12); ORIGINAL")
    field_op(0x025E3204, "extern void pmcs_field_speed_done(unsigned); pmcs_field_speed_done(r29); ORIGINAL")
    # Acceleration, braking and X/Z travel on Draggadon are per update.
    for pc, reg in ((0x0229E60C, 9), (0x0229E638, 11)):
        field_op(pc, f"extern float pmcs_delta30(void); double prev=f{reg}_0; f{reg}_0*=pmcs_delta30(); ORIGINAL f{reg}_0=prev;")
    for pc in (0x0229E74C, 0x0229E79C):
        field_op(pc, "extern float pmcs_delta30(void); ORIGINAL f12_0=f12_1=to_single(f12_0*pmcs_delta30());")
    field_op(0x0229D308, "extern float pmcs_ride_turn(unsigned,float); f1_0=f1_1=pmcs_ride_turn(r30,(float)f1_0); ORIGINAL")

    # Accumulate elapsed 60 Hz frames across multi-tick waitframe(1.0f) and wait_msec(16.666666f)
    # suspends for AngelScript frame-count getters (f_02457D60, getFieldFrameCount, getBattleFrameCount, getFrameCount).
    field_op(0x02457834, "extern double pmcs_wait_msec(unsigned, double, double, double); double v = to_single(pmcs_wait_msec(r30, f0_0, f31_0, f13_0)); f0_0 = v; f0_1 = v;")
    for pc in (0x02457E5C, 0x02457ED4, 0x02457F4C, 0x02457FC8):
        field_op(pc, "extern void pmcs_script_fc_ctx(unsigned); pmcs_script_fc_ctx(r3); ORIGINAL")
    for pc in (0x02457E88, 0x02457F00, 0x02457F7C):
        field_op(pc, "extern float pmcs_script_frame_count(float); ORIGINAL f1_0=f1_1=pmcs_script_frame_count((float)f1_0);")
    for pc in (0x02457E9C, 0x02457F14, 0x02457F90, 0x02457FD4):
        card_call(pc, 0x02116288, "extern float pmcs_script_frame_count(float); ORIGINAL c->f[1].ps0=c->f[1].ps1=pmcs_script_frame_count((float)c->f[1].ps0);")

    # Pull state machines (code_027.c, EUR = USA + 0xDC): pace unscaled 30 Hz integer counters
    # and 0.375f offset smoothing in FieldEvtTearOff, FieldTearOff, and FieldPullTape.
    # a) FieldEvtTearOff::OnUpdate (f_02333884 USA / 0x02333960 EUR): event pull duration & prompt hide
    field_op(0x0233398C, "extern uint32_t pmcs_countup_30hz(unsigned, uint32_t); r5 = pmcs_countup_30hz(r30 ^ 0x3338B0u, r5);")
    field_op(0x02333998, "extern int pmcs_countup_30hz_eq(unsigned, uint32_t, uint32_t); cr_set_u(c, 0, pmcs_countup_30hz_eq(r30 ^ 0x3338B0u, r5, r7) ? 0u : 1u, 0u);")
    # b) FieldTearOff::OnUpdate (f_02331394 USA / 0x02331470 EUR): prompt hide, hold/recovery waits, camera timers
    field_op(0x023314C8, "extern uint32_t pmcs_countup_30hz(unsigned, uint32_t); r10 = pmcs_countup_30hz(r28 ^ 0x3313ECu, r10);")
    field_op(0x023314D4, "extern int pmcs_countup_30hz_eq(unsigned, uint32_t, uint32_t); cr_set_u(c, 0, pmcs_countup_30hz_eq(r28 ^ 0x3313ECu, r10, r0) ? 0u : 1u, 0u);")
    field_op(0x02331930, "extern uint32_t pmcs_countup_30hz(unsigned, uint32_t); r11 = pmcs_countup_30hz(r28 ^ 0x331854u, r11);")
    field_op(0x023319BC, "extern uint32_t pmcs_countup_30hz(unsigned, uint32_t); r6 = pmcs_countup_30hz(r28 ^ 0x3318E0u, r6);")
    field_op(0x023319E8, "extern uint32_t pmcs_countup_30hz(unsigned, uint32_t); r6 = pmcs_countup_30hz(r28 ^ 0x3318E0u, r6);")
    field_op(0x02331A80, "extern uint32_t pmcs_countup_30hz_cap(unsigned, uint32_t, uint32_t); r7 = pmcs_countup_30hz_cap(r28 ^ 0x3319A4u, r7, r0);")
    field_op(0x02331C58, "extern uint32_t pmcs_countup_30hz_cap(unsigned, uint32_t, uint32_t); r5 = pmcs_countup_30hz_cap(r28 ^ 0x331B7Cu, r5, ld32(r29 + 0x18u));")
    # c) FieldTearOff offset exponential lerp (f_02331038 USA / 0x02331114 EUR, alpha30 = 0.375f)
    for pc in (0x02331194, 0x0233139C, 0x023313F8):
        field_op(pc, "extern float pmcs_exp_lerp(float); ORIGINAL f0_0 = f0_1 = pmcs_exp_lerp((float)f0_0);")
    # d) FieldPullTape::OnUpdate (f_02332674 USA / 0x02332750 EUR): prompt hide, recovery waits, camera reset
    field_op(0x02332898, "extern uint32_t pmcs_countup_30hz(unsigned, uint32_t); r4 = pmcs_countup_30hz(r28 ^ 0x3327BCu, r4);")
    field_op(0x023328A4, "extern int pmcs_countup_30hz_eq(unsigned, uint32_t, uint32_t); cr_set_u(c, 0, pmcs_countup_30hz_eq(r28 ^ 0x3327BCu, r4, r0) ? 0u : 1u, 0u);")
    field_op(0x02332C98, "extern uint32_t pmcs_countup_30hz(unsigned, uint32_t); r12 = pmcs_countup_30hz(r28 ^ 0x332BBCu, r12);")
    field_op(0x02332D1C, "extern uint32_t pmcs_countup_30hz(unsigned, uint32_t); r12 = pmcs_countup_30hz(r28 ^ 0x332BBCu, r12);")
    field_op(0x02333600, "extern uint32_t pmcs_countup_30hz_cap(unsigned, uint32_t, uint32_t); r10 = pmcs_countup_30hz_cap(r28 ^ 0x333524u, r10, ld32(r29 + 0x0Cu));")

    # 31. Unused battle cards (unused_cards.cpp, MPL-2.0)
    inject_before_marker(0x02170848, "    { extern void pmcs_qol_turn_ends(Cpu*); pmcs_qol_turn_ends(c); }", "qol_turn_ends_1")
    inject_before_marker(0x02170DE8, "    { extern void pmcs_qol_turn_ends(Cpu*); pmcs_qol_turn_ends(c); }", "qol_turn_ends_2")
    inject_before_marker(0x02188024, "    { extern void pmcs_qol_battle_ends(Cpu*); pmcs_qol_battle_ends(c); }", "qol_battle_ends")

    # 32. Smart card swap when deck is full (card_upgrades.cpp, MPL-2.0)
    inject_before_marker(0x022C76A4, "    { extern int pmcs_qol_card_fits(Cpu*); if (pmcs_qol_card_fits(c)) return; }", "qol_card_fits")
    inject_before_marker(0x022C7868, "    { extern void pmcs_qol_card_comes(Cpu*); pmcs_qol_card_comes(c); }", "qol_card_comes")
    wrap_line_marker(
        0x02623380,
        lambda orig: f"    {{ extern int pmcs_qol_shop_has_room(Cpu*); if (!pmcs_qol_shop_has_room(c)) {{ {orig} }} }} /* qol_shop_has_room */",
        "qol_shop_has_room",
        "/* qol_shop_has_room */",
    )
    wrap_line_marker(
        0x025E92B4,
        lambda orig: f"    {orig} {{ extern void pmcs_qol_shop_question(Cpu*); pmcs_qol_shop_question(c); }} /* qol_shop_question */",
        "qol_shop_question",
        "/* qol_shop_question */",
    )
    inject_before_marker(
        0x0262380C,
        f"    {{ extern int pmcs_qol_shop_trades(Cpu*); if (pmcs_qol_shop_trades(c)) {{ c->r[0] = 5u; st32(c->r[31] + 0x38u, c->r[0]); c->r[25] = c->r[31] + 0x134u; goto L_{H(0x02623470)}; }} }}",
        "qol_shop_trades",
    )

    # 33. Instant dialogue text (instant_text.cpp, MPL-2.0) - TextStarts is composed above in talk_typewriter.
    wrap_line_marker(
        0x025E9838,
        lambda orig: f"    {orig} {{ extern void pmcs_qol_text_read(Cpu*); pmcs_qol_text_read(c); }} /* qol_text_read */",
        "qol_text_read",
        "/* qol_text_read */",
    )
    wrap_line_marker(
        0x025E8F50,
        lambda orig: f"    {orig} {{ extern void pmcs_qol_text_spoken(Cpu*); pmcs_qol_text_spoken(c); }} /* qol_text_spoken */",
        "qol_text_spoken",
        "/* qol_text_spoken */",
    )

    # 34. Skip intro movie with clean audio fade (intro_skip.cpp, MPL-2.0)
    wrap_line_marker(
        0x024431C0,
        lambda orig: f"    {{ extern int pmcs_qol_intro_film(Cpu*); if (!pmcs_qol_intro_film(c)) {{ {orig} }} }} /* qol_intro_film */",
        "qol_intro_film",
        "/* qol_intro_film */",
    )
    wrap_line_marker(
        0x0244322C,
        lambda orig: f"    {{ extern int pmcs_qol_intro_film_key(Cpu*); if (!pmcs_qol_intro_film_key(c)) {{ {orig} }} }} /* qol_intro_film_key */",
        "qol_intro_film_key",
        "/* qol_intro_film_key */",
    )

    # 35. Optional Cheats QoL: Disable Kamek, Free Battle Spin, Hammer Scraps x2/x5/x10 (cheats.cpp, MPL-2.0)
    inject_before_marker(0x022CB4F0, "    { extern void pmcs_qol_kamek_comes(Cpu*); pmcs_qol_kamek_comes(c); }", "qol_kamek_comes")
    inject_before_marker(0x022C7400, "    { extern void pmcs_qol_scraps_counted(Cpu*); pmcs_qol_scraps_counted(c); }", "qol_scraps_counted")
    inject_before_marker(0x021EC904, "    { extern void pmcs_qol_spin_prices(Cpu*); pmcs_qol_spin_prices(c); }", "qol_spin_prices")
    inject_before_marker(0x021A5868, "    { extern void pmcs_qol_spin_runs(Cpu*); pmcs_qol_spin_runs(c); }", "qol_spin_runs")
    wrap_line_marker(
        0x024C4480,
        lambda orig: f"    {orig} {{ extern void pmcs_qol_huey_pays(Cpu*); pmcs_qol_huey_pays(c); }} /* qol_huey_pays */",
        "qol_huey_pays",
        "/* qol_huey_pays */",
    )

    # --- Bloque 3 (Parte B): Real Ultrawide / Expand mode (16:10 .. 21.5:9) ported from paintsplash (MPL-2.0) ---
    # 36. Camera region, title/one-picture cameras, and restore
    wrap_line_marker(
        0x0235DED0,
        lambda orig: f"    {orig} {{ extern void pmcs_expand_camera_region(Cpu*); pmcs_expand_camera_region(c); }} /* expand_camera_region */",
        "expand_camera_region",
        "/* expand_camera_region */",
    )
    inject_before_marker(0x023BD794, "    { extern void pmcs_expand_one_picture_cameras(Cpu*); pmcs_expand_one_picture_cameras(c); }", "expand_one_picture_cameras")
    inject_before_marker(0x023BE194, "    { extern void pmcs_expand_title_cameras(Cpu*); pmcs_expand_title_cameras(c); }", "expand_title_cameras")
    wrap_line_marker(
        0x023BE534,
        lambda orig: f"    {orig} {{ extern void pmcs_expand_restore(Cpu*); pmcs_expand_restore(c); }} /* expand_restore */",
        "expand_restore",
        "/* expand_restore */",
    )

    # 37. DRC 2D sheets, layouts, cutout line/sheet, cards, actors, coins, enemies monitor, and lists
    inject_before_marker(0x0238D284, "    { extern void pmcs_expand_sheet_place(Cpu*); pmcs_expand_sheet_place(c); }", "expand_sheet_place")
    # Layout + LayoutPlace share one hook; Part + LayoutPartPlace share one hook (avoid double execution).
    inject_before_marker(0x02630EE4, "    { extern void pmcs_expand_layout_place(Cpu*); pmcs_expand_layout_place(c); }", "expand_layout_place")
    inject_before_marker(0x026312B0, "    { extern void pmcs_expand_layout_part_place(Cpu*); pmcs_expand_layout_part_place(c); }", "expand_layout_part_place")
    inject_before_marker(0x022FBB18, "    { extern void pmcs_expand_cut_line_begin(Cpu*); pmcs_expand_cut_line_begin(c); }", "expand_cut_line_begin")
    inject_before_marker(0x022FBB40, "    { extern void pmcs_expand_cut_line_end(Cpu*); pmcs_expand_cut_line_end(c); }", "expand_cut_line_end")
    wrap_line_marker(
        0x02304DB0,
        lambda orig: f"    {{ extern void pmcs_expand_cut_sheet(unsigned, float); pmcs_expand_cut_sheet(c->r[31], (float)c->f[0].ps0); }} /* expand_cut_sheet */",
        "expand_cut_sheet",
        "/* expand_cut_sheet */",
    )
    wrap_line_marker(
        0x022F18F8,
        lambda orig: f"    {{ extern void pmcs_expand_cut_sheet(unsigned, float); pmcs_expand_cut_sheet(c->r[30], (float)c->f[9].ps0); }} /* expand_cut_sheet_fit */",
        "expand_cut_sheet_fit",
        "/* expand_cut_sheet_fit */",
    )
    inject_before_marker(0x02424950, "    { extern void pmcs_expand_card_scale(Cpu*); pmcs_expand_card_scale(c); }", "expand_card_scale")
    wrap_line_marker(
        0x02162738,
        lambda orig: f"    {orig} {{ extern void pmcs_expand_actor_scale(Cpu*); pmcs_expand_actor_scale(c); }} /* expand_actor_scale */",
        "expand_actor_scale",
        "/* expand_actor_scale */",
    )
    for eur_site, reg, add, mode, lbl in (
        (0x0242758C, 6, 0, 2, "expand_row_cards_1"),
        (0x02427B30, 8, 1, 1, "expand_row_cards_2"),
        (0x02426E38, 27, 0, 2, "expand_row_cards_3"),
        (0x0242CB44, 0, 0, 2, "expand_row_cards_4"),
        (0x0242CC84, 3, 0, 2, "expand_row_cards_5"),
    ):
        rhs = f"pmcs_expand_row_cards() + {add}" if add else "pmcs_expand_row_cards()"
        tag = f"/* {lbl} */"
        wrap_line_marker(
            eur_site,
            lambda orig, r=reg, expr=rhs, m=mode, t=tag: f"    {{ extern int pmcs_expand_row_cards(void); cr_set_s_m(c, 0, (int32_t)c->r[{r}], {expr}, {m}); }} {t}",
            lbl,
            tag,
        )
    wrap_line_marker(
        0x02184834,
        lambda orig: f"    {{ extern int pmcs_expand_enemies(Cpu*); if (pmcs_expand_enemies(c)) goto L_{H(0x021848B0)}; }} {orig} /* expand_enemies */",
        "expand_enemies",
        "/* expand_enemies */",
    )
    inject_before_marker(0x0238CA8C, "    { extern void pmcs_expand_pose(Cpu*); pmcs_expand_pose(c); }", "expand_pose")
    wrap_line_marker(
        0x02421238,
        lambda orig: "    { extern void pmcs_expand_status_floor(Cpu*); pmcs_expand_status_floor(c); } /* expand_status_floor */",
        "expand_status_floor",
        "/* expand_status_floor */",
    )
    wrap_line_marker(
        0x02420184,
        lambda orig: "    { extern int pmcs_expand_status_rows(int); c->r[3] = (uint32_t)pmcs_expand_status_rows((int)c->r[4]); } /* expand_status_rows */",
        "expand_status_rows",
        "/* expand_status_rows */",
    )
    inject_before_marker(
        0x0241A1D4,
        "    { extern int pmcs_expand_item_rows(unsigned); if (c->r[3]) { c->r[3] = (uint32_t)pmcs_expand_item_rows(c->r[3]); return; } }",
        "expand_item_rows",
    )

    touched.extend(patch_things())
    touched.extend(patch_events())
    return tuple(flush_gen(touched))

# Detect legacy WWHD f_XXXXXXXX symbol collisions dynamically
if not player:
    link_template = [a.replace("{sdk}", "sdk") for a in sdk["link"]]
    _sdk_refs_txt = sp.check_output(["llvm-nm", "-u", *[x for x in link_template if x.endswith(".obj")]], text=True)
    _sdk_legacy_syms = sorted(set(re.findall(r"\bU (f_([0-9A-F]{8})(?:_orig)?)\b", _sdk_refs_txt)))
else:
    _sdk_legacy_syms = sdk["legacy_symbols"]
_guest_opt = os.environ.get("PMCS_GUEST_OPT", "-O3")

# All EUR instruction addresses patched by patch_things / patch_events / patch_guest.
# Only their enclosing functions stay in plain Cpu-struct form so all ~27,350 other
# functions get full CRLIVE + LEAF + NONLEAF register localization.
_PATCHED_EUR_SITES = [
    0x026299D4, 0x0254BAC0, 0x0254A318, 0x0222A99C, 0x026BDE3C, 0x026BDEEC,
    0x0212E89C, 0x0212DA80, 0x0212FBCC, 0x0212FBD8, 0x0212FBDC, 0x0212FBFC,
    0x0212FFF0, 0x0212FFF4, 0x0262FF84, 0x022122B8, 0x0221231C, 0x02211E94,
    0x022120D4, 0x0265D938, 0x0265D980, 0x022C4668, 0x022C4014, 0x022B4198,
    0x025E3194, 0x0260A064, 0x024BB3D4, 0x024BC5A4, 0x02384BA0, 0x02382C88,
    0x0238583C, 0x025A2F88, 0x0241D518, 0x0241DE2C, 0x0241DEB0, 0x0241DF68,
    0x0241E01C, 0x0241E0D4, 0x0254BAC4, 0x0254BAD0, 0x02261C1C, 0x0233C76C,
    0x02516868, 0x0238D230, 0x0238A4E4, 0x0239A1EC, 0x023BA328, 0x0241D8A4,
    0x0241D924, 0x0241DDE0, 0x0243F9DC, 0x0243FF44, 0x024404F8, 0x024350F0,
    0x0242C1E0, 0x024300D4, 0x024304BC, 0x0243015C, 0x024308F4, 0x0243092C, 0x02430BB4,
    0x021EF104, 0x021EF37C, 0x02186950, 0x02186940, 0x0241F588, 0x0241D5E4,
    0x0241DBD8, 0x0241DC10, 0x022B37C8, 0x0231348C, 0x02416058, 0x024160B0,
    # Sprint 2 high-FPS gameplay/UI sites (grav, card paint, card tween, dialogue)
    0x0224FD40, 0x0219BCB4, 0x0219D750, 0x02430E2C, 0x02430E30, 0x024244FC, 0x025E97E0,
    # Sprint 2.5 Party followers & Chr timer high-FPS sites
    0x02313C28, 0x023152C4, 0x023156B8, 0x023163B8, 0x0231699C,
    0x023176A8, 0x02319214, 0x02319320, 0x0231A02C, 0x0224BC3C,
    # Sprint 2.6: both collision calls in the shared actor update
    0x0227C7E4, 0x0227C820,
    # Sprint 2.7: Mario vs. stopped Party contact
    0x022844B0, 0x02284588,
    # Sprint 3: High-FPS combat, NPC movement, loot physics, and global timer fixes (EUR addrs)
    # Battle Action Command (input ring + HammerWait/FlowerWait/TimingWait)
    0x02121E44, 0x02493548, 0x02493A40, 0x02494000,
    # Battle approach movement (_MovePosition)
    0x024CECE4,
    # Scripted NPC movement loops (WalkTo/WalkDistance/TableMove, Chase, RunAway, ChaseHeight)
    0x02511208, 0x02511278, 0x025143E8, 0x025150E4, 0x02515314,
    # Battle loot drop physics (code_011.c, EUR == USA)
    0x02146BBC, 0x02146EEC, 0x021472D0, 0x0214C5C0, 0x0214C66C,
    0x0214D288, 0x0214D324, 0x021511B4, 0x021514A0, 0x02151888,
    # Other high-FPS timers & physics
    0x02171878, 0x021BDC9C, 0x0225FBF0, 0x022A7E60, 0x0231C7D0,
    0x02504744, 0x0259E970,
    # Overworld/post-battle item reveal delay, post-spawn timer, scatter damping, and despawn/blink timers (code_023.c)
    0x022C46CC, 0x022C42BC, 0x022C45A4, 0x022C1FD8, 0x022C2080,
    # Hammer / Max Paint Capacity level-up & PMeterLayout HUD (code_012.c, EUR = USA + 0x14)
    0x0217D468, 0x0217D9BC, 0x0217EA38, 0x0217F0D4,
    # Battle card menu .bflyt layout animation playback speed QoL (code_053.c)
    0x02630ADC, 0x02632100,
    # Battle Spin ("Tómbola de Cartas") 30 Hz tweens, wait counters, coin roll, and layout speed
    0x021A4A48, 0x021A4A9C, 0x021A4AF4, 0x021A4B48, 0x021A4B9C, 0x021A4BF0,
    0x021A2FC8, 0x021A3214, 0x021A3314, 0x021A4178, 0x021A42AC, 0x021A4578, 0x021A4728,
    0x021A58A4, 0x02632550,
    # NPC RunAway / RunAwayLoop 30 Hz direction-reroll countdown (code_044.c)
    0x02521AB0, 0x02521C8C,
    # fld::player::UpdateMove(int frame) zone-entry/stair walk (code_047.c)
    0x0257EB58,
    # World Map node-arrival input cooldown timer (code_055.c)
    0x02672D54,
    # Pad::Update auto-repeat countdown (code_036.c, USA 0x0243BC20)
    0x0243BCFC,
    # Card Shop main update, Sell/Buy shelf tweens (code_052.c, USA 0x02621F34) & Buy button tween (USA 0x026212B8)
    0x02622010, 0x02621394,
    # Dialogue choice WdwSelect cursor slide tween (code_050.c, USA 0x025E41F4)
    0x025E42D0,
    # Sprint 4 (Bloque 1): wind/pot push, poison, cutout, rumble/blink/pull/burn, fades/card msg/flick, enemy fall
    0x022A8F60, 0x022ADA70, 0x022ADE98, 0x022AF4F4,
    0x022ABCD4, 0x022AC7D8,
    0x0230DCA4, 0x0231048C, 0x02310710, 0x02311230, 0x02311A0C, 0x0230F27C,
    0x0243B604, 0x0231BFB4, 0x0231D34C, 0x0232EC7C,
    0x0223A260, 0x02602D70, 0x02425D4C,
    0x022E28F4,
    # Bloque 2 (Parte A): Optional QoL mods & cheats (EUR addrs, MPL-2.0)
    # Unused battle cards
    0x02170848, 0x02170DE8, 0x02188024,
    # Smart card swap when deck is full
    0x022C76A4, 0x022C7868, 0x02623380, 0x025E92B4, 0x0262380C,
    # Instant dialogue text (TextStarts shares function with 0x025E97E0)
    0x025E9838, 0x025E8F50,
    # Skip intro movie
    0x024431C0, 0x0244322C,
    # Optional Cheats QoL (No Kamek, Free Battle Spin, Hammer Scraps)
    0x022CB4F0, 0x022C7400, 0x021EC904, 0x021A5868, 0x024C4480,
    # Thing cards, endgame shop stock, block collision, field speed and Draggadon
    0x022B3AB4, 0x022B3B94, 0x0261F3D8, 0x022FD1C0, 0x021A2A8C, 0x02482A80, 0x0254AA0C, 0x022C7E1C,
    0x022B568C, 0x02628168, 0x02628B08, 0x02628BF8, 0x0262818C, 0x02203ED0,
    0x02203F48, 0x021EC66C, 0x02430760, 0x022C7D20, 0x021A26A4, 0x022802B0,
    0x0253D11C, 0x025E3204, 0x0229E60C, 0x0229E638, 0x0229E74C, 0x0229E79C, 0x0229D308,
    # Bloque 3 (Parte B): Real Ultrawide / Expand mode (EUR addrs, MPL-2.0)
    0x0235DED0, 0x023BD794, 0x023BE194, 0x023BE534, 0x0238D284,
    0x02630EE4, 0x026312B0, 0x022FBB18, 0x022FBB40, 0x02304DB0,
    0x022F18F8, 0x02424950, 0x02162738, 0x0242758C, 0x02427B30,
    0x02426E38, 0x0242CB44, 0x0242CC84, 0x02184834, 0x0238CA8C,
    0x02421238, 0x02420184, 0x0241A1D4,
    # Pull state machines (FieldTearOff lerp/update, FieldPullTape, FieldEvtTearOff)
    0x02331194, 0x023314C8, 0x02332898, 0x0233398C,
]

host_only = "--host-only" in sys.argv
runtime_only = "--runtime-only" in sys.argv
if not release_host and not runtime_only and not host_only:
    sys.path.insert(0, str(Path("tools/recomp").resolve()))
    import builds as _game_builds
    _detected = _game_builds.identify(str(game / "code/main.rpx"))
    if not _detected or _detected.name not in ("CNFP01", "CNFE01"):
        sys.exit(f"Unrecognized main.rpx in {game}")
    BUILD_NAME = _detected.name
    recomp_cmd = [sys.executable, "-B", "tools/recomp/recomp.py", game / "code/main.rpx", gen]
    if os.environ.get("PMCS_PRESERVE_REGISTERS") == "1":
        recomp_cmd.append("--preserve-registers")
    else:
        plain_csv = ",".join(H(a) for a in _PATCHED_EUR_SITES)
        if BUILD_NAME == "CNFE01":
            plain_csv += ",025DD640,025E0CE0"
        recomp_cmd += [
            "--plain-sites", plain_csv,
            "--plain-range", "02053640:02053950",
            "--plain-range", "02748000:02750000",
        ]
    run(*recomp_cmd)

if not release_host:
    report_text = (gen / "report.txt").read_text()
    m_build = re.search(r"build: (CNFP01|CNFE01) ", report_text)
    if not m_build:
        sys.exit("Unexpected RPX build in build/gen/report.txt:\n" + report_text[:300])
    BUILD_NAME = m_build.group(1)
    print(f"[build_pmcs] Building {BUILD_NAME} (guest {_guest_opt}, PPC_NO_TRACE=1) from {game}", flush=True)

    # Find any guest function names in build/gen/funcs.h that collide with legacy SDK symbols
    funcs_h = (gen / "funcs.h").read_text()
    defined_guest = set(re.findall(r"\bvoid (f_[0-9A-F]{8})\(Cpu\*", funcs_h))
    collision_defines = [f"-D{name}=pmcs_{addr}" for name, addr in _sdk_legacy_syms if name in defined_guest]
    if collision_defines:
        print("[build_pmcs] Renaming colliding guest symbols:", collision_defines, flush=True)

else:
    collision_defines = []

host_obj_dir = build / "obj" / BUILD_NAME
guest_obj_dir = build / "guest" / BUILD_NAME
for directory in (host_obj_dir, guest_obj_dir):
    directory.mkdir(parents=True, exist_ok=True)

force_rebuild = "--rebuild" in sys.argv

# Hash shared guest headers once so guest objects invalidate whenever funcs.h/imports.h/ppc.h change.
_guest_hdr_hasher = hashlib.sha256()
for _hdr in (gen / "funcs.h", gen / "imports.h", Path("sdk/include/ppc.h")):
    if _hdr.is_file():
        _guest_hdr_hasher.update(_hdr.read_bytes())
_guest_hdr_hasher.update((" ".join([_guest_opt, *collision_defines])).encode())
_GUEST_ENV_DIGEST = _guest_hdr_hasher.hexdigest()

def guest_obj_path(src):
    return guest_obj_dir / (src.stem + ".o")

def compile_guest(src):
    obj = guest_obj_path(src)
    stamp = obj.with_suffix(".sha256")
    digest = hashlib.sha256(src.read_bytes() + _GUEST_ENV_DIGEST.encode()).hexdigest()
    if not force_rebuild and obj.is_file() and stamp.is_file() and stamp.read_text() == digest:
        return obj
    run(cc, *collision_defines,
        "-Isdk/include", "-I"+gen.as_posix(), _guest_opt, "-DNDEBUG", "-DPPC_NO_TRACE=1", "-std=gnu11",
        "-ffp-contract=off", "-fno-strict-aliasing", "-fwrapv", "-w", "-c", src,
        "-o", obj)
    stamp.write_text(digest)
    return obj

if host_only and BUILD_NAME == "CNFE01":
    # Upgrade an existing guest cache too. Otherwise --host-only would
    # silently link a host with no consumer for its state requests.
    touched = []
    boundary = patch_state_tick(touched)
    title_units = patch_state_title(touched)
    wheel_unit = patch_wheel_wait(touched)
    dispatch_unit = patch_wheel_dispatch(touched)
    flush_gen(touched)
    compile_guest(dispatch_unit)
    compile_guest(wheel_unit)
    compile_guest(boundary)
    for unit in title_units:
        compile_guest(unit)
elif not host_only and not release_host:
    if not runtime_only:
        patch_guest()
        sources = sorted(gen.glob("*.c"))
        if player:
            print(f"PMCS_COMPILE 0 {len(sources)}", flush=True)
        with concurrent.futures.ThreadPoolExecutor(min(4, os.cpu_count() or 2)) as pool:
            jobs = [pool.submit(compile_guest, src) for src in sources]
            for n, job in enumerate(concurrent.futures.as_completed(jobs), 1):
                job.result()
                if player:
                    print(f"PMCS_COMPILE {n} {len(sources)}", flush=True)
    else:
        changed = set(patch_guest())
        if BUILD_NAME == "CNFE01":
            changed.add(patch_state_tick([]))  # check the .sha256 even after an interrupted build
            changed.update(patch_state_title([]))
        # Also compile any guest .c whose object is missing/out-of-date for this region
        to_build = [p for p in sorted(gen.glob("*.c")) if p in changed or not guest_obj_path(p).is_file()]
        if to_build:
            with concurrent.futures.ThreadPoolExecutor(min(4, os.cpu_count() or 2)) as pool:
                list(pool.map(compile_guest, to_build))

if player:
    # Only the player's freshly generated objects enter this link. Keep all
    # paths quoted in the response file, including non-ASCII install paths.
    print("PMCS_LINK", flush=True)
    link = list(sdk["regions"][BUILD_NAME])
    link[link.index("{out}")] = (bin_dir / game_exe).as_posix()
    pos = link.index("{gamecode}")
    link[pos:pos + 1] = [guest_obj_path(src).as_posix() for src in sources]
    rsp = build / "link.rsp"
    rsp.write_text("\n".join(f'"{arg}"' for arg in link), encoding="utf-8")
    run(cxx, "@" + str(rsp))
    sys.exit(0)

for name in ("object","piece"):
    run("cmake","-DDIR="+str(Path(f"runtime/assets/game_{name}s").resolve()),
        "-DOUT="+str((gen/f"game_{name}_recipes.inc").resolve()),"-P",
        f"cmake/EmbedGame{name.title()}Recipes.cmake")

imgui = "runtime/third_party/imgui"
_host_opt = os.environ.get("PMCS_HOST_OPT", "-O3")
_host_march = os.environ.get("PMCS_HOST_MARCH", "-march=x86-64-v3")
_host_lto = os.environ.get("PMCS_HOST_LTO") == "1"
_host_pgo = os.environ.get("PMCS_HOST_PGO", "").strip().lower()
if _host_pgo not in ("", "generate", "use"):
    raise SystemExit(f"[build_pmcs] Invalid PMCS_HOST_PGO={_host_pgo!r} (expected '', 'generate', or 'use')")
_pgo_dir = Path(os.environ.get("PMCS_HOST_PGO_DIR", "profiles/pgo")).resolve()
_pgo_raw_dir = _pgo_dir / "raw"
_pgo_data = Path(os.environ.get("PMCS_HOST_PGO_DATA", str(_pgo_dir / "merged.profdata"))).resolve()
_pgo_data_sig = ""
flags = ["-std=c++20","-DNDEBUG","-DPMCS_CNFP01","-DIMGUI_DISABLE_OBSOLETE_FUNCTIONS","-DIMGUI_DISABLE_DEMO_WINDOWS",_host_opt,"-w","-I"+str(headers),"-I"+imgui,"-I"+imgui+"/backends"]
# LLVM-MinGW otherwise embeds the compilation time in each COFF header.
# Identical host objects must compare byte-for-byte across regional builds.
coff_flags = ["-mno-incremental-linker-compatible"] if release_host else []
flags.extend(coff_flags)
if _host_march:
    flags.append(_host_march)
if os.getenv("PMCS_NO_DEBUG") != "1":
    flags.append("-g")
if BUILD_NAME == "CNFE01":
    flags.append("-DPMCS_CNFE01")
if _host_pgo == "generate":
    _pgo_raw_dir.mkdir(parents=True, exist_ok=True)
    print(f"[build_pmcs] PGO generate enabled -> {_pgo_raw_dir}", flush=True)
elif _host_pgo == "use":
    raw_files = sorted(_pgo_raw_dir.glob("*.profraw")) if _pgo_raw_dir.is_dir() else []
    if raw_files and (not _pgo_data.is_file() or max(p.stat().st_mtime for p in raw_files) > _pgo_data.stat().st_mtime):
        _pgo_data.parent.mkdir(parents=True, exist_ok=True)
        run(str(toolchain / "llvm-profdata.exe"), "merge", "-output=" + str(_pgo_data), *[str(p) for p in raw_files])
        print(f"[build_pmcs] PGO merged {len(raw_files)} profile(s) -> {_pgo_data} ({_pgo_data.stat().st_size} bytes)", flush=True)
    if not _pgo_data.is_file():
        raise SystemExit(f"[build_pmcs] PMCS_HOST_PGO=use requires {_pgo_data} (or .profraw files in {_pgo_raw_dir})")
    _pgo_data_sig = f"pgo-data:{_pgo_data.stat().st_size}:{_pgo_data.stat().st_mtime_ns}"
    print(f"[build_pmcs] PGO use enabled <- {_pgo_data}", flush=True)
replacements = ["main","background_shaders","dynres","gfx/vulkan/headstart","gfx/vulkan/pipeline_worker","gfx/vulkan/pipeline_demand","gfx/vulkan/shaders","threads","hle/coreinit_mem","hle/fs","hle/ax","gfx/vulkan/draw","gfx/vulkan/backend","gfx/vulkan/surfaces","gfx/vulkan/overlay_sdl","gfx/vulkan/present","overlay/overlay"]
replacements += ["gx2/gx2_core","hle/system_stubs","gfx/vulkan/buffer_cache","gfx/renderer","report_header","remote_pad/remote_pad","platform/input_sdl","platform/thread_sampler","gfx/vulkan/record_worker","write_watch","gfx/vulkan/shader_compiler"]
replacements.append("gfx/vulkan/record_mt")
support_ui = ["mods/manager","mods/packages","mods/game_progress","mods/item_ring",
              "editor/demo_names","editor/model_import","editor/mcp"]
if BUILD_NAME == "CNFE01":
    replacements.append("savestate")
runtime = replacements + ["gfx/vulkan/pmcs_letters","gfx/vulkan/pmcs_prompts","gfx/vulkan/pmcs_hd_ui",
    "hle/color_splash","hle/pmcs_movie","pmcs_controls","pmcs_manual","pmcs_save_transfer","pmcs_things","pmcs_shop","pmcs_events","pmcs_qol","pmcs_drc_shapes","pmcs_expand","pmcs_menu_pad","pmcs_unpack","platform/pmcs_title",
                          "../third_party/cemu/Cafe/HW/Latte/LegacyShaderDecompiler/LatteDecompilerEmitGLSL",
                          "../third_party/cemu/Cafe/HW/Latte/LegacyShaderDecompiler/LatteDecompilerAnalyzer"]
gui = ["tools/installer/gui/setup_gui.cpp","tools/installer/gui/console_setup_win.cpp",
       imgui+"/backends/imgui_impl_sdl3.cpp",imgui+"/backends/imgui_impl_sdlrenderer3.cpp",
       "cmake/windows/utf8_startup.cpp"]
runtime_srcs = {"runtime/src/" + n + ".cpp" for n in runtime}
if BUILD_NAME == "CNFE01":
    runtime_srcs.add("runtime/src/pmcs_savestate.cpp")

def parse_depfile(dep_path):
    text = dep_path.read_text(errors="ignore").replace("\\\r\n", " ").replace("\\\n", " ")
    if ":" not in text:
        return None
    rhs = text.split(":", 1)[1]
    deps = []
    cur = []
    i = 0
    while i < len(rhs):
        ch = rhs[i]
        if ch == "\\" and i + 1 < len(rhs) and rhs[i + 1] == " ":
            cur.append(" ")
            i += 2
        elif ch in " \t\r\n":
            if cur:
                deps.append("".join(cur))
                cur = []
            i += 1
        else:
            cur.append(ch)
            i += 1
    if cur:
        deps.append("".join(cur))
    return deps

def compile_host(src):
    if BUILD_NAME == "CNFE01" and src == "runtime/src/savestate.cpp":
        src = "runtime/src/pmcs_savestate.cpp"
    safe_name = re.sub(r"[^A-Za-z0-9_.-]+", "_", src.replace("\\", "/")).lstrip("_")
    obj = host_obj_dir / (safe_name + ".o")
    dep = host_obj_dir / (safe_name + ".d")
    flg = host_obj_dir / (safe_name + ".flags")
    extra = []
    if src.endswith("/pmcs_unpack.cpp"):
        extra = ["-O3"]
    if src.endswith("/threads.cpp"):
        extra.append("-DWWHD_MSGQ_FAST=1")
    if src.endswith("/mods/item_ring.cpp"):
        extra.append("-D_USE_MATH_DEFINES")
    if "/vulkan/" in src or src.endswith(("/gx2/gx2_core.cpp","/overlay/overlay.cpp","/pmcs_manual.cpp","/LatteDecompilerEmitGLSL.cpp","/LatteDecompilerAnalyzer.cpp")):
        extra = ["-I"+str(vk_headers),"-DVK_NO_PROTOTYPES","-DVK_ENABLE_BETA_EXTENSIONS","-DENABLE_VULKAN=1",
                 '-DWWHD_PIPELINE_RUNTIME_ID="pmcs-v3"',
                 "-DWWHD_VK_SMOOTH=1","-DWWHD_HDR_OUTPUT=1","-include","runtime/third_party/cemu/cemu_shim.h",
                 "-Iruntime/third_party/cemu","-Iruntime/third_party/cemu/Cafe",
                 "-Iruntime/third_party/fmt/include","-Iruntime/third_party/xxhash","-Iruntime/third_party/stb"]
    if preview and src.endswith(("/pmcs_savestate.cpp","/vulkan/backend.cpp")):
        extra.append("-DPMCS_STATE_PREVIEW")
    in_runtime = src in runtime_srcs
    if in_runtime:
        if _host_lto:
            extra.append("-flto=thin")
        if _host_pgo == "generate" and not src.endswith("/thread_sampler.cpp"):
            extra.extend([f"-fprofile-generate={_pgo_raw_dir.as_posix()}", "-DWWHD_PGO_GENERATE_BUILD=1"])
        elif _host_pgo == "use":
            extra.extend([f"-fprofile-use={_pgo_data.as_posix()}", "-Wno-profile-instr-unprofiled", "-Wno-profile-instr-out-of-date"])
    cmd = [cxx, *flags, *extra, "-DWWHD_SDL_HOST=1", "-DWWHD_HAS_VULKAN=1", "-Iruntime/src",
           "-Isdk/include", "-Iruntime/include", "-I"+gen.as_posix(), "-MMD", "-MF", str(dep), "-c", src, "-o", str(obj)]
    sig_parts = list(cmd)
    if _host_pgo == "use" and in_runtime:
        sig_parts.append(_pgo_data_sig)
    cmd_sig = hashlib.sha256("\0".join(sig_parts).encode()).hexdigest()
    if not force_rebuild and obj.is_file() and dep.is_file() and flg.is_file() and flg.read_text() == cmd_sig:
        obj_mtime = obj.stat().st_mtime
        deps = parse_depfile(dep)
        if deps and all(Path(d).is_file() and Path(d).stat().st_mtime <= obj_mtime for d in deps):
            return obj.as_posix()
    run(*cmd)
    flg.write_text(cmd_sig)
    return obj.as_posix()

with concurrent.futures.ThreadPoolExecutor(min(8, os.cpu_count() or 2)) as pool:
    objects = list(pool.map(compile_host,["runtime/src/"+n+".cpp" for n in runtime]+gui))
    support = dict(zip(("sdk/obj/runtime_src_"+n.replace("/","_")+".cpp.obj" for n in support_ui),
                       pool.map(compile_host,["runtime/src/"+n+".cpp" for n in support_ui])))

if not preview:
    run(cxx,"-static","-mwindows",*objects[len(runtime):],resource("gui"),
        "sdk/lib/libimgui.a","sdk/lib/libSDL3.dll.a","-o",exe)
    if not release_host:
        shutil.copy2("sdk/runtime/SDL3.dll","SDL3.dll")
link = list(link_template)
for name,obj in zip(replacements,objects):
    link[link.index("sdk/obj/runtime_src_"+name.replace("/","_")+".cpp.obj")] = obj
link[link.index("sdk/obj/generated_wwhd.rc.res")] = resource("console")
# Old SDK features still reference WWHD-only functions. Never execute one
# at an unrelated PMCS address. Fail explicitly if a legacy hook is reached.
guards = build/"legacy.c"
guards.write_text('#include "ppc.h"\n' + "".join(
    f"void {name}(Cpu*c){{ppc_unimplemented(c,0x{addr},0);}}\n" for name,addr in _sdk_legacy_syms))
run(cc,*coff_flags,"-Isdk/include","-c",guards,"-o",build/"legacy.o")
# Keep the original member order, including the seven modules built from
# source. Their old SDK binaries are not needed as placeholders.
members = {a: a for a in link if a.startswith(("sdk/obj/runtime_src_mods_",
                                               "sdk/obj/runtime_src_editor_")) and a.endswith(".cpp.obj")}
members.update(support)
archive = build / "sdk_support.a"
archive.unlink(missing_ok=True)
run("llvm-ar","rcsD",archive,*(members[key] for key in sorted(members)))
link = [a for a in link if a not in members] + [archive.as_posix()]
host_pos = link.index("{gamecode}") + 1
link[host_pos:host_pos] = (
    objects[len(replacements):len(runtime)] + [(build/"legacy.o").as_posix()])
for name in ["imp_vpad_VPADRead","imp_gx2_GX2DrawEx","SDL_CreateWindow","SDL_SetWindowTitle"]:
    link.append("-Wl,--wrap="+name)
rsp = build/"link.rsp"
link.extend(["-lmfplat","-lmfuuid","-lole32"])
if _host_lto:
    link.append("-flto=thin")
if _host_pgo == "generate":
    link.append(f"-fprofile-generate={_pgo_raw_dir.as_posix()}")
elif _host_pgo == "use" and _host_lto:
    link.append(f"-fprofile-use={_pgo_data.as_posix()}")
if BUILD_NAME == "CNFE01":
    link.append("-lcrypt32")
if release_host:
    # Replace the upstream SDK's version in logs and --build-identity.
    info = build / "build_info.cpp"
    run("cmake", "-DSRC=" + Path.cwd().as_posix(), "-DOUT=" + info.resolve().as_posix(),
        "-DVERSION=" + sdk["version"], "-P", "cmake/BuildInfo.cmake")
    run(cxx, *coff_flags, "-Iruntime/src", "-c", info, "-o", build / "build_info.o")
    link[link.index("sdk/obj/generated_build_info.cpp.obj")] = (build / "build_info.o").as_posix()
    (build / "host.json").write_text(json.dumps(dict(
        link=link, legacy_symbols=_sdk_legacy_syms,
        toolchain=sdk["toolchain"], version=sdk["version"]), indent=2))
    sys.exit(0)
link[link.index("{gamecode}")] = " ".join(guest_obj_path(f).as_posix() for f in sorted(gen.glob("*.c")))
link[link.index("{out}")] = '"'+(bin_dir/game_exe).as_posix()+'"'
rsp.write_text(" ".join(link))
run(cxx,"@"+str(rsp))
for f in sdk["runtime_files"]:
    shutil.copy2(Path("sdk/runtime")/f,bin_dir/f)
shutil.copy2("portable.txt",bin_dir/"portable.txt")
shutil.copytree("runtime/assets/sci",out/"runtime/assets/sci",dirs_exist_ok=True)
# Keep the locally learned complete pipeline states for fresh profiles.
# Only the recipe archive is portable across profiles, never driver blobs.
cache_source = Path(os.environ.get("PMCS_CACHE_SOURCE", "data-pmcs/user/shader-prebuild/live"))
for recipe in cache_source.glob("vk-*.bin.recipes"):
    with recipe.open("rb") as stream:
        if stream.read(8) != b"WWVKPR02":
            continue
    seed = out/"runtime/assets/pmcs"/recipe.name
    seed.parent.mkdir(parents=True,exist_ok=True)
    if not seed.exists() or seed.stat().st_size < recipe.stat().st_size:
        shutil.copy2(recipe, seed)
# SPIR-V is keyed by the complete translated source and compiler version.
modules = cache_source / "vulkan-shaders/spirv.bin"
if modules.is_file():
    seed = out / "runtime/assets/pmcs/spirv.bin"
    seed.parent.mkdir(parents=True,exist_ok=True)
    # A fresh profile can contain fewer entries than the trained bundle.
    if not seed.exists() or seed.stat().st_size <= modules.stat().st_size:
        shutil.copy2(modules,seed)
guest_config = Path("data/guest-sdk.json")
if guest_config.is_file():
    config = json.loads(guest_config.read_text())
    config["compiler"] = ["../"+toolchain.as_posix()+"/"+cc+".exe"]
    (out/"guest-sdk.json").write_text(json.dumps(config,indent=2))
if _host_pgo == "generate":
    smoke_prof = (build / "build_identity.profraw").resolve()
    smoke_prof.unlink(missing_ok=True)
    sp.run([str(bin_dir / game_exe), "--build-identity"], check=True,
           env={**os.environ, "LLVM_PROFILE_FILE": str(smoke_prof)})
    if not smoke_prof.is_file() or smoke_prof.stat().st_size == 0:
        raise SystemExit(f"[build_pmcs] PGO smoke check FAILED: {smoke_prof} missing or empty")
    print(f"[build_pmcs] PGO smoke check OK ({smoke_prof.stat().st_size} bytes written to build_identity.profraw)", flush=True)
    smoke_prof.unlink(missing_ok=True)
    print(f"[build_pmcs] PGO generate build ready. Profiles will be written to: {_pgo_raw_dir}", flush=True)
else:
    run(bin_dir/game_exe,"--build-identity")
digest = re.search(r'g_guest_build_rpx_sha256\[\] = "([0-9a-f]{64})"', (gen/"table.c").read_text()).group(1)
game, tid = pmcs_setup.validate(game, digest)
sha_path = out/"rpx.sha256"
if not sha_path.is_file() or sha_path.read_text() != digest:
    sha_path.write_text(digest)
if preview:
    # Double-click launcher with a separate profile and game save. Never
    # publish smoke-test files or replace a running normal installation.
    for folder in ("user", "save"):
        (out/folder).mkdir(exist_ok=True)
    (out/"game.json").write_text(json.dumps(str(game.resolve())),encoding="ascii")
    launcher = preview_dir/"Probar Full Save States.cmd"
    launcher.write_text(
        '@echo off\ncd /d "%~dp0app" || exit /b 1\n'
        'set "PMCS_SESSION_LOG=%CD%\\latest.log"\n'
        'if not exist "latest.log" type nul > "latest.log"\n'
        'set "WWHD_USER_DIR=%CD%\\user"\n'
        'python -B -c "import json,os,subprocess as sp; from pathlib import Path; '
        'sp.Popen([str(Path(\'bin\',\'' + game_exe + '\').resolve()),\'--game\',json.loads(Path(\'game.json\').read_text()),'
        '\'--save\',os.path.abspath(\'save\'),\'--user-dir\',os.path.abspath(\'user\')])"\n'
        'if errorlevel 1 pause\n',encoding="ascii")
    print(f"[build_pmcs] Preview: {launcher}", flush=True)
    sys.exit(0)
pmcs_setup.install(out, Path("data-pmcs"), game, tid, sdk["version"], digest=digest)
print(f"[build_pmcs] SUCCESS: {Path('data-pmcs') / pmcs_setup.EXE}", flush=True)
