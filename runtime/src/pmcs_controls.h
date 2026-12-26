#pragma once
#include <cstdint>
#include <string>
namespace pmcs {
enum class BattlePhase : uint8_t {
    None = 0,
    SelectAdvanced = 1,
    SelectBasic = 2,
    Paint = 3,
    Throw = 4,
};

struct BattleHudState {
    BattlePhase phase = BattlePhase::None;
    uint32_t substate = 0;        // ctrl + 0x2C2C (2 = interactive, 3 = spin, 4/12 = popup)
    uint32_t selectedCount = 0;   // ctrl + 0x2C24
    uint32_t flags = 0;           // mgr + 0x1F34
    bool opponentsOpen = false;   // mgr + 0x1F44 || mgr + 0x1F45
    bool detailsOpen = false;     // mgr + 0x06D4
    bool handBusy = false;        // mgr + 0x0668 + 0x271 (hand animating in Select)
    bool focusCardValid = false;
    float focusCardX = 0.0f;
    float focusCardY = 0.0f;
    bool active = false;
};

enum class PauseTab : uint8_t {
    None = 0,
    Status = 1,   // tab 0 (Estado)
    Cards = 2,    // tab 1 (Cartas)
    Items = 3,    // tab 2 (Objetos)
    Help = 4,     // tab 3 (?)
};

struct PauseHudState {
    PauseTab tab = PauseTab::None;
    uint32_t tabDisabled = 0x1Fu;  // tabBar + 0xE0
    bool modalOpen = false;        // discard dialog or item detail popup
    bool detailsOpen = false;      // Cartas details drawer (page + 0x42C)
    bool canSort = false;          // Cartas Repartir enabled
    bool canDetails = false;       // Cartas Details enabled
    bool canTrash = false;         // Cartas Trash enabled (has cards, hand idle, !detailsOpen)
    uint8_t itemsSubTab = 0;       // Objetos: 0 = Key Items, 1 = Mail
    bool itemsHasFocus = false;    // Objetos: selected item tile visible & valid
    bool itemsCanInspect = false;  // Objetos: selected item can be opened with A
    float itemX = 0.0f;            // DRC X center (0..1280)
    float itemY = 0.0f;            // DRC Y center (0..720)
    float itemW = 510.0f;          // DRC width
    float itemH = 96.0f;           // DRC height
    bool active = false;
};

bool help_visible();
bool cursor(float& x,float& y,bool& down);
bool shop_input(unsigned status);
bool shop_focus(float& x,float& y,float& width,float& height);
int menu_key();
void set_menu_key(int key);
bool battle_hud_state(BattleHudState& out);
bool battle_dialogue(std::string& out);
bool pause_hud_state(PauseHudState& out);
void on_battle_start();
uint32_t battle_epoch();
bool battle_prompts_enabled();
void set_battle_prompts_enabled(bool enabled);
bool battle_dialogue_enabled();
void set_battle_dialogue_enabled(bool enabled);
}
