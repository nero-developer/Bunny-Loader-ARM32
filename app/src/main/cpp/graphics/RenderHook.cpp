#include "graphics/RenderHook.h"
#include "graphics/FrameProbe.h"
#include "boot/RunnerPacing.h"
#include "graphics/GlHooks.h"
#include "graphics/EffectRenderer.h"
#include "core/Log.h"
#include "hook/HookManager.h"
#include "il2cpp/Api.h"
#include "il2cpp/GuardedCall.h"
#include "il2cpp/Resolver.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <chrono>
#include <deque>
#include <cstring>
#include <initializer_list>
#include <mutex>

namespace bl::graphics {

namespace {

using FireFn = void (*)(Il2CppObject* camera, const MethodInfo*);

FireFn g_origFire = nullptr;
FireFn g_origPreCull = nullptr;

void prepareCamera(Il2CppObject* camera);

void hkPreCull(Il2CppObject* camera, const MethodInfo* method) {
    prepareCamera(camera);
    if (frameprobe::detailed) runtime::cameraBegin(camera);
    g_origPreCull(camera, method);
}

FieldInfo* g_runnerInstance = nullptr;
int32_t g_worldSettingsOff = -1, g_uiSettingsOff = -1, g_worldCameraOff = -1, g_uiCameraOff = -1;
const MethodInfo* g_getTargetTexture = nullptr;
const MethodInfo* g_getClearFlags = nullptr;
const MethodInfo* g_getDepth = nullptr;
bool g_camerasLogged = false;

constexpr size_t kMaxQueued = 4;
std::mutex g_queueMutex;
EffectFrame g_pending;
std::atomic<bool> g_pendingSet{false};
bool g_skipIdleCameras = false;
std::deque<EffectFrame> g_worldQueue, g_screenQueue;

std::mutex g_statsMutex;
RenderStats g_stats;

struct Marker {
    bool tried = false, ready = false;
    uint32_t handles[3] = {0, 0, 0};
    Il2CppObject* target = nullptr;
    Il2CppObject* source = nullptr;
    Il2CppObject* material = nullptr;
    const MethodInfo* blit = nullptr;
};
Marker g_marker;

Il2CppObject* readRef(Il2CppObject* obj, int32_t offset) {
    if (!obj || offset < 0) return nullptr;
    return *reinterpret_cast<Il2CppObject**>(reinterpret_cast<char*>(obj) + offset);
}

Il2CppObject* runner() {
    Il2CppObject* r = nullptr;
    il2cpp::api().field_static_get_value(g_runnerInstance, &r);
    return r;
}

bool g_profileCameras = false;
const MethodInfo* occlusion = nullptr;
Il2CppObject* configured[2] = {};
int64_t cameraStart = 0, cameraTime[2] = {};
unsigned cameraCount[2] = {};
int currentCamera = -1;

void prepareCamera(Il2CppObject* camera) {
    currentCamera = -1;
    if (!camera || !g_profileCameras) return;
    for (int i = 0; i < 2; ++i) {
        if (configured[i] != camera) continue;
        if (!frameprobe::detailed) return;
        currentCamera = i;
        cameraStart = frameprobe::Stamp::read(CLOCK_THREAD_CPUTIME_ID);
        return;
    }
    auto* r = runner();
    for (int i = 0; i < 2; ++i) {
        auto* settings = readRef(r, i ? g_uiSettingsOff : g_worldSettingsOff);
        if (camera != readRef(settings, i ? g_uiCameraOff : g_worldCameraOff)) continue;
        configured[i] = camera;
        if (occlusion) {
            bool value = false;
            void* args[] = { &value };
            Il2CppObject* error = nullptr;
            il2cpp::api().runtime_invoke(occlusion, camera, args, &error);
            BL_INFO("Sodium camera: %s occlusion off=%d", i ? "ui" : "world", !error);
        }
        break;
    }
}

Il2CppObject* invoke(const MethodInfo* method, Il2CppObject* self) {
    if (!method || !self) return nullptr;
    Il2CppObject* exc = nullptr;
    Il2CppObject* r = il2cpp::api().runtime_invoke(method, self, nullptr, &exc);
    return exc ? nullptr : r;
}

template <typename T>
T unbox(Il2CppObject* boxed) {
    return boxed ? *reinterpret_cast<T*>(reinterpret_cast<char*>(boxed) + sizeof(Il2CppObject)) : T{};
}

void logCamera(const char* label, Il2CppObject* camera) {
    BL_INFO("screen effects: camera %s %p: target %p, clearFlags %d, depth %.1f", label, camera,
            invoke(g_getTargetTexture, camera), unbox<int32_t>(invoke(g_getClearFlags, camera)),
            unbox<float>(invoke(g_getDepth, camera)));
}

const MethodInfo* findCtor(Il2CppClass* cls, std::initializer_list<const char*> types) {
    auto& a = il2cpp::api();
    void* iter = nullptr;
    while (const MethodInfo* m = a.class_get_methods(cls, &iter)) {
        if (std::strcmp(a.method_get_name(m), ".ctor") != 0) continue;
        if (a.method_get_param_count(m) != types.size()) continue;
        bool same = true;
        uint32_t i = 0;
        for (const char* type : types) {
            char* name = a.type_get_name(a.method_get_param(m, i++));
            same = same && name && std::strcmp(name, type) == 0;
            a.il2cpp_free(name);
        }
        if (same) return m;
    }
    return nullptr;
}

Il2CppObject* construct(Il2CppClass* cls, std::initializer_list<const char*> types, void** args) {
    auto& a = il2cpp::api();
    const MethodInfo* ctor = cls ? findCtor(cls, types) : nullptr;
    if (!ctor) return nullptr;
    Il2CppObject* obj = a.object_new(cls);
    Il2CppObject* exc = nullptr;
    a.runtime_invoke(ctor, obj, args, &exc);
    return exc ? nullptr : obj;
}

void setupMarker() {
    g_marker.tried = true;
    auto& a = il2cpp::api();
    Il2CppClass* renderTexture = il2cpp::findClass({"UnityEngine", "RenderTexture", {}});
    Il2CppClass* texture2D = il2cpp::findClass({"UnityEngine", "Texture2D", {}});
    Il2CppClass* material = il2cpp::findClass({"UnityEngine", "Material", {}});
    Il2CppClass* graphics = il2cpp::findClass({"UnityEngine", "Graphics", {}});
    Il2CppClass* device = il2cpp::findClass({"Microsoft.Xna.Framework.Graphics", "GraphicsDevice", {}});
    if (!renderTexture || !texture2D || !material || !graphics || !device) return;

    int32_t w = kMarkerWidth, h = kMarkerHeight, depth = 0;
    void* rtArgs[3] = {&w, &h, &depth};
    Il2CppObject* target = construct(renderTexture, {"System.Int32", "System.Int32", "System.Int32"}, rtArgs);

    Il2CppObject* exc = nullptr;
    const MethodInfo* white = a.class_get_method_from_name(texture2D, "get_whiteTexture", 0);
    Il2CppObject* source = white ? a.runtime_invoke(white, nullptr, nullptr, &exc) : nullptr;

    Il2CppObject* instance = nullptr;
    FieldInfo* instanceField = il2cpp::findField(device, "Instance");
    if (instanceField) a.field_static_get_value(instanceField, &instance);
    const MethodInfo* getMaterial = a.class_get_method_from_name(device, "GetMaterial", 1);
    int32_t offset = 0;
    void* matArgs[1] = {&offset};
    exc = nullptr;
    Il2CppObject* gameMaterial = instance && getMaterial ? a.runtime_invoke(getMaterial, instance, matArgs, &exc) : nullptr;
    void* copyArgs[1] = {gameMaterial};
    Il2CppObject* copy = gameMaterial && !exc ? construct(material, {"UnityEngine.Material"}, copyArgs) : nullptr;

    g_marker.blit = a.class_get_method_from_name(graphics, "Internal_BlitMaterial5", 5);
    if (!target || !source || !copy || !g_marker.blit) {
        BL_ERROR("screen effects: marker not set up (target %p, source %p, material %p, blit %p); "
                 "the effect goes at the end of the frame", target, source, copy, g_marker.blit);
        return;
    }
    g_marker.handles[0] = a.gchandle_new(target, false);
    g_marker.handles[1] = a.gchandle_new(source, false);
    g_marker.handles[2] = a.gchandle_new(copy, false);
    g_marker.target = target;
    g_marker.source = source;
    g_marker.material = copy;
    g_marker.ready = true;
    BL_INFO("screen effects: marker set up");
}

bool issueMarker() {
    using BlitFn = void (*)(Il2CppObject*, Il2CppObject*, Il2CppObject*, int32_t, bool, const MethodInfo*);
    const auto blit = reinterpret_cast<BlitFn>(il2cpp::methodPointer(g_marker.blit));
    auto call = [blit] {
        blit(g_marker.source, g_marker.target, g_marker.material, 0, true, g_marker.blit);
    };
    if (il2cpp::guarded(call)) return true;
    BL_ERROR("screen effects: the marker Blit threw; marker disabled");
    g_marker.ready = false;
    return false;
}

void push(std::deque<EffectFrame>& queue, EffectFrame&& frame) {
    if (queue.size() >= kMaxQueued) queue.pop_front();
    queue.push_back(std::move(frame));
}

void splitPending(EffectFrame& world, EffectFrame& screen) {
    EffectFrame pending;
    {
        std::lock_guard<std::mutex> lock(g_queueMutex);
        if (!g_pendingSet.load(std::memory_order_relaxed)) return;
        std::swap(pending, g_pending);
        g_pendingSet.store(false, std::memory_order_release);
    }
    const auto screens = static_cast<size_t>(std::count_if(pending.draws.begin(), pending.draws.end(),
        [](const EffectDraw& e) { return e.layer == EffectLayer::Screen; }));
    if (!screens) {
        world = std::move(pending);
        return;
    }
    if (screens == pending.draws.size()) {
        world.history = pending.history;
        pending.history = false;
        screen = std::move(pending);
        return;
    }
    screen.draws.reserve(screens);
    world.draws.reserve(pending.draws.size() - screens);
    for (EffectDraw& e : pending.draws) {
        (e.layer == EffectLayer::Screen ? screen : world).draws.push_back(std::move(e));
    }
    world.targets = pending.targets;
    screen.targets = std::move(pending.targets);
    world.history = pending.history;
}

void hkFireOnPostRender(Il2CppObject* camera, const MethodInfo* method) {
    g_origFire(camera, method);
    if (frameprobe::detailed && g_origPreCull) runtime::cameraEnd(camera);
    if (currentCamera >= 0 && camera == configured[currentCamera]) {
        const int i = currentCamera;
        currentCamera = -1;
        auto end = frameprobe::Stamp::read(CLOCK_THREAD_CPUTIME_ID);
        if (cameraStart >= 0 && end >= cameraStart) {
            cameraTime[i] += end - cameraStart;
            if (++cameraCount[i] == 240) {
                BL_INFO("Sodium camera: %s %.3f ms", i ? "ui" : "world", cameraTime[i] / 240000000.0);
                cameraCount[i] = 0;
                cameraTime[i] = 0;
            }
        }
    }
    if (g_skipIdleCameras && !g_pendingSet.load(std::memory_order_acquire)) return;

    Il2CppObject* r = runner();
    Il2CppObject* world = readRef(readRef(r, g_worldSettingsOff), g_worldCameraOff);
    Il2CppObject* ui = readRef(readRef(r, g_uiSettingsOff), g_uiCameraOff);
    if (!g_camerasLogged && world && ui) {
        g_camerasLogged = true;
        logCamera("world", world);
        logCamera("interface", ui);
    }

    bool issued = false;
    int64_t markerNs = 0;
    if (camera == world) {
        EffectFrame worldList, screenList;
        splitPending(worldList, screenList);
        if ((!worldList.empty() || worldList.history) && g_marker.ready) {
            const auto started = std::chrono::steady_clock::now();
            issued = issueMarker();
            markerNs = std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - started).count();
        }
        if (!issued) {
            if (screenList.draws.empty()) screenList = std::move(worldList);
            else {
                screenList.draws.reserve(screenList.draws.size() + worldList.draws.size());
                for (EffectDraw& e : worldList.draws) screenList.draws.push_back(std::move(e));
            }
            screenList.history = screenList.history || worldList.history;
            worldList = EffectFrame();
        }
        std::lock_guard<std::mutex> lock(g_queueMutex);
        if (issued) push(g_worldQueue, std::move(worldList));
        if (!screenList.empty()) push(g_screenQueue, std::move(screenList));
    }

