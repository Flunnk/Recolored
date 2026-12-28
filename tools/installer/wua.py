"""Cemu Wii U archive (.wua / ZArchive) reader and extractor for Recolored.

Ported from SomeComputerGuy/paintsplash runtime/src/disc/wua.cpp and
Recolored tools/wudextract/zarchive.cpp (MPL-2.0).

This Source Code Form is subject to the terms of the Mozilla Public
License, v. 2.0. If a copy of the MPL was not distributed with this
file, You can obtain one at https://mozilla.org/MPL/2.0/.
"""
from collections import deque
from dataclasses import dataclass
import hashlib
import os
from pathlib import Path
import re
import shutil
import struct

BLOCK_SIZE = 0x10000  # 64 KiB uncompressed block
BLOCKS_PER_RECORD = 16
RECORD_SIZE = 8 + 2 * BLOCKS_PER_RECORD  # 40 bytes
FOOTER_SIZE = 0x90  # 144 bytes
MAGIC = 0x169F52D6
VERSION = 0x61BF3A01
MAX_META_SECTION = 64 << 20
MAX_TREE_DEPTH = 32
GAME_DIRS = ("code", "content", "meta")
COLOR_SPLASH_TITLE_IDS = (
    "000500001F600B00",  # EUR (CNFP01)
    "000500001F600A00",  # USA (CNFE01)
    "00050000101F6000",  # EUR alt
    "00050000101F5F00",  # USA alt
)
_TITLE_DIR_RE = re.compile(r"^([0-9a-fA-F]{16})(?:_v([0-9]+))?$")


def _load_zstd():
    """Return a decompress(data) callable using stdlib compression.zstd (Py 3.14+) or optional fallback."""
    try:
        from compression import zstd as _stdlib_zstd
        return _stdlib_zstd.decompress
    except ImportError:
        pass
    try:
        import zstandard as _zstandard
        dctx = _zstandard.ZstdDecompressor()
        return lambda data: dctx.decompress(data, max_output_size=BLOCK_SIZE)
    except ImportError:
        pass
    try:
        import pyzstd as _pyzstd
        return _pyzstd.decompress
    except ImportError:
        return None


_ZSTD_DECOMPRESS = _load_zstd()


def has_zstd():
    return _ZSTD_DECOMPRESS is not None


def _require_zstd():
    if _ZSTD_DECOMPRESS is None:
        raise ValueError(
            "Zstd decompression is unavailable in this Python runtime. "
            "Use the bundled Python (tools/python/python.exe, Python 3.14+ with compression.zstd)."
        )
    return _ZSTD_DECOMPRESS


def _decode_name(raw):
    try:
        return raw.decode("utf-8")
    except UnicodeDecodeError:
        return raw.decode("latin-1")


@dataclass(frozen=True)
class ArchiveFile:
    path: str
    offset: int
    size: int


@dataclass(frozen=True)
class _Node:
    is_file: bool
    name: str
    a: int  # file: offset, dir: first child
    b: int  # file: size, dir: child count


def is_wua_file(path):
    """Return True if path is a regular file with .wua extension or a valid ZArchive footer."""
    p = Path(path)
    if not p.is_file():
        return False
    if p.suffix.lower() == ".wua":
        return True
    try:
        size = p.stat().st_size
        if size < FOOTER_SIZE:
            return False
        with p.open("rb") as f:
            f.seek(size - 8)
            tail = f.read(8)
        if len(tail) != 8:
            return False
        ver, magic = struct.unpack(">II", tail)
        return ver == VERSION and magic == MAGIC
    except OSError:
        return False


