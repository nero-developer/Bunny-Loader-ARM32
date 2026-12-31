#pragma once

#include "core/Log.h"
#include <android/performance_hint.h>
#include <cstdint>
#include <dlfcn.h>
#include <unistd.h>

namespace bl::runtime {

class RunnerHint {
    using Manager = APerformanceHintManager;
    using Session = APerformanceHintSession;
    using Get = Manager* (*)();
    using Create = Session* (*)(Manager*, const int32_t*, size_t, int64_t);
    using Report = int (*)(Session*, int64_t);
    using Close = void (*)(Session*);

    void* library = nullptr;
    Session* session = nullptr;
    Report report = nullptr;
    Close close = nullptr;
    bool unavailable = false;
    unsigned warmup = 0;

    void open() {
        if (!library) library = dlopen("libandroid.so", RTLD_NOW | RTLD_LOCAL);
        if (!library) return;
        auto get = reinterpret_cast<Get>(dlsym(library, "APerformanceHint_getManager"));
        auto create = reinterpret_cast<Create>(dlsym(library, "APerformanceHint_createSession"));
        report = reinterpret_cast<Report>(dlsym(library, "APerformanceHint_reportActualWorkDuration"));
        close = reinterpret_cast<Close>(dlsym(library, "APerformanceHint_closeSession"));
        if (!get || !create || !report || !close) return;
        auto* manager = get();
        const int32_t tid = gettid();
        if (manager) session = create(manager, &tid, 1, 12000000);
    }

public:
    void reset() {
        if (session) close(session);
        session = nullptr;
        warmup = 0;
    }

    ~RunnerHint() {
        reset();
        if (library) dlclose(library);
    }

    void submit(int64_t elapsed) {
        if (unavailable || elapsed <= 0) return;
        if (!session) {
            if (++warmup < 60) return;
            open();
            unavailable = !session;
            BL_INFO("Sodium ADPF: XNA 12 ms budget %s", session ? "active" : "unavailable");
            return;
        }
        if (report(session, elapsed)) {
            reset();
            unavailable = true;
            BL_WARN("Sodium ADPF: reporting stopped");
        }
    }
};

}
