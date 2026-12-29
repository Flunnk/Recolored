// Standalone host unit test for pmcs_save_transfer.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "exception_report.h"
#include "platform/host.h"
#include "pmcs_save_transfer.h"

namespace fs = std::filesystem;

namespace {

using namespace pmcs::save_transfer;

void write_bytes(const fs::path& p, const std::string& data) {
    fs::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    assert(out);
    out.write(data.data(), std::streamsize(data.size()));
    out.close();
    assert(out);
}

std::string read_bytes(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    assert(in);
    return {std::istreambuf_iterator<char>(in), {}};
}

std::string u8str(const fs::path& p) {
    const auto u = p.u8string();
    return std::string(reinterpret_cast<const char*>(u.data()), u.size());
}

}  // namespace

int main(int argc, char** argv) {
    assert(argc >= 2 && "usage: pmcs_save_transfer_test <workdir> [fixtures_dir]");
    const fs::path work = argv[1];
    const fs::path fixtures = argc >= 3 ? fs::path(argv[2]) : work;
    std::error_code ec;
    fs::remove_all(work, ec);
    fs::create_directories(work);

    const fs::path srcSave = work / "save_orig";
    const fs::path dstSave = work / "save_dest";
    const fs::path dstBackups = work / "save_dest_backups";

    const std::string origMain = "DATA00-ORIGINAL-PAYLOAD-1234567890";
    const std::string origCf = "CF-DATA-0123";
    const std::string origPr = "PR-PROFILE-ABCD";
    write_bytes(srcSave / "user" / "data00.bin", origMain);
    write_bytes(srcSave / "user" / "cf.bin", origCf);
    write_bytes(srcSave / "user" / "pr.bin", origPr);

    // 1. Export to zip (auto .zip extension)
    const fs::path exportedNoExt = work / "exported_save";
    const auto ez = export_to_zip(u8str(srcSave), u8str(exportedNoExt));
    assert(ez.ok);
    const fs::path exportedZip = work / "exported_save.zip";
    assert(fs::is_regular_file(exportedZip));
    assert(ez.outputPath == u8str(fs::absolute(exportedZip).lexically_normal()));
    std::puts("[OK] export_to_zip (auto .zip)");

    // 2. Export to empty folder -> <dir>/user/...
    const fs::path emptyOut = work / "empty_export";
    fs::create_directories(emptyOut);
    const auto ef1 = export_to_folder(u8str(srcSave), u8str(emptyOut));
    assert(ef1.ok);
    assert(read_bytes(emptyOut / "user" / "data00.bin") == origMain);
    assert(read_bytes(emptyOut / "user" / "cf.bin") == origCf);
    assert(read_bytes(emptyOut / "user" / "pr.bin") == origPr);
    std::puts("[OK] export_to_folder (empty dir)");

    // 3. Export to non-empty folder -> creates Recolored-Save-YYYY-MM-DD/user/...
    const fs::path busyOut = work / "busy_export";
    write_bytes(busyOut / "unrelated.txt", "keep me");
    const auto ef2 = export_to_folder(u8str(srcSave), u8str(busyOut));
    assert(ef2.ok);
    assert(ef2.outputPath != u8str(fs::absolute(busyOut).lexically_normal()));
    assert(fs::is_regular_file(fs::path(ef2.outputPath) / "user" / "data00.bin"));
    assert(fs::is_regular_file(busyOut / "unrelated.txt"));
    std::puts("[OK] export_to_folder (non-empty dir creates subfolder)");

    // 4. Import into empty destination from exported stored zip
    const auto prev1 = inspect_import(u8str(dstSave), u8str(exportedZip));
    assert(prev1.ok && !prev1.hasExistingSave && prev1.fileCount == 3);
    const auto imp1 = apply_import(u8str(dstSave), u8str(exportedZip), dstBackups);
    assert(imp1.ok && imp1.needRestart);
    assert(read_bytes(dstSave / "user" / "data00.bin") == origMain);
    assert(read_bytes(dstSave / "user" / "cf.bin") == origCf);
    assert(read_bytes(dstSave / "user" / "pr.bin") == origPr);
    std::puts("[OK] import from stored zip (round-trip)");

    // 5. Import from Python-generated deflated zip, overwriting existing save + checking backup!
    const fs::path deflatedZip = fixtures / "deflated.zip";
    assert(argc < 3 || fs::is_regular_file(deflatedZip));
    if (fs::is_regular_file(deflatedZip)) {
        const auto prev2 = inspect_import(u8str(dstSave), u8str(deflatedZip));
        assert(prev2.ok && prev2.hasExistingSave);
        const auto imp2 = apply_import(u8str(dstSave), u8str(deflatedZip), dstBackups);
        assert(imp2.ok && imp2.needRestart);
        assert(read_bytes(dstSave / "user" / "data00.bin") == "DEFLATED-SAVE-DATA");
        // Verify pre-overwrite backup kept origMain
        bool foundBackup = false;
        for (const auto& entry : fs::directory_iterator(dstBackups)) {
            if (!entry.is_directory()) continue;
            const fs::path bMain = entry.path() / "save" / "user" / "data00.bin";
            if (fs::is_regular_file(bMain) && read_bytes(bMain) == origMain) {
                foundBackup = true;
                break;
            }
        }
        assert(foundBackup && "backup of original save not found!");
        std::puts("[OK] import from deflated zip + pre-overwrite backup verified");
    }

    // 6. Import from Windows-backslash zip (PowerShell Compress-Archive format)
    const fs::path backslashZip = fixtures / "backslash.zip";
    assert(argc < 3 || fs::is_regular_file(backslashZip));
    if (fs::is_regular_file(backslashZip)) {
        const auto impBs = apply_import(u8str(dstSave), u8str(backslashZip), dstBackups);
        assert(impBs.ok);
        assert(read_bytes(dstSave / "user" / "data00.bin") == "BACKSLASH-SAVE-DATA");
        std::puts("[OK] import from backslash zip");
    }

    // 7. Import from Cemu nested folder
    const fs::path cemuDir = work / "cemu_root";
    write_bytes(cemuDir / "mlc01/usr/save/00050000/101f5c00/user/80000001/data00.bin", "CEMU-SAVE-DATA");
    const auto impCemu = apply_import(u8str(dstSave), u8str(cemuDir), dstBackups);
    assert(impCemu.ok);
    assert(read_bytes(dstSave / "user" / "data00.bin") == "CEMU-SAVE-DATA");
    std::puts("[OK] import from Cemu nested folder");

    // 8. Import from bare data00.bin
    const fs::path bareSave = work / "bare" / "data00.bin";
    write_bytes(bareSave, "BARE-SAVE-DATA");
    const auto impBare = apply_import(u8str(dstSave), u8str(bareSave), dstBackups);
    assert(impBare.ok);
    assert(read_bytes(dstSave / "user" / "data00.bin") == "BARE-SAVE-DATA");
    std::puts("[OK] import from bare data00.bin");

    // 9. Negative cases: empty folder, corrupt zip, ambiguous multi-save folder, self-import
    const fs::path emptyIn = work / "empty_in";
    fs::create_directories(emptyIn);
    assert(!inspect_import(u8str(dstSave), u8str(emptyIn)).ok);

    const fs::path badZip = work / "corrupt.zip";
    write_bytes(badZip, "not a zip at all!");
    assert(!inspect_import(u8str(dstSave), u8str(badZip)).ok);

    const fs::path multiDir = work / "multi";
    write_bytes(multiDir / "a/user/data00.bin", "AAA");
    write_bytes(multiDir / "b/user/data00.bin", "BBB");
    assert(!inspect_import(u8str(dstSave), u8str(multiDir)).ok);

    assert(!apply_import(u8str(dstSave), u8str(dstSave), dstBackups).ok);
    assert(!apply_import(u8str(dstSave), u8str(dstSave / "user"), dstBackups).ok);

    // Ensure destination remained untouched after all negative cases
    assert(read_bytes(dstSave / "user" / "data00.bin") == "BARE-SAVE-DATA");
    std::puts("[OK] negative cases (empty, corrupt, ambiguous, self-import)");

    return 0;
}
