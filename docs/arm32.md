# Building the ARM32 port

The integration baseline is [2342eed](https://github.com/JonataOliveiraa/Bunny-Loader/commit/2342eed2542410d596bd6425a344dc71ec46b63f). The Android application lives in app/, the managed API and generator in csharp/, and the companion modules in catalog/ and play/. Use samples/, tests/ and tools/ for examples, checks and build utilities.

## Private inputs

Keep the four matching ARMv7 game libraries in app/src/main/jniLibs/armeabi-v7a/, unity-classes.jar in app/libs/, game assets under local/game-assets/bin/Data/, and ARM32 reference assemblies under local/refs/DummyDll/. Sprite inputs belong under local/sprites/. Optional launcher scenes go under local/launcher-assets/. Keep signing material outside version control.

## Build

Use JDK 17, .NET 10 and the Android SDK/NDK versions declared in the Gradle scripts. Run these from the repository root on Linux with Android tooling available.

```sh
python3 tests/ARM32/check-scan.py
bash tools/build-libzt-armv7.sh
bash gradlew -Pbl.arm32Only=true :app:assembleRelease
```

The private validation job prebuilds BunnyLoader.csproj with BlPointerSize=4. Do not reuse assemblies generated for ARM64. The player package does not include the ARM32 test runner. Inspect the merged manifest, ABI list and signing certificate before delivery.
