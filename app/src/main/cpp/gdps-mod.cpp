// Unnamed GDPS additions to the game itself (no Geode needed).
// Loaded by GeometryDashActivity right after Geometry Dash's own library.
//
// Share level settings: choose how the level can be copied (free, with a password, or not at
// all). GD 2.2 took this option away and uploads every new level as free to copy; the server
// still stores the password the game sends, so we set it before the upload.
//
// The game library exports its functions, so everything is looked up by name with dlsym.
#include <jni.h>
#include <dlfcn.h>
#include <link.h>
#include <sys/mman.h>
#include <unistd.h>
#include <android/log.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>

#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "UnnamedGDPS", __VA_ARGS__)

#if defined(__aarch64__)

namespace {

// ---- finding the game -----------------------------------------------------------------------

void* g_game = nullptr;

int findGame(dl_phdr_info* info, size_t, void* out) {
    if (info->dlpi_name && std::strstr(info->dlpi_name, "libcocos2dcpp.so")) {
        *static_cast<const char**>(out) = info->dlpi_name;
        return 1;
    }
    return 0;
}

template <class F>
F sym(const char* name) {
    return reinterpret_cast<F>(g_game ? dlsym(g_game, name) : nullptr);
}

// ---- a tiny arm64 hook --------------------------------------------------------------------------
// Replaces the first 4 instructions of a function with a jump to ours. The 4 instructions are
// copied to a trampoline (followed by a jump back) so the original can still be called. Only safe
// if none of those instructions depend on where they are, which hook() checks.

bool isPcRelative(std::uint32_t ins) {
    if ((ins & 0x1f000000) == 0x10000000) return true; // adr / adrp
    if ((ins & 0x7c000000) == 0x14000000) return true; // b / bl
    if ((ins & 0xfe000000) == 0x54000000) return true; // b.cond
    if ((ins & 0x7e000000) == 0x34000000) return true; // cbz / cbnz
    if ((ins & 0x7e000000) == 0x36000000) return true; // tbz / tbnz
    if ((ins & 0x3b000000) == 0x18000000) return true; // ldr (literal)
    return false;
}

bool protect(void* address, size_t size, int prot) {
    auto page = static_cast<std::uintptr_t>(getpagesize());
    auto start = reinterpret_cast<std::uintptr_t>(address) & ~(page - 1);
    auto end = (reinterpret_cast<std::uintptr_t>(address) + size + page - 1) & ~(page - 1);
    return mprotect(reinterpret_cast<void*>(start), end - start, prot) == 0;
}

void writeJump(std::uint32_t* at, void* to) {
    at[0] = 0x58000051; // ldr x17, #8
    at[1] = 0xd61f0220; // br x17
    std::memcpy(at + 2, &to, sizeof(to));
}

template <class F>
bool hook(const char* name, F detour, F* original) {
    auto* target = sym<std::uint32_t*>(name);
    if (!target) { LOG("hook: %s not found", name); return false; }
    for (int i = 0; i < 4; i++) {
        if (isPcRelative(target[i])) { LOG("hook: %s can't be hooked safely", name); return false; }
    }

    // trampoline: the 4 original instructions, then jump back to the rest of the function
    auto* tramp = static_cast<std::uint32_t*>(mmap(nullptr, 32, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    if (tramp == MAP_FAILED) return false;
    std::memcpy(tramp, target, 16);
    writeJump(tramp + 4, target + 4);
    __builtin___clear_cache(reinterpret_cast<char*>(tramp), reinterpret_cast<char*>(tramp + 8));
    if (!protect(tramp, 32, PROT_READ | PROT_EXEC)) return false;

    // the function itself jumps to ours
    bool rwx = protect(target, 16, PROT_READ | PROT_WRITE | PROT_EXEC);
    if (!rwx && !protect(target, 16, PROT_READ | PROT_WRITE)) { LOG("hook: can't write %s", name); return false; }
    writeJump(target, reinterpret_cast<void*>(detour));
    protect(target, 16, PROT_READ | PROT_EXEC);
    __builtin___clear_cache(reinterpret_cast<char*>(target), reinterpret_cast<char*>(target + 4));

    *original = reinterpret_cast<F>(tramp);
    return true;
}

// ---- cocos2d / GD helpers -----------------------------------------------------------------------

// CCSize has a user-written copy constructor, so it's returned through memory (like the game does)
struct Size {
    float width = 0, height = 0;
    Size() = default;
    Size(const Size& o) : width(o.width), height(o.height) {}
};

// A member-function pointer as the game passes it (Itanium ABI): address + this-adjustment
struct MenuHandler { void (*fn)(void*, void*); std::intptr_t adj; };

struct Api {
    void* (*director)();
    Size (*winSize)(void*);
    void* (*label)(const char*, const char*);
    void (*setString)(void*, const char*);
    void (*labelScale)(void*, float);
    void (*setVisible)(void*, bool);
    void (*addChild)(void*, void*, int);
    void (*setPosition)(void*, float, float);
    void* (*menu)();
    void* (*sprite)(const char*);
    void (*spriteScale)(void*, float);
    void (*flipX)(void*, bool);
    void* (*getChildren)(void*);
    void* (*lastObject)(void*);
    void* (*button)(void*, void*, void*, MenuHandler);
    const float* (*getPosition)(void*);
} api;

bool loadApi() {
    api.director = sym<decltype(api.director)>("_ZN7cocos2d10CCDirector14sharedDirectorEv");
    api.winSize = sym<decltype(api.winSize)>("_ZN7cocos2d10CCDirector10getWinSizeEv");
    api.label = sym<decltype(api.label)>("_ZN7cocos2d13CCLabelBMFont6createEPKcS2_");
    api.setString = sym<decltype(api.setString)>("_ZN7cocos2d13CCLabelBMFont9setStringEPKc");
    api.labelScale = sym<decltype(api.labelScale)>("_ZN7cocos2d13CCLabelBMFont8setScaleEf");
    api.setVisible = sym<decltype(api.setVisible)>("_ZN7cocos2d6CCNode10setVisibleEb");
    api.addChild = sym<decltype(api.addChild)>("_ZN7cocos2d6CCNode8addChildEPS0_i");
    api.setPosition = sym<decltype(api.setPosition)>("_ZN7cocos2d6CCNode11setPositionEff");
    api.menu = sym<decltype(api.menu)>("_ZN7cocos2d6CCMenu6createEv");
    api.sprite = sym<decltype(api.sprite)>("_ZN7cocos2d8CCSprite25createWithSpriteFrameNameEPKc");
    api.spriteScale = sym<decltype(api.spriteScale)>("_ZN7cocos2d8CCSprite8setScaleEf");
    api.flipX = sym<decltype(api.flipX)>("_ZN7cocos2d8CCSprite8setFlipXEb");
    api.getChildren = sym<decltype(api.getChildren)>("_ZN7cocos2d6CCNode11getChildrenEv");
    api.lastObject = sym<decltype(api.lastObject)>("_ZN7cocos2d7CCArray10lastObjectEv");
    api.getPosition = sym<decltype(api.getPosition)>("_ZN7cocos2d6CCNode11getPositionEv");
    api.button = sym<decltype(api.button)>("_ZN21CCMenuItemSpriteExtra6createEPN7cocos2d6CCNodeES2_PNS0_8CCObjectEMS3_FvS4_E");

    void** all = reinterpret_cast<void**>(&api);
    for (size_t i = 0; i < sizeof(api) / sizeof(void*); i++) {
        if (!all[i]) { LOG("missing game function #%zu", i); return false; }
    }
    return true;
}

template <class T>
T& field(void* obj, std::uintptr_t offset) {
    return *reinterpret_cast<T*>(static_cast<std::uint8_t*>(obj) + offset);
}

// ---- copy settings ------------------------------------------------------------------------------

constexpr std::uintptr_t kMainLayer = 0x248;     // FLAlertLayer::m_mainLayer
constexpr std::uintptr_t kButtonMenu = 0x228;    // FLAlertLayer::m_buttonMenu
constexpr std::uintptr_t kPassword = 0x3d4;     // GJGameLevel::m_password (seeded: value = [0x3d4] - [0x3d8])
constexpr std::uintptr_t kPasswordSeed = 0x3d8;

// What the server understands: 1 = free copy, 2 = no copying (this mod), 1XXXXXX = password XXXXXX
enum class Copy { Free, Password, Off };

struct State {
    void* level = nullptr;
    Copy mode = Copy::Free;
    int password = 0;
    void* modeLabel = nullptr;
    void* passwordLabel = nullptr;
    void* passwordButton = nullptr;
} g;

int readPassword(void* level) { return field<int>(level, kPassword) - field<int>(level, kPasswordSeed); }
void writePassword(void* level, int value) { field<int>(level, kPassword) = value + field<int>(level, kPasswordSeed); }

int randomPassword() {
    static std::mt19937 rng{std::random_device{}()};
    return std::uniform_int_distribution<int>(1, 999999)(rng);
}

void apply(bool write = true) {
    if (!g.level) return;
    if (write) writePassword(g.level, g.mode == Copy::Free ? 1 : g.mode == Copy::Off ? 2 : 1000000 + g.password);

    api.setString(g.modeLabel, g.mode == Copy::Free ? "Free copy" : g.mode == Copy::Off ? "No copying" : "Password");
    char text[32];
    std::snprintf(text, sizeof(text), "Password: %06d", g.password);
    api.setString(g.passwordLabel, text);
    api.setVisible(g.passwordLabel, g.mode == Copy::Password);
    api.setVisible(g.passwordButton, g.mode == Copy::Password);
}

void onPrev(void*, void*) {
    g.mode = g.mode == Copy::Free ? Copy::Off : g.mode == Copy::Password ? Copy::Free : Copy::Password;
    if (g.mode == Copy::Password && g.password == 0) g.password = randomPassword();
    apply();
}
void onNext(void*, void*) {
    g.mode = g.mode == Copy::Free ? Copy::Password : g.mode == Copy::Password ? Copy::Off : Copy::Free;
    if (g.mode == Copy::Password && g.password == 0) g.password = randomPassword();
    apply();
}
void onNewPassword(void*, void*) {
    g.password = randomPassword();
    apply();
}

void* button(const char* frame, float scale, bool flip, void* target, void (*callback)(void*, void*)) {
    void* sprite = api.sprite(frame);
    if (!sprite) return nullptr;
    api.spriteScale(sprite, scale);
    if (flip) api.flipX(sprite, true);
    return api.button(sprite, nullptr, target, MenuHandler{callback, 0});
}

using Init = bool (*)(void*, void*, void*);
Init ShareLevelSettingsLayer_init_original = nullptr;

bool ShareLevelSettingsLayer_init(void* self, void* level, void* shareLayer) {
    if (!ShareLevelSettingsLayer_init_original(self, level, shareLayer)) return false;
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
    if (void* children = api.getChildren(mainLayer)) {
        if (void* note = api.lastObject(children)) api.setVisible(note, false);
    }

    Size win = api.winSize(api.director());
    float cx = win.width / 2.f, cy = win.height / 2.f;
    float rowY = cy - 52.f, pwY = cy - 80.f;

    void* title = api.label("Copying", "goldFont.fnt");
    api.labelScale(title, 0.6f);
    api.setPosition(title, cx - 95.f, rowY);
    api.addChild(mainLayer, title, 2);

    g.modeLabel = api.label("Free copy", "bigFont.fnt");
    api.labelScale(g.modeLabel, 0.5f);
    api.setPosition(g.modeLabel, cx + 35.f, rowY);
    api.addChild(mainLayer, g.modeLabel, 2);

    // buttons go into the popup's own button menu: menus added later don't get touches in a popup
    void* menu = field<void*>(self, kButtonMenu);
    if (!menu) return true;
    const float* menuPos = api.getPosition(menu);
    auto place = [&](void* b, float x, float y) {
        api.addChild(menu, b, 0);
        api.setPosition(b, x - menuPos[0], y - menuPos[1]);
    };
    if (void* b = button("navArrowBtn_001.png", 0.45f, true, self, &onPrev)) place(b, cx - 40.f, rowY);
    if (void* b = button("navArrowBtn_001.png", 0.45f, false, self, &onNext)) place(b, cx + 110.f, rowY);

    g.passwordLabel = api.label("Password: 000000", "bigFont.fnt");
    api.labelScale(g.passwordLabel, 0.4f);
    api.setPosition(g.passwordLabel, cx - 10.f, pwY);
    api.addChild(mainLayer, g.passwordLabel, 2);

    if ((g.passwordButton = button("GJ_updateBtn_001.png", 0.45f, false, self, &onNewPassword))) {
        place(g.passwordButton, cx + 95.f, pwY);
    }

    apply(false); // only change the level when the player picks something
    return true;
}

void setup() {
    const char* path = nullptr;
    dl_iterate_phdr(&findGame, &path);
    if (!path) { LOG("game library isn't loaded"); return; }
    g_game = dlopen(path, RTLD_NOW | RTLD_NOLOAD);
    if (!g_game) { LOG("can't open %s", path); return; }

    if (!loadApi()) return;

    if (hook("_ZN23ShareLevelSettingsLayer4initEP11GJGameLevelP15ShareLevelLayer",
             &ShareLevelSettingsLayer_init, &ShareLevelSettingsLayer_init_original)) {
        LOG("copy settings ready");
    }
}

}

#endif

extern "C" JNIEXPORT jint JNI_OnLoad(JavaVM*, void*) {
#if defined(__aarch64__)
    setup();
#endif
    return JNI_VERSION_1_6;
}
