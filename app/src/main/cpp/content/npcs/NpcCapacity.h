#pragma once

namespace bl {

constexpr int localTypeCapacity(int count, int vanilla) {
#if defined(__arm__) || defined(BL_TEST_ARM_CAPACITY)
    if (count > vanilla && count <= 4081) {
        const int alignment = count <= 1021 ? (vanilla == 697 ? 8 : 4) : 16;
        return ((count - 2) / alignment + 1) * alignment + 1;
    }
#endif
    return count;
}

constexpr int npcCapacity(int count) { return localTypeCapacity(count, 697); }
constexpr int buffCapacity(int count) { return localTypeCapacity(count, 401); }

}
