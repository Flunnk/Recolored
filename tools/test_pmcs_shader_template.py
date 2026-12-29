"""Unit tests for tools/pmcs_shader_template.py."""
import contextlib
import io
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

HERE = Path(__file__).resolve().parent
if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))
if str(HERE / "release") not in sys.path:
    sys.path.insert(0, str(HERE / "release"))

import guard  # noqa: E402
import pmcs_shader_template as cli  # noqa: E402
import shaderprep as prep  # noqa: E402
import shaderprep_format as fmt  # noqa: E402


def _vulkan_pipeline(vs_hash=1, ps_hash=2):
    state = {k: [0] * n for k, n in fmt.VK_GROUPS.items()}
    state["viewport"] = [0, 1, 1]
    state["raster"][10] = 0x3F800000
    state["multisample"][1] = 1
    return {
        "backend": "vulkan",
        "shader_hashes": [vs_hash, ps_hash, 0],
        "key_words": [0] * 46,
        "dynamic_uniforms": 0,
        "descriptors": [[], []],
        "rendering": [0, 0, 0],
        "formats": [],
        "bindings": [],
        "attributes": [],
        "state": state,
        "attachments": [],
        "dynamics": [0, 1, 4, 8],
    }


class PmcsShaderTemplateTests(unittest.TestCase):
    def _make_pmcs_game(self, root):
        for rel in fmt.PMCS_SEAL_KEY_FILES:
            p = Path(root) / "content" / Path(*rel.split("/"))
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_bytes(b"synthetic pmcs key " + rel.encode())
        return root

    def test_merge_deduplicates_raw_recording_and_template(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            ps_code = b"SYNTH_PS_CODE_" * 4
            rec_path = root / "session.bin"
            with rec_path.open("wb") as f:
                prep.write_record(f, prep.REC_SHADER, prep.shader_record(0, ps_code, b"", [(0xA214, 6), (0xC000, 0x1234)]))

            base_tpl = root / "base.bin"
            prep.write_template({
                "version": 3,
                "states": [{
                    "hash": prep.prog_hash(ps_code),
                    "vertex": 0,
                    "fetch": None,
                    "registers": [[0xA214, 6]],
                }],
                "pipelines": [_vulkan_pipeline(10, 20)],
            }, str(base_tpl), guarded=True)

            out_tpl = root / "merged.bin"
            buf = io.StringIO()
            with contextlib.redirect_stdout(buf):
                rc = cli.main(["merge", str(out_tpl), str(base_tpl), str(rec_path)])
            self.assertEqual(rc, 0)
            doc = fmt.decode(out_tpl.read_bytes())
            self.assertEqual(len(doc["states"]), 1)  # deduplicated + ALU bank stripped
            self.assertEqual(len(doc["pipelines"]), 1)
            problems = []
            guard.check_entry("tools/shadercache/template.bin", out_tpl.read_bytes(), problems)
            self.assertEqual(problems, [])

    def test_seal_prints_valid_key_and_passes_guard(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            game = self._make_pmcs_game(root / "game")
            plain = root / "plain.bin"
            sealed = root / "template.bin"
            prep.write_template({
                "version": 3,
                "states": [],
                "pipelines": [_vulkan_pipeline(1, 2)],
            }, str(plain), guarded=True)

            buf = io.StringIO()
            with patch.object(prep, "game_shaders", return_value={}), contextlib.redirect_stdout(buf):
                rc = cli.main(["seal", str(plain), "--out", str(sealed), "--game", str(game)])
            self.assertEqual(rc, 0)
            key_line = next(line for line in buf.getvalue().splitlines() if line.startswith("WWHD_TEMPLATE_KEY="))
            hex_key = key_line.split("=", 1)[1].strip()
            self.assertEqual(len(hex_key), 64)
            with patch.dict(os.environ, {"WWHD_TEMPLATE_KEY": hex_key}):
                problems = []
                guard.check_entry("tools/shadercache/template.bin", sealed.read_bytes(), problems)
                self.assertEqual(problems, [])
            # Round-trip open with game key
            opened = fmt.open_sealed(sealed.read_bytes(), fmt.game_key(str(game)))
            self.assertEqual(opened, plain.read_bytes())

    def test_update_accumulates_deduplicates_and_passes_guard(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            game = self._make_pmcs_game(root / "game")
            target = root / "tools/shadercache/template.bin"
            sub1 = root / "sub1.bin"
            sub2 = root / "sub2.bin"
            ps_code = b"UPD_PS_CODE_" * 4
            prep.write_template({
                "version": 3,
                "states": [{
                    "hash": prep.prog_hash(ps_code),
                    "vertex": 0,
                    "fetch": None,
                    "registers": [[0xA214, 6]],
                }],
                "pipelines": [_vulkan_pipeline(1, 2)],
            }, str(sub1), guarded=True)
            prep.write_template({
                "version": 3,
                "states": [{
                    "hash": prep.prog_hash(ps_code),
                    "vertex": 0,
                    "fetch": None,
                    "registers": [[0xA214, 6]],
                }],
                "pipelines": [_vulkan_pipeline(1, 2), _vulkan_pipeline(3, 4)],
            }, str(sub2), guarded=True)
            with patch.object(prep, "game_shaders", return_value={}), contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(cli.main(["update", str(sub1), "--out", str(target), "--game", str(game)]), 0)
                self.assertEqual(cli.main(["update", str(sub2), "--out", str(target), "--game", str(game)]), 0)
            doc = fmt.decode(target.read_bytes())
            self.assertEqual(len(doc["states"]), 1)
            self.assertEqual(len(doc["pipelines"]), 2)
            problems = []
            guard.check_entry("tools/shadercache/template.bin", target.read_bytes(), problems)
            self.assertEqual(problems, [])


if __name__ == "__main__":
    unittest.main()
