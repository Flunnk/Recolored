#include "pmcs_save_transfer.h"

#include "mods/mod_archive.h"
#include "mods/save_backup.h"
#include "mods/save_folder.h"
#include "platform/host.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <set>
#include <system_error>
#include <vector>

namespace pmcs::save_transfer {
namespace {
namespace fs = std::filesystem;

constexpr uint64_t kMaxSaveFileBytes = 16ull * 1024 * 1024;
constexpr size_t kMaxSearchDepth = 8;

fs::path path_from_utf8(const std::string& s) {
    if (s.empty()) return {};
    return fs::path(std::u8string(s.begin(), s.end()));
}

std::string utf8_from_path(const fs::path& p) {
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

std::string lower_ascii(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    }
    return s;
}

bool ends_with_ci(const std::string& s, const std::string& suffix) {
    if (s.size() < suffix.size()) return false;
    const std::string tail = lower_ascii(s.substr(s.size() - suffix.size()));
    return tail == lower_ascii(suffix);
}

std::string date_stamp() {
    std::time_t tt = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &tt);
#else
    localtime_r(&tt, &tm);
#endif
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y-%m-%d", &tm);
    return buf;
}

std::pair<uint16_t, uint16_t> dos_datetime(std::time_t tt) {
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &tt);
#else
    localtime_r(&tt, &tm);
#endif
    const int year = std::clamp(tm.tm_year + 1900, 1980, 2107);
    const uint16_t time = uint16_t(((tm.tm_hour & 0x1F) << 11) | ((tm.tm_min & 0x3F) << 5) | ((tm.tm_sec / 2) & 0x1F));
    const uint16_t date = uint16_t((((year - 1980) & 0x7F) << 9) | (((tm.tm_mon + 1) & 0x0F) << 5) | (tm.tm_mday & 0x1F));
    return {time, date};
}

uint32_t crc32_ieee(const uint8_t* data, size_t n) {
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; ++i) {
        c ^= data[i];
        for (int b = 0; b < 8; ++b)
            c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

void put_u16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(uint8_t(v & 0xFF));
    out.push_back(uint8_t((v >> 8) & 0xFF));
}

void put_u32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(uint8_t(v & 0xFF));
    out.push_back(uint8_t((v >> 8) & 0xFF));
    out.push_back(uint8_t((v >> 16) & 0xFF));
    out.push_back(uint8_t((v >> 24) & 0xFF));
}

