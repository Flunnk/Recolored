// Windows SDK test. Pass a disposable build directory, never the live state folder.
#include "pmcs_state_file.h"
#include "state_memory.h"
#include <cassert>
#include <random>

int main(int argc,char** argv) {
    using namespace pmcs::state;
    assert(argc==2);
    const auto dir=std::filesystem::path(argv[1])/("state-test-"+std::to_string(GetCurrentProcessId()));
    if (!std::filesystem::create_directory(dir)) return 1;
    const std::string path=(dir/"slot1.bin").string();
    std::mt19937 random(71);
    std::vector<uint8_t> bytes(blockBytes*2+1);
    for (size_t i=blockBytes;i<2*blockBytes;++i) bytes[i]=random();
    const std::string scope="fixture-1";
    const auto first=write_slot(path,bytes,scope,"TN_PortArea",700,{},{});
    assert(read_header(open_slot(path,false).get(),scope)==first);
    assert(read_slot(path,first,scope)==bytes);
    try { read_header(open_slot(path,false).get(),"wrong-profile"); assert(false); }
    catch (const std::runtime_error&) {}
    auto refused=[&](Receipt receipt) {
        try { (void)read_slot(path,receipt,scope); } catch (const std::runtime_error&) { return true; }
        return false;
    };
    const auto originalBytes=bytes;
    auto overwrite_refused=[&](Receipt previous,const std::string& previousScope) {
        try { write_slot(path,bytes,scope,"TN_PortArea",801,previous,previousScope); }
        catch (const std::runtime_error&) { return true; }
        return false;
    };
    bytes[3]++;
    assert(overwrite_refused({},scope)); // file appeared after discovery
    assert(overwrite_refused(first,"wrong-profile"));
    assert(read_slot(path,first,scope)==originalBytes);
    const auto second=write_slot(path,bytes,scope,"TN_PortArea",800,first,scope);
    assert(overwrite_refused(first,scope)); // another process already replaced it
    assert(read_slot(path+".bak",first,scope)==originalBytes);
    // A locked destination must preserve both files.
    {
        auto held=open_slot(path,false);
        assert(held && overwrite_refused(second,scope));
    }
    assert(refused(first) && read_slot(path,second,scope)==bytes);
    assert(read_slot(path+".bak",first,scope)==originalBytes);
    // Overwriting an older ABI keeps the backup bound to its old scope.
    const std::string updatedScope="fixture-2";
    const auto third=write_slot(path,bytes,updatedScope,"TN_PortArea",900,second,scope);
    assert(read_slot(path,third,updatedScope)==bytes);
    assert(read_slot(path+".bak",second,scope)==bytes);
    {
        auto file=std::fopen(path.c_str(),"r+b");
        assert(file && !fseek(file,-1,SEEK_END));
        int last=fgetc(file);
        assert(last!=EOF && !fseek(file,-1,SEEK_END));
        fputc(last^1,file);
        fclose(file);
    }
    try { (void)read_slot(path,third,updatedScope); assert(false); }
    catch (const std::runtime_error&) {}
    assert(overwrite_refused(third,updatedScope));
    assert(read_slot(path+".bak",second,scope)==bytes);
    std::filesystem::resize_file(path,12);
    assert(overwrite_refused(third,updatedScope));
    assert(std::filesystem::file_size(path)==12);
    std::filesystem::remove(path);
    std::filesystem::remove(path+".bak");

    // Exercise both sides of the former SDK limit and zero-page restoration.
    const uint32_t start=0x4fff0000u;
    std::vector<uint8_t> ram(3*ss::kMemoryChunk);
    ram[2]=12;
    ram.back()=87;
    auto ptr=[&](uint32_t a){return ram.data()+(a-start);};
    auto touched=[](const uint8_t*,size_t){return true;};
    const auto plan=ss::plan_regions({{start,uint32_t(ram.size())}},ptr,touched);
    assert(plan.pages.at(0).size()==2);
    struct Sink {
        ss::Writer out;
        bool bytes(const void* p,size_t n){out.bytes(p,n);return true;}
    } sink;
    assert(ss::stream_regions(sink,plan,ptr));
    const auto receipt=write_slot(path,sink.out.b,scope,"TN_PortArea",902,{},{});
    auto loaded=read_slot(path,receipt,scope);
    ss::Reader r(loaded.data(),loaded.size());
    std::vector<ss::MemoryRegion> regions;
    ss::MemoryChunks chunks;
    assert(ss::read_regions(r,regions,chunks));
    auto original=ram;
    std::fill(ram.begin(),ram.end(),0xff);
    ss::restore_regions(regions,chunks,ptr,touched);
    assert(ram==original);
    std::filesystem::remove(path);
    assert(std::filesystem::remove(dir));
    puts("PMCS state: compressed, literal, partial, guarded replacement, backup, stale, truncated and sparse restore OK");
}
