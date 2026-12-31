# Changelog

## ARMv7 mod compatibility

Restored tile and shader bindings, matrix calls and hook names. See the [API report](Docs/arm32-api.md) for architecture-specific layouts.

## v50 beta

- Port the SetFactory overloads and named boolean set bounds checks for mod compatibility.
- Limit background texture decoding to two workers on ARMv7. Stop queuing new decodes when ready buffers reach 24 MiB. Individual in-flight images can still exceed this threshold.
- Adapt Mantovani's texture pack changes through [PR #54](https://github.com/JonataOliveiraa/Bunny-Loader/pull/54) at `a556aff7`. Includes inventory slot backgrounds, HUD fill ordering, minimap frames and layout textures.

## Unreleased

### Launcher and ARMv7 runtime

- Add [Mantovani’s Modpacks](Docs/mantovani-ports.md#modpacks), restore animated selection and allow minimizing the compilation dialog.
- Port [#40](https://github.com/JonataOliveiraa/Bunny-Loader/pull/40) to disable the in-game mod menu for the current session.
- Request Players and Worlds separately through the Android document picker.
- Port [Mantovani’s follow-up PRs](Docs/mantovani-ports.md), including touch regions, item slots, map colors, package selection, import reports, tag rendering and HUD textures.
- Build a single Bunny Loader package under `com.bunnyloader.potatolabs`. Back up saves before changing package or signing key.
- Import worlds, characters and their maps directly through Terraria’s Android document provider. Keep only read access and let the user release it. Compare existing copies, including maps, before allocating a new name.
- Export worlds and characters with supported mod sidecars. Include character maps. Import standalone saves or ZIP archives without overwriting an existing save.
- Select the bundled ARMv7 libzt only when Multiplayer Mod requests its embedded ARM64 library. Keep the original mod archive unchanged.

### Packages and compatibility

- Port [#38](https://github.com/JonataOliveiraa/Bunny-Loader/pull/38) by MantovaniDevTrue and keep import progress visible across tabs.
- Add select-all for the current filter, drag selection with edge scrolling and a compact compilation dialog.
- Keep descriptions visible while remote media downloads and restore the short startup animation.
- Reserve the built-in performance module identity. Public builds omit its package and implementation.
- Provide a parameterless MiscShaderData.Apply overload for older ARMv7 mod callers.
- Show a message when the optional Discord SDK or its app ID is missing.
- Pass large list and dictionary values inline on ARMv7. This fixes the startup crash seen when registering Split bestiary data on the Galaxy A13.
- Restore legacy by-value getters alongside static ref-readonly properties in the ARM32 runtime at build time. Mod assemblies stay untouched.
- Exclude the duplicate collision declaration from ARM32 builds.
- Known issues include drop report layout checks, some NPC limits, and memory pressure when loading the entire catalog.

### NPC dialogue, death and callback returns

- Adapted the upstream SetTalkNPC and HappinessClicked hooks for town portraits, localized mood and housing text. Portraits reuse cached images and fall back to the original head for oversized textures.
- Moved CheckDead, PreKill and OnKill to guarded ARMv7 stages. Whole-method callbacks remain available if the layout differs. Boss potion cancellation now resumes after the call, outside the hook entry.
- Preserved r12 and FPSCR across ARM32 callbacks. World updates, NPC regeneration, scaling and boss drops now return an explicit continuation.
- Used the IL2CPP static data accessor and pointer-sized class layout for managed field and tile access.

### Town NPCs and drawing

- Added ARMv7 stages for throwing, shooting, magic and melee inside AI_007_TownEntities. The adapter calls TownNPCAttackStrength and TownNPCAttackCooldown after damage calculation and before the game updates its attack timers. Both the base cooldown and random extra cooldown are passed by reference.
- TownNPCAttackProj and TownNPCAttackProjSpeed can change projectile type, attack delay, speed, gravity correction and spread before launch. TownNPCAttackShoot can change the in-between-shots flag. Throwing uses the random vector call inside the active NPC attack.
- Applied TownNPCAttackMagic to aura light and TownNPCAttackSwing to swing dimensions and the melee rectangle.
- Added native DrawTownAttackGun and DrawTownAttackSwing stages in DrawNPCExtras. Mods receive the item texture, source rectangle, scale, holdout or swing size and swing offset.
- Added PreDrawInWorld, PostDrawInWorld, PreDrawInInventory and PostDrawInInventory stages in DrawItem and DrawItemIcon. The inventory stage reads the game's frame, colors, origin, position and fitted scale. Cancelled draws still reach the post stage.
- Adjusted inline item rendering for text with one or more zero RGB channels. Black remains excluded.

### Compatibility and fallback behavior

The native stages target the local ARMv7 game library. The loader compares the expected instruction sequences before installing each stage group. These checks can reject a different game build. The managed fallbacks remain available for town attacks, NPC drawing and item drawing. They cannot reproduce all native timing changes, and some sprite and icon parameters are approximations. The inline color change is skipped if the expected sequence is absent.

The NPC event mask covers AI, frame selection, effect reset, activity, regeneration, scaling, defaults and death. The system stage dispatcher accepts the player, NPC and item begin/end stages, gore end, transform and clock advance. This describes source coverage only. Loot ordering can still differ from ARM64 on the whole-method fallback. This revision has not been compiled or run on a device.

### Earlier port work

- Added ARM32 argument packing, eight-byte alignment for wide values and indirect structure returns. Separated pointer-sized arguments from 64-bit integers.
- Added NPC scaling and loot handling, projectile adjustments and world and inventory item drawing callbacks.
- Integrated [Steam resource packs](https://github.com/JonataOliveiraa/Bunny-Loader/pull/16) from MantovaniDevTrue at f1784ba7, including SteamPipe, Zstd, XNB conversion, subpacks, translations and synchronization. Kept the old native table size for runtimes without ResourceSoundPacks.
- Stage package extraction before replacing an installed version and retain the previous copy during replacement.