struct TempDir {
    fs::path path;
    explicit TempDir(const char* prefix) {
        static std::atomic<uint64_t> seq{0};
        std::error_code ec;
        const auto base = fs::temp_directory_path(ec);
        const auto root = ec ? fs::current_path() : base;
        const auto nowTicks = std::chrono::steady_clock::now().time_since_epoch().count();
        for (int i = 0; i < 64; ++i) {
            const fs::path cand = root / (std::string(prefix) + "-" + std::to_string(nowTicks) + "-" +
                                          std::to_string(seq.fetch_add(1)));
            if (!fs::exists(cand, ec)) {
                fs::create_directories(cand, ec);
                if (!ec) { path = cand; return; }
            }
        }
    }
    ~TempDir() {
        if (!path.empty()) {
            std::error_code ec;
            fs::remove_all(path, ec);
        }
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
};

struct SaveFileEntry {
    std::string name;  // filename inside user/
    fs::path path;
    uint64_t size = 0;
};

std::vector<SaveFileEntry> collect_save_files(const fs::path& userDir, std::string& error) {
    std::vector<SaveFileEntry> out;
    std::error_code ec;
    if (!fs::is_directory(userDir, ec)) return out;
    for (const auto& entry : fs::directory_iterator(userDir, ec)) {
        if (entry.is_symlink(ec) || !entry.is_regular_file(ec)) continue;
        const std::string name = utf8_from_path(entry.path().filename());
        if (!save_folder::game_file(name)) continue;
        const uint64_t sz = entry.file_size(ec);
        if (ec) { error = "Could not read size of " + name + ": " + ec.message(); return {}; }
        out.push_back({name, entry.path(), sz});
    }
    std::sort(out.begin(), out.end(), [](const SaveFileEntry& a, const SaveFileEntry& b) {
        return lower_ascii(a.name) < lower_ascii(b.name);
    });
    return out;
}

bool read_file_bytes(const fs::path& p, std::vector<uint8_t>& out, uint64_t maxBytes, std::string& error) {
    std::error_code ec;
    const uint64_t sz = fs::file_size(p, ec);
    if (ec) { error = "Could not inspect " + utf8_from_path(p) + ": " + ec.message(); return false; }
    if (sz > maxBytes) { error = utf8_from_path(p.filename()) + " is unexpectedly large."; return false; }
    std::ifstream in(p, std::ios::binary);
    if (!in) { error = "Could not open " + utf8_from_path(p) + "."; return false; }
    out.resize(size_t(sz));
    if (sz > 0) in.read(reinterpret_cast<char*>(out.data()), std::streamsize(sz));
    if (!in && sz > 0) { error = "Could not read " + utf8_from_path(p) + "."; return false; }
    return true;
}

bool write_file_atomic(const fs::path& dst, const uint8_t* data, size_t n, std::string& error) {
    std::error_code ec;
    if (!dst.parent_path().empty()) {
        fs::create_directories(dst.parent_path(), ec);
        if (ec) { error = "Could not create folder: " + ec.message(); return false; }
    }
    const fs::path tmp = path_from_utf8(utf8_from_path(dst) + ".pmcs-tmp");
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) { error = "Could not write " + utf8_from_path(dst) + "."; return false; }
        if (n > 0) out.write(reinterpret_cast<const char*>(data), std::streamsize(n));
        out.flush();
        if (!out) {
            out.close();
            fs::remove(tmp, ec);
            error = "Could not finish writing " + utf8_from_path(dst) + ".";
            return false;
        }
    }
    if (!host::replace_file(utf8_from_path(tmp), utf8_from_path(dst))) {
        fs::remove(tmp, ec);
        error = "Could not replace " + utf8_from_path(dst) + ".";
        return false;
    }
    return true;
}

bool copy_file_atomic(const fs::path& src, const fs::path& dst, std::string& error) {
    std::vector<uint8_t> bytes;
    if (!read_file_bytes(src, bytes, kMaxSaveFileBytes, error)) return false;
    return write_file_atomic(dst, bytes.data(), bytes.size(), error);
}

bool is_ignorable_entry(const std::string& name) {
    const std::string low = lower_ascii(name);
    return low == ".ds_store" || low == "desktop.ini" || low == "thumbs.db";
}

bool dir_has_non_ignorable(const fs::path& dir) {
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return false;
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (!is_ignorable_entry(utf8_from_path(entry.path().filename()))) return true;
    }
    return false;
}

bool same_or_inside(const fs::path& a, const fs::path& b) {
    return save_folder::inside(a, b);
}

std::string summarize_files(const std::vector<SaveFileEntry>& files) {
    uint64_t total = 0;
    const fs::path* mainSave = nullptr;
    for (const auto& f : files) {
        total += f.size;
        if (lower_ascii(f.name) == "data00.bin") mainSave = &f.path;
    }
    std::string s = std::to_string(files.size()) + (files.size() == 1 ? " file (" : " files (") +
                    mods::saves::size_text(total) + ")";
    if (mainSave) {
        const int64_t mtime = save_folder::modified(*mainSave);
        if (mtime > 0) s += ", saved " + save_folder::local_time(mtime);
    }
    return s;
}

