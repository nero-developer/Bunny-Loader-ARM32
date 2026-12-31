#pragma once

namespace bl::runtime {

void installFramePacing();

void tickFramePacing();
bool hideDust();
bool simpleSky();
int previewSodiumScale(int scale);
void applySodiumOptions(int flags, int scale);

}
