---
trigger: model_decision
description: Strict invariants and guardrails when editing tools/build_pmcs.py, runtime/src/pmcs_*.{h,cpp}, or fixing Native FPS bugs in Recolored.
---

# Recolored Guest & Native FPS Patching Guardrails

When modifying guest patches (`tools/build_pmcs.py`) or Native FPS runtime hooks (`runtime/src/pmcs_*.h`, `runtime/src/pmcs_*.cpp`):

- **Never modify protected comparison binaries or saves:** Never overwrite, rename, or delete `data-pmcs/bin/recolored-ruedas.exe`, `data-pmcs/bin/recolored-shyguy.exe`, or anything inside `data-pmcs/save/`.
- **Preserve 30 FPS bit-identically:** Every Native FPS hook must cleanly bypass when `!pmcs::native_mode()` (and when `pmcs::effective_guest_fps() == 30` or `pmcs_delta30() >= 0.999f`) so Legacy/Native 30 FPS matches the original Wii U behavior.
- **Keep real Native FPS:** Do not throttle a scene or sequence down to 30 FPS (e.g., via `wheelSequence30`) as a workaround when true 60/120/240 FPS synchronization is possible, unless the user explicitly asks for it.
- **Author all guest patch sites with EUR (`CNFP01`) addresses wrapped in `H(0x02xxxxxx)`:** Never hardcode USA (`CNFE01`) addresses in `tools/build_pmcs.py` (note: `build/gen/code_*.c` is USA; convert using `_CS_EUR_CODE_RANGES`, e.g., `+0xDC` for `0x022D9D2C..0x0274F810`, `+0x8C` for `0x021A7704..0x022D9AF4`, `+0x00` for `0x02000020..0x0215D1F0`). Always verify with `python tools/test_pmcs_addrs.py`.
- **Support both localized and plain-site registers, idempotently:** Cached `build/gen/code_*.c` files use localized registers (`r3`, `f1_0`), whereas fresh recompilation / `--preserve-registers` uses `c->r[3]`, `c->f[1].ps0`. Prefer `field_op` / `card_call`, or explicitly handle both register forms with a done-tag so repeated `python tools/build_pmcs.py --runtime-only` runs stay idempotent.
- **Never `import build_pmcs` in ad-hoc Python scripts:** `tools/build_pmcs.py` executes top-level build logic on import. Read its tables as text or run `python tools/test_pmcs_addrs.py` instead.
