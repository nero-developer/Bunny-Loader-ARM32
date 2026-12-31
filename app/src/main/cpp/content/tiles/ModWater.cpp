#include "content/tiles/ModWater.h"
#include "core/Log.h"
#include "hook/Arm32Frame.h"
#include "hook/HookManager.h"
#include <cstring>
#include "hook/CodePatch.h"
#include "il2cpp/Api.h"
#include "il2cpp/Resolver.h"

namespace bl::runtime {

namespace {

#if defined(__arm__)
struct WaterLoop {
    void* original = nullptr;
    uint8_t* base = nullptr;
    uint32_t count = kVanillaWaterStyleCount;
} g_loop;

void* nextWaterStyle(Arm32RegisterFrame* frame, void* opaque) {
    const auto& loop = *static_cast<WaterLoop*>(opaque);
    const uint32_t style = frame->general[7];
    if (style >= loop.count) return loop.base + 0xc78;
    if (style == 1 || style == 11 || style == 14) return loop.base + 0xaa8;
    return loop.base + 0xb20;
}

bool extendWaterLoops(const MethodInfo* m, uint32_t from, uint32_t to) {
    auto* code = static_cast<uint8_t*>(il2cpp::methodPointer(m));
    if (!code || to > 255) return false;
    if (!g_loop.original) {
        constexpr uint32_t dispatch[] = {
            0xe2470001, 0xe350000e, 0x8a000013, 0xe28f1004, 0xe7910100, 0xe081f000,
            0xffffffcc, 0x44, 0x44, 0x44, 0x44, 0x44, 0x44, 0x44, 0x44, 0x44,
            0xffffffcc, 0x44, 0x44, 0xffffffcc, 0x19c
        };
        if (std::memcmp(code + 0xac4, dispatch, sizeof(dispatch))) return false;
        g_loop.base = code;
        int slot = bl::hook::registerArm32FrameStage(nextWaterStyle, &g_loop);
        if (slot < 0 || !bl::hook::install(code + 0xac4, bl::hook::arm32FrameThunk(slot), &g_loop.original))
            return false;
    }
    if (!replaceInstruction(code, 0x214, 0xe3540000u | from, 0xe3540000u | to)) return false;
    g_loop.count = to;
    return true;
}
#else
constexpr int kHeaderInFloats = 8;
#endif

int g_count = kVanillaWaterStyleCount;

}

bool setWaterStyleCount(int total) {
    if (total <= g_count) return true;
    auto& a = il2cpp::api();
    Il2CppClass* main = il2cpp::findClass({"Terraria", "Main", {}});
    const MethodInfo* m = main ? a.class_get_method_from_name(main, "DrawWaters", 1) : nullptr;
    if (!m) {
        BL_ERROR("mod water: Main.DrawWaters not found");
        return false;
    }
    const auto from = static_cast<uint32_t>(g_count), to = static_cast<uint32_t>(total);
#if defined(__arm__)
    if (!extendWaterLoops(m, from, to)) {
        BL_ERROR("mod water: unsupported ARM32 water dispatch for %d styles", total);
        return false;
    }
#else
    const int fade = patchLoopEnd(m, from + kHeaderInFloats, to + kHeaderInFloats);
    const int draw = patchLoopEnd(m, from, to, true);
    if (fade != 1 || draw != 1) {
        BL_ERROR("mod water: Main.DrawWaters loops did not match (fade %d, draw %d; expected 1 and 1): %s",
                 fade, draw, describeMethodCode(m).c_str());
        return false;
    }
#endif
    BL_INFO("mod water: Main.DrawWaters walks %d styles (was %d)", total, g_count);
    g_count = total;
    return true;
}

}
