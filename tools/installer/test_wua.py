"""Unit tests for tools/installer/wua.py and .wua integration in pmcs_setup.py.

Run with:
  tools\\python\\python.exe tools/installer/test_wua.py
  python tools/installer/test_wua.py
"""
from collections import deque
import hashlib
import io
import json
from pathlib import Path
import shutil
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch

_HERE = str(Path(__file__).resolve().parent)
if _HERE not in sys.path:
    sys.path.insert(0, _HERE)

import pmcs_setup  # noqa: E402
import wua  # noqa: E402

try:
    from compression import zstd as _stdlib_zstd
    _ZSTD_COMPRESS = _stdlib_zstd.compress
except ImportError:
    _ZSTD_COMPRESS = None


def _pattern(length, seed):
    out = bytearray(length)
    x = (seed * 2654435761 + 1) & 0xFFFFFFFF
    for i in range(length):
        x ^= (x << 13) & 0xFFFFFFFF
        x ^= (x >> 17) & 0xFFFFFFFF
        x ^= (x << 5) & 0xFFFFFFFF
        out[i] = x & 0xFF
    return bytes(out)


def _mixed(length, seed):
    """Alternating pseudo-random and zero runs so some 64 KiB blocks compress and some stay raw."""
    buf = bytearray(_pattern(length, seed))
    for i in range(length):
        if (i // 40000) % 2:
            buf[i] = 0
    return bytes(buf)


class _ZWriter:
    """Minimal synthetic ZArchive (.wua) writer matching tools/wudextract/wua_test.cpp."""

    def __init__(self, compress=True):
        self.compress = compress and (_ZSTD_COMPRESS is not None)
        self.nodes = [{"name": "", "file": False, "offset": 0, "size": 0, "kids": [], "first": 0}]
        self.stream = bytearray()

    def _child(self, dir_idx, name, is_file):
        for k in self.nodes[dir_idx]["kids"]:
            if self.nodes[k]["name"] == name:
                return k
        idx = len(self.nodes)
        self.nodes.append({"name": name, "file": is_file, "offset": 0, "size": 0, "kids": [], "first": 0})
        self.nodes[dir_idx]["kids"].append(idx)
        return idx

    def add(self, path, data):
        d = 0
        parts = path.split("/")
        for part in parts[:-1]:
            d = self._child(d, part, False)
        f = self._child(d, parts[-1], True)
        self.nodes[f]["offset"] = len(self.stream)
        self.nodes[f]["size"] = len(data)
        self.stream.extend(data)

    def finish(self, *, magic=wua.MAGIC, version=wua.VERSION, override_size=None, corrupt_hash=False):
        data = bytearray(self.stream)
        if not data:
            data = bytearray(wua.BLOCK_SIZE)
        elif len(data) % wua.BLOCK_SIZE:
            data.extend(b"\x00" * (wua.BLOCK_SIZE - (len(data) % wua.BLOCK_SIZE)))

        out = bytearray()
        blocks = []
        for b in range(len(data) // wua.BLOCK_SIZE):
            raw = bytes(data[b * wua.BLOCK_SIZE:(b + 1) * wua.BLOCK_SIZE])
            if self.compress:
                comp = _ZSTD_COMPRESS(raw, level=3)
                if len(comp) < wua.BLOCK_SIZE:
                    blocks.append((len(out), len(comp)))
                    out.extend(comp)
                    continue
            blocks.append((len(out), wua.BLOCK_SIZE))
            out.extend(raw)

        sec = [(0, 0)] * 6
        sec[0] = (0, len(out))
        while len(out) % 8:
            out.append(0)

        rec_off = len(out)
        for r in range((len(blocks) + wua.BLOCKS_PER_RECORD - 1) // wua.BLOCKS_PER_RECORD):
            rec = bytearray(wua.RECORD_SIZE)
            struct.pack_into(">Q", rec, 0, blocks[r * wua.BLOCKS_PER_RECORD][0])
            for k in range(wua.BLOCKS_PER_RECORD):
                idx = r * wua.BLOCKS_PER_RECORD + k
                if idx < len(blocks):
                    struct.pack_into(">H", rec, 8 + 2 * k, blocks[idx][1] - 1)
                else:
                    # Point unused slots safely to an invalid trailing length (> data_size) only if needed,
                    # or leave 0 when within bounds; our reader also handles trailing slots gracefully.
                    struct.pack_into(">H", rec, 8 + 2 * k, 0)
            out.extend(rec)
        sec[1] = (rec_off, len(out) - rec_off)

        name_off = len(out)
        name_offsets = [0x7FFFFFFF] * len(self.nodes)
        for i in range(1, len(self.nodes)):
            name_offsets[i] = len(out) - name_off
            nb = self.nodes[i]["name"].encode("utf-8")
            if len(nb) >= 0x80:
                out.append((len(nb) & 0x7F) | 0x80)
                out.append(len(nb) >> 7)
            else:
                out.append(len(nb))
            out.extend(nb)
        sec[2] = (name_off, len(out) - name_off)

        order = []
        q = deque([0])
        next_child = 1
        while q:
            i = q.popleft()
            order.append(i)
            self.nodes[i]["kids"].sort(key=lambda idx: self.nodes[idx]["name"].lower())
            self.nodes[i]["first"] = next_child
            next_child += len(self.nodes[i]["kids"])
            for k in self.nodes[i]["kids"]:
                q.append(k)

        tree_off = len(out)
        for i in order:
            n = self.nodes[i]
            e = bytearray(16)
            struct.pack_into(">I", e, 0, (0x80000000 if n["file"] else 0) | name_offsets[i])
            if n["file"]:
                struct.pack_into(">III", e, 4, n["offset"] & 0xFFFFFFFF, n["size"] & 0xFFFFFFFF,
                                 ((n["size"] >> 32) << 16) | (n["offset"] >> 32))
            else:
                struct.pack_into(">II", e, 4, n["first"], len(n["kids"]))
            out.extend(e)
        sec[3] = (tree_off, len(out) - tree_off)
        sec[4] = (len(out), 0)
        sec[5] = (len(out), 0)

        ft = bytearray(wua.FOOTER_SIZE)
        for i, (off, sz) in enumerate(sec):
            struct.pack_into(">QQ", ft, i * 16, off, sz)
        total_size = override_size if override_size is not None else (len(out) + wua.FOOTER_SIZE)
        struct.pack_into(">QII", ft, 0x80, total_size, version, magic)
        out.extend(ft)

        hash_at = len(out) - wua.FOOTER_SIZE + 96
        digest = hashlib.sha256(out).digest()
        if corrupt_hash:
            digest = bytes([digest[0] ^ 0xFF]) + digest[1:]
        out[hash_at:hash_at + 32] = digest
        return bytes(out)


def _meta_xml(tid, ver=16):
    return f"<menu><title_id>{tid}</title_id><title_version>{ver}</title_version></menu>".encode("utf-8")


class WuaTests(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(self.enterContext(tempfile.TemporaryDirectory(prefix="wua-test-"))).resolve()

    def test_header_and_footer_validation(self):
        tiny = self.tmp / "tiny.wua"
        tiny.write_bytes(b"short")
        with self.assertRaisesRegex(ValueError, "too small"):
            wua.WuaArchive(tiny)

        w = _ZWriter()
        w.add("000500001f600a00_v16/code/main.rpx", b"rpx")
        w.add("000500001f600a00_v16/meta/meta.xml", _meta_xml("000500001F600A00"))
        w.add("000500001f600a00_v16/content/a", b"1")

        bad_magic = self.tmp / "bad_magic.wua"
        bad_magic.write_bytes(w.finish(magic=0xDEADBEEF))
        with self.assertRaisesRegex(ValueError, "Not a Cemu .wua"):
            wua.WuaArchive(bad_magic)

        bad_ver = self.tmp / "bad_ver.wua"
        bad_ver.write_bytes(w.finish(version=0x12345678))
        with self.assertRaisesRegex(ValueError, "unsupported ZArchive version"):
            wua.WuaArchive(bad_ver)

        trunc = self.tmp / "trunc.wua"
        data = w.finish()
        trunc.write_bytes(data[:-10])
        with self.assertRaisesRegex(ValueError, "incomplete|Not a Cemu"):
            wua.WuaArchive(trunc)

        mismatch_sz = self.tmp / "mismatch_sz.wua"
        mismatch_sz.write_bytes(w.finish(override_size=len(data) + 16))
        with self.assertRaisesRegex(ValueError, "incomplete or truncated"):
            wua.WuaArchive(mismatch_sz)

    def test_path_traversal_rejected(self):
        w = _ZWriter()
        w.add("000500001f600a00_v16/code/main.rpx", b"rpx")
        w.add("000500001f600a00_v16/content/../evil.bin", b"bad")
        p = self.tmp / "evil.wua"
        p.write_bytes(w.finish())
        with self.assertRaisesRegex(ValueError, "unsafe or invalid"):
            wua.WuaArchive(p)

    def test_extract_synthetic_color_splash_roundtrip(self):
        files = {
            "code/main.rpx": _pattern(100000, 1),
            "code/app.xml": _meta_xml("000500001F600A00", 16),
            "meta/meta.xml": _meta_xml("000500001F600A00", 16),
            "content/big.bin": _mixed(1200000, 4),  # > 16 blocks, mix of compressed & raw
            "content/empty.bin": b"",
            "content/a/b/deep.bin": _pattern(70000, 9),
        }
        w = _ZWriter(compress=True)
        for rel, content in files.items():
            w.add(f"000500001f600a00_v16/{rel}", content)
        # Include an unrelated title and a stray root file that must be ignored.
        w.add("0005000010143500_v0/code/cking.rpx", _pattern(500, 2))
        w.add("readme.txt", b"ignore me")

        arc_path = self.tmp / "color_splash.wua"
        arc_path.write_bytes(w.finish())

        arc = wua.WuaArchive(arc_path)
        self.assertEqual(arc.title_id, "000500001F600A00")
        self.assertEqual(arc.effective_version, 16)
        self.assertTrue(wua.is_wua_file(arc_path))

        out = self.tmp / "extracted"
        progress_events = []
        arc.extract(out, emit=progress_events.append)
        self.assertTrue(progress_events)
        self.assertEqual(progress_events[-1]["detail"], "100%")

        for rel, expected in files.items():
            actual = (out / rel).read_bytes()
            self.assertEqual(actual, expected, f"Mismatch in {rel}")
        self.assertFalse((out / "readme.txt").exists())

        digest = hashlib.sha256(files["code/main.rpx"]).hexdigest()
        _, tid = pmcs_setup.validate(out, digest)
        self.assertEqual(tid, "000500001F600A00")

    def test_update_overlay_prefers_v16_and_keeps_base_title_id(self):
        base_rpx = b"BASE_V0_RPX"
        upd_rpx = b"UPDATE_V16_RPX"
        w = _ZWriter(compress=False)
        w.add("000500001f600a00_v0/code/main.rpx", base_rpx)
        w.add("000500001f600a00_v0/meta/meta.xml", _meta_xml("000500001F600A00", 0))
        w.add("000500001f600a00_v0/content/base.bin", b"BASE")
        w.add("0005000e1f600a00_v16/code/main.rpx", upd_rpx)
        w.add("0005000e1f600a00_v16/meta/meta.xml", _meta_xml("0005000E1F600A00", 16))
        w.add("0005000e1f600a00_v16/content/patch.bin", b"PATCH")

        arc_path = self.tmp / "base_plus_update.wua"
        arc_path.write_bytes(w.finish())

        digest = hashlib.sha256(upd_rpx).hexdigest()
        path, tid, arc = pmcs_setup.validate_wua(arc_path, digest)
        self.assertEqual(path, arc_path)
        self.assertEqual(tid, "000500001F600A00")
        self.assertEqual(arc.effective_version, 16)
        self.assertEqual(arc.update_folder, "0005000e1f600a00_v16")
        self.assertEqual(arc.read_file_bytes("content/base.bin"), b"BASE")
        self.assertEqual(arc.read_file_bytes("content/patch.bin"), b"PATCH")

    def test_error_cases_corrupt_missing_title_v16_and_disk_space(self):
        # Missing Color Splash
        other = _ZWriter(compress=False)
        other.add("0005000010143500_v0/code/cking.rpx", b"wwhd")
        other_path = self.tmp / "other.wua"
        other_path.write_bytes(other.finish())
        with self.assertRaisesRegex(ValueError, "does not contain Paper Mario: Color Splash"):
            wua.WuaArchive(other_path)

        # Corrupt SHA-256
        bad = _ZWriter(compress=False)
        bad.add("000500001f600a00_v16/code/main.rpx", b"rpx")
        bad.add("000500001f600a00_v16/meta/meta.xml", _meta_xml("000500001F600A00", 16))
        bad.add("000500001f600a00_v16/content/x", b"data")
        bad_path = self.tmp / "corrupt_sha.wua"
        bad_path.write_bytes(bad.finish(corrupt_hash=True))
        arc = wua.WuaArchive(bad_path)
        with self.assertRaisesRegex(ValueError, "SHA-256 does not match"):
            arc.extract(self.tmp / "corrupt_out")

        # Missing v16 hint
        v0 = _ZWriter(compress=False)
        v0.add("000500001f600a00_v0/code/main.rpx", b"old_v0_rpx")
        v0.add("000500001f600a00_v0/meta/meta.xml", _meta_xml("000500001F600A00", 0))
        v0.add("000500001f600a00_v0/content/x", b"data")
        v0_path = self.tmp / "v0_only.wua"
        v0_path.write_bytes(v0.finish())
        with self.assertRaisesRegex(ValueError, "v16"):
            pmcs_setup.validate_wua(v0_path, "0" * 64)

        # Not enough disk space
        good_path = self.tmp / "good.wua"
        good_path.write_bytes(bad.finish(corrupt_hash=False))
        good_arc = wua.WuaArchive(good_path)
        with patch("wua.shutil.disk_usage") as usage:
            usage.return_value.free = 0
            with self.assertRaisesRegex(ValueError, "Not enough disk space"):
                good_arc.extract(self.tmp / "nospace")

    def test_wizard_probe_and_install_wua(self):
        rpx = _pattern(2048, 7)
        digest = hashlib.sha256(rpx).hexdigest()
        w = _ZWriter(compress=True)
        w.add("000500001f600a00_v16/code/main.rpx", rpx)
        w.add("000500001f600a00_v16/meta/meta.xml", _meta_xml("000500001F600A00", 16))
        w.add("000500001f600a00_v16/content/data.bin", _mixed(100000, 12))
        arc_path = self.tmp / "pmcs.wua"
        arc_path.write_bytes(w.finish())

        pkg = self.tmp / "pkg"
        (pkg / "sdk/pmcs/bin").mkdir(parents=True)
        (pkg / "sdk/manifest.json").write_text(json.dumps({"version": "test"}))
        (pkg / "sdk/pmcs/rpx.sha256").write_text(digest)
        (pkg / "sdk/pmcs" / pmcs_setup.EXE).write_bytes(b"exe")
        data = self.tmp / "data"

        events = []
        reqs = "\n".join([
            json.dumps({"cmd": "probe", "id": 1, "path": str(arc_path)}),
            json.dumps({"cmd": "install", "id": 2, "source": "archive", "path": str(arc_path)}),
            json.dumps({"cmd": "quit"}),
        ]) + "\n"
        with patch("sys.stdin", io.StringIO(reqs)):
            self.assertEqual(pmcs_setup.wizard(pkg, data, events.append), 0)

        replies = [e for e in events if e.get("event") == "reply"]
        self.assertEqual([r["ok"] for r in replies], [True, True], replies)
        self.assertEqual(replies[0]["kind"], "archive")
        self.assertIn("v16", replies[0]["message"])
        self.assertEqual((data / "game/code/main.rpx").read_bytes(), rpx)
        self.assertFalse(list(data.glob("build-*")))

        # Failed extraction leaves existing install untouched and cleans up temp dir.
        bad_arc = self.tmp / "bad.wua"
        bad_arc.write_bytes(w.finish(corrupt_hash=True))
        before = (data / "install.json").read_bytes()
        with self.assertRaisesRegex(ValueError, "SHA-256"):
            pmcs_setup.install(None, data, bad_arc, "000500001F600A00", "test", digest=digest)
        self.assertEqual((data / "install.json").read_bytes(), before)
        self.assertFalse(list(data.glob("build-*")))


if __name__ == "__main__":
    unittest.main()
