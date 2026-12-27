# ARMv7 beta

Keep a backup of your players and worlds. Install updates over the existing app using the same signing key. If Android reports a signature conflict, stop and keep the previous installation.

## Before filing a report

1. Record the version and Android build number, device model, Android version and available storage.
2. Try the tutorial or a disposable world with one mod plus required dependencies. Note the first action that failed, the weapon or NPC involved, and whether this was single player or multiplayer.
3. In a diagnostic build, export Settings → Diagnostics → ZIP. Review the archive before sharing. Keep logs private if they include personal information.

## Catalog runs in private diagnostic builds

Settings → Developer → Automatic mod test → select a compatible player and world → Run or resume catalog. Select real saves as the source. The runner creates throwaway copies. It downloads and executes third-party mod code with the permissions of the game. Separate folders protect against normal package replacement, but do not sandbox the code. Use a trusted catalog, Wi-Fi and a charger.

Keep the app in the foreground. Between games you can pause or stop the queue. If Android removes the launcher, reopen the same option to resume. The queue records the next package and skips an interrupted case on retry. A package has up to three retries when a case was in progress. A four-minute interval without test progress is recorded as a timeout. A system crash dialog or device lock can require intervention.

The ZIP includes CatalogReport.log. FINISHED means the runner reached the end. NOT_TRIGGERED means that no item use or equipment change was detected for at least one case. SETUP_ERROR means the package or its dependencies could not be prepared. An interrupted process does not prove which mod caused the crash. The automated pass covers registered items, buffs, NPCs and nine base-game probes. It does not certify damage, mining, networking, every weapon combination or every boss phase.

## Version policy

The beta is **v50**. After the beta use **Major.Minor.Patch.Bug**. Major covers large changes, Minor covers significant features, Patch covers smaller features and corrections, and Bug covers bug fixes. The Android version code increases independently.
