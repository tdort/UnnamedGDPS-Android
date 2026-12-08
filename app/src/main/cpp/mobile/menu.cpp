// Main menu: RobTop's logo and socials move into a Credits popup, opened by a new button in the
// middle of the bottom row. (The PC version is src/main.cpp.)
#include "api.hpp"

namespace gdps {
namespace {

constexpr const char* kServerName = "Unnamed GDPS";
constexpr const char* kServerOwner = "tdort";
constexpr const char* kServerDiscord = "https://discord.gg/Heaj6rk6aB";

constexpr uintptr_t kAlertButtonMenu = 0x228; // FLAlertLayer::m_buttonMenu
constexpr uintptr_t kAlertHeight = 0x28c;     // FLAlertLayer::m_height

// ---- which main menu button is which --------------------------------------------------------------
// While MenuLayer::init runs we note the buttons by the function each one calls.

struct MenuButtons {
    void* achievements = nullptr;
    void* options = nullptr;
    void* stats = nullptr;
    void* newgrounds = nullptr;
    void* facebook = nullptr; // its parent menu also holds the RobTop logo and the other socials
};

bool g_inMenuInit = false;
MenuButtons g_buttons;
void* g_menuLayer = nullptr;

using ButtonCreate = void* (*)(void*, void*, void*, MenuHandler);
ButtonCreate buttonCreate_original = nullptr;

void* buttonCreate(void* sprite, void* selected, void* target, MenuHandler callback) {
    void* item = buttonCreate_original(sprite, selected, target, callback);
    if (g_inMenuInit && item) {
        auto is = [&](Fn f) { return callback.fn == address(f); };
        if (is(Fn::MenuLayer_onAchievements)) g_buttons.achievements = item;
        else if (is(Fn::MenuLayer_onOptions)) g_buttons.options = item;
        else if (is(Fn::MenuLayer_onStats)) g_buttons.stats = item;
        else if (is(Fn::MenuLayer_onNewgrounds)) g_buttons.newgrounds = item;
        else if (is(Fn::MenuLayer_onFacebook)) g_buttons.facebook = item;
    }
    return item;
}

// ---- Credits popup --------------------------------------------------------------------------------

void onServerDiscord(void*, void*) { cc::openUrl(kServerDiscord); }

struct RowButton { const char* frame; void* target; const void* callback; };

/** Adds a row of buttons to the popup's button menu, centred at screen height `y`. */
void addButtonRow(void* alert, const RowButton* buttons, int n, float y) {
    void* menu = field<void*>(alert, kAlertButtonMenu);
    if (!menu) return;
    Size win = cc::winSize();
    Point menuPos = cc::getPosition(menu);
    constexpr float spacing = 34.f;
    for (int i = 0; i < n; i++) {
        void* s = cc::sprite(buttons[i].frame);
        if (!s) continue;
        cc::setScale(s, 0.8f);
        void* b = cc::button(s, buttons[i].target, buttons[i].callback);
        if (!b) continue;
        cc::addChild(menu, b, 0);
        float x = win.width / 2.f + (static_cast<float>(i) - (n - 1) / 2.f) * spacing;
        cc::setPosition(b, x - menuPos.x, y - menuPos.y); // inside the menu, relative to it
    }
}

void onCredits(void*, void*) {
    // Six lines: each credit is followed by two empty lines where its buttons go.
    constexpr int kLines = 6;
    char text[512];
    snprintf(text, sizeof(text),
             "<cy>Geometry Dash</c> is made by <cg>RobTop Games</c>.\n \n \n"
             "<cl>%s</c> is made by <co>%s</c>.\n \n ",
             kServerName, kServerOwner);

    TempStr desc(text);
    using Create = void* (*)(void*, const char*, GStr*, const char*, const char*, float);
    void* alert = fn<Create>(Fn::FLAlertLayer_create)(nullptr, "Credits", &desc.s, "OK", nullptr, 360.f);
    if (!alert) return;

    // FLAlertLayer makes the popup 120 units taller than its text and centres the text 5 above the middle
    Size win = cc::winSize();
    float height = field<float>(alert, kAlertHeight);
    float textHeight = height - 120.f;
    float lineHeight = textHeight / kLines;
    float textTop = win.height / 2.f + 5.f + textHeight / 2.f;
    auto lineY = [&](float line) { return textTop - (line + 0.5f) * lineHeight; };

    // under RobTop's line: his socials, using the game's own buttons and links
    if (g_menuLayer) {
        RowButton robtop[] = {
            {"gj_fbIcon_001.png", g_menuLayer, address(Fn::MenuLayer_onFacebook)},
            {"gj_twIcon_001.png", g_menuLayer, address(Fn::MenuLayer_onTwitter)},
            {"gj_ytIcon_001.png", g_menuLayer, address(Fn::MenuLayer_onYouTube)},
            {"gj_twitchIcon_001.png", g_menuLayer, address(Fn::MenuLayer_onTwitch)},
            {"gj_discordIcon_001.png", g_menuLayer, address(Fn::MenuLayer_onDiscord)},
        };
        addButtonRow(alert, robtop, 5, lineY(1.5f));
    }

    // under the server's line: its Discord
    RowButton server[] = {{"gj_discordIcon_001.png", alert, reinterpret_cast<const void*>(&onServerDiscord)}};
    addButtonRow(alert, server, 1, lineY(4.5f));

    fn<void (*)(void*)>(Fn::FLAlertLayer_show)(alert);
}

// ---- MenuLayer::init ------------------------------------------------------------------------------

using MenuInit = bool (*)(void*);
MenuInit menuInit_original = nullptr;

bool menuInit(void* self) {
    g_buttons = {};
    g_inMenuInit = true;
    bool ok = menuInit_original(self);
    g_inMenuInit = false;
    if (!ok) return false;
    g_menuLayer = self;
    loadDemonSheet(); // the main menu comes back after every texture reload

    // Geode (and its node IDs) expects GD's own menu layout; changing it crashes Geode. Credits stay on PC.
    if (geodeLoaded()) {
        banOnMenu(self);
        return true;
    }

    // 1) remove RobTop's logo and social buttons from the bottom left (they move into Credits)
    if (g_buttons.facebook) {
        if (void* socialMenu = cc::getParent(g_buttons.facebook)) cc::removeFromParent(socialMenu);
    }

    // 2) add a Credits button in the middle of the bottom row
    if (g_buttons.achievements && g_buttons.options && g_buttons.stats) {
        void* bottomMenu = cc::getParent(g_buttons.options);
        void* s = cc::sprite("communityCreditsBtn_001.png");
        if (bottomMenu && s) {
            cc::setScale(s, 1.2f); // same size as the other round buttons
            if (void* credits = cc::button(s, self, reinterpret_cast<const void*>(&onCredits))) {
                cc::addChild(bottomMenu, credits, 0);

                void* row[5] = {g_buttons.achievements, g_buttons.options, credits, g_buttons.stats, g_buttons.newgrounds};
                int n = g_buttons.newgrounds ? 5 : 4;
                Point a = cc::getPosition(g_buttons.achievements);
                Point b = cc::getPosition(g_buttons.options);
                float spacing = b.x - a.x;
                for (int i = 0; i < n; i++) {
                    cc::setPosition(row[i], (static_cast<float>(i) - (n - 1) / 2.f) * spacing, a.y);
                }
            }
        }
    }
    banOnMenu(self);
    return true;
}

}

void setupMenu() {
    hook(Fn::CCMenuItemSpriteExtra_create, &buttonCreate, &buttonCreate_original);
    hook(Fn::MenuLayer_init, &menuInit, &menuInit_original);
}

}
