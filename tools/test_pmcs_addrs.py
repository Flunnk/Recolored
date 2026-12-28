"""Validate CNFP01 (EUR) <-> CNFE01 (USA) address mappings in tools/build_pmcs.py
and runtime/src/pmcs_addrs.h without requiring an installed EUR RPX.

Checks:
1. All 0x02xxxxxx EUR literals used in patch sites and _PATCHED_EUR_SITES map cleanly
   via eur_to_usa() and round-trip via usa_to_eur() with zero collisions.
2. All 21 corrected EUR literals (including the 10 key fixes and the special
   0x0219BCB4 <-> 0x0219BC88 site) resolve to their exact expected USA addresses.
3. All 11 entries in runtime/src/pmcs_addrs.h satisfy usa_to_eur(usa) == eur.
4. When the local Paint Splash reference checkout is present, confirms the embedded
   tables match tools/recomp/release_cs_eur.txt line-for-line.
"""
import ast
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
BUILD_PMCS = ROOT / "tools" / "build_pmcs.py"
PMCS_ADDRS = ROOT / "runtime" / "src" / "pmcs_addrs.h"
PS_REF = Path(r"C:\Users\Ernestoilet\AppData\Local\Temp\paintsplash-review-79b3f48ccfcd4686ab0e291b8202ebe3")

MAPPING_ASSIGN_NAMES = {
    "_CS_EUR_CODE_RANGES",
    "_CS_EUR_FUNC_ENTRIES",
    "_CS_EUR_SITE_OVERRIDES",
    "_CS_USA_TO_EUR_FUNC",
    "_CS_EUR_TO_USA_FUNC",
    "_CS_EUR_TO_USA_SITE",
}

EXPECTED_CORRECTIONS = (
    # (eur_addr, usa_addr, label)
    (0x02171878, 0x02171864, "battle spin/slot timer"),
    (0x0217D468, 0x0217D454, "max paint rollup"),
    (0x0217D5A4, 0x0217D590, "max paint bounce"),
    (0x0217D9BC, 0x0217D9A8, "pmeter tween 1"),
    (0x0217DBEC, 0x0217DBD8, "pmeter hold 1"),
    (0x0217DD90, 0x0217DD7C, "pmeter tween 2"),
    (0x0217E184, 0x0217E170, "pmeter hold 2"),
    (0x0217E278, 0x0217E264, "pmeter hold 3"),
    (0x0217E304, 0x0217E2F0, "pmeter tween 3"),
    (0x0217E4E0, 0x0217E4CC, "pmeter hold 4"),
    (0x0217EA38, 0x0217EA24, "pmeter color tween"),
    (0x0217F0D4, 0x0217F0C0, "pmeter orb delay"),
    (0x0217F158, 0x0217F144, "pmeter orb flight 1"),
    (0x0217F208, 0x0217F1F4, "pmeter orb flight 2"),
    (0x0219A5E8, 0x0219A5C8, "battle phase SelectBasic"),
    (0x0219BCB4, 0x0219BC88, "paint accel 1 (internal EUR diff)"),
    (0x0219CCDC, 0x0219CCA4, "battle phase Paint"),
    (0x0219D750, 0x0219D718, "paint accel 2"),
    (0x0219E264, 0x0219E22C, "battle phase Throw"),
    (0x021BDC9C, 0x021BDC10, "battle spin angle"),
    (0x021D1DAC, 0x021D1D20, "stair collision Sprint 2.6"),
)


def load_mapping_namespace(src: str):
    tree = ast.parse(src, filename=str(BUILD_PMCS))
    ns = {}
    selected = []
    for node in tree.body:
        if isinstance(node, ast.Assign):
            names = {t.id for t in node.targets if isinstance(t, ast.Name)}
            if names & MAPPING_ASSIGN_NAMES:
                selected.append(node)
        elif isinstance(node, ast.FunctionDef) and node.name in ("usa_to_eur", "eur_to_usa"):
            selected.append(node)
    mod = ast.Module(body=selected, type_ignores=[])
    exec(compile(mod, str(BUILD_PMCS), "exec"), ns)
    return tree, ns


def collect_eur_literals(tree: ast.AST):
    """Collect 0x02xxxxxx integer literals outside mapping definition tables."""
    skip_nodes = set()
    for node in tree.body:
        if isinstance(node, ast.Assign):
            names = {t.id for t in node.targets if isinstance(t, ast.Name)}
            if names & MAPPING_ASSIGN_NAMES:
                for child in ast.walk(node):
                    skip_nodes.add(id(child))
    lits = {}
    for node in ast.walk(tree):
        if id(node) in skip_nodes:
            continue
        if isinstance(node, ast.Constant) and isinstance(node.value, int):
            if 0x02000000 <= node.value <= 0x02800000:
                lits.setdefault(node.value, []).append(node.lineno)
    return lits


