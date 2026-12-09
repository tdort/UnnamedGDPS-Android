// What the mobile mod needs from the game, the same on Android and iOS (both arm64, same object
// layouts). platform_android.cpp and platform_ios.cpp say where things are on each.
// The feature files (copy.cpp, demons.cpp, menu.cpp) only use what's here, so they build unchanged
// for both. They don't use the C++ standard library: the iOS build has none.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace gdps {

// ---- game functions -----------------------------------------------------------------------------

enum class Fn : int {
#define X(name, android, ios) name,
#include "functions.def"
#undef X
    Count
};

/** Where a game function is (null if it couldn't be found). */
void* address(Fn f);

template <class F>
F fn(Fn f) { return reinterpret_cast<F>(address(f)); }

/** Replaces a game function: `detour` runs instead, `original` gets something that runs the real one. */
bool hookRaw(Fn f, void* detour, void** original);
template <class F>
bool hook(Fn f, F detour, F* original) {
    return hookRaw(f, reinterpret_cast<void*>(detour), reinterpret_cast<void**>(original));
}

void log(const char* text);

/** Geode is loaded too. */
bool geodeLoaded();

/**
 * With Geode on, our Geode mod (geode-mod/) does everything and this mod stays out of the way:
 * every replaced function just runs the original. (Checked once: Geode loads before the game runs.)
 */
inline bool geodeActive() {
    static int state = -1;
    if (state < 0) state = geodeLoaded() ? 1 : 0;
    return state == 1;
}

/** Fetches a web page into `out` (zero-terminated). Blocks: only call it from runInBackground. */
bool httpGet(const char* url, char* out, size_t size);
/** Runs `job(arg)` on a new thread. */
void runInBackground(void (*job)(void*), void* arg);
/** Closes the game right away (save first). */
void quitGame();

/** Makes the mod's pictures findable by the game (Android: they're in a folder of their own). */
void prepareResources();

// ---- the game's std::string, as raw bytes -------------------------------------------------------
// (libc++ on both, but Android and iOS lay it out differently)

struct GStr { uint64_t words[3]; };
void strInit(GStr* s, const char* text);  // s is uninitialised storage
void strFree(GStr* s);
const char* strData(const GStr* s);

/** A string made for one call and freed afterwards. */
struct TempStr {
    GStr s;
    explicit TempStr(const char* text) { strInit(&s, text); }
    ~TempStr() { strFree(&s); }
    TempStr(const TempStr&) = delete;
    TempStr& operator=(const TempStr&) = delete;
};

// ---- small libc bits (declared here so the iOS build needs no SDK) ------------------------------

extern "C" {
int snprintf(char*, size_t, const char*, ...);
size_t strlen(const char*);
int strcmp(const char*, const char*);
int strncmp(const char*, const char*, size_t);
void* memcpy(void*, const void*, size_t);
int atoi(const char*);
}

/** Where `needle` starts in `text`, or null. */
inline const char* find(const char* text, const char* needle) {
    size_t n = strlen(needle);
    for (; *text; text++) if (strncmp(text, needle, n) == 0) return text;
    return nullptr;
}

template <class T>
T& field(void* obj, uintptr_t offset) { return *reinterpret_cast<T*>(static_cast<uint8_t*>(obj) + offset); }

// ---- cocos2d ------------------------------------------------------------------------------------

struct Point {
    float x = 0, y = 0;
    Point() = default;
    Point(float x_, float y_) : x(x_), y(y_) {}
    Point(const Point& o) : x(o.x), y(o.y) {} // user-written copy: passed and returned through memory, like cocos2d's
};
struct Size {
    float width = 0, height = 0;
    Size() = default;
    Size(float w, float h) : width(w), height(h) {}
    Size(const Size& o) : width(o.width), height(o.height) {}
};
struct Rect {
    Point origin;
    Size size;
    Rect() = default;
    Rect(const Rect& o) : origin(o.origin), size(o.size) {}
};
struct Color3B { uint8_t r, g, b; };

// A member-function pointer as the game passes it (Itanium ABI): address + this-adjustment
struct MenuHandler { const void* fn; intptr_t adj; };

namespace cc {
    void* director();
    Size winSize();
    void* label(const char* text, const char* font);
    void setString(void* label, const char* text);
    void setColor(void* label, Color3B color);
    void* sprite(const char* frame);  // null if the frame isn't loaded
    void flipX(void* sprite, bool flip);
    void* scale9(const char* file);   // the whole picture, stretchable
    void setOpacity9(void* scale9, uint8_t opacity);
    /** A CCMenuItemSpriteExtra calling callback(target, sender) when pressed. */
    void* button(void* sprite, void* target, const void* callback);

    // CCNode (virtual functions, called through the object)
    void setScale(void* n, float s);
    void setScaleX(void* n, float s);
    void setScaleY(void* n, float s);
    float getScale(void* n);
    void setPosition(void* n, float x, float y);
    Point getPosition(void* n);
    Size getContentSize(void* n);
    void setContentSize(void* n, Size s);
    void setVisible(void* n, bool v);
    void addChild(void* parent, void* child, int z);
    void* getChildren(void* n);
    void* getParent(void* n);
    void removeFromParent(void* n);
    int getTag(void* n);
    void setTag(void* n, int tag);

    // CCArray
    unsigned count(void* array);
    void* at(void* array, unsigned i);
    void push(void* array, void* obj);

    // sprite frames
    bool hasFrame(const char* name);
    void addSpriteFrames(const char* plist);

    void openUrl(const char* url);
}

// ---- features -----------------------------------------------------------------------------------

void setupCopy();
void setupMenu();
void setupDemons();
/** The main menu appeared: check for bans and show the notice (ban.cpp). */
void banOnMenu(void* menuLayer);
/** Loads the Legendary/Mythic faces if they aren't yet (demons.cpp). */
void loadDemonSheet();

/** Called once, when the game is loaded: sets up every feature. */
inline void setupAll() {
    setupCopy();
    setupMenu();
    setupDemons();
}

}
