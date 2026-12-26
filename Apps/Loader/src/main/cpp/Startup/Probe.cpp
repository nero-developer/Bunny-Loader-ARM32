#include "Startup/Probe.h"
#include "Game/Content/common/GameTexts.h"
#include "Game/Content/common/ModNet.h"
#include "Startup/FramePacing.h"
#include "Startup/LibWatcher.h"
#include "Graphics/RenderHook.h"
#include "Startup/QuickStart.h"
#include "Platform/Log.h"
#include "Bridge/GameRuntime/Api.h"
#include "Bridge/GameRuntime/Resolver.h"
#include "Game/Content/common/GameRefs.h"

#include "Runtime/dotnet/DotnetHost.h"
#include "Mods/ModLoader.h"
#include "Platform/Config.h"
#include "Game/Menu/Cheats.h"
#include "Game/Content/items/ModItemSave.h"
#include "Game/Content/items/VisualItemClone.h"
#include "Game/Content/tiles/ModTileSave.h"
#include "Game/Content/npcs/ModNpcSave.h"
#include "Game/Content/items/ModItems.h"
#include "Game/Content/npcs/ModNpcs.h"
#include "Game/Content/walls/ModWalls.h"
#include "Game/Content/common/ModTextures.h"
#include "Game/Content/ui/TextTags.h"
#include "Game/Menu/CheatButton.h"
#include "Game/Menu/DevTools.h"
#include "Runtime/api/Console.h"

#include <chrono>
#include <dlfcn.h>
#include <thread>

namespace bl::runtime {

namespace {

using DomainGetFn = Il2CppDomain* (*)();

constexpr int kSettleMs = 10000;
constexpr int kRetries = 12;
constexpr int kRetryGapMs = 2500;

bool il2cppReady() {
    void* lib = dlopen("libil2cpp.so", RTLD_NOLOAD | RTLD_NOW);
    if (!lib) return false;
    auto domain_get = reinterpret_cast<DomainGetFn>(dlsym(lib, "il2cpp_domain_get"));
    return domain_get && domain_get() != nullptr;
}

constexpr int kLoadPollMs = 100;
constexpr int kLoadWaitMaxMs = 180000;

void waitGameContentLoaded() {
    Il2CppClass* main = il2cpp::findClass({"Terraria", "Main", {}});
    FieldInfo* done = main ? il2cpp::findField(main, "_isAsyncLoadComplete") : nullptr;
    if (!done) {
        BL_WARN("probe: Main._isAsyncLoadComplete not found; not waiting for the game to load");
        return;
    }
    auto& a = il2cpp::api();
    for (int waited = 0;; waited += kLoadPollMs) {
        uint8_t loaded = 0;
        a.field_static_get_value(done, &loaded);
        if (loaded) {
            if (waited) BL_DEBUG("probe: game loaded (+%d ms of waiting)", waited);
            return;
        }
        if (waited >= kLoadWaitMaxMs) {
            BL_ERROR("probe: the game did not finish loading in %d s; loading the mods anyway", kLoadWaitMaxMs / 1000);
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(kLoadPollMs));
    }
}

void probeThread() {
    struct Finished {
        ~Finished() { markProbeFinished(); }
    } finished;
    const auto settleDeadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(kSettleMs);
    BL_DEBUG("probe: waiting for the game to settle (at most %d ms)...", kSettleMs);
    if (loader::watcherInstalled() && !loader::waitForIl2cppInit(settleDeadline)) {
        BL_WARN("probe: il2cpp_init has not finished after %d ms; waiting for it", kSettleMs);
        loader::waitForIl2cppInit();
    }
    waitForGameLoaded(settleDeadline);

    for (int i = 0; i < kRetries; ++i) {
        if (il2cppReady()) {
            BL_DEBUG("probe: il2cpp ready; loading the API");
            auto& a = il2cpp::api();
            if (!a.load()) {
                BL_ERROR("probe: Api::load() failed");
                return;
            }
            struct Attached {
                Il2CppThread* thread;
                ~Attached() {
                    auto& api = il2cpp::api();
                    if (thread && api.thread_detach) api.thread_detach(thread);
                }
            } attached{a.thread_attach(a.domain_get())};
            if (!resolveGameRefs()) {
                BL_ERROR("probe: resolveGameRefs failed");
                return;
            }
            BL_DEBUG("probe: references resolved");
            installSplashHook();
            waitGameContentLoaded();

            script::installConsoleLog();

            runtime::registerGameTexts();
            if (!config().enabledMods.empty() && !config().dotnetDir.empty()) {
                std::string key = std::to_string(config().gameVersion);
                for (const ModSpec& m : config().enabledMods) key += "|" + m.id + "=" + m.entry;
                runtime::content::prefetchWarmTextures(config().dotnetDir + "/texwarm.txt", key);
            }
            mods::loadAll(config().modsDir, config().enabledMods);
            dotnet::host().finishLoading();
            runtime::installNetGuard();
            BL_INFO("probe: %zu mod(s) loaded", mods::loadedCount());
            registerUnloadedPool(countMissingItemKeys());
            registerUnloadedWall();
            prepareModNpcs();

            installCheats();
            installDevTools();
            installFramePacing();
            graphics::installRenderHook();
            installModItemSave();
            installVisualItemClone();
            installModTileSave();
            installModNpcSave();
            ui::installCheatButton();
            installTextTags();
            markCoreReady();
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(kRetryGapMs));
    }
    BL_ERROR("probe: il2cpp was not ready in time");
}

}

void startResolutionProbe() {
    std::thread(probeThread).detach();
}

}
