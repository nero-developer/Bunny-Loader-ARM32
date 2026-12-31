# ARM32 • 0.5.17-beta

Unreleased integration preview. This page covers the 32-bit port.

- Added ARMv7 support to native hooks, IL2CPP bindings, Mono and C# proxy generation.
- Adapted projectile collision checks and effect compilation for 32-bit Android.
- Included ARM32 Sodium as an optional preinstalled mod. Enable it in Packages to show its settings.
- Restored the upstream launcher, in-game menu, console completion and package controls.
- Added ELF32 dependency checks and retained support for ELF64.
- Removed the internal mod test runner, floating window and microphone access from the player build.
- Restored 225 missing upstream API signatures. See the [comparison](../../docs/arm32-api.md) for the remaining architecture differences.

Back up your worlds and characters before testing.
