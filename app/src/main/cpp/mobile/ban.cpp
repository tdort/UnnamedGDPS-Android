// Ban notice: when the main menu first shows, ask the server whether this player is banned
// (unnamedBanStatus.php) and say so in a popup.
//   IP ban:       Quit / Appeal (the popup comes back if closed any other way)
//   account ban:  Quit / Continue / Appeal (levels can still be played and downloaded)
//   smaller bans: a note saying what's limited
// Appeal opens the appeal page in the browser and closes the game. (The PC version is src/bans.cpp.)
#include "api.hpp"

namespace gdps {
namespace {

constexpr const char* kStatusURL = "https://unnamedgdps.cc.cd/unnamedBanStatus.php";
constexpr uintptr_t kAccountID = 0x160;        // GJAccountManager::m_accountID
constexpr uintptr_t kAlertButtonMenu = 0x228;  // FLAlertLayer::m_buttonMenu

// ---- the answer from the server ---------------------------------------------------------------

enum class Kind { None, Account, IP };

struct Status {
    Kind kind = Kind::None;
    char name[64] = {};
    char reason[256] = {};
    char ends[48] = {};
    char appeal[256] = {};
    char limits[256] = {};
};

Status g_status;
int g_state = 0; // 0 = not asked, 1 = asking, 2 = answered (written by the background thread)
int g_accountID = 0;

int loadState() { return __atomic_load_n(&g_state, __ATOMIC_ACQUIRE); }

void copyValue(char* out, size_t size, const char* from, const char* end) {
    size_t n = static_cast<size_t>(end - from);
    if (n >= size) n = size - 1;
    memcpy(out, from, n);
    out[n] = 0;
}

void parse(const char* text, Status& s) {
    while (text && *text) {
        const char* end = text;
        while (*end && *end != '\n') end++;
        const char* eq = text;
        while (eq < end && *eq != '=') eq++;
        if (eq < end) {
            auto key = [&](const char* k) { size_t n = strlen(k); return static_cast<size_t>(eq - text) == n && strncmp(text, k, n) == 0; };
            const char* v = eq + 1;
            if (key("ban")) s.kind = strncmp(v, "ip", 2) == 0 ? Kind::IP : strncmp(v, "account", 7) == 0 ? Kind::Account : Kind::None;
            else if (key("name")) copyValue(s.name, sizeof(s.name), v, end);
            else if (key("reason")) copyValue(s.reason, sizeof(s.reason), v, end);
            else if (key("ends")) copyValue(s.ends, sizeof(s.ends), v, end);
            else if (key("appeal")) copyValue(s.appeal, sizeof(s.appeal), v, end);
            else if (key("limits")) copyValue(s.limits, sizeof(s.limits), v, end);
        }
        text = *end ? end + 1 : nullptr;
    }
}

void fetch(void*) {
    char url[160];
    snprintf(url, sizeof(url), "%s?accountID=%d", kStatusURL, g_accountID);
    static char response[2048];
    Status s;
    if (httpGet(url, response, sizeof(response)) && strncmp(response, "ban=", 4) == 0) parse(response, s);
    g_status = s; // an unanswered request counts as "not banned"
    __atomic_store_n(&g_state, 2, __ATOMIC_RELEASE);
}

// ---- the popup --------------------------------------------------------------------------------

bool g_shown = false;      // shown (or nothing to show) this launch
void* g_alert = nullptr;   // the IP ban popup, to bring it back if it's closed
float g_quitIn = -1.f;     // seconds until the game closes (after Appeal, so the browser can open first)

void quitNow() {
    void* app = fn<void* (*)()>(Fn::CCApplication_sharedApplication)();
    if (app) fn<void (*)(void*, bool)>(Fn::AppDelegate_trySaveGame)(app, true);
    quitGame();
}

void appeal() {
    cc::openUrl(g_status.appeal[0] ? g_status.appeal : "https://unnamedgdps.cc.cd/appeal/");
    g_quitIn = 1.5f;
}
void onAppeal(void*, void*) { appeal(); }

// FLAlertLayerProtocol: an object whose first word is a vtable with FLAlert_Clicked in slot 0
void alertClicked(void*, void*, bool btn2);
void* const kDelegateVtable[] = {reinterpret_cast<void*>(&alertClicked)};
struct Delegate { void* const* vtable; } g_delegate{kDelegateVtable};

void alertClicked(void*, void*, bool btn2) {
    if (g_status.kind == Kind::IP) {
        if (btn2) appeal();
        else quitNow();
    } else if (g_status.kind == Kind::Account) {
        if (!btn2) quitNow(); // btn2 = Continue
    }
}

/** A button like GD's: the yellow rounded box with gold text. */
void* textButton(const char* text, void* target, const void* callback) {
    void* box = cc::scale9("GJ_button_01.png");
    void* label = cc::label(text, "goldFont.fnt");
    if (!box || !label) return nullptr;
    cc::setScale(label, 0.8f);
    Size labelSize = cc::getContentSize(label);
    Size size(labelSize.width * 0.8f + 24.f, 30.f);
    cc::setContentSize(box, size);
    cc::setPosition(label, size.width / 2.f, size.height / 2.f + 1.f);
    cc::addChild(box, label, 1);
    return cc::button(box, target, callback);
}

void* showAlert(const char* title, const char* text, const char* btn1, const char* btn2, float width) {
    TempStr desc(text);
    using Create = void* (*)(void*, const char*, GStr*, const char*, const char*, float);
    void* alert = fn<Create>(Fn::FLAlertLayer_create)(&g_delegate, title, &desc.s, btn1, btn2, width);
    if (alert) fn<void (*)(void*)>(Fn::FLAlertLayer_show)(alert);
    return alert;
}

/** Spreads the buttons of the popup's button menu evenly in one row (keeping their height). */
void spreadButtons(void* alert) {
    void* menu = field<void*>(alert, kAlertButtonMenu);
    void* children = cc::getChildren(menu);
    unsigned n = cc::count(children);
    if (n < 2) return;
    float widths[8], total = 0.f;
    if (n > 8) n = 8;
    for (unsigned i = 0; i < n; i++) {
        void* b = cc::at(children, i);
        widths[i] = cc::getContentSize(b).width * cc::getScale(b);
        total += widths[i];
    }
    constexpr float gap = 12.f;
    total += gap * (n - 1);
    float y = cc::getPosition(cc::at(children, 0)).y;
    float x = -total / 2.f;
    for (unsigned i = 0; i < n; i++) {
        cc::setPosition(cc::at(children, i), x + widths[i] / 2.f, y);
        x += widths[i] + gap;
    }
}

void showStatus() {
    const Status& s = g_status;
    char text[900];
    if (s.kind == Kind::IP) {
        snprintf(text, sizeof(text),
                 "Your <cr>IP address</c> is banned from Unnamed GDPS.\n"
                 "<cy>Reason:</c> %s\n<cy>Ends:</c> %s\n\n"
                 "If you think this is a mistake, you can appeal.",
                 s.reason[0] ? s.reason : "none given", s.ends);
        g_alert = showAlert("Banned", text, "Quit", "Appeal", 380.f);
    } else if (s.kind == Kind::Account) {
        snprintf(text, sizeof(text),
                 "The account <cy>%s</c> is banned.\n"
                 "<cy>Reason:</c> %s\n<cy>Ends:</c> %s\n\n"
                 "You can still play and download levels, but not use your account.",
                 s.name[0] ? s.name : "you're logged in to", s.reason[0] ? s.reason : "none given", s.ends);
        void* alert = showAlert("Banned", text, "Quit", "Continue", 380.f);
        if (alert) {
            if (void* b = textButton("Appeal", alert, reinterpret_cast<const void*>(&onAppeal))) {
                cc::addChild(field<void*>(alert, kAlertButtonMenu), b, 0);
                spreadButtons(alert);
            }
        }
    } else if (s.limits[0]) {
        snprintf(text, sizeof(text), "A moderator has limited some things for you:\n<cy>%s</c>", s.limits);
        showAlert("Limited", text, "OK", nullptr, 340.f);
    }
}

/** Whether `node` is one of `parent`'s children (compares pointers only). */
bool hasChild(void* parent, void* node) {
    void* children = cc::getChildren(parent);
    for (unsigned i = 0; i < cc::count(children); i++) if (cc::at(children, i) == node) return true;
    return false;
}

// Runs every 0.25 s on the main menu (cocos stops it when the menu goes away)
void tick(void* menuLayer, float dt) {
    if (g_quitIn >= 0.f) {
        g_quitIn -= dt;
        if (g_quitIn < 0.f) quitNow();
        return;
    }
    if (loadState() != 2) return;
    if (!g_shown) {
        g_shown = true;
        showStatus();
        return;
    }
    // an IP ban leaves only Quit or Appeal: bring the popup back if it was closed another way
    if (g_status.kind == Kind::IP) {
        void* scene = cc::getParent(menuLayer);
        if (scene && !hasChild(scene, g_alert)) showStatus();
    }
}

}

void banOnMenu(void* menuLayer) {
    if (g_state == 0) {
        g_state = 1;
        void* am = fn<void* (*)()>(Fn::GJAccountManager_sharedState)();
        g_accountID = am ? field<int>(am, kAccountID) : 0;
        runInBackground(&fetch, nullptr);
    }
    if (g_shown && g_status.kind != Kind::IP && g_quitIn < 0.f) return;
    using Schedule = void (*)(void*, MenuHandler, float);
    fn<Schedule>(Fn::CCNode_schedule)(menuLayer, MenuHandler{reinterpret_cast<const void*>(&tick), 0}, 0.25f);
}

}
