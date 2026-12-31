#pragma once
#include <cstdint>

namespace bl::runtime {

void installScenery();
void installRunnerPacing();
void cameraBegin(void* camera);
void cameraEnd(void* camera);
void recordRunnerPhase(bool draw, int64_t cpu);

}
