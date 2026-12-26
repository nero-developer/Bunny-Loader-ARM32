#pragma once
#include <string>
#include "Bridge/GameRuntime/Types.h"

namespace bl::runtime {

void installModItemSave();
int countMissingItemKeys();
Il2CppObject* expandChestItem(int chestIndex, int slot);
bool storeChestItemData(int chestIndex, int slot, Il2CppObject* item);

}
