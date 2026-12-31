#include "boot/FramePacing.h"
#include "boot/RunnerPacing.h"
#include "core/Log.h"
#include "graphics/SpriteMatrix.h"
#include "graphics/GlHooks.h"
#include "hook/HookManager.h"
#include "il2cpp/Api.h"
#include "il2cpp/Resolver.h"

#include <chrono>
#include <jni.h>
#include <cstdlib>
#include <atomic>
#include <cstdint>

namespace bl::runtime {

namespace {

using SetTargetFn = void (*)(int32_t, const MethodInfo*);
SetTargetFn g_origSetTarget = nullptr;
bool g_uncap = false;
int g_target = 120;
using FrameFn = int32_t (*)(const MethodInfo*);
using DrawFn = void (*)(Il2CppObject*, const MethodInfo*);
DrawFn g_drawGore = nullptr;
DrawFn g_drawGoreBehind = nullptr;
FrameFn g_frameCount = nullptr;
const MethodInfo* g_frameMethod = nullptr;
std::atomic<int> g_fps{0};

std::atomic<bool> hideGore{false}, dustHidden{false};
std::atomic<int> visuals{0};
JavaVM* vm = nullptr;
jweak activity = nullptr;
DrawFn rain = nullptr;
using Flare = void (*)(const MethodInfo*);
Flare flare = nullptr;
struct SceneArea { float x, y; int width, height, top; };
using Stars = void (*)(Il2CppObject*, SceneArea, bool, const MethodInfo*);
Stars stars = nullptr;

void drawRain(Il2CppObject* self, const MethodInfo* method) {
    if (!(visuals.load(std::memory_order_relaxed) & 8)) rain(self, method);
}

void drawStars(Il2CppObject* self, SceneArea area, bool bg, const MethodInfo* method) {
    if (!(visuals.load(std::memory_order_relaxed) & 16)) stars(self, area, bg, method);
}

void drawFlare(const MethodInfo* method) {
    if (!(visuals.load(std::memory_order_relaxed) & 32)) flare(method);
}

void drawGore(Il2CppObject* self, const MethodInfo* method) {
    if (!hideGore.load(std::memory_order_relaxed)) g_drawGore(self, method);
}

void drawGoreBehind(Il2CppObject* self, const MethodInfo* method) {
    if (!hideGore.load(std::memory_order_relaxed)) g_drawGoreBehind(self, method);
}

void sampleFrames() {
    static int updates = 0;
    if (++updates < 60) return;
    updates = 0;
    using Clock = std::chrono::steady_clock;
    const auto now = Clock::now();
    const int count = g_frameCount(g_frameMethod);
    static auto last = now;
    static int previous = count;
    static int printed = 0;
    const double elapsed = std::chrono::duration<double>(now - last).count();
    if (elapsed > 0.2 && elapsed < 4.0 && count > previous) {
        const double fps = (count - previous) / elapsed;
        g_fps.store(int(fps + 0.5), std::memory_order_relaxed);
        if (printed < 12 || printed % 10 == 0) BL_INFO("ARM32 Sodium: measured Unity %.2f frames/s", fps);
        ++printed;
    } else {
        g_fps.store(0, std::memory_order_relaxed);
    }
    previous = count;
    last = now;
}

const MethodInfo* g_getTarget60 = nullptr;
const MethodInfo* g_setTarget60 = nullptr;
const MethodInfo* g_getUnityTarget = nullptr;
std::atomic<bool> g_reapply{false};

void hkSetTargetFrameRate(int32_t value, const MethodInfo* m) {
    if (g_uncap && value < g_target) value = g_target;
    else if (value == 60) value = 61;
    g_origSetTarget(value, m);
}

}

void installFramePacing() {
    auto& a = il2cpp::api();
#if defined(__arm__)
    if (auto* hz = std::getenv("BL_PRESENT_HZ")) {
        int rate = std::atoi(hz);
        if (rate >= 30 && rate <= 240) g_target = rate * 2;
    }
    g_uncap = std::getenv("BL_ARM32_UNCAP_FPS") != nullptr;
#endif
    Il2CppClass* app = il2cpp::findClass({"UnityEngine", "Application", {}});
    const MethodInfo* set = app ? a.class_get_method_from_name(app, "set_targetFrameRate", 1) : nullptr;
    if (!set || !hook::install(set, hkSetTargetFrameRate, &g_origSetTarget)) {
        BL_ERROR("frames: Application.set_targetFrameRate not hooked; on a 90 Hz screen the game runs at 45 fps");
        return;
    }
    g_getUnityTarget = g_uncap ? a.class_get_method_from_name(app, "get_targetFrameRate", 0) : nullptr;
    Il2CppClass* main = il2cpp::findClass({"Terraria", "Main", {}});
#if defined(__arm__)
    if (std::getenv("BL_ARM32_SODIUM")) {
        Il2CppClass* time = il2cpp::findClass({"UnityEngine", "Time", {}});
        g_frameMethod = time ? a.class_get_method_from_name(time, "get_frameCount", 0) : nullptr;
        if (g_frameMethod) g_frameCount = reinterpret_cast<FrameFn>(il2cpp::methodPointer(g_frameMethod));
    }
    if (main && std::getenv("BL_ARM32_SODIUM")) {
        installScenery();
        graphics::installSwapMonitor();
        if (g_uncap) {
            graphics::installMotion();
            installRunnerPacing();
        }
        hideGore.store(std::getenv("BL_ARM32_HIDE_GORE") != nullptr);
        dustHidden.store(std::getenv("BL_ARM32_HIDE_DUST") != nullptr);
        auto hide = [&](const char* name, DrawFn replacement, DrawFn* original) {
            const MethodInfo* draw = a.class_get_method_from_name(main, name, 0);
            if (!draw || !hook::install(draw, replacement, original)) BL_ERROR("ARM32 Sodium: missing %s", name);
        };
        hide("DrawGore", drawGore, &g_drawGore);
        hide("DrawRain", drawRain, &rain);
        auto* sky = a.class_get_method_from_name(main, "DrawStarsInBackground", 2);
        auto* lens = a.class_get_method_from_name(main, "DrawLensFlare", 0);
        uint32_t flags = 0;
        if (sky && a.method_get_flags && !(a.method_get_flags(sky, &flags) & 0x10))
            hook::install(sky, drawStars, &stars);
        if (lens && a.method_get_flags && (a.method_get_flags(lens, &flags) & 0x10))
            hook::install(lens, drawFlare, &flare);
        visuals.store(std::getenv("BL_SIMPLE_SCENERY") ? 4 : 0);
        hide("DrawGoreBehind", drawGoreBehind, &g_drawGoreBehind);
    }
#endif
    g_getTarget60 = main ? a.class_get_method_from_name(main, "get_Setting_Target60FPS", 0) : nullptr;
    g_setTarget60 = main ? a.class_get_method_from_name(main, "set_Setting_Target60FPS", 1) : nullptr;
    g_reapply.store(g_getTarget60 && g_setTarget60, std::memory_order_release);
}

bool hideDust() { return dustHidden.load(std::memory_order_relaxed); }

namespace worldclock {
static std::atomic<jclass> clockClass{nullptr};
static jmethodID clockMethod;
bool dispatch(jobject callback, bool cancel) {
    auto cls = clockClass.load();
    JNIEnv* env = nullptr;
    if (!cls || vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK ||
        env->ExceptionCheck()) return false;
    auto queued = env->CallStaticBooleanMethod(cls, clockMethod, callback, jint(cancel));
    if (!env->ExceptionCheck()) return queued;
    env->ExceptionClear();
    return false;
}
}
using worldclock::clockClass;
using worldclock::clockMethod;

extern "C" JNIEXPORT void JNICALL Java_dev_bunnyloader_GameActivity_bindSodium(JNIEnv* env, jobject self) {
    env->GetJavaVM(&vm);
    auto cls = env->GetObjectClass(self);
    auto method = env->GetStaticMethodID(cls, "scheduleWorldFrame", "(Landroid/view/Choreographer$FrameCallback;Z)Z");
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (method && !clockClass.load()) {
        clockMethod = method;
        clockClass.store(static_cast<jclass>(env->NewGlobalRef(cls)));
    }
    env->DeleteLocalRef(cls);
    if (activity) env->DeleteWeakGlobalRef(activity);
    activity = env->NewWeakGlobalRef(self);
}

bool simpleSky() { return visuals.load(std::memory_order_relaxed) & 4; }

int previewSodiumScale(int scale) {
    JNIEnv* env = nullptr;
    if (!vm || !activity || vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) return 0;
    auto self = env->NewLocalRef(activity);
    if (!self) return 0;
    auto cls = env->GetObjectClass(self);
    int result = 0;
    if (scale > 0) {
        auto preview = env->GetMethodID(cls, "previewSodiumScale", "(I)I");
        if (preview) result = env->CallIntMethod(self, preview, scale);
    }
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        result = 0;
        BL_WARN("Sodium preview unavailable");
    }
    env->DeleteLocalRef(cls);
    env->DeleteLocalRef(self);
    return result;
}