    std::lock_guard<std::mutex> lock(g_statsMutex);
    if (camera == world) g_stats.worldPostRender++;
    else if (camera == ui) g_stats.uiPostRender++;
    else g_stats.otherPostRender++;
    if (issued) g_stats.markersIssued++;
    g_stats.markerCpuNs += markerNs;
    g_stats.markerReady = g_marker.ready;
}

bool resolveCameras() {
    Il2CppClass* runnerClass = il2cpp::findClass({"", "XNAUnityRunner", {}});
    Il2CppClass* worldClass = il2cpp::findClass({"", "XNAWorldCameraSettings", {}});
    Il2CppClass* uiClass = il2cpp::findClass({"", "XNAUICameraSettings", {}});
    if (!runnerClass || !worldClass || !uiClass) return false;

    g_runnerInstance = il2cpp::findField(runnerClass, "_instance");
    g_worldSettingsOff = il2cpp::fieldOffset(runnerClass, "WorldCameraSettings");
    g_uiSettingsOff = il2cpp::fieldOffset(runnerClass, "UICameraSettings");
    g_worldCameraOff = il2cpp::fieldOffset(worldClass, "Camera");
    g_uiCameraOff = il2cpp::fieldOffset(uiClass, "Camera");
    return g_runnerInstance && g_worldSettingsOff >= 0 && g_uiSettingsOff >= 0
        && g_worldCameraOff >= 0 && g_uiCameraOff >= 0;
}

}

