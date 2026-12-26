# Build Bunny Loader for ARMv7

Use JDK 17, Android SDK 34, NDK 30.0.16248370 and the [.NET SDK pinned by the project](../global.json). Set the Android SDK path in `local.properties`. Keep all game files from the same build.

| Local path | Contents |
| --- | --- |
| `Apps/Loader/src/main/jniLibs/armeabi-v7a/` | ARMv7 libraries including libmain.so, libunity.so, libil2cpp.so and libGNS_Wrapper.so |
| `Assets/GameData/src/main/assets/` | Game data including bin/Data/Managed/Metadata/global-metadata.dat |
| `Dependencies/GameReferences/DummyDll/` | ARM32 references including Assembly-CSharp.dll |
| `Apps/Loader/libs/unity-classes.jar` | Matching Unity Java classes |
| `keystore.properties` | Local release signing settings for storeFile, storePassword, keyAlias and keyPassword |

### Multiplayer Mod

The optional ARMv7 ZeroTier library uses the official [libzt sources](https://github.com/zerotier/libzt/tree/a707ea6ae0910efdc1125d04758c411e2e9ea4f9). With Bash, CMake, Ninja and Git available, set `ANDROID_NDK_HOME` to the NDK directory and run `bash Tools/build-libzt-armv7.sh` before assembling. The script checks the ELF class, ARM machine type and the 21 exports used by Multiplayer Mod 3.2.2. It puts the library and its license under `Apps/Loader/build/generated/`. Run the script again after a clean.

### Release

In PowerShell, run the following from the repository root. The ARM32 flag selects four-byte pointers for the C# generator.

```powershell
.\gradlew.bat :app:assembleRelease "-Pbl.arm32Only=true" --max-workers=1 --no-parallel
```

Keep signing keys, game assets, dumps and proprietary libraries out of Git.


The ARM32 build uses the same application ID as upstream. Android will reject an update signed with a different key. Export your saves before changing builds. Keep publicly distributed forks consistent with the [trademark policy](../TRADEMARKS.md).