class WuaArchive:
    """Reader and streaming extractor for Cemu .wua (ZArchive) files containing Color Splash."""

    def __init__(self, path, title_ids=COLOR_SPLASH_TITLE_IDS):
        self.path = Path(path).resolve()
        self._allowed_ids = {tid.upper() for tid in title_ids}
        self.file_size = 0
        self.expected_sha256 = b""
        self.data_offset = 0
        self.data_size = 0
        self._block_offsets = []
        self._block_lengths = []
        self.title_id = ""
        self.title_folder = ""
        self.title_version = 0
        self.update_folder = ""
        self.update_version = -1
        self.files = []
        self.found_titles = []
        self._open()

    def _read_exact(self, f, offset, length):
        if offset < 0 or length < 0 or offset > self.file_size or length > self.file_size - offset:
            raise ValueError("The .wua archive is damaged (read beyond end of file).")
        f.seek(offset)
        data = f.read(length)
        if len(data) != length:
            raise ValueError("The .wua archive is truncated or unreadable.")
        return data

    def _open(self):
        try:
            self.file_size = self.path.stat().st_size
        except OSError as exc:
            raise ValueError(f"Cannot open .wua archive: {exc}") from exc
        if self.file_size < FOOTER_SIZE:
            raise ValueError("Not a valid Cemu .wua archive (file is too small).")

        with self.path.open("rb") as f:
            footer = self._read_exact(f, self.file_size - FOOTER_SIZE, FOOTER_SIZE)
            recorded_size, version, magic = struct.unpack_from(">QII", footer, 0x80)
            if magic != MAGIC or version != VERSION:
                raise ValueError("Not a Cemu .wua archive (or unsupported ZArchive version).")
            if recorded_size != self.file_size:
                raise ValueError(
                    "The .wua archive is incomplete or truncated "
                    "(file size does not match the archive footer)."
                )
            self.expected_sha256 = footer[96:128]
            sections = []
            for i in range(6):
                off, sz = struct.unpack_from(">QQ", footer, i * 16)
                if off > self.file_size or sz > self.file_size - off:
                    raise ValueError("The .wua archive is damaged (section out of range).")
                sections.append((off, sz))

            (data_off, data_sz), (rec_off, rec_sz), (name_off, name_sz), (tree_off, tree_sz) = sections[:4]
            self.data_offset = data_off
            self.data_size = data_sz
            if rec_sz % RECORD_SIZE != 0 or rec_sz > MAX_META_SECTION:
                raise ValueError("The .wua archive is damaged (invalid offset records).")
            if name_sz > MAX_META_SECTION:
                raise ValueError("The .wua archive is damaged (invalid name table size).")
            if tree_sz == 0 or tree_sz % 16 != 0 or tree_sz > MAX_META_SECTION:
                raise ValueError("The .wua archive is damaged (invalid file tree size).")

            rec_raw = self._read_exact(f, rec_off, rec_sz)
            names_raw = self._read_exact(f, name_off, name_sz)
            tree_raw = self._read_exact(f, tree_off, tree_sz)

        # Decode offset records (16 blocks per 40-byte record)
        rec_count = len(rec_raw) // RECORD_SIZE
        block_offsets = []
        block_lengths = []
        for r in range(rec_count):
            base_pos = r * RECORD_SIZE
            cur_off = struct.unpack_from(">Q", rec_raw, base_pos)[0]
            for j in range(BLOCKS_PER_RECORD):
                stored = struct.unpack_from(">H", rec_raw, base_pos + 8 + 2 * j)[0] + 1
                if cur_off > data_sz or stored > data_sz - cur_off:
                    # Trailing unused slots in the last record may exceed data_sz; stop cleanly when encountered.
                    if r == rec_count - 1 and j > 0:
                        break
                    raise ValueError("The .wua archive is damaged (block offset out of range).")
                block_offsets.append(cur_off)
                block_lengths.append(stored)
                cur_off += stored
        self._block_offsets = block_offsets
        self._block_lengths = block_lengths

        def name_at(off):
            if off == 0x7FFFFFFF:
                return ""
            if off >= len(names_raw):
                raise ValueError("The .wua archive's file names are damaged.")
            first = names_raw[off]
            off += 1
            if first & 0x80:
                if off >= len(names_raw):
                    raise ValueError("The .wua archive's file names are damaged.")
                length = (first & 0x7F) | (names_raw[off] << 7)
                off += 1
            else:
                length = first
            if length > len(names_raw) - off:
                raise ValueError("The .wua archive's file names are damaged.")
            name = _decode_name(names_raw[off:off + length])
            if not name or name in (".", "..") or "/" in name or "\\" in name or "\x00" in name:
                raise ValueError("The .wua archive contains an unsafe or invalid file name.")
            return name

        uncompressed_cap = rec_count * BLOCKS_PER_RECORD * BLOCK_SIZE
        node_count = len(tree_raw) // 16
        nodes = []
        for i in range(node_count):
            w0, w1, w2, w3 = struct.unpack_from(">IIII", tree_raw, i * 16)
            is_file = bool(w0 & 0x80000000)
            name_off_val = w0 & 0x7FFFFFFF
            if i == 0:
                if is_file:
                    raise ValueError("The .wua archive is damaged (root entry is not a folder).")
                name = ""
            else:
                name = name_at(name_off_val)
            if is_file:
                f_off = w1 | ((w3 & 0xFFFF) << 32)
                f_sz = w2 | (((w3 >> 16) & 0xFFFF) << 32)
                if f_off > uncompressed_cap or f_sz > uncompressed_cap - f_off:
                    raise ValueError("The .wua archive is damaged (file extent out of range).")
                nodes.append(_Node(True, name, f_off, f_sz))
            else:
                if w2 and (w1 <= i or w1 > node_count or w2 > node_count - w1):
                    raise ValueError("The .wua archive is damaged (folder child range invalid).")
                nodes.append(_Node(False, name, w1, w2))

        self._select_title(nodes)

    def _collect(self, nodes, dir_idx):
        out = {}
        stack = deque([(dir_idx, "", 0)])
        while stack:
            idx, prefix, depth = stack.popleft()
            if depth > MAX_TREE_DEPTH:
                raise ValueError("The .wua archive is damaged (folder nesting too deep).")
            node = nodes[idx]
            for child_idx in range(node.a, node.a + node.b):
                child = nodes[child_idx]
                rel = f"{prefix}{child.name}" if not prefix else f"{prefix}/{child.name}"
                if child.is_file:
                    top = rel.split("/", 1)[0].lower()
                    if top in GAME_DIRS:
                        out[rel] = ArchiveFile(rel, child.a, child.b)
                else:
                    stack.append((child_idx, rel, depth + 1))
        return out

    def _select_title(self, nodes):
        root = nodes[0]
        base_candidates = []
        update_candidates = []
        found = []
        for child_idx in range(root.a, root.a + root.b):
            t = nodes[child_idx]
            if t.is_file:
                continue
            m = _TITLE_DIR_RE.match(t.name)
            if not m:
                continue
            tid = m.group(1).upper()
            ver = int(m.group(2)) if m.group(2) is not None else 0
            found.append(t.name)
            if tid in self._allowed_ids:
                files = self._collect(nodes, child_idx)
                if "code/main.rpx" in files:
                    base_candidates.append((ver, tid, t.name, files))
            elif tid.startswith("0005000E"):
                files = self._collect(nodes, child_idx)
                if files:
                    update_candidates.append((ver, tid, t.name, files))

        self.found_titles = found
        if not base_candidates:
            if found:
                listed = ", ".join(found[:6])
                if len(found) > 6:
                    listed += ", ..."
                raise ValueError(
                    "This .wua archive does not contain Paper Mario: Color Splash "
                    f"(USA CNFE01 or EUR CNFP01). Found: {listed}."
                )
            raise ValueError("This .wua archive contains no Wii U game titles.")

        # Prefer highest base title version.
        base_candidates.sort(key=lambda item: item[0], reverse=True)
        base_ver, base_tid, base_name, merged = base_candidates[0]
        self.title_id = base_tid
        self.title_folder = base_name
        self.title_version = base_ver

        # Overlay matching update title (0005000E<low8>_v<ver>) if present and newer/equal.
        low8 = base_tid[8:]
        matching_updates = [
            item for item in update_candidates
            if item[1][8:] == low8 and item[0] >= base_ver
        ]
        if matching_updates:
            matching_updates.sort(key=lambda item: item[0], reverse=True)
            upd_ver, _upd_tid, upd_name, upd_files = matching_updates[0]
            self.update_folder = upd_name
            self.update_version = upd_ver
            for rel, entry in upd_files.items():
                # Keep base meta/meta.xml and code/app.xml so title_id validation checks the base title ID.
                if rel.lower() in ("meta/meta.xml", "code/app.xml") and rel in merged:
                    continue
                merged[rel] = entry

        # Sort files by stream offset for sequential disk reads during extraction.
        self.files = sorted(merged.values(), key=lambda f: f.offset)

    @property
    def uncompressed_bytes(self):
        return sum(f.size for f in self.files)

    @property
    def effective_version(self):
        return max(self.title_version, self.update_version)

    def _decompress_block(self, f, block_idx):
        if block_idx < 0 or block_idx >= len(self._block_offsets):
            raise ValueError("The .wua archive is damaged (missing data block).")
        rel_off = self._block_offsets[block_idx]
        stored_len = self._block_lengths[block_idx]
        raw = self._read_exact(f, self.data_offset + rel_off, stored_len)
        if stored_len == BLOCK_SIZE:
            return raw
        if stored_len > BLOCK_SIZE:
            raise ValueError("The .wua archive is damaged (block size exceeds 64 KiB).")
        decompress = _require_zstd()
        try:
            out = decompress(raw)
        except Exception as exc:
            raise ValueError("The .wua archive is damaged (Zstd decompression failed).") from exc
        if len(out) > BLOCK_SIZE:
            raise ValueError("The .wua archive is damaged (decompressed block exceeds 64 KiB).")
        return out

    def has_file(self, rel_path):
        target = rel_path.replace("\\", "/").lower()
        return any(entry.path.lower() == target for entry in self.files)

    def read_file_bytes(self, rel_path, max_bytes=64 << 20):
        target = rel_path.replace("\\", "/").lower()
        entry = next((e for e in self.files if e.path.lower() == target), None)
        if entry is None:
            return None
        if entry.size > max_bytes:
            raise ValueError(f"File inside .wua is unexpectedly large: {entry.path}")
        if entry.size == 0:
            return b""
        buf = bytearray()
        with self.path.open("rb") as f:
            pos = entry.offset
            end = entry.offset + entry.size
            while pos < end:
                blk_idx = pos // BLOCK_SIZE
                blk = self._decompress_block(f, blk_idx)
                within = pos % BLOCK_SIZE
                take = min(BLOCK_SIZE - within, end - pos)
                if within + take > len(blk):
                    raise ValueError("The .wua archive is damaged (truncated data block).")
                buf.extend(blk[within:within + take])
                pos += take
        return bytes(buf)

    def verify_sha256(self, emit=None, progress_offset=0, progress_total=0):
        """Verify full-archive SHA-256 (with footer hash field zeroed)."""
        hash_start = self.file_size - FOOTER_SIZE + 96
        hash_end = hash_start + 32
        sha = hashlib.sha256()
        pos = 0
        last_pct = -1
        total_for_emit = progress_total or self.file_size
        with self.path.open("rb") as f:
            while pos < self.file_size:
                chunk = f.read(min(4 << 20, self.file_size - pos))
                if not chunk:
                    raise ValueError("The .wua archive is truncated or unreadable.")
                end = pos + len(chunk)
                if end > hash_start and pos < hash_end:
                    m = bytearray(chunk)
                    lo = max(0, hash_start - pos)
                    hi = min(len(chunk), hash_end - pos)
                    m[lo:hi] = b"\x00" * (hi - lo)
                    sha.update(m)
                else:
                    sha.update(chunk)
                pos = end
                if emit and total_for_emit > 0:
                    done = progress_offset + pos
                    pct = done * 100 // total_for_emit
                    if pct != last_pct:
                        emit(dict(event="progress", done=done, total=total_for_emit, detail=f"{pct}%"))
                        last_pct = pct
        if sha.digest() != self.expected_sha256:
            raise ValueError(
                "The .wua archive is damaged: its SHA-256 does not match "
                "(incomplete download or copy, or a disk error)."
            )

    def extract(self, out_dir, emit=None, verify=True):
        """Extract selected Color Splash files into out_dir, checking disk space and SHA-256."""
        out_root = Path(out_dir).resolve()
        need = self.uncompressed_bytes
        out_root.parent.mkdir(parents=True, exist_ok=True)
        free = shutil.disk_usage(out_root.parent).free
        if free < need:
            raise ValueError(
                f"Not enough disk space to extract the .wua archive. "
                f"Free at least {need / 2**30:.2f} GiB on the installation drive and try again."
            )

        out_root.mkdir(parents=True, exist_ok=True)
        # Ensure decompression support exists before doing any heavy I/O.
        if any(length < BLOCK_SIZE for length in self._block_lengths):
            _require_zstd()

        total_work = need + (self.file_size if verify else 0)
        if verify:
            self.verify_sha256(emit=emit, progress_offset=0, progress_total=total_work)

        # Group files by the block range they touch so each 64 KiB block is decompressed once.
        needed_blocks = set()
        for entry in self.files:
            if entry.size == 0:
                continue
            first_blk = entry.offset // BLOCK_SIZE
            last_blk = (entry.offset + entry.size - 1) // BLOCK_SIZE
            for b in range(first_blk, last_blk + 1):
                needed_blocks.add(b)

        sorted_blocks = sorted(needed_blocks)
        done = self.file_size if verify else 0
        last_pct = -1
        # Map each file to an open handle only while its blocks are being streamed.
        open_handles = {}
        file_idx = 0
        try:
            # Create zero-byte files and parent dirs up front.
            for entry in self.files:
                dst = out_root / entry.path
                if out_root not in dst.resolve().parents:
                    raise ValueError(f"Unsafe path in .wua archive: {entry.path}")
                dst.parent.mkdir(parents=True, exist_ok=True)
                if entry.size == 0:
                    dst.write_bytes(b"")

            non_empty = [e for e in self.files if e.size > 0]
            with self.path.open("rb") as f:
                for blk_idx in sorted_blocks:
                    lo = blk_idx * BLOCK_SIZE
                    hi = lo + BLOCK_SIZE
                    while file_idx < len(non_empty) and non_empty[file_idx].offset < hi:
                        entry = non_empty[file_idx]
                        file_idx += 1
                        dst = out_root / entry.path
                        open_handles[entry.path] = (entry, dst.open("wb"))
                    if not open_handles:
                        continue
                    blk = self._decompress_block(f, blk_idx)
                    finished = []
                    for key, (entry, fh) in open_handles.items():
                        seg_start = max(lo, entry.offset)
                        seg_end = min(hi, entry.offset + entry.size)
                        if seg_start >= seg_end:
                            continue
                        b_start = seg_start - lo
                        b_end = seg_end - lo
                        if b_end > len(blk):
                            raise ValueError("The .wua archive is damaged (truncated data block).")
                        fh.write(blk[b_start:b_end])
                        done += seg_end - seg_start
                        if seg_end >= entry.offset + entry.size:
                            finished.append(key)
                    for key in finished:
                        _, fh = open_handles.pop(key)
                        fh.close()
                    if emit and total_work > 0:
                        pct = done * 100 // total_work
                        if pct != last_pct:
                            emit(dict(event="progress", done=done, total=total_work, detail=f"{pct}%"))
                            last_pct = pct

            if open_handles:
                raise ValueError("The .wua archive is damaged (incomplete file data).")
        except OSError as exc:
            raise ValueError(f"Failed while extracting .wua archive (disk full?): {exc}") from exc
        finally:
            for _, fh in open_handles.values():
                try:
                    fh.close()
                except OSError:
                    pass
