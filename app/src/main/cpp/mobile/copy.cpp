// Share settings: choose how the level can be copied (free, with a password, or not at all).
// GD 2.2 took this option away and uploads every new level as free to copy; the server still stores
// the password the game sends, so we set it before the upload. (The PC version is src/copy.cpp.)
#include "api.hpp"

namespace gdps {
namespace {

constexpr uintptr_t kButtonMenu = 0x228;      // FLAlertLayer::m_buttonMenu
constexpr uintptr_t kMainLayer = 0x248;       // FLAlertLayer::m_mainLayer
constexpr uintptr_t kPassword = 0x3d4;        // GJGameLevel::m_password (seeded: value = [0x3d4] - [0x3d8])
constexpr uintptr_t kPasswordSeed = 0x3d8;
constexpr uintptr_t kInputTextField = 0x240;  // CCTextInputNode::m_textField
constexpr uintptr_t kInputMaxLength = 0x250;  // CCTextInputNode::m_maxLabelLength
constexpr size_t kTextGetString = 0x4e0;      // CCTextFieldTTF::getString in its vtable

// What the server understands: 1 = free copy, 2 = no copying (this mod), 1XXXXXX = password XXXXXX
enum class Copy { Free, Password, Off };

struct State {
    void* level = nullptr;
    Copy mode = Copy::Free;
    int password = 0;
    void* modeLabel = nullptr;
    void* passwordLabel = nullptr;
    void* passwordBox = nullptr;
    void* passwordInput = nullptr;
} g;

int readPassword(void* level) { return field<int>(level, kPassword) - field<int>(level, kPasswordSeed); }
void writePassword(void* level, int value) { field<int>(level, kPassword) = value + field<int>(level, kPasswordSeed); }

void* textInput(const char* placeholder) {
    // bigFont is huge at full size: the box is made twice as big and drawn at half size
    return fn<void* (*)(float, float, const char*, const char*, int, const char*)>(Fn::CCTextInputNode_create)(
        220.f, 60.f, placeholder, "Thonburi", 24, "bigFont.fnt");
}
void setAllowedChars(void* input, const char* chars) {
    TempStr s(chars);
    fn<void (*)(void*, GStr*)>(Fn::CCTextInputNode_setAllowedChars)(input, &s.s);
}
void setInputText(void* input, const char* text) {
    TempStr s(text);
    fn<void (*)(void*, GStr*)>(Fn::CCTextInputNode_setString)(input, &s.s);
}
const char* inputText(void* input) {
    void* textField = field<void*>(input, kInputTextField);
    if (!textField) return nullptr;
    auto getString = *reinterpret_cast<const char* (**)(void*)>(*static_cast<uint8_t**>(textField) + kTextGetString);
    return getString(textField);
}

/** The digits typed in the box, as a password (-1 if there are none). */
int typedPassword() {
    if (!g.passwordInput) return -1;
    const char* text = inputText(g.passwordInput);
    int value = 0, digits = 0;
    for (; text && *text && digits < 6; text++) {
        if (*text >= '0' && *text <= '9') { value = value * 10 + (*text - '0'); digits++; }
    }
    return digits ? value : -1;
}

/** Puts the choice into the level (the password from the box). */
void save() {
    if (!g.level) return;
    int value = 1;
    if (g.mode == Copy::Off) value = 2;
    else if (g.mode == Copy::Password) {
        int typed = typedPassword();
        value = typed >= 0 ? 1000000 + typed : 1; // an empty box means free copy
    }
    writePassword(g.level, value);
}

void apply() {
    if (!g.level) return;
    cc::setString(g.modeLabel, g.mode == Copy::Free ? "Free copy" : g.mode == Copy::Off ? "No copying" : "Password");
    bool show = g.mode == Copy::Password;
    cc::setVisible(g.passwordLabel, show);
    cc::setVisible(g.passwordBox, show);
    cc::setVisible(g.passwordInput, show);
}

void onPrev(void*, void*) {
    g.mode = g.mode == Copy::Free ? Copy::Off : g.mode == Copy::Password ? Copy::Free : Copy::Password;
    apply();
    save();
}
void onNext(void*, void*) {
    g.mode = g.mode == Copy::Free ? Copy::Password : g.mode == Copy::Password ? Copy::Off : Copy::Free;
    apply();
    save();
}

void* arrow(bool left, void* target, void (*callback)(void*, void*)) {
    void* s = cc::sprite("navArrowBtn_001.png");
    if (!s) return nullptr;
    cc::setScale(s, 0.45f);
    if (left) cc::flipX(s, true);
    return cc::button(s, target, reinterpret_cast<const void*>(callback));
}

using Init = bool (*)(void*, void*, void*);
Init init_original = nullptr;

bool init(void* self, void* level, void* shareLayer) {
    if (geodeActive()) return init_original(self, level, shareLayer);
    if (!init_original(self, level, shareLayer)) return false;
    if (!level) return true;

    g = {};
    g.level = level;
    // -1 = new level (GD makes it 1 when the popup closes), 0 = an old level that can't be copied
    int current = readPassword(level);
    if (current == 0 || current == 2) g.mode = Copy::Off;
    else if (current > 1000000 && current <= 1999999) { g.mode = Copy::Password; g.password = current - 1000000; }
    else g.mode = Copy::Free;

    // the popup is 360 x 220 in the middle of the screen; GD's note about 2.2 copying sits at the
    // bottom (the last thing it adds) - our options go there instead
    void* mainLayer = field<void*>(self, kMainLayer);
    if (!mainLayer) return true;
    void* children = cc::getChildren(mainLayer);
    if (unsigned n = cc::count(children)) cc::setVisible(cc::at(children, n - 1), false);

    Size win = cc::winSize();
    float cx = win.width / 2.f, cy = win.height / 2.f;
    float rowY = cy - 52.f, pwY = cy - 80.f;

    void* title = cc::label("Copying", "goldFont.fnt");
    cc::setScale(title, 0.6f);
    cc::setPosition(title, cx - 95.f, rowY);
    cc::addChild(mainLayer, title, 2);

    g.modeLabel = cc::label("Free copy", "bigFont.fnt");
    cc::setScale(g.modeLabel, 0.5f);
    cc::setPosition(g.modeLabel, cx + 35.f, rowY);
    cc::addChild(mainLayer, g.modeLabel, 2);

    // buttons go into the popup's own button menu: menus added later don't get touches in a popup
    void* menu = field<void*>(self, kButtonMenu);
    if (!menu) return true;
    Point menuPos = cc::getPosition(menu);
    auto place = [&](void* b, float x, float y) {
        cc::addChild(menu, b, 0);
        cc::setPosition(b, x - menuPos.x, y - menuPos.y);
    };
    if (void* b = arrow(true, self, &onPrev)) place(b, cx - 40.f, rowY);
    if (void* b = arrow(false, self, &onNext)) place(b, cx + 110.f, rowY);

    g.passwordLabel = cc::label("Password", "goldFont.fnt");
    cc::setScale(g.passwordLabel, 0.6f);
    cc::setPosition(g.passwordLabel, cx - 95.f, pwY);
    cc::addChild(mainLayer, g.passwordLabel, 2);

    // the dark rounded box GD draws behind its text inputs
    if ((g.passwordBox = cc::scale9("square02_small.png"))) {
        cc::setContentSize(g.passwordBox, Size(120.f, 30.f));
        cc::setOpacity9(g.passwordBox, 100);
        cc::setPosition(g.passwordBox, cx + 35.f, pwY);
        cc::addChild(mainLayer, g.passwordBox, 2);
    }
    if ((g.passwordInput = textInput("Type here"))) {
        field<int>(g.passwordInput, kInputMaxLength) = 6;
        setAllowedChars(g.passwordInput, "0123456789");
        if (g.mode == Copy::Password) {
            char text[8];
            snprintf(text, sizeof(text), "%06d", g.password);
            setInputText(g.passwordInput, text);
        }
        cc::setScale(g.passwordInput, 0.5f);
        cc::setPosition(g.passwordInput, cx + 35.f, pwY);
        cc::addChild(mainLayer, g.passwordInput, 3);
    }

    apply(); // the level only changes when the player picks something
    return true;
}

using Close = void (*)(void*, void*);
Close onClose_original = nullptr;

// the back button and the close button both end up here: save what was typed
void onClose(void* self, void* sender) {
    if (geodeActive()) return onClose_original(self, sender);
    if (g.level && g.mode == Copy::Password) save();
    g = {};
    onClose_original(self, sender);
}

}

void setupCopy() {
    hook(Fn::ShareLevelSettingsLayer_init, &init, &init_original);
    hook(Fn::ShareLevelSettingsLayer_onClose, &onClose, &onClose_original);
}

}
