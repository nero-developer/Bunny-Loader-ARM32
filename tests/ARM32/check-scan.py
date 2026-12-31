from pathlib import Path
import subprocess
import tempfile

cpp = Path("app/src/main/cpp")
source = (cpp / "content/projectiles/ProjectileStrikes.cpp").read_text()
scan = source[source.index("struct Rect"):source.index("bool resolveScan")]
scan = scan[:scan.index("Il2CppArray* readArray")] + """
Il2CppArray* table;
Il2CppArray* readArray(FieldInfo*) { return table; }
""" + scan[scan.index("template <typename T>"):]

test = """
#include "il2cpp/Types.h"
#include <cassert>
#include <climits>
#include <cstddef>
""" + scan + """
struct Target { unsigned char active; Vec2 position; int width, height; Vec2 net; };
struct Shot { int type, style; };
int main() {
    g_at = {0, 4, 0, 0, offsetof(Target, position), offsetof(Target, width),
            offsetof(Target, height), offsetof(Target, net)};
    struct { Il2CppArray header; unsigned char flags[3]; } types{};
    table = &types.header;
    table->length = 3;
    Shot s{1, 0};
    assert(plainCollision(&s));
    types.flags[1] = 1;
    assert(!plainCollision(&s));
    for (int style : {15, 19, 137, 190}) {
        Shot unusual{0, style};
        assert(!plainCollision(&unusual));
    }
    Shot unknown{3, 0};
    assert(!plainCollision(&unknown));
    struct { Il2CppArray header; Target* entries[200]; } world{};
    Target enemies[200]{};
    for (int i = 0; i < 200; ++i) world.entries[i] = enemies + i;
    Rect hit{0, 0, 12, 8};
    assert(!nearAny(hit, &world.header));
    enemies[199] = {1, {20, 0}, 10, 10, {0, 0}};
    assert(!nearAny(hit, &world.header));
    enemies[199].net.x = -1;
    assert(nearAny(hit, &world.header));
    enemies[199].active = 0;
    assert(!nearAny(hit, &world.header));
    world.entries[1] = nullptr;
    assert(nearAny(hit, &world.header));
}
"""
with tempfile.TemporaryDirectory() as root:
    binary = Path(root) / "scan"
    subprocess.run(["clang++", "-std=c++20", "-include", "initializer_list", "-I", str(cpp),
                    "-x", "c++", "-", "-o", str(binary)], input=test, text=True, check=True)
    subprocess.run([binary], check=True)