// Normalizes Windows backslashes in ZIP entry names inside a temporary copy so PowerShell
// Compress-Archive zips pass mods::archive::stage()'s strict path check.
bool normalize_zip_backslashes(const fs::path& srcZip, const fs::path& dstZip, bool& changed) {
    changed = false;
    std::vector<uint8_t> b;
    std::string ignored;
    if (!read_file_bytes(srcZip, b, mods::archive::kArchiveLimit, ignored)) return false;
    if (b.size() < 22) return false;
    auto u16 = [&](size_t p) -> uint16_t { return uint16_t(b[p] | (uint16_t(b[p + 1]) << 8)); };
    auto u32 = [&](size_t p) -> uint32_t { return uint32_t(u16(p)) | (uint32_t(u16(p + 2)) << 16); };

    size_t eocd = b.size() - 22;
    bool found = false;
    for (size_t n = 0; n <= 65535 && n <= eocd; ++n) {
        const size_t cand = eocd - n;
        if (u32(cand) == 0x06054b50u && cand + 22 + u16(cand + 20) == b.size()) {
            eocd = cand;
            found = true;
            break;
        }
    }
    if (!found) return false;
    const uint16_t count = u16(eocd + 10);
    size_t pos = u32(eocd + 16);
    const size_t cdSize = u32(eocd + 12);
    if (!count || pos > eocd || cdSize != eocd - pos) return false;

    for (uint16_t i = 0; i < count; ++i) {
        if (pos + 46 > eocd || u32(pos) != 0x02014b50u) return false;
        const uint16_t nameLen = u16(pos + 28);
        const uint16_t extraLen = u16(pos + 30);
        const uint16_t commentLen = u16(pos + 32);
        const uint32_t localOff = u32(pos + 42);
        if (pos + 46 + nameLen + extraLen + commentLen > eocd) return false;
        for (uint16_t k = 0; k < nameLen; ++k) {
            if (b[pos + 46 + k] == '\\') { b[pos + 46 + k] = '/'; changed = true; }
        }
        if (uint64_t(localOff) + 30 > eocd || u32(localOff) != 0x04034b50u) return false;
        const uint16_t localNameLen = u16(localOff + 26);
        if (uint64_t(localOff) + 30 + localNameLen > eocd) return false;
        for (uint16_t k = 0; k < localNameLen; ++k) {
            if (b[localOff + 30 + k] == '\\') { b[localOff + 30 + k] = '/'; changed = true; }
        }
        pos += 46 + nameLen + extraLen + commentLen;
    }
    if (!changed) return true;
    std::ofstream out(dstZip, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
    out.close();
    return bool(out);
}

bool locate_save_dir(const fs::path& root, fs::path& outDir, std::string& error) {
    std::error_code ec;
    if (fs::is_regular_file(root / "user" / "data00.bin", ec) && !fs::is_symlink(root / "user" / "data00.bin", ec)) {
        outDir = root / "user";
        return true;
    }
    if (fs::is_regular_file(root / "data00.bin", ec) && !fs::is_symlink(root / "data00.bin", ec)) {
        outDir = root;
        return true;
    }
    // Bounded recursive search for folders containing data00.bin (handles Cemu mlc01/.../80000001/ and nested zips).
    std::set<fs::path> found;
    fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
    if (ec) { error = "Could not inspect selected folder: " + ec.message(); return false; }
    for (; it != end; it.increment(ec)) {
        if (ec) { ec.clear(); continue; }
        if (it.depth() > int(kMaxSearchDepth)) {
            if (it->is_directory(ec)) it.disable_recursion_pending();
            continue;
        }
        if (it->is_symlink(ec)) {
            if (it->is_directory(ec)) it.disable_recursion_pending();
            continue;
        }
        if (it->is_regular_file(ec) && lower_ascii(utf8_from_path(it->path().filename())) == "data00.bin") {
            found.insert(it->path().parent_path());
        }
    }
    if (found.empty()) {
        error = "No data00.bin save file was found in the selection.";
        return false;
    }
    if (found.size() > 1) {
        error = "Multiple save folders found inside selection; pick the specific folder containing data00.bin.";
        return false;
    }
    outDir = *found.begin();
    return true;
}

bool prepare_import_source(const fs::path& saveDir, const fs::path& source,
                           TempDir& temp, fs::path& outUserDir,
                           std::vector<SaveFileEntry>& outFiles, std::string& error) {
    std::error_code ec;
    if (source.empty() || !fs::exists(source, ec)) {
        error = "The selected save file or folder does not exist.";
        return false;
    }
    if (fs::is_symlink(source, ec)) {
        error = "Symbolic links are not supported for save import.";
        return false;
    }

    const fs::path absSave = fs::absolute(saveDir).lexically_normal();
    const fs::path absSaveUser = absSave / "user";
    const fs::path absSource = fs::absolute(source).lexically_normal();

    if (fs::is_directory(absSource, ec)) {
        if (save_folder::same_folder(absSource, absSave) ||
            save_folder::same_folder(absSource, absSaveUser) ||
            same_or_inside(absSource, absSaveUser)) {
            error = "Cannot import from the active save folder itself.";
            return false;
        }
        if (!locate_save_dir(absSource, outUserDir, error)) return false;
        if (save_folder::same_folder(outUserDir, absSaveUser)) {
            error = "Cannot import from the active save folder itself.";
            return false;
        }
    } else if (fs::is_regular_file(absSource, ec)) {
        const std::string fname = utf8_from_path(absSource.filename());
        if (ends_with_ci(fname, ".zip")) {
            if (temp.path.empty()) {
                error = "Could not create a temporary folder to extract the archive.";
                return false;
            }
            fs::path zipToExtract = absSource;
            bool changed = false;
            const fs::path normZip = temp.path / "normalized.zip";
            if (normalize_zip_backslashes(absSource, normZip, changed) && changed)
                zipToExtract = normZip;

            const fs::path stageDir = temp.path / "extracted";
            try {
                mods::archive::stage(zipToExtract, stageDir);
            } catch (const std::exception& e) {
                error = std::string("Could not read save archive: ") + e.what();
                return false;
            }
            if (!locate_save_dir(stageDir, outUserDir, error)) return false;
        } else if (save_folder::game_file(fname)) {
            if (same_or_inside(absSource.parent_path(), absSaveUser)) {
                error = "Cannot import a save file directly from the active save folder.";
                return false;
            }
            const bool isMain = (lower_ascii(fname) == "data00.bin");
            if (!isMain && !fs::is_regular_file(absSaveUser / "data00.bin", ec)) {
                error = "Please choose data00.bin, a save folder, or a .zip archive.";
                return false;
            }
            if (temp.path.empty()) {
                error = "Could not create a temporary folder for import.";
                return false;
            }
            const fs::path stagedUser = temp.path / "single" / "user";
            fs::create_directories(stagedUser, ec);
            if (ec) { error = "Could not stage save file: " + ec.message(); return false; }
            if (!copy_file_atomic(absSource, stagedUser / absSource.filename(), error)) return false;
            outUserDir = stagedUser;
        } else {
            error = "Unsupported file type. Choose a .zip save archive, data00.bin, or a save folder.";
            return false;
        }
    } else {
        error = "The selected path is not a regular file or folder.";
        return false;
    }

    outFiles = collect_save_files(outUserDir, error);
    if (!error.empty()) return false;
    if (outFiles.empty()) {
        error = "No Color Splash save files were found in the selection.";
        return false;
    }
    for (const auto& f : outFiles) {
        if (f.size > kMaxSaveFileBytes) {
            error = f.name + " is unexpectedly large to be a Color Splash save file.";
            return false;
        }
        if (lower_ascii(f.name) == "data00.bin" && f.size == 0) {
            error = "data00.bin is empty and cannot be imported.";
            return false;
        }
    }
    return true;
}

bool create_safety_backup(const fs::path& saveDir, const fs::path& backupRootOverride,
                          std::string& backupName, std::string& error) {
    if (backupRootOverride.empty()) {
        std::lock_guard<std::mutex> guard(mods::saves::mutex());
        auto& store = mods::saves::store();
        if (!store.configured()) {
            error = "Save backup store is not configured.";
            return false;
        }
        const auto res = store.create("before-restore");
        if (!res.ok) { error = res.error; return false; }
        backupName = res.name;
        return true;
    }
    mods::saves::Store store(saveDir, backupRootOverride);
    const auto res = store.create("before-restore");
    if (!res.ok) { error = res.error; return false; }
    backupName = res.name;
    return true;
}

}  // namespace

