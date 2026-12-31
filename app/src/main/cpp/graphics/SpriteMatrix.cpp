#include "graphics/FrameProbe.h"
#include "boot/RunnerPacing.h"
#include "graphics/SpriteMatrix.h"
#include "core/Log.h"
#include "hook/HookManager.h"
#include "il2cpp/Api.h"
#include "il2cpp/Resolver.h"
#include "il2cpp/Types.h"

#include "graphics/Motion.h"
#include <chrono>
#include <cstring>
#include <mutex>

namespace bl::graphics {

namespace {

struct Slot {
    Il2CppObject* batcher = nullptr;
    float m11 = 1, m12 = 0, m21 = 0, m22 = 1, m41 = 0, m42 = 0;
    int32_t start = 0;
    bool immediate = false;
};

constexpr int kSlots = 16;

Slot g_slots[kSlots];
int32_t g_pending = 0;
std::mutex g_mutex;

struct Offsets {
    int32_t batcher = -1;
    int32_t itemList = -1;
    int32_t itemCount = -1;
    int32_t vertex[4] = {-1, -1, -1, -1};
} g_off;

using EndFn = void (*)(Il2CppObject* self, const MethodInfo*);
using ImmediateFn = void (*)(Il2CppObject* self, Il2CppObject* effect, const MethodInfo*);

EndFn g_origEnd = nullptr;
ImmediateFn g_origImmediate = nullptr;

template <typename T>
T& at(void* object, int32_t offset) {
    return *reinterpret_cast<T*>(static_cast<char*>(object) + offset);
}

int32_t pending() { return __atomic_load_n(&g_pending, __ATOMIC_ACQUIRE); }

Il2CppObject* batcherOf(void* batch) { return batch ? at<Il2CppObject*>(batch, g_off.batcher) : nullptr; }

int find(Il2CppObject* batcher) {
    for (int i = 0; i < kSlots; ++i)
        if (g_slots[i].batcher == batcher) return i;
    return -1;
}

bool take(Il2CppObject* batcher, Slot& out) {
    std::lock_guard<std::mutex> lock(g_mutex);
    int i = find(batcher);
    if (i < 0) return false;
    out = g_slots[i];
    g_slots[i].batcher = nullptr;
    __atomic_sub_fetch(&g_pending, 1, __ATOMIC_RELEASE);
    return true;
}

bool peek(Il2CppObject* batcher, Slot& out) {
    std::lock_guard<std::mutex> lock(g_mutex);
    int i = find(batcher);
    if (i < 0) return false;
    out = g_slots[i];
    return true;
}

template<bool translateOnly = false>
void transform(Il2CppObject* batcher, int32_t first, int32_t end, const Slot& s) {
    if (first < 0 || first >= end) return;
    auto* items = at<Il2CppArray*>(batcher, g_off.itemList);
    if (!items) return;

    const int32_t length = static_cast<int32_t>(items->length);
    if (end > length) end = length;
    auto** data = static_cast<char**>(arrayData(items));

    for (int32_t i = first; i < end; ++i) {
        char* item = data[i];
        if (!item) continue;

        for (int32_t offset : g_off.vertex) {
            auto* p = reinterpret_cast<float*>(item + offset);
            if constexpr (translateOnly) {
                p[0] += s.m41;
                p[1] += s.m42;
            } else {
                float x = p[0], y = p[1];
                p[0] = x * s.m11 + y * s.m21 + s.m41;
                p[1] = x * s.m12 + y * s.m22 + s.m42;
            }
        }
    }
}

void hkEnd(Il2CppObject* self, const MethodInfo* method) {
    if (pending() != 0 && self) {
        Il2CppObject* batcher = batcherOf(self);
        Slot s;
        if (batcher && take(batcher, s) && !s.immediate) {
            int32_t count = at<int32_t>(batcher, g_off.itemCount);
            transform(batcher, s.start <= count ? s.start : 0, count, s);
        }
    }

    g_origEnd(self, method);
}

void hkImmediate(Il2CppObject* self, Il2CppObject* effect, const MethodInfo* method) {
    if (pending() != 0 && self) {
        Slot s;
        if (peek(self, s) && s.immediate) transform(self, 0, 1, s);
    }

    g_origImmediate(self, effect, method);
}

const MethodInfo* findMethod(Il2CppClass* cls, const char* name, uint32_t params) {
    auto& a = il2cpp::api();
    void* iter = nullptr;

    while (const MethodInfo* m = a.class_get_methods(cls, &iter))
        if (std::strcmp(a.method_get_name(m), name) == 0 && a.method_get_param_count(m) == params) return m;

    return nullptr;
}

bool resolveBatch(Il2CppClass*& batch, Il2CppClass*& batcher) {
    const char* xna = "Microsoft.Xna.Framework.Graphics";
    batch = il2cpp::findClass({xna, "SpriteBatch", {}});
    batcher = il2cpp::findClass({xna, "SpriteBatcher", {}});
    Il2CppClass* item = il2cpp::findClass({xna, "SpriteBatchItem", {}});
    if (!batch || !batcher || !item) {
        BL_ERROR("sprite matrix: game classes missing");
        return false;
    }

    g_off.batcher = il2cpp::fieldOffset(batch, "_batcher");
    g_off.itemList = il2cpp::fieldOffset(batcher, "_batchItemList");
    g_off.itemCount = il2cpp::fieldOffset(batcher, "_batchItemCount");
    g_off.vertex[0] = il2cpp::fieldOffset(item, "vertexTL");
    g_off.vertex[1] = il2cpp::fieldOffset(item, "vertexTR");
    g_off.vertex[2] = il2cpp::fieldOffset(item, "vertexBL");
    g_off.vertex[3] = il2cpp::fieldOffset(item, "vertexBR");

    for (auto offset : g_off.vertex) if (offset < 0) return false;
    return g_off.batcher >= 0 && g_off.itemList >= 0 && g_off.itemCount >= 0;
}

bool setup() {
    static int state = 0;
    if (state != 0) return state > 0;
    state = -1;

    Il2CppClass *batch = nullptr, *batcher = nullptr;
    if (!resolveBatch(batch, batcher)) return false;
    const MethodInfo* end = findMethod(batch, "End", 0);
    const MethodInfo* immediate = findMethod(batcher, "DrawImmediateBatch", 1);

    if (!end || !immediate) {
        BL_ERROR("sprite matrix: game methods or fields missing");
        return false;
    }

    if (!hook::install(end, hkEnd, &g_origEnd) || !hook::install(immediate, hkImmediate, &g_origImmediate)) {
        BL_ERROR("sprite matrix: game methods not hooked");
        return false;
    }

    state = 1;
    return true;
}

}

namespace {

using Clock = std::chrono::steady_clock;
double seconds() { return std::chrono::duration<double>(Clock::now().time_since_epoch()).count(); }

thread_local DrawClock timing;
thread_local float remaining = 0;
struct Group {
    FieldInfo* array = nullptr;
    int type = -1;
    Motion* motion = nullptr;
    int capacity = 0;
};

Motion npcs[201], projectiles[1001];
Group npcGroup, projectileGroup;
FieldInfo* spriteBatch = nullptr;
int position = -1;
using Draw = void (*)(Il2CppObject*, Il2CppObject*, const MethodInfo*);
using Npc = void (*)(Il2CppObject*, int, bool, const MethodInfo*);
using Projectile = void (*)(Il2CppObject*, int, const MethodInfo*);
Draw originalDraw = nullptr;
Npc originalNpc = nullptr;
Projectile originalProjectile = nullptr;

void drawFrame(Il2CppObject* self, Il2CppObject* time, const MethodInfo* method) {
    const double start = seconds();
    remaining = timing.remaining(start);
    static thread_local frameprobe::Window probe;
    const auto sample = frameprobe::detailed ? frameprobe::Stamp::now() : frameprobe::Stamp{};
    originalDraw(self, time, method);
    if (frameprobe::detailed) bl::runtime::recordRunnerPhase(true, probe.record("draw", sample));
    remaining = 0;
    static double total = 0, window = start;
    static int count = 0;
    const double now = seconds();
    total += now - start;
    if (++count == 240) {
        BL_INFO("Sodium: DoDraw %.3f ms, %.2f draws/s", total * 1000 / count, count / (now - window));
        window = now;
        total = 0;
        count = 0;
    }
}

template<class F>
void drawEntity(Group& group, int index, F draw) {
    if (!timing.active || index < 0 || index >= group.capacity) return draw();
    Il2CppArray* list = nullptr;
    auto get = il2cpp::api().field_static_get_value;
    get(group.array, &list);
    if (!list || static_cast<uint32_t>(index) >= list->length) return draw();
    auto* entity = static_cast<Il2CppObject**>(arrayData(list))[index];
    if (!entity) return draw();
    auto& motion = group.motion[index];
    motion.sample(timing.tick, reinterpret_cast<uintptr_t>(entity), at<int>(entity, group.type),
                  at<float>(entity, position), at<float>(entity, position + 4));
    if (!remaining || (!motion.dx && !motion.dy)) return draw();
    Il2CppObject* batch = nullptr;
    get(spriteBatch, &batch);
    auto* batcher = batcherOf(batch);
    if (!batcher) return draw();
    const int first = at<int>(batcher, g_off.itemCount);
    draw();
    const int end = at<int>(batcher, g_off.itemCount);
    if (first < 0 || end <= first || batcherOf(batch) != batcher) return;
    Slot shift;
    shift.m41 = motion.dx * remaining;
    shift.m42 = motion.dy * remaining;
    transform<true>(batcher, first, end, shift);
}

void drawNpc(Il2CppObject* self, int i, bool behind, const MethodInfo* method) {
    drawEntity(npcGroup, i, [&] { originalNpc(self, i, behind, method); });
}

void drawProjectile(Il2CppObject* self, int i, const MethodInfo* method) {
    drawEntity(projectileGroup, i, [&] { originalProjectile(self, i, method); });
}

}

void motionTick() { timing.update(seconds()); }

void installMotion() {
    auto& a = il2cpp::api();
    auto* main = il2cpp::findClass({"Terraria", "Main", {}});
    auto* entity = il2cpp::findClass({"Terraria", "Entity", {}});
    Il2CppClass *batch = nullptr, *batcher = nullptr;
    if (!main || !entity || !a.method_get_flags || !a.field_get_flags || !a.class_from_il2cpp_type ||
        !a.method_get_param || !a.method_get_return_type || !a.field_static_get_value ||
        !resolveBatch(batch, batcher)) return;
    auto matches = [&](const Il2CppType* type, const char* name) {
        auto* cls = type ? a.class_from_il2cpp_type(type) : nullptr;
        return cls && std::strcmp(a.class_get_name(cls), name) == 0;
    };
    auto instance = [&](const char* name, const char* arg, bool second = false) -> const MethodInfo* {
        const auto* m = findMethod(main, name, second ? 2 : 1);
        uint32_t flags = 0;
        if (!m || (a.method_get_flags(m, &flags) & 16) || !matches(a.method_get_return_type(m), "Void")
            || !matches(a.method_get_param(m, 0), arg)
            || (second && !matches(a.method_get_param(m, 1), "Boolean"))) return nullptr;
        return m;
    };
    auto shared = [&](const char* name) -> FieldInfo* {
        auto* f = il2cpp::findField(main, name);
        return f && (a.field_get_flags(f) & 16) ? f : nullptr;
    };
    spriteBatch = shared("spriteBatch");
    position = il2cpp::fieldOffset(entity, "position");
    auto* frame = instance("DoDraw", "GameTime");
    if (!frame || position < 0 || !spriteBatch || !hook::install(frame, drawFrame, &originalDraw)) {
        BL_ERROR("ARM32 Sodium: incompatible drawing path");
        return;
    }
    auto bind = [&](Group& group, const char* name, const char* field, auto& history,
                    const MethodInfo* method, auto callback, auto* original) {
        auto* cls = il2cpp::findClass({"Terraria", name, {}});
        group.array = shared(field);
        group.type = cls ? il2cpp::fieldOffset(cls, "type") : -1;
        group.motion = history;
        group.capacity = sizeof(history) / sizeof(Motion);
        return method && group.array && group.type >= 0 && hook::install(method, callback, original);
    };
    bool n = bind(npcGroup, "NPC", "npc", npcs, instance("DrawNPC", "Int32", true), drawNpc, &originalNpc);
    bool p = bind(projectileGroup, "Projectile", "projectile", projectiles, instance("DrawProj", "Int32"), drawProjectile, &originalProjectile);
    BL_INFO("ARM32 Sodium: motion hooks NPC=%d projectiles=%d", n, p);
}

int32_t spriteMatrixBegin(void* batch, const float* matrix, int32_t immediate) {
    if (!batch || !matrix || !setup()) return 0;
    Il2CppObject* batcher = batcherOf(batch);
    if (!batcher) return 0;

    Slot s;
    s.batcher = batcher;
    s.m11 = matrix[0];
    s.m12 = matrix[1];
    s.m21 = matrix[2];
    s.m22 = matrix[3];
    s.m41 = matrix[4];
    s.m42 = matrix[5];
    s.start = at<int32_t>(batcher, g_off.itemCount);
    s.immediate = immediate != 0;

    std::lock_guard<std::mutex> lock(g_mutex);
    int i = find(batcher);
    if (i < 0) {
        i = find(nullptr);
        if (i < 0) return -1;
        __atomic_add_fetch(&g_pending, 1, __ATOMIC_RELEASE);
    }

    g_slots[i] = s;
    return 1;
}

int32_t spriteMatrixGet(void* batch, float* matrix) {
    if (pending() == 0 || !batch || !matrix) return 0;
    Slot s;
    if (!peek(batcherOf(batch), s)) return 0;

    matrix[0] = s.m11;
    matrix[1] = s.m12;
    matrix[2] = s.m21;
    matrix[3] = s.m22;
    matrix[4] = s.m41;
    matrix[5] = s.m42;
    return 1;
}

void spriteMatrixDrop(void* batch) {
    if (pending() == 0 || !batch) return;
    Slot s;
    take(batcherOf(batch), s);
}

int32_t* spriteMatrixPending() { return &g_pending; }

}
