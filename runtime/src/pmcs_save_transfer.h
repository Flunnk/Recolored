#pragma once
#include <cstdint>
#include <filesystem>
#include <string>

namespace pmcs::save_transfer {

struct TransferResult {
    bool ok = false;
    bool needRestart = false;
    std::string message;
    std::string outputPath;  // exported .zip file or folder
};

struct ImportPreview {
    bool ok = false;
    bool hasExistingSave = false;
    std::string error;
    std::string sourcePath;
    std::string sourceSummary;
    std::string existingSummary;
    size_t fileCount = 0;
    uint64_t totalBytes = 0;
};

std::string default_zip_name();
TransferResult export_to_zip(const std::string& saveDir, const std::string& destZipPath);
TransferResult export_to_folder(const std::string& saveDir, const std::string& destFolder);
ImportPreview inspect_import(const std::string& saveDir, const std::string& sourcePath);
// backupRootOverride is only for standalone tests; pass empty in game to use mods::saves::store().
TransferResult apply_import(const std::string& saveDir, const std::string& sourcePath,
                            const std::filesystem::path& backupRootOverride = {});

}  // namespace pmcs::save_transfer