def check_reference_file(ns):
    if not PS_REF.is_dir():
        print("[skip] Paint Splash reference checkout not found; skipping file diff check.")
        return
    eur_txt = subprocess.check_output(
        ["git", "-C", str(PS_REF), "show", "HEAD:tools/recomp/release_cs_eur.txt"],
        text=True,
    )
    ref_codes = []
    ref_funcs = []
    for line in eur_txt.splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        parts = line.split()
        if parts[0] == "code":
            ref_codes.append((int(parts[1], 16), int(parts[2], 16), int(parts[3], 16)))
        elif parts[0] == "func":
            ref_funcs.append((int(parts[1], 16), int(parts[2], 16)))
    assert list(ns["_CS_EUR_CODE_RANGES"]) == ref_codes, "Code ranges mismatch release_cs_eur.txt"
    assert list(ns["_CS_EUR_FUNC_ENTRIES"]) == ref_funcs, "Func entries mismatch release_cs_eur.txt"
    print(f"[ok] Embedded tables match release_cs_eur.txt ({len(ref_codes)} ranges, {len(ref_funcs)} func entries).")


def main():
    src = BUILD_PMCS.read_text(encoding="utf-8")
    tree, ns = load_mapping_namespace(src)
    eur_to_usa = ns["eur_to_usa"]
    usa_to_eur = ns["usa_to_eur"]

    check_reference_file(ns)

    # 1. Verify all 21 corrected EUR -> USA entries.
    for eur_addr, expected_usa, label in EXPECTED_CORRECTIONS:
        actual_usa = eur_to_usa(eur_addr)
        assert actual_usa == expected_usa, f"{label}: EUR 0x{eur_addr:08X} -> USA 0x{actual_usa:08X} != 0x{expected_usa:08X}"
        roundtrip = usa_to_eur(actual_usa)
        assert roundtrip == eur_addr, f"{label}: USA 0x{actual_usa:08X} -> EUR 0x{roundtrip:08X} != 0x{eur_addr:08X}"
    print(f"[ok] All {len(EXPECTED_CORRECTIONS)} corrected EUR addresses match expected USA addresses.")

    # 2. Verify all 0x02xxxxxx EUR literals in tools/build_pmcs.py map cleanly & bijectively.
    lits = collect_eur_literals(tree)
    usa_to_eur_seen = {}
    errors = []
    for eur_addr, lines in sorted(lits.items()):
        try:
            usa_addr = eur_to_usa(eur_addr)
        except ValueError as exc:
            errors.append(f"EUR 0x{eur_addr:08X} (lines {lines}): {exc}")
            continue
        rt = usa_to_eur(usa_addr)
        if rt != eur_addr:
            errors.append(f"EUR 0x{eur_addr:08X} -> USA 0x{usa_addr:08X} -> EUR 0x{rt:08X} (roundtrip mismatch, lines {lines})")
        if usa_addr in usa_to_eur_seen and usa_to_eur_seen[usa_addr] != eur_addr:
            errors.append(f"Collision: USA 0x{usa_addr:08X} mapped from both EUR 0x{usa_to_eur_seen[usa_addr]:08X} and 0x{eur_addr:08X}")
        usa_to_eur_seen[usa_addr] = eur_addr
    if errors:
        for err in errors:
            print("[fail]", err, file=sys.stderr)
        sys.exit(1)
    print(f"[ok] All {len(lits)} unique 0x02xxxxxx literals in tools/build_pmcs.py map bijectively with 0 collisions.")

    # 3. Verify runtime/src/pmcs_addrs.h (11/11).
    addrs_h = PMCS_ADDRS.read_text(encoding="utf-8")
    usa_sec = addrs_h.split("#ifdef PMCS_CNFE01")[1].split("#else")[0]
    eur_sec = addrs_h.split("#else")[1].split("#endif")[0]
    usa_defs = dict(re.findall(r"#define\s+(\w+)\s+(?:0x|f_)([0-9A-Fa-f]{8})", usa_sec))
    eur_defs = dict(re.findall(r"#define\s+(\w+)\s+(?:0x|f_)([0-9A-Fa-f]{8})", eur_sec))
    assert usa_defs and set(usa_defs) == set(eur_defs), "pmcs_addrs.h USA/EUR macro set mismatch"
    for name in sorted(usa_defs):
        u = int(usa_defs[name], 16)
        e = int(eur_defs[name], 16)
        assert usa_to_eur(u) == e, f"pmcs_addrs.h {name}: USA 0x{u:08X} -> EUR 0x{usa_to_eur(u):08X} != 0x{e:08X}"
        assert eur_to_usa(e) == u, f"pmcs_addrs.h {name}: EUR 0x{e:08X} -> USA 0x{eur_to_usa(e):08X} != 0x{u:08X}"
    print(f"[ok] runtime/src/pmcs_addrs.h {len(usa_defs)}/{len(usa_defs)} entries exact.")

    # 4. Confirm special EUR paint accel branch exists in build_pmcs.py.
    assert "0219BCB4: ECCC682A" in src and "c->f[6].ps0 = v" in src, "Missing special EUR 0x0219BCB4 patch branch"
    print("[ok] Special EUR 0x0219BCB4 branch verified.")


if __name__ == "__main__":
    main()
