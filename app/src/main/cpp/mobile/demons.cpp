// Two extra demon difficulties: Legendary (between Insane and Extreme) and Mythic (above Extreme).
// (The PC version is src/demons.cpp; the numbers are explained there.)
//   level data (key 43):   Legendary = 7,  Mythic = 8
//   sprite frame number:   Legendary = 11, Mythic = 12
//   search demonFilter:    Legendary = 6,  Mythic = 7
//   demon rating:          Legendary = 6,  Mythic = 7
// Faces live in UnnamedGDPSSheet(-hd/-uhd).plist/png, shipped next to the game's own resources.
#include "api.hpp"

namespace gdps {
namespace {

constexpr int kLegendaryData = 7, kMythicData = 8;     // key 43
constexpr int kLegendaryFrame = 11, kMythicFrame = 12; // difficulty_XX_
constexpr int kLegendaryRate = 6, kMythicRate = 7;     // rating / demonFilter

// object layouts on Android and iOS
constexpr uintptr_t kLevelDemonA = 0x3a4, kLevelDemonB = 0x3a8; // GJGameLevel: seeded "is demon"
constexpr uintptr_t kLevelDemonDifficulty = 0x3b0;
constexpr uintptr_t kLevelCellLevel = 0x230;
constexpr uintptr_t kLevelInfoLevel = 0x1f8;
constexpr uintptr_t kAlertButtonMenu = 0x228;
constexpr uintptr_t kAlertMainLayer = 0x248;
constexpr uintptr_t kDemonFilterItems = 0x298;
constexpr uintptr_t kRateDemonItems = 0x2b8;
constexpr uintptr_t kSearchDemonFilter = 0x1a0;

float absf(float v) { return v < 0 ? -v : v; }

void frameName(char* out, size_t size, int frame, bool longName) {
    snprintf(out, size, "difficulty_%02d_%s", frame, longName ? "btn2_001.png" : "btn_001.png");
}

// ---- which level is being drawn ---------------------------------------------------------------
// GD turns a level's demon type into a face number inline (unknown types become Hard Demon),
// so while a level cell / level page is being set up we remember the level and fix the face.

int g_contextDemon = -1;

int demonOf(void* level) {
    if (!level) return -1;
    if (field<int>(level, kLevelDemonA) - field<int>(level, kLevelDemonB) != 1) return -1;
    return field<int>(level, kLevelDemonDifficulty);
}

struct DemonContext {
    int saved;
    explicit DemonContext(void* level) : saved(g_contextDemon) { g_contextDemon = demonOf(level); }
    ~DemonContext() { g_contextDemon = saved; }
};

using VoidMember = void (*)(void*);
VoidMember loadCustomLevelCell_original = nullptr;
VoidMember setupLevelInfo_original = nullptr;
VoidMember updateLabelValues_original = nullptr;

void loadCustomLevelCell(void* self) {
    if (geodeActive()) return loadCustomLevelCell_original(self);
    DemonContext ctx(field<void*>(self, kLevelCellLevel));
    loadCustomLevelCell_original(self);
}
void setupLevelInfo(void* self) {
    if (geodeActive()) return setupLevelInfo_original(self);
    DemonContext ctx(field<void*>(self, kLevelInfoLevel));
    setupLevelInfo_original(self);
}
void updateLabelValues(void* self) {
    if (geodeActive()) return updateLabelValues_original(self);
    DemonContext ctx(field<void*>(self, kLevelInfoLevel));
    updateLabelValues_original(self);
}

// GJDifficultySprite::getDifficultyFrame(int difficulty, GJDifficultyName name) -> "difficulty_XX_btn(2)_001.png"
using GetDifficultyFrame = GStr (*)(int, int);
GetDifficultyFrame getDifficultyFrame_original = nullptr;

GStr getDifficultyFrame(int difficulty, int name) {
    if (geodeActive()) return getDifficultyFrame_original(difficulty, name);
    if (difficulty == 6 && g_contextDemon == kLegendaryData) difficulty = kLegendaryFrame;
    else if (difficulty == 6 && g_contextDemon == kMythicData) difficulty = kMythicFrame;

    if (difficulty == kLegendaryFrame || difficulty == kMythicFrame) {
        loadDemonSheet();
        char buf[64];
        frameName(buf, sizeof(buf), difficulty, name == 1);
        GStr out;
        strInit(&out, buf);
        return out;
    }
    return getDifficultyFrame_original(difficulty, name);
}

// ---- helpers for the popups ---------------------------------------------------------------------

constexpr int kMaxRow = 12;

/** Re-centres a row of menu items (in menu space) and widens the popup's background if needed. */
void layoutRow(void* alert, void** items, int n, float centerX, float y, float gap, float minBgWidth) {
    float widths[kMaxRow];
    float total = 0.f;
    for (int i = 0; i < n; i++) {
        widths[i] = cc::getContentSize(items[i]).width * cc::getScale(items[i]);
        total += widths[i];
    }
    total += gap * (n - 1);
    float x = centerX - total / 2.f;
    for (int i = 0; i < n; i++) {
        cc::setPosition(items[i], x + widths[i] / 2.f, y);
        x += widths[i] + gap;
    }

    // the background is the first thing these popups add to their main layer
    void* mainLayer = field<void*>(alert, kAlertMainLayer);
    void* children = mainLayer ? cc::getChildren(mainLayer) : nullptr;
    if (cc::count(children) > 0) {
        void* bg = cc::at(children, 0);
        Size size = cc::getContentSize(bg);
        float wanted = total + 50.f;
        if (wanted > size.width && wanted > minBgWidth) cc::setContentSize(bg, Size(wanted, size.height));
    }
}

int arrayItems(void* array, void** out) {
    int n = 0;
    for (unsigned i = 0; i < cc::count(array) && n < kMaxRow - 2; i++) out[n++] = cc::at(array, i);
    return n;
}

void* addRatingItem(void* alert, void* array, int frame, int tag, Fn selectRating, float scale) {
    char name[64];
    frameName(name, sizeof(name), frame, true);
    void* s = cc::sprite(name);
    if (!s) return nullptr;
    cc::setScale(s, scale);
    void* item = cc::button(s, alert, address(selectRating));
    if (!item) return nullptr;
    cc::setTag(item, tag);
    cc::addChild(field<void*>(alert, kAlertButtonMenu), item, 0);
    cc::push(array, item);
    return item;
}

/** Puts `item` right after `after` (or at the end). */
void insertAfter(void** v, int& n, void* after, void* item) {
    int at = n;
    for (int i = 0; i < n; i++) if (v[i] == after) { at = i + 1; break; }
    for (int i = n; i > at; i--) v[i] = v[i - 1];
    v[at] = item;
    n++;
}

void* findByTag(void** v, int n, int tag) {
    for (int i = 0; i < n; i++) if (cc::getTag(v[i]) == tag) return v[i];
    return nullptr;
}

// ---- Demon Filter (search) ----------------------------------------------------------------------

using BoolMember = bool (*)(void*);
BoolMember demonFilterInit_original = nullptr;

int savedDemonFilter() {
    void* glm = fn<void* (*)()>(Fn::GameLevelManager_sharedState)();
    return glm ? fn<int (*)(void*, const char*)>(Fn::GameLevelManager_getIntForKey)(glm, "demon_filter") : 0;
}

bool demonFilterInit(void* self) {
    if (geodeActive()) return demonFilterInit_original(self);
    if (!demonFilterInit_original(self)) return false;
    loadDemonSheet();

    void* array = field<void*>(self, kDemonFilterItems);
    void* row[kMaxRow];
    int n = arrayItems(array, row);
    if (n < 2) return true;
    Point first = cc::getPosition(row[0]);
    Point last = cc::getPosition(row[n - 1]);

    void* legendary = addRatingItem(self, array, kLegendaryFrame, kLegendaryFrame, Fn::DemonFilterSelectLayer_selectRating, 1.1f);
    void* mythic = addRatingItem(self, array, kMythicFrame, kMythicFrame, Fn::DemonFilterSelectLayer_selectRating, 1.1f);

    // order: All, Easy, Medium, Hard, Insane, Legendary, Extreme, Mythic
    if (legendary) insertAfter(row, n, findByTag(row, n, 9), legendary);
    if (mythic) row[n++] = mythic;
    layoutRow(self, row, n, (first.x + last.x) / 2.f, first.y, 6.f, 380.f);

    // Re-apply the selection now that our buttons exist, so they get dimmed like the others
    // (GD picked the selection before they were added). A saved Legendary/Mythic filter is selected here too.
    int saved = savedDemonFilter();
    void* selected = saved == kLegendaryFrame ? legendary : saved == kMythicFrame ? mythic : findByTag(row, n, saved);
    if (!selected) selected = findByTag(row, n, 0);
    if (selected) fn<void (*)(void*, void*)>(Fn::DemonFilterSelectLayer_selectRating)(self, selected);
    return true;
}

// The search request: GD only knows demonFilter 1-5, so Legendary/Mythic go out as 6/7.
using WriteSpecialFilters = GStr (*)(void*, void*);
WriteSpecialFilters writeSpecialFilters_original = nullptr;

GStr writeSpecialFilters(void* self, void* search) {
    if (geodeActive()) return writeSpecialFilters_original(self, search);
    int& filter = field<int>(search, kSearchDemonFilter);
    int original = filter;
    if (original != kLegendaryFrame && original != kMythicFrame) return writeSpecialFilters_original(self, search);

    filter = 10; // write it as Extreme...
    GStr out = writeSpecialFilters_original(self, search);
    filter = original;

    // ...then swap in our value
    const char* text = strData(&out);
    const char* from = "&demonFilter=5";
    const char* at = find(text, from);
    if (!at) return out;
    size_t before = static_cast<size_t>(at - text);
    size_t total = strlen(text);
    char stackBuf[1024];
    if (total >= sizeof(stackBuf)) return out;
    memcpy(stackBuf, text, before);
    memcpy(stackBuf + before, original == kLegendaryFrame ? "&demonFilter=6" : "&demonFilter=7", 14);
    memcpy(stackBuf + before + 14, at + 14, total - before - 14 + 1);
    strFree(&out);
    strInit(&out, stackBuf);
    return out;
}

// ---- rating demons (mods, and demon votes) ------------------------------------------------------

using RateDemonInit = bool (*)(void*, int);
RateDemonInit rateDemonInit_original = nullptr;

bool rateDemonInit(void* self, int levelID) {
    if (geodeActive()) return rateDemonInit_original(self, levelID);
    if (!rateDemonInit_original(self, levelID)) return false;
    loadDemonSheet();

    void* array = field<void*>(self, kRateDemonItems);
    void* row[kMaxRow];
    int n = arrayItems(array, row);
    if (n < 2) return true;
    Point first = cc::getPosition(row[0]);
    Point last = cc::getPosition(row[n - 1]);

    void* legendary = addRatingItem(self, array, kLegendaryFrame, kLegendaryRate, Fn::RateDemonLayer_selectRating, 1.1f);
    void* mythic = addRatingItem(self, array, kMythicFrame, kMythicRate, Fn::RateDemonLayer_selectRating, 1.1f);

    // order: Easy, Medium, Hard, Insane, Legendary, Extreme, Mythic (tags 1-5 are GD's)
    if (legendary) insertAfter(row, n, findByTag(row, n, 4), legendary);
    if (mythic) row[n++] = mythic;
    layoutRow(self, row, n, (first.x + last.x) / 2.f, first.y, 6.f, 380.f);

    // refresh the highlight so the new buttons start dimmed like the rest
    fn<void (*)(void*, void*)>(Fn::RateDemonLayer_selectRating)(self, nullptr);
    return true;
}

// ---- profile demon breakdown --------------------------------------------------------------------
// The server appends Legendary/Mythic counts (classic, classic, platformer, platformer) after the
// usual 13 values of the demon info string.

struct ExtraDemons { bool present = false; int legendary = 0, mythic = 0, legendaryPlat = 0, mythicPlat = 0; };
ExtraDemons g_extraDemons;

using FromString = void* (*)(GStr*);
FromString fromString_original = nullptr;

void* demonInfoFromString(GStr* str) {
    if (geodeActive()) return fromString_original(str);
    int v[20];
    int n = 0;
    const char* p = strData(str);
    while (p && n < 20) {
        v[n++] = atoi(p);
        const char* comma = find(p, ",");
        p = comma ? comma + 1 : nullptr;
    }
    g_extraDemons = {};
    if (n >= 17) g_extraDemons = {true, v[13], v[14], v[15], v[16]};
    else g_extraDemons.present = true; // still show the columns, with zeros

    void* popup = fromString_original(str);
    g_extraDemons = {};
    return popup;
}

using DemonInfoInit = bool (*)(void*, int, int, int, int, int, int, int, int, int, int, int, int);
DemonInfoInit demonInfoInit_original = nullptr;

bool demonInfoInit(void* self, int a, int b, int c, int d, int e, int f, int g, int h, int i, int j, int weekly, int gauntlet) {
    if (geodeActive()) return demonInfoInit_original(self, a, b, c, d, e, f, g, h, i, j, weekly, gauntlet);
    if (!demonInfoInit_original(self, a, b, c, d, e, f, g, h, i, j, weekly, gauntlet)) return false;
    if (!g_extraDemons.present) return true;
    loadDemonSheet();

    // GD lays out 5 columns 70 apart around the centre: face, classic count 50 below, platformer 26 below that.
    void* mainLayer = field<void*>(self, kAlertMainLayer);
    Size win = cc::winSize();
    float cx = win.width / 2.f, faceY = win.height / 2.f + 35.f;
    auto oldX = [&](int col) { return cx - 140.f + col * 70.f; };
    constexpr float step = 54.f;
    auto newX = [&](int col) { return cx - 3.f * step + col * step; };
    // new columns: Easy, Medium, Hard, Insane, Legendary, Extreme, Mythic
    const int remap[5] = {0, 1, 2, 3, 5};

    float faceScale = 1.f, labelScale = 1.f;
    void* children = cc::getChildren(mainLayer);
    for (unsigned k = 0; k < cc::count(children); k++) {
        void* node = cc::at(children, k);
        Point p = cc::getPosition(node);
        for (int col = 0; col < 5; col++) {
            if (absf(p.x - oldX(col)) > 1.f) continue;
            float dy = faceY - p.y;
            if (absf(dy) < 1.f) faceScale = cc::getScale(node);
            else if (absf(dy - 50.f) < 1.f) labelScale = cc::getScale(node);
            else if (absf(dy - 76.f) >= 1.f) continue;
            cc::setPosition(node, newX(remap[col]), p.y);
        }
    }

    auto addColumn = [&](int col, int frame, int classic, int platformer) {
        char name[64];
        frameName(name, sizeof(name), frame, true);
        if (void* face = cc::sprite(name)) {
            cc::setScale(face, faceScale);
            cc::setPosition(face, newX(col), faceY);
            cc::addChild(mainLayer, face, 0);
        }
        char num[16];
        snprintf(num, sizeof(num), "%d", classic);
        if (void* l = cc::label(num, "goldFont.fnt")) {
            cc::setScale(l, labelScale);
            cc::setPosition(l, newX(col), faceY - 50.f);
            cc::addChild(mainLayer, l, 0);
        }
        snprintf(num, sizeof(num), "%d", platformer);
        if (void* l = cc::label(num, "goldFont.fnt")) {
            cc::setScale(l, labelScale);
            cc::setColor(l, {255, 200, 255});
            cc::setPosition(l, newX(col), faceY - 76.f);
            cc::addChild(mainLayer, l, 0);
        }
    };
    addColumn(4, kLegendaryFrame, g_extraDemons.legendary, g_extraDemons.legendaryPlat);
    addColumn(6, kMythicFrame, g_extraDemons.mythic, g_extraDemons.mythicPlat);
    return true;
}

}

void loadDemonSheet() {
    prepareResources();
    if (!cc::hasFrame("difficulty_11_btn_001.png")) cc::addSpriteFrames("UnnamedGDPSSheet.plist");
}

void setupDemons() {
    hook(Fn::GJDifficultySprite_getDifficultyFrame, &getDifficultyFrame, &getDifficultyFrame_original);
    hook(Fn::LevelCell_loadCustomLevelCell, &loadCustomLevelCell, &loadCustomLevelCell_original);
    hook(Fn::LevelInfoLayer_setupLevelInfo, &setupLevelInfo, &setupLevelInfo_original);
    hook(Fn::LevelInfoLayer_updateLabelValues, &updateLabelValues, &updateLabelValues_original);

    hook(Fn::DemonFilterSelectLayer_init, &demonFilterInit, &demonFilterInit_original);
    hook(Fn::GameLevelManager_writeSpecialFilters, &writeSpecialFilters, &writeSpecialFilters_original);
    hook(Fn::RateDemonLayer_init, &rateDemonInit, &rateDemonInit_original);

    hook(Fn::DemonInfoPopup_createFromString, &demonInfoFromString, &fromString_original);
    hook(Fn::DemonInfoPopup_init, &demonInfoInit, &demonInfoInit_original);
}

}
