using System;
using System.Text.Json;

namespace Terraria.ModLoader.Core;

internal enum FrameSkipOption
{
    Auto,
    On,
    Off,
}

internal static class FrameSkipSetting
{
    const string Name = "frameskip", Property = "Mode";

    static bool forcing;

    internal static FrameSkipOption Mode { get; private set; }

    internal static void Install() =>
        ItemHooks.Once("FrameSkipSetting", () =>
        {
            Restore();
            GeneralSettingRow.AddButton("FrameSkipRow", () => GeneralSettingRow.Text("FrameSkip" + Mode), () => Set((FrameSkipOption)(((int)Mode + 1) % 3)));
        });

    static void Restore()
    {
        FrameSkipOption mode = FrameSkipOption.Auto;
        try
        {
            if (SettingFile.Read(Name, Property) is { ValueKind: JsonValueKind.String } value
                && Enum.TryParse(value.GetString(), out FrameSkipOption parsed) && Enum.IsDefined(parsed))
                mode = parsed;
        }
        catch (Exception e)
        {
            BunnyLoader.Log.Warn($"FrameSkip: save path unavailable ({e.Message}); using Auto");
        }

        Apply(mode);
    }

    internal static void Set(FrameSkipOption mode)
    {
        Apply(mode);
        SettingFile.Write(Name, Property, mode.ToString());
    }

    // TODO: a stall longer than 0.25 s is never caught up in any mode; Game.UnityUpdate resets its clock natively.
    // TODO: Off and On were only measured on MuMu (60 Hz); check them on a phone with a 90/120 Hz screen (highFrameRate path).
    static void Apply(FrameSkipOption mode)
    {
        Mode = mode;

        XNAUnityRunner runner = XNAUnityRunner._instance;
        if (!runner.IsNull) runner.DisableVariableUpdate = mode == FrameSkipOption.Off;

        bool force = mode == FrameSkipOption.On;
        if (force == forcing) return;

        forcing = force;
        if (force) Microsoft.Xna.Framework.On_Game.UnityUpdate += ForceVariableUpdate;
        else Microsoft.Xna.Framework.On_Game.UnityUpdate -= ForceVariableUpdate;
    }

    // TODO: the once-per-second fps check inside orig can still turn variable mode off for one frame (56-62 updates/s), dropping that frame's backlog.
    static void ForceVariableUpdate(Microsoft.Xna.Framework.On_Game.orig_UnityUpdate orig, Microsoft.Xna.Framework.Game self, float elapsedTime)
    {
        self.updateModeVariable = true;
        orig(self, elapsedTime);
    }
}
