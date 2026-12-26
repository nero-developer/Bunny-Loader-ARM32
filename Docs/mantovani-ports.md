# ARMv7 integration notes

The patches below come from [MantovaniDevTrue](https://github.com/MantovaniDevTrue) for [Bunny Loader](https://github.com/JonataOliveiraa/Bunny-Loader). The port keeps the ARMv7 calling conventions and the existing Steam Workshop and launcher changes. Some upstream PRs have already been merged. In those cases this port uses the merged version, including follow-up fixes.

| Upstream PR | ARMv7 integration |
| --- | --- |
| [#16](https://github.com/JonataOliveiraa/Bunny-Loader/pull/16) | Steam Workshop resource packs, font and audio conversion, subpacks. |
| [#17](https://github.com/JonataOliveiraa/Bunny-Loader/pull/17) | UIItemSlot, region-based touch blocking and the mod UI input lifecycle. |
| [#26](https://github.com/JonataOliveiraa/Bunny-Loader/pull/26) | Use packed map colors for modded walls and tiles. Preserve vanilla entries. |
| [#27](https://github.com/JonataOliveiraa/Bunny-Loader/pull/27) | Update the cheat overlay and rebuild its DEX from Java when the native library builds. |
| [#28](https://github.com/JonataOliveiraa/Bunny-Loader/pull/28) | Import multiple packages with Android’s document picker while retaining Steam import. |
| [#29](https://github.com/JonataOliveiraa/Bunny-Loader/pull/29) | Select, enable, disable and remove packages in batches. |
| [#30](https://github.com/JonataOliveiraa/Bunny-Loader/pull/30) | Expose ItemID.Sets.BossSummon in the split ARMv7 ItemID sources and update both sample items. |
| [#31](https://github.com/JonataOliveiraa/Bunny-Loader/pull/31) | Newest-first catalog sorting. Reuse the parsed date and avoid duplicate spotlight results. |
| [#32](https://github.com/JonataOliveiraa/Bunny-Loader/pull/32) | Render text tags in launcher screens and strip them from plain-text fields. |
| [#33](https://github.com/JonataOliveiraa/Bunny-Loader/pull/33) | Parse color and gradient tags in native UI text. |
| [#34](https://github.com/JonataOliveiraa/Bunny-Loader/pull/34) | Hook supported draw and measure methods and scan tag candidates in place. |
| [#35](https://github.com/JonataOliveiraa/Bunny-Loader/pull/35) | Retry pending pack assets and resolve HUD aliases by pack priority. |
| [#36](https://github.com/JonataOliveiraa/Bunny-Loader/pull/36) | Report import conflicts, cancellations and failed filenames. Count all imported subpacks. |
| [#38](https://github.com/JonataOliveiraa/Bunny-Loader/pull/38) | Minimize an import to a floating card and reopen it for update or subpack choices. |
| [#40](https://github.com/JonataOliveiraa/Bunny-Loader/pull/40) | Tap the bunny logo and confirm to hide the overlay until the next game session. |

## Modpacks

The [seven-part Modpacks series](https://github.com/MantovaniDevTrue/Bunny-Loader/tree/stack/modpack-07-export-import) by Mantovani, through `a1f06c04`, adds the local collection, preview, apply, undo and `.blpack` exchange. [PR #29](https://github.com/JonataOliveiraa/Bunny-Loader/pull/29) provides shared selection controls.

The ARMv7 port keeps built-in packages outside shared sets, rejects path separators in package IDs and keeps the outer archive open between nested packages.
