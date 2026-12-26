// CNFE01 v2. Only the small receipt is protected with Windows DPAPI.
// The payload contains game data and stays private to the local installation.
#pragma once
#include "savestate.h"
#include "platform/host.h"
#include "platform/filesystem.h"
#include <algorithm>
#include <array>
#include <memory>
#include <stdexcept>
#include <bcrypt.h>
#include <dpapi.h>
#include <ctime>

// The Windows release SDK ships the raw LZ4 archive without its headers.
// Only these two stable C entry points are used by PMCS.
extern "C" int LZ4_compress_default(const char*,char*,int,int);
extern "C" int LZ4_decompress_safe(const char*,char*,int,int);

namespace pmcs::state {
constexpr size_t maxBytes=2ull<<30;
constexpr size_t blockBytes=1u<<20;
struct Receipt {
    uint64_t bytes=0;
    std::array<uint8_t,32> digest{};
    std::string stage;
    uint64_t timestamp=0;
    uint32_t step=0;
    bool operator==(const Receipt&) const = default;
};
inline void require(bool ok,const char* message) {
    if (!ok) throw std::runtime_error(message);
}
inline void check_budget(size_t n) {
    require(n && n<=maxBytes,"Invalid state size");
#ifdef _WIN32
    MEMORYSTATUSEX status{sizeof(status)};
    if (GlobalMemoryStatusEx(&status))
        require(status.ullAvailPageFile>n+(128u<<20),"Not enough free memory");
#endif
}
using File=std::unique_ptr<FILE,decltype(&std::fclose)>;
inline File open_slot(const std::string& path,bool writing) {
#ifdef _WIN32
    return File(_wfopen(std::filesystem::u8path(path).c_str(),writing?L"wb":L"rb"),std::fclose);
#else
    return File(std::fopen(path.c_str(),writing?"wb":"rb"),std::fclose);
#endif
}
// Verify large files a block at a time, without a second full snapshot in RAM.
struct Sha256 {
    BCRYPT_ALG_HANDLE alg=nullptr;
    BCRYPT_HASH_HANDLE hash=nullptr;
    Sha256() {
        require(BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0,"Cannot initialize SHA-256");
        if (BCryptCreateHash(alg,&hash,nullptr,0,nullptr,0,0)<0) {
            BCryptCloseAlgorithmProvider(alg,0);
            throw std::runtime_error("Cannot create SHA-256 hash");
        }
    }
    Sha256(const Sha256&)=delete;
    ~Sha256() { BCryptDestroyHash(hash); BCryptCloseAlgorithmProvider(alg,0); }
    void add(const uint8_t* data,size_t size) {
        require(BCryptHashData(hash,const_cast<PUCHAR>(data),ULONG(size),0)>=0,"Cannot hash state");
    }
    std::array<uint8_t,32> finish() {
        std::array<uint8_t,32> out{};
        require(BCryptFinishHash(hash,out.data(),ULONG(out.size()),0)>=0,"Cannot verify full state");
        return out;
    }
};
inline std::array<uint8_t,32> fingerprint(const std::vector<uint8_t>& bytes) {
    Sha256 hash;
    hash.add(bytes.data(),bytes.size());
    return hash.finish();
}
// Bind the receipt to the state ABI (original 2.2 used the executable),
// save profile, RPX and slot number.
inline std::vector<uint8_t> protect(std::vector<uint8_t>& data,const std::string& scope,bool seal) {
    DATA_BLOB input{DWORD(data.size()),data.data()},output{};
    DATA_BLOB context{DWORD(scope.size()),(BYTE*)scope.data()};
    const BOOL ok=seal ? CryptProtectData(&input,L"PMCSUSA2",&context,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&output)
                       : CryptUnprotectData(&input,nullptr,&context,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&output);
    require(ok,seal?"Cannot protect slot header":"Incompatible build, profile or damaged slot");
    std::unique_ptr<void,decltype(&LocalFree)> memory(output.pbData,LocalFree);
    return {output.pbData,output.pbData+output.cbData};
}
inline Receipt read_header(FILE* file,const std::string& scope) {
    char magic[8];
    uint32_t size=0;
    require(file && fread(magic,1,8,file)==8 && !memcmp(magic,"PMCSUSA2",8) &&
            fread(&size,sizeof size,1,file)==1 && size && size<=4096,"Missing or invalid state header");
    std::vector<uint8_t> buffer(size);
    require(fread(buffer.data(),1,size,file)==size,"Incomplete state header");
    auto decoded=protect(buffer,scope,false);
    ss::Reader r(decoded.data(),decoded.size());
    Receipt v;
    v.bytes=r.u64(); v.digest=r.pod<decltype(v.digest)>(); v.timestamp=r.u64();
    v.step=r.u32(); v.stage=r.str();
    require(r.ok && r.at_end() && v.bytes && v.bytes<=maxBytes && !v.stage.empty() &&
            v.stage.size()<=128 && v.timestamp>0 && v.timestamp<32503680000ull,"Invalid state metadata");
    return v;
}
inline void verify_slot(const std::string& path,const Receipt& receipt,const std::string& scope,
                        uint8_t* output=nullptr) {
    auto f=open_slot(path,false);
    require(read_header(f.get(),scope)==receipt,"Slot replaced since discovery");
    Sha256 hash;
    std::vector<uint8_t> block(output?0:blockBytes);
    std::vector<char> compressed(blockBytes);
    for (size_t off=0;off<receipt.bytes;off+=blockBytes) {
        auto* dst=reinterpret_cast<char*>(output?output+off:block.data());
        const size_t raw=std::min(blockBytes,size_t(receipt.bytes)-off);
        uint32_t size;
        require(fread(&size,sizeof(size),1,f.get())==1 && size<raw,"Invalid state block");
        if (size) {
            require(fread(compressed.data(),1,size,f.get())==size &&
                    LZ4_decompress_safe(compressed.data(),dst,int(size),int(raw))==int(raw),"Corrupt state block");
        } else require(fread(dst,1,raw,f.get())==raw,"Truncated state");
        hash.add(reinterpret_cast<uint8_t*>(dst),raw);
    }
    require(fgetc(f.get())==EOF && !ferror(f.get()) &&
            receipt.digest==hash.finish(),"Slot changed or damaged");
}
inline std::vector<uint8_t> read_slot(const std::string& path,const Receipt& receipt,const std::string& scope) {
    check_budget(receipt.bytes);
    std::vector<uint8_t> bytes(receipt.bytes);
    verify_slot(path,receipt,scope,bytes.data());
    return bytes;
}
inline Receipt write_slot(const std::string& path,const std::vector<uint8_t>& bytes,
                          const std::string& scope,const std::string& stage,uint32_t step,
                          const Receipt& previous,const std::string& previousScope) {
    require(!bytes.empty() && bytes.size()<=maxBytes,"Invalid state size");
    require(!stage.empty() && stage.size()<=128,"Missing field identity");
    const Receipt receipt{bytes.size(),fingerprint(bytes),stage,uint64_t(std::time(nullptr)),step};
    ss::Writer w;
    w.u64(receipt.bytes); w.pod(receipt.digest); w.u64(receipt.timestamp);
    w.u32(step); w.str(stage);
    auto header=protect(w.b,scope,true);
    const uint32_t headerSize=uint32_t(header.size());
    const auto filePath=std::filesystem::u8path(path);
    std::filesystem::create_directories(filePath.parent_path());
    const std::string temp=path+"."+std::to_string(GetCurrentProcessId())+".part";
    struct Cleanup {
        std::filesystem::path path;
        ~Cleanup(){std::error_code ec;std::filesystem::remove(path,ec);}
    } cleanup{std::filesystem::u8path(temp)};
    auto f=open_slot(temp,true);
    require(bool(f),"Cannot open state file");
    require(headerSize && headerSize<=4096 && fwrite("PMCSUSA2",1,8,f.get())==8 &&
            fwrite(&headerSize,sizeof headerSize,1,f.get())==1 &&
            fwrite(header.data(),1,headerSize,f.get())==headerSize,"State write failed");
    std::vector<char> compressed(blockBytes);
    for (size_t off=0;off<bytes.size();off+=blockBytes) {
        const auto* src=reinterpret_cast<const char*>(bytes.data()+off);
        const int raw=int(std::min(blockBytes,bytes.size()-off));
        // A zero length prefix means literal bytes (incompressible block).
        const uint32_t size=LZ4_compress_default(src,compressed.data(),raw,raw-1);
        const size_t n=size?size:raw;
        require(fwrite(&size,sizeof(size),1,f.get())==1 &&
                fwrite(size?compressed.data():src,1,n,f.get())==n,"State write failed");
    }
    require(host::flush_file(f.get()) && fclose(f.release())==0,"Cannot flush state");
    verify_slot(temp,receipt,scope);

    // Serialize the compare-and-replace across game processes. A crash releases
    // the lock. Never replace a slot that was empty when the operation began.
    const auto lockPath=std::filesystem::u8path(path+".lock");
    HANDLE lock=CreateFileW(lockPath.c_str(),GENERIC_WRITE,0,nullptr,OPEN_ALWAYS,
                            FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE,nullptr);
    require(lock!=INVALID_HANDLE_VALUE,"State slot busy or read-only");
    std::unique_ptr<void,decltype(&CloseHandle)> unlock(lock,CloseHandle);
    if (!previous.bytes) {
        require(MoveFileExW(cleanup.path.c_str(),filePath.c_str(),MOVEFILE_WRITE_THROUGH)!=0,
                "Cannot create slot (file already exists or is locked)");
        return receipt;
    }

    // Fail before rotating a good backup if the destination is already locked.
    // DELETE is the access right Windows requires for renaming a file.
    HANDLE probe=CreateFileW(filePath.c_str(),DELETE,FILE_SHARE_READ|FILE_SHARE_DELETE,
                              nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    require(probe!=INVALID_HANDLE_VALUE,"State slot missing or locked");
    CloseHandle(probe);
    require(read_header(open_slot(path,false).get(),previousScope)==previous,"Slot replaced since discovery");

    // Preserve the old file, including its original DPAPI context. Verify the
    // copy before rotating the last good backup or changing the live slot.
    const auto backup=path+".bak";
    const auto staging=temp+".bak";
    Cleanup removeBackup{std::filesystem::u8path(staging)};
    require(CopyFileW(filePath.c_str(),removeBackup.path.c_str(),FALSE)!=0,"Cannot back up state slot");
    verify_slot(staging,previous,previousScope);
    require(read_header(open_slot(path,false).get(),previousScope)==previous,"Slot replaced since discovery");
    require(host::replace_file(staging,backup),"Cannot commit state backup");
    require(host::replace_file(temp,path),"Cannot commit state file");
    return receipt;
}
}