void installRenderHook() {
    g_skipIdleCameras = std::getenv("BL_ARM32_SODIUM") != nullptr;
    auto& a = il2cpp::api();
    if (!resolveCameras()) {
        BL_ERROR("screen effects: XNAUnityRunner cameras not found");
        return;
    }

    Il2CppClass* camera = il2cpp::findClass({"UnityEngine", "Camera", {}});
    const MethodInfo* fire = camera ? a.class_get_method_from_name(camera, "FireOnPostRender", 1) : nullptr;
    if (camera) {
        g_getTargetTexture = a.class_get_method_from_name(camera, "get_targetTexture", 0);
        g_getClearFlags = a.class_get_method_from_name(camera, "get_clearFlags", 0);
        g_getDepth = a.class_get_method_from_name(camera, "get_depth", 0);
    }
    const bool hooked = fire && hook::install(fire, hkFireOnPostRender, &g_origFire);
    if (!hooked) BL_ERROR("screen effects: Camera.FireOnPostRender not hooked");
    if (hooked && std::getenv("BL_ARM32_UNCAP_FPS")) {
        g_profileCameras = std::getenv("BL_ARM32_MALI") != nullptr;
        occlusion = a.class_get_method_from_name(camera, "set_useOcclusionCulling", 1);
        BL_INFO("Sodium camera: occlusion API=%d", occlusion != nullptr);
        const auto* pre = a.class_get_method_from_name(camera, "FireOnPreCull", 1);
        if (!pre || !hook::install(pre, hkPreCull, &g_origPreCull))
            BL_WARN("Sodium: camera timing unavailable");
    }
    {
        std::lock_guard<std::mutex> lock(g_statsMutex);
        g_stats.hookInstalled = hooked;
    }
}

