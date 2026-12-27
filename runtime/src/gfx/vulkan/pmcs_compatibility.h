#pragma once
#include <initializer_list>
#include <string_view>

namespace pmcs::compat {
enum class Mode { Automatic, Performance, Safe };
inline constexpr char setting[] = "pmcsVulkanCompatibility";
inline constexpr char variable[] = "PMCS_VK_COMPATIBILITY";
inline constexpr const char* names[] = {"automatic", "performance", "safe"};

// Set once before Vulkan starts. The overlay only edits the choice for next launch.
inline Mode startup = Mode::Automatic;
inline bool overridden = false;
inline bool forceFreshVertices = false;

constexpr Mode parse(std::string_view value) {
    if (value == "performance") return Mode::Performance;
    if (value == "safe") return Mode::Safe;
    return Mode::Automatic;
}

constexpr bool force_fresh_vertices(Mode mode, unsigned vendor) {
    return mode == Mode::Safe || (mode == Mode::Automatic && vendor == 0x10de);
}

// The loader reads its filters before a physical device can be selected. Only
// explicit Safe mode changes process-wide defaults. Automatic uses the chosen
// Vulkan device, even on laptops with both integrated and discrete adapters.
template<class Paths, class Fallback>
void safe_defaults(Mode mode, const Paths& cpuPaths, Fallback fallback) {
    if (mode != Mode::Safe) return;
    fallback("VK_LOADER_LAYERS_DISABLE", "~implicit~");
    for (const char* key : cpuPaths) fallback(key, "0");
    for (const char* key : {"WWHD_VK_RECORD_WORKER", "WWHD_VK_ASYNC_PIPELINES", "WWHD_VK_ASYNC_SHADERS",
                            "WWHD_VK_BATCH_RUNS", "WWHD_VK_INDEX_RUNS"})
        fallback(key, "0");
}
}  // namespace pmcs::compat
