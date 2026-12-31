#pragma once
#include "hook/HookManager.h"
#include "core/Log.h"
#include <atomic>
#include <cstring>
#include <jni.h>
#include <link.h>
#include <sys/prctl.h>
#include <time.h>

namespace bl::runtime::worldclock {
inline std::atomic<unsigned> pulses{0};
#if defined(__arm__)
bool dispatch(jobject callback, bool cancel);
using Schedule = void (*)(void*, jobject**);
inline Schedule postFrame, removeFrame;
inline std::atomic<unsigned> lastWorldMs{0};

inline unsigned now() {
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return unsigned(t.tv_sec) * 1000u + unsigned(t.tv_nsec / 1000000);
}

inline void active(bool world) {
    lastWorldMs.store(world ? now() : 0, std::memory_order_relaxed);
}

inline void post(void* target, jobject** frame) {
    const auto last = lastWorldMs.load(std::memory_order_relaxed);
    if (last && now() - last < 160 && frame && *frame && **frame) {
        thread_local const bool unity = [] {
            char name[16]{};
            return !prctl(PR_GET_NAME, name) && !strcmp(name, "UnityChoreograp");
        }();
        if (unity && dispatch(**frame, false)) {
#if defined(BL_FRAME_DIAGNOSTICS) && BL_FRAME_DIAGNOSTICS
            pulses.fetch_add(1, std::memory_order_relaxed);
#endif
            return;
        }
    }
    postFrame(target, frame);
}

inline void remove(void* target, jobject** frame) {
    if (frame && *frame && **frame) dispatch(**frame, true);
    removeFrame(target, frame);
}

inline void install() {
    dl_iterate_phdr([](dl_phdr_info* info, size_t, void*) -> int {
        if (!info->dlpi_name || !strstr(info->dlpi_name, "/libunity.so")) return 0;
        for (int i = 0; i < info->dlpi_phnum; ++i) {
            const auto& h = info->dlpi_phdr[i];
            if (h.p_type != PT_LOAD || !(h.p_flags & PF_X) || !(h.p_flags & PF_R) ||
                h.p_vaddr > 0x60b500 || h.p_vaddr + h.p_filesz < 0x60b600) continue;
            auto* a = reinterpret_cast<unsigned char*>(info->dlpi_addr + 0x60b500);
            auto* b = a + 128;
            constexpr char prefix[] = "\x70\xb5\x05\x46\x17\x48\x0c\x46\x78\x44\x00\x78\xbf\xf3\x5b\x8f";
            if (memcmp(a, prefix, 16) || memcmp(b, prefix, 16) ||
                memcmp(a+116, "\x8d\xc5\x1a\x00\x2d\xa3\x1d\x00", 8) ||
                memcmp(b+116, "\x25\xa3\x1d\x00\xad\xa2\x1d\x00", 8)) break;
            bool ready = hook::install(b+1, reinterpret_cast<void*>(remove), reinterpret_cast<void**>(&removeFrame))
                      && hook::install(a+1, reinterpret_cast<void*>(post), reinterpret_cast<void**>(&postFrame));
            BL_INFO("Sodium clock: Unity looper=%d", ready);
            return 1;
        }
        BL_INFO("Sodium clock: system scheduling");
        return 1;
    }, nullptr);
}
#else
inline void install() {}
inline void active(bool) {}
#endif
}