void noteMarkerHit() {
    std::lock_guard<std::mutex> lock(g_statsMutex);
    g_stats.markerHits++;
}

void submitEffects(EffectFrame&& frame) {
    if (!frame.empty()) {
        installGlHooks();
        if (!g_marker.tried) setupMarker();
    }
    std::lock_guard<std::mutex> lock(g_queueMutex);
    g_pending = std::move(frame);
    g_pendingSet.store(true, std::memory_order_release);
}

bool takeWorldEffects(EffectFrame& out) {
    std::lock_guard<std::mutex> lock(g_queueMutex);
    if (g_worldQueue.empty()) return false;
    out = std::move(g_worldQueue.front());
    g_worldQueue.pop_front();
    return true;
}

bool takeScreenEffects(EffectFrame& out) {
    std::lock_guard<std::mutex> lock(g_queueMutex);
    if (g_screenQueue.empty()) return false;
    out = std::move(g_screenQueue.front());
    g_screenQueue.pop_front();
    std::lock_guard<std::mutex> statsLock(g_statsMutex);
    g_stats.screenFrames++;
    return true;
}

RenderStats renderStats() {
    RenderStats copy;
    {
        std::lock_guard<std::mutex> lock(g_statsMutex);
        copy = g_stats;
    }
    EffectRenderer::FillStats(copy);
    fillGlHookStats(copy);
    return copy;
}

}
