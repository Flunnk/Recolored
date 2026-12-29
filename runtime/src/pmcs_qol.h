// Optional Quality of Life (QoL) mods and optional gameplay cheats for Paper Mario: Color Splash.
// Derived from SomeComputerGuy/paintsplash (MPL-2.0):
//   unused_cards.cpp, card_upgrades.cpp, instant_text.cpp, intro_skip.cpp, cheats.cpp.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once
#include <atomic>

namespace pmcs::qol {
inline std::atomic<bool> unusedCards{false};
inline std::atomic<bool> cardUpgrades{false};
inline std::atomic<bool> instantText{false};
inline std::atomic<bool> introSkip{false};
inline std::atomic<bool> titleSkip{true};
inline std::atomic<bool> cheatNoKamek{false};
inline std::atomic<bool> cheatFreeSpin{false};
inline std::atomic<int> cheatHammerScraps{1};  // 1, 2, 5, 10

inline std::atomic<bool> firstStrike{false};
inline std::atomic<bool> replicas{false}, fullShop{false}, unlimitedThings{false}, spinThings{false};
struct CardOption {
    std::atomic<bool>* value;
    const char *key, *env, *label, *description;
};
inline constexpr CardOption cardOptions[] = {
    {&firstStrike, "pmcsCheatFirstStrike", "PMCS_CHEAT_FIRST_STRIKE", "First strike wins",
     "Win regular encounters by hitting the enemy with a hammer or jumping on it before battle."},
    {&replicas, "pmcsCheatReplicas", "PMCS_CHEAT_REPLICAS", "Replicas count as real",
     "Use the real Thing's attack and allow replicas at cutouts."},
    {&fullShop, "pmcsCheatStock", "PMCS_CHEAT_STOCK", "Full card shop",
     "Reopen the shop to see its endgame selection at normal prices."},
    {&unlimitedThings, "pmcsCheatCopies", "PMCS_CHEAT_COPIES", "Allow duplicate Things",
     "Collect another copy in a level or from the Wringer, the dealer or Battle Spin."},
    {&spinThings, "pmcsCheatSpinThings", "PMCS_CHEAT_SPIN_THINGS", "Real Things in Battle Spin",
     "Receive unpainted Things instead of replicas outside the tutorial. Respects the duplicate limit."},
};

inline int valid_hammer_scraps(int v) {
    return (v == 2 || v == 5 || v == 10) ? v : 1;
}

void reset_transient_state();
}  // namespace pmcs::qol
