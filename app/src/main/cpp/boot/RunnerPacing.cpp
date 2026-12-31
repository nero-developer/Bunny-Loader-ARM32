#include "boot/RunnerPacing.h"
#include "il2cpp/Api.h"
#include "il2cpp/Resolver.h"
#include "hook/HookManager.h"
#include "cheats/Cheats.h"
#include "graphics/FrameProbe.h"
#include "boot/RunnerHint.h"
#include "boot/WorldClock.h"
#include "boot/FramePacing.h"
#include <cstdlib>
#include <cstring>

namespace bl::runtime {
namespace {
using Execute = void (*)(Il2CppObject*, float, const MethodInfo*);
Execute original = nullptr;
bool useHints = false;
thread_local RunnerHint hint;
int gameOffset, fixedOffset, highOffset, variableOffset;

bool named(const Il2CppType* type, const char* expected) {
    auto& a = il2cpp::api();
    char* name = type ? a.type_get_name(type) : nullptr;
    if (!name) return false;
    bool match = std::strcmp(name, expected) == 0;
    a.il2cpp_free(name);
    return match;
}

int member(Il2CppClass* cls, const char* name, const char* type) {
    auto& a = il2cpp::api();
    auto* field = a.class_get_field_from_name(cls, name);
    if (!field || !a.field_get_flags || (a.field_get_flags(field) & 0x10) ||
        !named(a.field_get_type(field), type)) return -1;
    auto offset = a.field_get_offset(field);
    return offset >= sizeof(Il2CppObject) && offset < 4096 ? int(offset) : -1;
}

Il2CppObject* gameOf(Il2CppObject* runner) {
    Il2CppObject* game;
    std::memcpy(&game, reinterpret_cast<char*>(runner) + gameOffset, sizeof(game));
    return game;
}

struct Timeline {
    frameprobe::Stamp previous{}, interval{}, work{};
    unsigned count = 0, bypass = 0, fixed = 0, variable = 0;
    unsigned updates = 0, draws = 0, slow = 0, stalls = 0;
    int64_t updateCpu = 0, drawCpu = 0;
    bool sampling = false;
    int64_t cameraStart = 0, cameraCpu = 0, pendingCpu = 0;
    void* camera = nullptr;
    unsigned cameras = 0, pendingCount = 0;
};
thread_local Timeline timeline;

using Surface = bool (*)(const MethodInfo*);
using Lights = void (*)(int, int, int, int, const MethodInfo*);
Surface surface = nullptr;
Lights lights = nullptr;

struct WorldPass {
    int64_t lightCpu = 0;
    unsigned backgrounds = 0, calls = 0;
};
thread_local WorldPass pass;

bool surfaceEnabled(const MethodInfo* method) {
    if (!simpleSky() || !bl::runtime::inWorld()) return surface(method);
    if (frameprobe::detailed) ++pass.backgrounds;
    return false;
}

void measureLights(int x, int right, int y, int bottom, const MethodInfo* method) {
    if (!timeline.sampling) return lights(x, right, y, bottom, method);
    auto start = frameprobe::Stamp::read(CLOCK_THREAD_CPUTIME_ID);
    lights(x, right, y, bottom, method);
    auto end = frameprobe::Stamp::read(CLOCK_THREAD_CPUTIME_ID);
    if (start >= 0 && end >= start) pass.lightCpu += end - start;
    ++pass.calls;
}

void setupWorld() {
    auto& a = il2cpp::api();
    auto* main = il2cpp::findClassQuiet("Terraria", "Main");
    auto* lighting = il2cpp::findClassQuiet("Terraria", "Lighting");
    auto* bg = main ? a.class_get_method_from_name(main, "ShouldDrawSurfaceBackground", 0) : nullptr;
    auto* light = lighting ? a.class_get_method_from_name(lighting, "LightTiles", 4) : nullptr;
    uint32_t flags = 0;
    bool simple = bg && (a.method_get_flags(bg, &flags) & 0x10) &&
        named(a.method_get_return_type(bg), "System.Boolean") && hook::install(bg, surfaceEnabled, &surface);
    bool measure = frameprobe::detailed && light && (a.method_get_flags(light, &flags) & 0x10) &&
        named(a.method_get_return_type(light), "System.Void");
    for (int i = 0; measure && i < 4; ++i)
        measure = named(a.method_get_param(light, i), "System.Int32");
    measure = measure && hook::install(light, measureLights, &lights);
    BL_INFO("Sodium world: simple=%d lights=%d", simple, measure);
}

void execute(Il2CppObject* runner, float elapsed, const MethodInfo* method) {
    auto& t = timeline;
    auto* game = runner ? gameOf(runner) : nullptr;
    if (!game || !inWorld()) {
        worldclock::active(false);
        if (useHints) hint.reset();
        t = {};
        return original(runner, elapsed, method);
    }
    auto start = frameprobe::detailed ? frameprobe::Stamp::now() : frameprobe::Stamp{};
    if (!frameprobe::detailed && useHints) start.wall = frameprobe::Stamp::read(CLOCK_MONOTONIC);
    if (frameprobe::detailed && (start.wall <= 0 || start.cpu < 0 || start.wall < t.previous.wall ||
        start.cpu < t.previous.cpu || start.wall - t.previous.wall > 250000000)) {
        if (useHints) hint.reset();
        t = {};
    }
    if (frameprobe::detailed && !t.previous.wall) pass = {};
    t.camera = nullptr;
    t.sampling = frameprobe::detailed && t.previous.wall != 0;
    auto* data = reinterpret_cast<unsigned char*>(game);
    const bool fixed = reinterpret_cast<unsigned char*>(runner)[fixedOffset] != 0;
    worldclock::active(!fixed);
    const bool high = data[highOffset] != 0;
    const auto previousMode = data[variableOffset];
    const bool bypass = high && !fixed;
    if (bypass) {
        data[highOffset] = 0;
        data[variableOffset] = 1;
    }
    if (t.sampling) {
        t.fixed += fixed;
        t.bypass += bypass;
        t.variable += data[variableOffset] != 0;
    }
    original(runner, elapsed, method);
    if (bypass && gameOf(runner) == game) {
        data[highOffset] = 1;
        data[variableOffset] = previousMode;
    }
    if (!frameprobe::detailed) {
        if (useHints && start.wall > 0) {
            const auto duration = frameprobe::Stamp::read(CLOCK_MONOTONIC) - start.wall;
            if (duration > 0 && duration < 250000000) hint.submit(duration);
            else hint.reset();
        }
        return;
    }
    auto end = frameprobe::Stamp::now();
    if (end.wall < start.wall || end.cpu < start.cpu || end.wall - start.wall > 250000000) {
        t = {};
        return;
    }
    if (t.sampling) {
        t.sampling = false;
        if (useHints) hint.submit(end.wall - start.wall);
        t.cameraCpu += t.pendingCpu;
        t.cameras += t.pendingCount;
        t.pendingCount = 0;
        t.pendingCpu = 0;
        const auto duration = end.wall - t.previous.wall;
        t.slow += duration > 16666667;
        t.stalls += duration > 33333333;
        t.interval.wall += duration;
        t.interval.cpu += end.cpu - t.previous.cpu;
        t.work.wall += end.wall - start.wall;
        t.work.cpu += end.cpu - start.cpu;
        if (++t.count == 240) {
            const double ms = 1e-6 / t.count, hz = 1e9 / t.interval.wall;
            BL_INFO("Sodium clock: pulses=%u", worldclock::pulses.exchange(0));
            if (useHints) BL_INFO("Sodium world: simple=%u lighting=%u lightCpu=%.3f ms", pass.backgrounds, pass.calls, pass.lightCpu * ms);
            pass = {};
            BL_INFO("Sodium XNA n=%u bypass=%u fixed=%u variable=%u updates=%.2f draws=%.2f ns=%lld ticks=%u rendered=%u over16=%u over33=%u runner=%.3f tickCpu=%.3f drawCpu=%.3f otherCpu=%.3f outsideCpu=%.3f cameras=%u cameraCpu=%.3f offCpu=%.3f ms",
                    t.count, t.bypass, t.fixed, t.variable, t.updates * hz, t.draws * hz,
                    static_cast<long long>(t.interval.wall), t.updates, t.draws, t.slow, t.stalls,
                    t.work.wall * ms, t.updateCpu * ms, t.drawCpu * ms,
                    (t.work.cpu - t.updateCpu - t.drawCpu) * ms,
                    (t.interval.cpu - t.work.cpu) * ms, t.cameras, t.cameraCpu * ms,
                    (t.interval.wall - t.interval.cpu) * ms);
            t = {};
        }
    }
    t.previous = end;
}
}

void recordRunnerPhase(bool draw, int64_t cpu) {
    auto& t = timeline;
    if (!t.sampling || cpu < 0) return;
    if (draw) {
        ++t.draws;
        t.drawCpu += cpu;
    } else {
        ++t.updates;
        t.updateCpu += cpu;
    }
}

void cameraBegin(void* camera) {
    auto& t = timeline;
    if (!camera || t.sampling || !t.previous.wall || t.camera) return;
    t.camera = camera;
    t.cameraStart = frameprobe::Stamp::read(CLOCK_THREAD_CPUTIME_ID);
}

void cameraEnd(void* camera) {
    auto& t = timeline;
    if (!camera || camera != t.camera) return;
    t.camera = nullptr;
    const auto now = frameprobe::Stamp::read(CLOCK_THREAD_CPUTIME_ID);
    if (t.cameraStart < 0 || now < t.cameraStart) return;
    t.pendingCpu += now - t.cameraStart;
    ++t.pendingCount;
}

void installScenery() { setupWorld(); }

void installRunnerPacing() {
    useHints = std::getenv("BL_ARM32_MALI") != nullptr;
    auto& a = il2cpp::api();
    auto* runner = il2cpp::findClassQuiet("", "XNAUnityRunner");
    auto* game = il2cpp::findClassQuiet("Microsoft.Xna.Framework", "Game");
    if (!runner || !game || !a.type_get_name || !a.il2cpp_free || !a.method_get_flags ||
        !a.method_get_param || !a.method_get_return_type || !a.field_get_flags) return;
    gameOffset = member(runner, "_game", "Microsoft.Xna.Framework.Game");
    fixedOffset = member(runner, "DisableVariableUpdate", "System.Boolean");
    highOffset = member(game, "highFrameRate", "System.Boolean");
    variableOffset = member(game, "updateModeVariable", "System.Boolean");
    auto* fn = a.class_get_method_from_name(runner, "ExecuteFrame", 1);
    uint32_t flags = 0;
    if (gameOffset < 0 || fixedOffset < 0 || highOffset < 0 || variableOffset < 0 ||
        !fn || (a.method_get_flags(fn, &flags) & 0x10) ||
        !named(a.method_get_param(fn, 0), "System.Single") ||
        !named(a.method_get_return_type(fn), "System.Void") ||
        !hook::install(fn, execute, &original)) {
        BL_WARN("Sodium: XNA pacing unavailable");
        return;
    }
    worldclock::install();

    BL_INFO("Sodium: XNA pacing ready");
}

}
