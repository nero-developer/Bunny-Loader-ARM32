#include "graphics/Motion.h"
#include <cassert>
#define BL_TEST_ARM_CAPACITY
#include "content/npcs/NpcCapacity.h"
static_assert(bl::buffCapacity(401) == 401);
static_assert(bl::buffCapacity(402) == 405);
static_assert(bl::buffCapacity(501) == 501);
static_assert(bl::npcCapacity(699) == 705);
static_assert(bl::npcCapacity(697) == 697);
static_assert(bl::npcCapacity(787) == 793);
static_assert(bl::npcCapacity(789) == 793);
static_assert(bl::npcCapacity(1022) == 1025);
#include <initializer_list>
using namespace bl::graphics;

int main() {
    for (int hz : {60, 90, 120}) {
        DrawClock clock;
        for (int i = 0; i <= 60; ++i) {
            clock.update(i / 60.);
            for (int j = 0; j < (i+1)*hz/60 - i*hz/60; ++j)
                clock.remaining(i / 60. + j / double(hz));
        }
        assert(clock.active == (hz > 60));
        if (clock.active) assert(std::abs(clock.remaining(1 + 1./120) - .5) < .001);
        clock.update(2);
        assert(!clock.active);
    }
    Motion m;
    m.sample(1, 1, 1, 10, 20);
    m.sample(2, 1, 1, 20, 24);
    assert(m.dx == -10 && m.dy == -4);
    m.sample(3, 1, 1, 200, 20);
    assert(!m.dx && !m.dy);
    m.sample(4, 2, 1, 201, 21);
    assert(!m.dx && !m.dy);
    m.sample(6, 2, 1, 202, 22);
    assert(!m.dx && !m.dy);
}
