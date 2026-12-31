# ARM32 review checklist

The integration baseline is 0.5.17-beta. Keep the official launcher, menu, saves and package workflows in sync with upstream. ARM32 Sodium is the optional built-in mod in this branch.

## Build verification

- Run the upstream layout check and the ARM32 projectile scan checks.
- Compile the managed API with 4-byte pointers. Verify the game references, runtime files, native code and generated bindings target the same ABI.
- Build the release and run Android unit tests, including ELF32 and ELF64 dependency parsing.
- Inspect the APK for the ARMv7 runtime, Example Mod and Sodium. Reject microphone and system overlay permissions.

## Hardware checks before publishing

1. Back up saves before an upgrade. Verify the signing certificate and Android version code. Test upgrading and a fresh install separately.
2. Open the store, change tabs and download a resource pack. Test background imports and package selection.
3. Start a world with Sodium disabled. Repeat with it enabled. Check scale, default settings, dust, gore and controls.
4. Compare hit counts with ordinary projectiles, whips, lasers and custom collision shapes. Check mod effects and compiler errors.
5. Test NPC saves and reloads, fights with modded weapons and multiplayer with an ARM64 host. Check player movement, mod synchronization and world persistence.

## Integration

Rebase on the maintainer's actual target branch when it exists. Review content rights, signing configuration and device results before opening a PR. Keep private build history, game assets and internal tools out of the patch.
