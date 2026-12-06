// cocos2d helpers for the mobile mod (same on Android and iOS).
#include "api.hpp"

namespace gdps {
namespace {

// CCNode virtual functions: byte offsets in the vtable (same on Android and iOS)
constexpr size_t kGetTag = 0x40, kSetTag = 0x48;
constexpr size_t kSetScaleX = 0x80, kSetScaleY = 0x90, kSetScale = 0xa0, kGetScale = 0xa8;
constexpr size_t kGetPosition = 0xc0, kSetPositionXY = 0xc8;
constexpr size_t kSetContentSize = 0x140, kGetContentSize = 0x148;
constexpr size_t kSetVisible = 0x158;
constexpr size_t kAddChildZ = 0x1d0, kGetChildren = 0x1e8, kGetParent = 0x200, kRemoveFromParent = 0x208;

// CCArray::data -> ccArray { unsigned num at 0, CCObject** arr at 0x10 }
constexpr uintptr_t kArrayData = 0x38;

template <class F>
F virt(void* obj, size_t offset) { return *reinterpret_cast<F*>(*static_cast<uint8_t**>(obj) + offset); }

}

namespace cc {

void* director() { return fn<void* (*)()>(Fn::CCDirector_sharedDirector)(); }
Size winSize() { return fn<Size (*)(void*)>(Fn::CCDirector_getWinSize)(director()); }
void* label(const char* text, const char* font) { return fn<void* (*)(const char*, const char*)>(Fn::CCLabelBMFont_create)(text, font); }
void setString(void* l, const char* text) { if (l) fn<void (*)(void*, const char*)>(Fn::CCLabelBMFont_setString)(l, text); }
void setColor(void* l, Color3B c) { if (l) fn<void (*)(void*, const Color3B*)>(Fn::CCLabelBMFont_setColor)(l, &c); }
void* sprite(const char* frame) { return fn<void* (*)(const char*)>(Fn::CCSprite_createWithSpriteFrameName)(frame); }
void flipX(void* s, bool f) { if (s) fn<void (*)(void*, bool)>(Fn::CCSprite_setFlipX)(s, f); }

void* scale9(const char* file) {
    Rect whole; // an empty rect means the whole texture
    return fn<void* (*)(const char*, const Rect*)>(Fn::CCScale9Sprite_create)(file, &whole);
}
void setOpacity9(void* s, uint8_t o) { if (s) fn<void (*)(void*, uint8_t)>(Fn::CCScale9Sprite_setOpacity)(s, o); }

void* button(void* sprite, void* target, const void* callback) {
    if (!sprite) return nullptr;
    return fn<void* (*)(void*, void*, void*, MenuHandler)>(Fn::CCMenuItemSpriteExtra_create)(sprite, nullptr, target, MenuHandler{callback, 0});
}

void setScale(void* n, float s) { if (n) virt<void (*)(void*, float)>(n, kSetScale)(n, s); }
void setScaleX(void* n, float s) { if (n) virt<void (*)(void*, float)>(n, kSetScaleX)(n, s); }
void setScaleY(void* n, float s) { if (n) virt<void (*)(void*, float)>(n, kSetScaleY)(n, s); }
float getScale(void* n) { return n ? virt<float (*)(void*)>(n, kGetScale)(n) : 1.f; }
void setPosition(void* n, float x, float y) { if (n) virt<void (*)(void*, float, float)>(n, kSetPositionXY)(n, x, y); }
Point getPosition(void* n) {
    if (!n) return {};
    const Point* p = virt<const Point* (*)(void*)>(n, kGetPosition)(n);
    return *p;
}
Size getContentSize(void* n) {
    if (!n) return {};
    const Size* s = virt<const Size* (*)(void*)>(n, kGetContentSize)(n);
    return *s;
}
void setContentSize(void* n, Size s) { if (n) virt<void (*)(void*, const Size*)>(n, kSetContentSize)(n, &s); }
void setVisible(void* n, bool v) { if (n) virt<void (*)(void*, bool)>(n, kSetVisible)(n, v); }
void addChild(void* p, void* c, int z) { if (p && c) virt<void (*)(void*, void*, int)>(p, kAddChildZ)(p, c, z); }
void* getChildren(void* n) { return n ? virt<void* (*)(void*)>(n, kGetChildren)(n) : nullptr; }
void* getParent(void* n) { return n ? virt<void* (*)(void*)>(n, kGetParent)(n) : nullptr; }
void removeFromParent(void* n) { if (n) virt<void (*)(void*)>(n, kRemoveFromParent)(n); }
int getTag(void* n) { return n ? virt<int (*)(void*)>(n, kGetTag)(n) : -1; }
void setTag(void* n, int t) { if (n) virt<void (*)(void*, int)>(n, kSetTag)(n, t); }

unsigned count(void* array) {
    if (!array) return 0;
    void* data = field<void*>(array, kArrayData);
    return data ? field<unsigned>(data, 0) : 0;
}
void* at(void* array, unsigned i) {
    if (i >= count(array)) return nullptr;
    void* data = field<void*>(array, kArrayData);
    return field<void**>(data, 0x10)[i];
}
void push(void* array, void* obj) { if (array && obj) fn<void (*)(void*, void*)>(Fn::CCArray_addObject)(array, obj); }

bool hasFrame(const char* name) {
    void* cache = fn<void* (*)()>(Fn::CCSpriteFrameCache_sharedSpriteFrameCache)();
    return cache && fn<void* (*)(void*, const char*)>(Fn::CCSpriteFrameCache_spriteFrameByName)(cache, name);
}
void addSpriteFrames(const char* plist) {
    void* cache = fn<void* (*)()>(Fn::CCSpriteFrameCache_sharedSpriteFrameCache)();
    if (cache) fn<void (*)(void*, const char*)>(Fn::CCSpriteFrameCache_addSpriteFramesWithFile)(cache, plist);
}

void openUrl(const char* url) {
    void* app = fn<void* (*)()>(Fn::CCApplication_sharedApplication)();
    if (app) virt<void (*)(void*, const char*)>(app, 0x68)(app, url); // CCApplication::openURL, as GD calls it
}

}
}