std::string default_zip_name() {
    return "recolored-save-" + date_stamp() + ".zip";
}

TransferResult export_to_zip(const std::string& saveDir, const std::string& destZipPath) {
    TransferResult r;
    if (destZipPath.empty()) { r.message = "No destination file selected."; return r; }

    const fs::path save = path_from_utf8(saveDir);
    const fs::path userDir = save / "user";
    std::string err;
    const auto files = collect_save_files(userDir, err);
    if (!err.empty()) { r.message = err; return r; }
    if (files.empty()) { r.message = "No save files found to export."; return r; }

    std::string zipStr = destZipPath;
    if (!ends_with_ci(zipStr, ".zip")) zipStr += ".zip";
    const fs::path zipPath = fs::absolute(path_from_utf8(zipStr)).lexically_normal();

    if (same_or_inside(zipPath, userDir)) {
        r.message = "Choose a destination outside the active save/user folder.";
        return r;
    }

    struct CentralEntry {
        std::string entryName;
        uint32_t crc;
        uint32_t size;
        uint32_t localOffset;
        uint16_t dosTime;
        uint16_t dosDate;
    };

    std::vector<uint8_t> archive;
    std::vector<CentralEntry> cd;
    uint64_t totalBytes = 0;

    for (const auto& f : files) {
        std::vector<uint8_t> data;
        if (!read_file_bytes(f.path, data, kMaxSaveFileBytes, err)) { r.message = err; return r; }
        const std::string entryName = "user/" + f.name;
        const uint32_t crc = crc32_ieee(data.data(), data.size());
        const int64_t mtime = save_folder::modified(f.path);
        const auto [dosT, dosD] = dos_datetime(mtime > 0 ? std::time_t(mtime) : std::time(nullptr));
        const uint32_t localOff = uint32_t(archive.size());

        // Local file header (method 0 = stored, UTF-8 flag 0x0800)
        put_u32(archive, 0x04034b50u);
        put_u16(archive, 20);
        put_u16(archive, 0x0800);
        put_u16(archive, 0);
        put_u16(archive, dosT);
        put_u16(archive, dosD);
        put_u32(archive, crc);
        put_u32(archive, uint32_t(data.size()));
        put_u32(archive, uint32_t(data.size()));
        put_u16(archive, uint16_t(entryName.size()));
        put_u16(archive, 0);
        archive.insert(archive.end(), entryName.begin(), entryName.end());
        archive.insert(archive.end(), data.begin(), data.end());

        cd.push_back({entryName, crc, uint32_t(data.size()), localOff, dosT, dosD});
        totalBytes += data.size();
    }

    const uint32_t cdOffset = uint32_t(archive.size());
    for (const auto& e : cd) {
        put_u32(archive, 0x02014b50u);
        put_u16(archive, 20);
        put_u16(archive, 20);
        put_u16(archive, 0x0800);
        put_u16(archive, 0);
        put_u16(archive, e.dosTime);
        put_u16(archive, e.dosDate);
        put_u32(archive, e.crc);
        put_u32(archive, e.size);
        put_u32(archive, e.size);
        put_u16(archive, uint16_t(e.entryName.size()));
        put_u16(archive, 0);
        put_u16(archive, 0);
        put_u16(archive, 0);
        put_u16(archive, 0);
        put_u32(archive, 0);
        put_u32(archive, e.localOffset);
        archive.insert(archive.end(), e.entryName.begin(), e.entryName.end());
    }
    const uint32_t cdSize = uint32_t(archive.size()) - cdOffset;

    // End of central directory
    put_u32(archive, 0x06054b50u);
    put_u16(archive, 0);
    put_u16(archive, 0);
    put_u16(archive, uint16_t(cd.size()));
    put_u16(archive, uint16_t(cd.size()));
    put_u32(archive, cdSize);
    put_u32(archive, cdOffset);
    put_u16(archive, 0);

    if (!write_file_atomic(zipPath, archive.data(), archive.size(), err)) {
        r.message = err;
        return r;
    }

    r.ok = true;
    r.outputPath = utf8_from_path(zipPath);
    r.message = "Exported " + std::to_string(files.size()) + (files.size() == 1 ? " file (" : " files (") +
                mods::saves::size_text(totalBytes) + ") to " + utf8_from_path(zipPath.filename());
    return r;
}

