#pragma once

#include "core/Log.h"
#include <cstdint>
#include <sys/prctl.h>
#include <time.h>
#include <unistd.h>

namespace frameprobe {

#if defined(BL_FRAME_DIAGNOSTICS) && BL_FRAME_DIAGNOSTICS
inline constexpr bool detailed = true;
#else
inline constexpr bool detailed = false;
#endif

struct Stamp {
    int64_t wall, cpu;

    static int64_t read(clockid_t id) {
        timespec t{};
        if (clock_gettime(id, &t)) return -1;
        return int64_t(t.tv_sec) * 1000000000 + t.tv_nsec;
    }

    static Stamp now() {
        return {read(CLOCK_MONOTONIC), read(CLOCK_THREAD_CPUTIME_ID)};
    }
};

struct Window {
    Stamp last{}, span{}, work{};
    unsigned count = 0;

    int64_t record(const char* phase, Stamp start) {
        auto end = Stamp::now();
        if (start.wall <= 0 || start.cpu < 0 || end.wall < start.wall || end.cpu < start.cpu ||
            start.wall < last.wall || start.cpu < last.cpu || (last.wall && end.wall - last.wall > 250000000)) {
            *this = {};
            return -1;
        }
        if (last.wall) {
            span.wall += end.wall - last.wall;
            span.cpu += end.cpu - last.cpu;
            work.wall += end.wall - start.wall;
            work.cpu += end.cpu - start.cpu;
            if (++count == 240) {
                char name[16]{};
                prctl(PR_GET_NAME, name, 0, 0, 0);
                const double ms = 1e-6 / count;
                BL_INFO("Sodium probe %s tid=%d %s n=%u cycle=%.3f cpu=%.3f phase=%.3f phaseCpu=%.3f gap=%.3f gapCpu=%.3f ms",
                        phase, int(gettid()), name, count, span.wall * ms, span.cpu * ms,
                        work.wall * ms, work.cpu * ms, (span.wall - work.wall) * ms,
                        (span.cpu - work.cpu) * ms);
                *this = {};
            }
        }
        last = end;
        return end.cpu - start.cpu;
    }
};

}
