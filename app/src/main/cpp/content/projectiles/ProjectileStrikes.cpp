#include "boost/Boost.h"
#include "content/projectiles/ProjectileStrikes.h"

#include "core/Log.h"
#include "hook/HookManager.h"
#include "il2cpp/Resolver.h"
#include "il2cpp/Signature.h"

#include <climits>
#include <mutex>

namespace bl::runtime {

namespace {

using DamagePveFn = void (*)(void*, void*, float, const MethodInfo*);

DamagePveFn g_damagePve = nullptr;
thread_local void* t_projectile = nullptr;
std::mutex g_mx;
int g_state = 0;

struct Rect { int32_t x, y, w, h; };
struct Vec2 { float x, y; };

struct Offsets {
    int32_t projType, projAiStyle, projDamage;
    int32_t npcActive, npcPosition, npcWidth, npcHeight, npcNetOffset;
} g_at;

FieldInfo* g_npcs = nullptr;
FieldInfo* g_complex = nullptr;

constexpr int32_t kNpcCount = 200;
constexpr int32_t kMargin = 8;
constexpr int32_t kAhead = 6;
Il2CppArray* readArray(FieldInfo* field) {
    Il2CppArray* value = nullptr;
    il2cpp::api().field_static_get_value(field, &value);
    return value;
}

template <typename T>
const T& at(const void* object, size_t offset) {
    return *reinterpret_cast<const T*>(static_cast<const uint8_t*>(object) + offset);
}

int32_t toInt(float v) {
    if (!(v >= -2147483648.f && v < 2147483648.f)) return INT_MIN;
    return static_cast<int32_t>(v);
}

bool plainCollision(const void* projectile) {
    const int32_t style = at<int32_t>(projectile, g_at.projAiStyle);
    if (style == 15 || style == 19 || style == 137 || style == 190) return false;
    auto* complex = readArray(g_complex);
    const int32_t type = at<int32_t>(projectile, g_at.projType);
    if (!complex || type < 0 || static_cast<uintptr_t>(type) >= complex->length) return false;
    return at<uint8_t>(complex, sizeof(Il2CppArray) + static_cast<size_t>(type)) == 0;
}

// margin: NPC 414 is hit 8 px outside its box; the game's own test decides the rest
bool near(const Rect& p, float px, float py, const void* npc) {
    const int64_t x = int64_t{toInt(px)} - kMargin, y = int64_t{toInt(py)} - kMargin;
    const int64_t w = at<int32_t>(npc, g_at.npcWidth) + 2 * kMargin, h = at<int32_t>(npc, g_at.npcHeight) + 2 * kMargin;
    return p.x < x + w && x < int64_t{p.x} + p.w && p.y < y + h && y < int64_t{p.y} + p.h;
}

bool nearAny(const Rect& p, Il2CppArray* npcs) {
    const auto* list = static_cast<const uint8_t* const*>(arrayData(npcs));
    for (int32_t i = 0; i < kNpcCount; ++i) {
        // the NPCs are scattered in memory: fetch a few ahead
        if (i + kAhead < kNpcCount && list[i + kAhead]) {
            __builtin_prefetch(list[i + kAhead] + g_at.npcPosition);
            __builtin_prefetch(list[i + kAhead] + g_at.npcActive);
            __builtin_prefetch(list[i + kAhead] + g_at.npcNetOffset);
        }
        const void* npc = list[i];
        if (!npc) return true;
        if (!at<uint8_t>(npc, g_at.npcActive)) continue;
        const Vec2& position = at<Vec2>(npc, g_at.npcPosition);
        const Vec2& net = at<Vec2>(npc, g_at.npcNetOffset);
        if (near(p, position.x + net.x, position.y + net.y, npc)) return true;
    }
    return false;
}

bool resolveScan() {
    using namespace bl::il2cpp;
    Il2CppClass* projectile = findClass({"Terraria", "Projectile", {}});
    Il2CppClass* npc = findClass({"Terraria", "NPC", {}});
    Il2CppClass* entity = findClass({"Terraria", "Entity", {}});
    Il2CppClass* main = findClass({"Terraria", "Main", {}});
    Il2CppClass* sets = findClass({"Terraria.ID", "ProjectileID", "Sets"});
    if (!projectile || !npc || !entity || !main || !sets) return false;
    g_at = {fieldOffset(projectile, "type"), fieldOffset(projectile, "aiStyle"), fieldOffset(projectile, "damage"),
            fieldOffset(npc, "active"), fieldOffset(entity, "position"),
            fieldOffset(entity, "width"), fieldOffset(entity, "height"), fieldOffset(npc, "netOffset")};
    for (int32_t offset : {g_at.projType, g_at.projAiStyle, g_at.projDamage, g_at.npcActive, g_at.npcPosition,
                           g_at.npcWidth, g_at.npcHeight, g_at.npcNetOffset})
        if (offset <= 0) return false;
    g_npcs = findField(main, "npc");
    g_complex = findField(sets, "IsAComplexCollision");
    return g_npcs && g_complex && api().field_static_get_value;
}

bool scanReady = false;

void hkDamagePve(void* self, void* rectangle, float multiplier, const MethodInfo* method) {
    if (scanReady && boost::enabled() && self && rectangle && at<int32_t>(self, g_at.projDamage) > 0 && plainCollision(self)) {
        boost::count(boost::ScansSeen);
        auto* npcs = readArray(g_npcs);
        if (npcs && npcs->length >= kNpcCount && !nearAny(*static_cast<const Rect*>(rectangle), npcs)) {
            boost::count(boost::ScansSkipped);
            return;
        }
    }
    void* outer = t_projectile;
    t_projectile = self;
    g_damagePve(self, rectangle, multiplier, method);
    t_projectile = outer;
}

bool install() {
    using namespace bl::il2cpp;
    auto* cls = findClass({"Terraria", "Projectile", ""});
    auto* method = cls ? findMethodBySignature(cls, parseSignature("void Damage_PVE(ref Rectangle projRectangle, float projectileSpecificDamageMultiplier)")) : nullptr;
    if (!method) {
        BL_ERROR("projectile strikes: Projectile.Damage_PVE was not found");
        return false;
    }
    scanReady = resolveScan();
    BL_INFO("projectile scan: %s", scanReady ? "ready" : "unavailable");
    if (!hook::install(method, hkDamagePve, &g_damagePve)) {
        BL_ERROR("projectile strikes: the Projectile.Damage_PVE hook was refused");
        return false;
    }
    return true;
}

}

bool watchProjectileDamage() {
    std::lock_guard<std::mutex> lock(g_mx);
    if (g_state == 0) g_state = install() ? 1 : -1;
    return g_state == 1;
}

void* projectileDamaging() { return t_projectile; }

}