TransferResult export_to_folder(const std::string& saveDir, const std::string& destFolder) {
    TransferResult r;
    if (destFolder.empty()) { r.message = "No destination folder selected."; return r; }

    const fs::path absSave = fs::absolute(path_from_utf8(saveDir)).lexically_normal();
    const fs::path userDir = absSave / "user";
    std::string err;
    const auto files = collect_save_files(userDir, err);
    if (!err.empty()) { r.message = err; return r; }
    if (files.empty()) { r.message = "No save files found to export."; return r; }

    const fs::path picked = fs::absolute(path_from_utf8(destFolder)).lexically_normal();
    if (same_or_inside(picked, absSave)) {
        r.message = "Choose a destination folder outside the active save folder.";
        return r;
    }

    std::error_code ec;
    fs::path targetRoot = picked;
    const bool looksLikeSave = fs::is_directory(picked / "user", ec) || fs::exists(picked / "data00.bin", ec);
    if (!looksLikeSave && dir_has_non_ignorable(picked)) {
        const std::string baseName = "Recolored-Save-" + date_stamp();
        targetRoot = picked / baseName;
        for (int n = 2; fs::exists(targetRoot, ec); ++n) {
            targetRoot = picked / (baseName + "-" + std::to_string(n));
        }
    }

    const fs::path targetUser = targetRoot / "user";
    fs::create_directories(targetUser, ec);
    if (ec) { r.message = "Could not create export folder: " + ec.message(); return r; }

    uint64_t totalBytes = 0;
    for (const auto& f : files) {
        if (!copy_file_atomic(f.path, targetUser / f.name, err)) {
            r.message = err;
            return r;
        }
        totalBytes += f.size;
    }

    r.ok = true;
    r.outputPath = utf8_from_path(targetRoot);
    r.message = "Exported " + std::to_string(files.size()) + (files.size() == 1 ? " file (" : " files (") +
                mods::saves::size_text(totalBytes) + ") to " + r.outputPath;
    return r;
}

