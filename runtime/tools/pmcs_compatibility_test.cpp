#include "gfx/vulkan/device_choice.h"
#include "gfx/vulkan/pmcs_compatibility.h"
#include <cassert>
#include <map>

using namespace pmcs::compat;

int main() {
    for (int i = 0; i < 3; ++i) assert(parse(names[i]) == Mode(i));
    assert(parse("") == Mode::Automatic && parse("unknown") == Mode::Automatic);

    // A hybrid laptop may have an NVIDIA adapter but render on its integrated GPU.
    std::vector<gfxvk::DeviceInfo> devices{{"Intel", "integrated", "a"}, {"NVIDIA", "discrete", "b"}};
    devices[0].vendor = 0x8086;
    devices[1].vendor = 0x10de;
    auto automatic = [&](const char* saved) {
        auto choice = gfxvk::choose_device(devices, saved, "");
        return force_fresh_vertices(Mode::Automatic, devices.at(choice.index).vendor);
    };
    assert(automatic(""));
    assert(!automatic("a"));
    devices[1].unavailable = "no presentation support";
    assert(!automatic("b"));
    assert(!force_fresh_vertices(Mode::Automatic, 0x1002));
    assert(!force_fresh_vertices(Mode::Performance, 0x10de));
    assert(force_fresh_vertices(Mode::Safe, 0x10de));
    assert(force_fresh_vertices(Mode::Safe, 0x1002));

    const char* paths[] = {"WWHD_VK_FETCH_MEMO", "WWHD_VK_REUSE_VERTEX_SNAPSHOTS"};
    std::map<std::string, std::string> env;
    auto fallback = [&](const char* name, const char* value) { env.try_emplace(name, value); };
    safe_defaults(Mode::Automatic, paths, fallback);
    safe_defaults(Mode::Performance, paths, fallback);
    assert(env.empty());
    env["WWHD_VK_ASYNC_SHADERS"] = "1";
    safe_defaults(Mode::Safe, paths, fallback);
    assert(env.at("WWHD_VK_ASYNC_SHADERS") == "1");
    assert(env.at("VK_LOADER_LAYERS_DISABLE") == "~implicit~");
    for (auto path : paths) assert(env.at(path) == "0");
    assert(env.at("WWHD_VK_RECORD_WORKER") == "0");
    assert(env.at("WWHD_VK_ASYNC_PIPELINES") == "0");
    assert(env.at("WWHD_VK_BATCH_RUNS") == "0" && env.at("WWHD_VK_INDEX_RUNS") == "0");
}
