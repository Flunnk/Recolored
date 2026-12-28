#pragma once
#include <atomic>
#include <mutex>
#include <string>
#include <string_view>

namespace pmcs {
inline std::atomic<bool> bonusRoom{false};
inline std::atomic<bool> towerInterior{false};
inline std::atomic<bool> kinopioBoots{false};
inline std::atomic<unsigned> fieldGeneration{};
inline std::mutex stageMutex;
inline std::string stageName;
inline std::string current_stage() {
    std::lock_guard lock(stageMutex);
    return stageName;
}
inline void field_loaded(std::string_view stage) {
    std::lock_guard lock(stageMutex);
    stageName=stage;
    ++fieldGeneration;
    kinopioBoots = stage == "R2_KinopioBoots";
    towerInterior = stage == "RB_WallBreak" || stage == "RB_LongStairs";
    bonusRoom = stage == "DR_RedRoom" || stage == "DR_YellowRoom" ||
                stage == "DR_BlueRoom" || stage == "data_bonusroom";
}
}