ImportPreview inspect_import(const std::string& saveDir, const std::string& sourcePath) {
    ImportPreview p;
    p.sourcePath = sourcePath;
    TempDir temp("pmcs-save-inspect");
    fs::path importUser;
    std::vector<SaveFileEntry> importFiles;
    if (!prepare_import_source(path_from_utf8(saveDir), path_from_utf8(sourcePath), temp, importUser, importFiles, p.error)) {
        return p;
    }

    p.fileCount = importFiles.size();
    for (const auto& f : importFiles) p.totalBytes += f.size;
    p.sourceSummary = summarize_files(importFiles);

    std::string ignored;
    const auto existing = collect_save_files(path_from_utf8(saveDir) / "user", ignored);
    p.hasExistingSave = !existing.empty();
    if (p.hasExistingSave) p.existingSummary = summarize_files(existing);
    p.ok = true;
    return p;
}

TransferResult apply_import(const std::string& saveDir, const std::string& sourcePath,
                            const fs::path& backupRootOverride) {
    TransferResult r;
    const fs::path absSave = fs::absolute(path_from_utf8(saveDir)).lexically_normal();
    const fs::path destUser = absSave / "user";

    TempDir temp("pmcs-save-import");
    fs::path importUser;
    std::vector<SaveFileEntry> importFiles;
    std::string err;
    if (!prepare_import_source(absSave, path_from_utf8(sourcePath), temp, importUser, importFiles, err)) {
        r.message = err;
        return r;
    }

    const auto existing = collect_save_files(destUser, err);
    if (!err.empty()) { r.message = err; return r; }

    std::string backupName;
    if (!existing.empty()) {
        if (!create_safety_backup(absSave, backupRootOverride, backupName, err)) {
            r.message = "Import cancelled: could not back up current save (" + err + ").";
            return r;
        }
    }

    std::error_code ec;
    fs::create_directories(destUser, ec);
    if (ec) { r.message = "Could not create save folder: " + ec.message(); return r; }

    uint64_t totalBytes = 0;
    for (const auto& f : importFiles) {
        if (!copy_file_atomic(f.path, destUser / f.name, err)) {
            r.message = "Import failed while writing " + f.name + ": " + err +
                        (backupName.empty() ? "" : " (previous save backed up in save-backups/" + backupName + ")");
            return r;
        }
        totalBytes += f.size;
    }

    r.ok = true;
    r.needRestart = true;
    r.message = "Imported " + std::to_string(importFiles.size()) + (importFiles.size() == 1 ? " file (" : " files (") +
                mods::saves::size_text(totalBytes) + ").";
    if (!backupName.empty())
        r.message += " Previous save backed up to save-backups/" + backupName + ".";
    return r;
}

}  // namespace pmcs::save_transfer
