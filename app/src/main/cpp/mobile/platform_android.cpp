// Android: the game library (libcocos2dcpp.so) exports its functions, so they're found by name.
// Hooks overwrite the start of a function with a jump; the overwritten instructions go to a
// trampoline (rewritten if they depend on where they are) so the original can still run.
// Loaded by the launcher's GeometryDashActivity right after the game's library.
#include "api.hpp"

#include <jni.h>
#include <dlfcn.h>
#include <link.h>
#include <sys/mman.h>
#include <unistd.h>
#include <android/log.h>
#include <string>
#include <new>
#include <cstring>
#include <cstdlib>
#include <thread>

namespace gdps {
namespace {

void* g_game = nullptr;

const char* const kSymbols[] = {
#define X(name, android, ios) android,
#include "functions.def"
#undef X
};
void* g_addresses[static_cast<int>(Fn::Count)] = {};
bool g_looked[static_cast<int>(Fn::Count)] = {};

int findGame(dl_phdr_info* info, size_t, void* out) {
    if (info->dlpi_name && std::strstr(info->dlpi_name, "libcocos2dcpp.so")) {
        *static_cast<const char**>(out) = info->dlpi_name;
        return 1;
    }
    return 0;
}

// ---- inline hooks -------------------------------------------------------------------------------

bool protect(void* address, size_t size, int prot) {
    auto page = static_cast<uintptr_t>(getpagesize());
    auto start = reinterpret_cast<uintptr_t>(address) & ~(page - 1);
    auto end = (reinterpret_cast<uintptr_t>(address) + size + page - 1) & ~(page - 1);
    return mprotect(reinterpret_cast<void*>(start), end - start, prot) == 0;
}

void writeJump(uint32_t* at, const void* to) {
    at[0] = 0x58000051; // ldr x17, #8
    at[1] = 0xd61f0220; // br x17
    std::memcpy(at + 2, &to, sizeof(to));
}

/**
 * Copies one instruction from `pc` into the trampoline at `out`. Instructions that use their own
 * address are rewritten to load the absolute value from `literals`. Returns the number of words
 * written, or 0 if the instruction can't be moved.
 */
int relocate(uint32_t ins, uintptr_t pc, uint32_t* out, uint64_t* literal) {
    auto loadLiteral = [&](unsigned rd, uint64_t value) {
        *literal = value;
        auto distance = reinterpret_cast<intptr_t>(literal) - reinterpret_cast<intptr_t>(out);
        out[0] = 0x58000000 | (static_cast<uint32_t>(distance / 4) << 5) | rd; // ldr xd, literal
    };
    if ((ins & 0x9f000000) == 0x90000000) { // adrp xd, page
        int64_t imm = ((ins >> 29) & 3) | (((ins >> 5) & 0x7ffff) << 2);
        if (imm & (1 << 20)) imm -= 1 << 21;
        loadLiteral(ins & 31, (pc & ~uintptr_t(0xfff)) + (imm << 12));
        return 1;
    }
    if ((ins & 0x9f000000) == 0x10000000) { // adr xd, label
        int64_t imm = ((ins >> 29) & 3) | (((ins >> 5) & 0x7ffff) << 2);
        if (imm & (1 << 20)) imm -= 1 << 21;
        loadLiteral(ins & 31, pc + imm);
        return 1;
    }
    if ((ins & 0x7c000000) == 0x14000000 || (ins & 0xfe000000) == 0x54000000 || (ins & 0x7e000000) == 0x34000000 ||
        (ins & 0x7e000000) == 0x36000000 || (ins & 0x3b000000) == 0x18000000) {
        return 0; // branches and literal loads: not needed so far
    }
    out[0] = ins;
    return 1;
}

// Hooks start with a single "b stub" into memory we map near the game library, so that a hooking
// library loaded after us (Geode) can move that one instruction like any other. Far memory would need
// a 16-byte jump with an address inside it, which other hookers can't relocate.
constexpr intptr_t kBranchRange = 120 << 20; // b reaches +-128 MB
constexpr size_t kPoolSize = 64 * 1024;
uint8_t* g_pool = nullptr;
size_t g_poolUsed = 0;

bool near(const void* a, uintptr_t target, size_t size) {
    intptr_t d = reinterpret_cast<intptr_t>(a) - static_cast<intptr_t>(target);
    return d > -kBranchRange && d + static_cast<intptr_t>(size) < kBranchRange;
}

/** `size` bytes of writable memory within branch range of `target` (made executable by the caller). */
uint8_t* allocNear(uintptr_t target, size_t size) {
    size = (size + 15) & ~size_t(15);
    if (g_pool && g_poolUsed + size <= kPoolSize && near(g_pool, target, kPoolSize)) {
        uint8_t* p = g_pool + g_poolUsed;
        g_poolUsed += size;
        return p;
    }
    auto page = static_cast<uintptr_t>(getpagesize());
    for (intptr_t d = 1 << 20; d < kBranchRange - static_cast<intptr_t>(kPoolSize); d += 1 << 20) {
        for (int sign : {-1, 1}) {
            auto hint = reinterpret_cast<void*>((target + sign * d) & ~(page - 1));
            void* p = mmap(hint, kPoolSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
            if (p == MAP_FAILED) continue;
            if (!near(p, target, kPoolSize)) { munmap(p, kPoolSize); continue; }
            g_pool = static_cast<uint8_t*>(p);
            g_poolUsed = size;
            return g_pool;
        }
    }
    return nullptr;
}

bool hookAt(uint32_t* target, void* detour, void** original) {
    auto addr = reinterpret_cast<uintptr_t>(target);
    // stub: [jump to detour: 4 words] [first instruction, moved][nop][jump back: 4 words][literal]
    auto* stub = reinterpret_cast<uint32_t*>(allocNear(addr, 48));
    if (!stub) return false;
    if (!protect(g_pool, kPoolSize, PROT_READ | PROT_WRITE)) return false;
    writeJump(stub, detour);
    uint32_t* tramp = stub + 4;
    auto* literal = reinterpret_cast<uint64_t*>(stub + 10);
    if (!relocate(target[0], addr, tramp, literal)) {
        protect(g_pool, kPoolSize, PROT_READ | PROT_EXEC);
        return false;
    }
    tramp[1] = 0xd503201f; // nop (keeps the jump's address 8-aligned)
    writeJump(tramp + 2, target + 1);
    __builtin___clear_cache(reinterpret_cast<char*>(stub), reinterpret_cast<char*>(stub + 12));
    if (!protect(g_pool, kPoolSize, PROT_READ | PROT_EXEC)) return false;

    bool rwx = protect(target, 4, PROT_READ | PROT_WRITE | PROT_EXEC);
    if (!rwx && !protect(target, 4, PROT_READ | PROT_WRITE)) return false;
    auto distance = reinterpret_cast<intptr_t>(stub) - static_cast<intptr_t>(addr);
    target[0] = 0x14000000 | (static_cast<uint32_t>(distance / 4) & 0x3ffffff); // b stub
    protect(target, 4, PROT_READ | PROT_EXEC);
    __builtin___clear_cache(reinterpret_cast<char*>(target), reinterpret_cast<char*>(target + 1));

    *original = tramp;
    return true;
}

}

void* address(Fn f) {
    int i = static_cast<int>(f);
    if (!g_looked[i]) {
        g_addresses[i] = g_game ? dlsym(g_game, kSymbols[i]) : nullptr;
        g_looked[i] = true;
        if (!g_addresses[i]) __android_log_print(ANDROID_LOG_WARN, "UnnamedGDPS", "missing %s", kSymbols[i]);
    }
    return g_addresses[i];
}

bool hookRaw(Fn f, void* detour, void** original) {
    auto* target = static_cast<uint32_t*>(address(f));
    if (!target || !hookAt(target, detour, original)) {
        __android_log_print(ANDROID_LOG_WARN, "UnnamedGDPS", "can't hook %s", kSymbols[static_cast<int>(f)]);
        return false;
    }
    return true;
}

namespace {
int findGeode(dl_phdr_info* info, size_t, void* out) {
    // the file name only: the launcher's own paths contain "geode" (com.geode.launcher)
    const char* name = info->dlpi_name;
    const char* base = name ? std::strrchr(name, '/') : nullptr;
    base = base ? base + 1 : name;
    if (base && std::strstr(base, "Geode")) { *static_cast<bool*>(out) = true; return 1; }
    return 0;
}
}

bool geodeLoaded() {
    bool found = false;
    dl_iterate_phdr(&findGeode, &found);
    return found;
}

void log(const char* text) { __android_log_print(ANDROID_LOG_INFO, "UnnamedGDPS", "%s", text); }

// The game only finds pictures in its own APK; the launcher copies ours to a folder and says where
// (UNNAMEDGDPS_RESOURCES). A path starting with / is opened as a file.
void prepareResources() {
    static bool done = false;
    if (done) return;
    done = true;
    const char* dir = std::getenv("UNNAMEDGDPS_RESOURCES");
    if (!dir || !*dir) { log("no resources folder"); return; }
    void* files = fn<void* (*)()>(Fn::CCFileUtils_sharedFileUtils)();
    if (files) fn<void (*)(void*, const char*)>(Fn::CCFileUtils_addSearchPath)(files, dir);
}

// ---- web requests, through the launcher's Java side (com.geode.launcher.gdps.GdpsNet) ----------

namespace {
JavaVM* g_vm = nullptr;
jclass g_net = nullptr;     // global ref, found while the app's class loader is active (JNI_OnLoad)
jmethodID g_get = nullptr;
}

bool httpGet(const char* url, char* out, size_t size) {
    if (!size) return false;
    out[0] = 0;
    if (!g_vm || !g_net || !g_get) return false;
    JNIEnv* env = nullptr;
    bool attached = false;
    if (g_vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
        if (g_vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return false;
        attached = true;
    }
    bool ok = false;
    jstring jurl = env->NewStringUTF(url);
    auto result = static_cast<jstring>(env->CallStaticObjectMethod(g_net, g_get, jurl));
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (result) {
        const char* chars = env->GetStringUTFChars(result, nullptr);
        if (chars) {
            std::strncpy(out, chars, size - 1);
            out[size - 1] = 0;
            env->ReleaseStringUTFChars(result, chars);
            ok = true;
        }
        env->DeleteLocalRef(result);
    }
    env->DeleteLocalRef(jurl);
    if (attached) g_vm->DetachCurrentThread();
    return ok;
}

void runInBackground(void (*job)(void*), void* arg) {
    std::thread([job, arg] { job(arg); }).detach();
}

void quitGame() { std::exit(0); }

// the game uses the same libc++ (libc++_shared.so), so its std::string is ours
void strInit(GStr* s, const char* text) {
    new (s) std::string(text);
}
void strFree(GStr* s) {
    using std::string;
    reinterpret_cast<string*>(s)->~string();
}
const char* strData(const GStr* s) { return reinterpret_cast<const std::string*>(s)->c_str(); }

}

extern "C" JNIEXPORT jint JNI_OnLoad(JavaVM* vm, void*) {
#if !defined(__aarch64__)
    // offsets and hooks are for 64-bit ARM only; 32-bit devices just play without the additions
    return JNI_VERSION_1_6;
#endif
    gdps::g_vm = vm;
    JNIEnv* env = nullptr;
    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) == JNI_OK) {
        if (jclass net = env->FindClass("com/geode/launcher/gdps/GdpsNet")) {
            gdps::g_net = static_cast<jclass>(env->NewGlobalRef(net));
            gdps::g_get = env->GetStaticMethodID(net, "get", "(Ljava/lang/String;)Ljava/lang/String;");
        }
        if (env->ExceptionCheck()) env->ExceptionClear();
    }
    const char* path = nullptr;
    dl_iterate_phdr(&gdps::findGame, &path);
    if (path) gdps::g_game = dlopen(path, RTLD_NOW | RTLD_NOLOAD);
    if (gdps::g_game) {
        gdps::setupAll();
        gdps::log("ready");
    } else {
        gdps::log("game library isn't loaded");
    }
    return JNI_VERSION_1_6;
}