void applySodiumOptions(int flags, int scale) {
    if (!std::getenv("BL_ARM32_SODIUM")) return;
    visuals.store(flags & 63, std::memory_order_relaxed);
    hideGore.store(flags & 1, std::memory_order_relaxed);
    dustHidden.store(flags & 2, std::memory_order_relaxed);
    BL_INFO("Sodium config: effects=%d scale=%d", flags, scale);
    JNIEnv* env = nullptr;
    if (!vm || !activity || vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) return;
    auto self = env->NewLocalRef(activity);
    if (!self) return;
    auto cls = env->GetObjectClass(self);
    auto apply = env->GetMethodID(cls, "applySodiumScale", "(I)V");
    if (apply) env->CallVoidMethod(self, apply, scale);
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        BL_WARN("Sodium scale unavailable");
    }
    env->DeleteLocalRef(cls);
    env->DeleteLocalRef(self);
}

void tickFramePacing() {
    if (g_uncap) graphics::motionTick();
    if (g_frameCount) sampleFrames();
    if (!g_reapply.load(std::memory_order_acquire) || !g_reapply.exchange(false, std::memory_order_acq_rel)) return;
    using GetFn = bool (*)(const MethodInfo*);
    using SetFn = void (*)(bool, const MethodInfo*);
    const bool target60 = reinterpret_cast<GetFn>(il2cpp::methodPointer(g_getTarget60))(g_getTarget60);
    const SetFn set = reinterpret_cast<SetFn>(il2cpp::methodPointer(g_setTarget60));
    if (g_uncap) {
        auto* quality = il2cpp::findClassQuiet("UnityEngine", "QualitySettings");
        auto* sync = quality ? il2cpp::api().class_get_method_from_name(quality, "set_vSyncCount", 1) : nullptr;
        if (sync && il2cpp::methodPointer(sync))
            reinterpret_cast<SetTargetFn>(il2cpp::methodPointer(sync))(0, sync);
        auto* rendering = il2cpp::findClassQuiet("UnityEngine.Rendering", "OnDemandRendering");
        auto* interval = rendering ? il2cpp::api().class_get_method_from_name(rendering, "set_renderFrameInterval", 1) : nullptr;
        if (interval && il2cpp::methodPointer(interval))
            reinterpret_cast<SetTargetFn>(il2cpp::methodPointer(interval))(1, interval);
        BL_INFO("ARM32 Sodium: game requested %d, requesting Unity target %d", target60 ? 60 : 30, g_target);
        Il2CppClass* app = il2cpp::findClass({"UnityEngine", "Application", {}});
        auto method = app ? il2cpp::api().class_get_method_from_name(app, "set_targetFrameRate", 1) : nullptr;
        if (method && g_origSetTarget) g_origSetTarget(g_target, method);
    } else {
        set(!target60, g_setTarget60);
        set(target60, g_setTarget60);
    }
    if (g_uncap && g_getUnityTarget) {
        using GetTargetFn = int32_t (*)(const MethodInfo*);
        const auto getTarget = reinterpret_cast<GetTargetFn>(il2cpp::methodPointer(g_getUnityTarget));
        if (getTarget) BL_INFO("ARM32 Sodium: Unity frame rate target = %d", getTarget(g_getUnityTarget));
    }
    BL_INFO("frames: target reset by the game (Setting_Target60FPS = %s)", target60 ? "yes" : "no");
}

}
