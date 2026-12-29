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
    bool slotVisible = false;     // f_0263192C(mgr + 0x288, "l_BtnSlot") != 0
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

enum class CardShopMode : uint8_t {
    None = 0,
    Buy = 1,
    Sell = 2,
};

struct CardShopHudState {
    bool active = false;
    CardShopMode mode = CardShopMode::None;
    bool detailsOpen = false;
    bool canCancel = false;
    bool canSecondary = false;   // Buy: Tus cartas (Y); Sell: Repartir (Y)
    bool canDetails = false;     // Buy & Sell: Detalles (X)
    bool canConfirm = false;     // Buy: Comprar (A); Sell: Vender (R / +)
    bool hasFocusCard = false;   // Sell: focused card is unsold & selectable with A
    float confirmX = 0.0f;       // Buy: l_BtnBuy pos; Sell: l_BtnSell pos (1280x720)
    float confirmY = 0.0f;
    bool confirmPosValid = false;
    float focusCardX = 0.0f;     // Sell: focused card pos (1280x720)
    float focusCardY = 0.0f;
};

struct CutoutHudState {
    bool active = false;
    bool tracing = false;
    float scissorsX = 640.0f;
    float scissorsY = 360.0f;
    float stickX = 0.0f;
    float stickY = 0.0f;
};

struct PaperyzeHudState {
    bool active = false;
    bool detailsOpen = false;
    bool canCancel = false;
    bool canDetails = false;
    bool hasFocusCard = false;
    float focusCardX = 0.0f;
    float focusCardY = 0.0f;
};

struct BattleSpinHudState {
    bool active = false;
    bool canPressR = false;  // l_BtnSlotFront ("Frente") or l_BtnSlotSlow ("Lento") active
};

bool help_visible();
bool shop_input(unsigned status);
bool shop_focus(float& x,float& y,float& width,float& height);
int menu_key();
void set_menu_key(int key);
bool battle_hud_state(BattleHudState& out);
bool battle_dialogue(std::string& out);
bool pause_hud_state(PauseHudState& out);
bool card_shop_hud_state(CardShopHudState& out);
bool paperyze_hud_state(PaperyzeHudState& out);
void battle_spin_tick(unsigned slot);
bool battle_spin_hud_state(BattleSpinHudState& out);
bool cutout_hud_state(CutoutHudState& out);
void on_battle_start();
uint32_t battle_epoch();
bool battle_prompts_enabled();
void set_battle_prompts_enabled(bool enabled);
bool battle_dialogue_enabled();
void set_battle_dialogue_enabled(bool enabled);
bool cutout_assist_enabled();
void set_cutout_assist_enabled(bool enabled);
}
