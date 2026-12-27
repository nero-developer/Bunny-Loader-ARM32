<h1 align="center">Bunny Loader ARM32</h1>

<p align="center"><strong>An unofficial port for 32-bit Android devices</strong><br>
Based on <a href="https://github.com/JonataOliveiraa/Bunny-Loader">Bunny Loader</a> by JonataOliveiraa and contributors.</p>

<p align="center">
  <img alt="Android ARMv7" src="https://img.shields.io/badge/Android-armeabi--v7a-3DDC84?logo=android">
  <img alt="C# and .NET 10" src="https://img.shields.io/badge/C%23-.NET%2010-512BD4?logo=dotnet">
  <img alt="Source only" src="https://img.shields.io/badge/status-source%20only-d89b34">
  <a href="LICENSE.md"><img alt="License" src="https://img.shields.io/badge/license-PolyForm%20Noncommercial-596982"></a>
</p>

<p align="center">
  <a href="Docs/build-armv7.md">Build</a> ·
  <a href="CHANGELOG.md">Changelog</a> ·
  <a href="https://github.com/nero-developer/bunny-loader-arm32/releases">Releases</a>
</p>

## Beta testing

The current beta stays on **v50**. Android builds carry a separate revision number. Back up your saves before updating. See [the beta checklist](Docs/BETA.md) for reproducible reports and the version policy.

## Public build

This repository contains the ARMv7 loader. The bundled performance module is exclusive to the private build. Its package identity is reserved to prevent third-party imports from impersonating it.

## Source map

[Loader](Apps/Loader) · [Catalog](Apps/Catalog) · [Examples](Examples) · [Native tests](Tests/Native) · [Tools](Tools)

## Mods and saves

- Select packages in bulk or drag across the list.
- Save a set of mods, preview changes and exchange `.blpack` files under **Packages → Modpacks**. Only install mods from sources you trust.
- Install [Steam Workshop resource packs](Docs/resource-packs-steam-subpacks.md).
- Open **Import from Terraria** and select **Players** or **Worlds** under Terraria. Grant read access to each folder once. Some devices also request the character’s map folder. Open Terraria first if it is missing from the picker.
- Export a world or character to a ZIP. Character archives include explored maps. Saves from a newer game version may not load.

**Source only.** You need your own compatible copy of Terraria Mobile. Back up saves before switching builds.

[Upstream](https://github.com/JonataOliveiraa/Bunny-Loader) · [Mantovani’s contributions](Docs/mantovani-ports.md) · [ARMv7 port](https://github.com/nero-developer) · [License](LICENSE.md) · [Third-party notices](THIRD_PARTY_NOTICES.md) · [Trademarks](TRADEMARKS.md)
