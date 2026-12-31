using System.Collections.Generic;
using Terraria.ModLoader;
using Microsoft.Xna.Framework.Graphics;

namespace Terraria;

public readonly partial struct Main
{
    public static unsafe ref TileData tile => ref *(TileData*)TileMemory.World;

    [System.ThreadStatic] static Player currentPlayerOverride;

    public static Player CurrentPlayer => currentPlayerOverride.IsNull ? LocalPlayer : currentPlayerOverride;

    internal static Player CurrentPlayerOverride
    {
        get => currentPlayerOverride;
        set => currentPlayerOverride = value;
    }

    public static IEnumerable<WorldItem> ActiveItems
    {
        get
        {
            var items = item;
            for (int i = 0; i < maxItems && i < items.Length; i++)
            {
                WorldItem current = items[i];
                if (current.IsNull) continue;
                Item inner = current.inner;
                if (!inner.IsNull && inner.type != 0) yield return current;
            }
        }
    }

    public static IEnumerable<Player> ActivePlayers
    {
        get
        {
            var players = player;
            for (int i = 0; i < maxPlayers && i < players.Length; i++)
            {
                Player current = players[i];
                if (!current.IsNull && current.active) yield return current;
            }
        }
    }

    public void OpenShop(string shopName) => NPCShopDatabase.OpenShop(shopName);

    static SceneMetrics currentSceneMetrics;

    public static ref SceneMetrics SceneMetrics
    {
        get
        {
            currentSceneMetrics = _usingSeparateCameraSceneMetrics ? _cameraSceneMetrics : _playerSceneMetrics;
            return ref currentSceneMetrics;
        }
    }

    public static Color DiscoColor => new(DiscoR, DiscoG, DiscoB);

    public static void NewText(object o, Color? color = null) =>
        NewText(o is Terraria.Localization.LocalizedText text ? text.Value : o?.ToString(), color ?? new Color(255, 255, 255, 255));

    public static void EntitySpriteDraw(Texture2D texture, Microsoft.Xna.Framework.Vector2 position, Microsoft.Xna.Framework.Rectangle? sourceRectangle, Color color, float rotation, Microsoft.Xna.Framework.Vector2 origin, float scale, SpriteEffects effects, float worthless = 0f) =>
        EntitySpriteDraw(texture, position, sourceRectangle ?? new Microsoft.Xna.Framework.Rectangle(0, 0, texture.Width, texture.Height), color, rotation, origin, scale, effects, worthless);

    public static void EntitySpriteDraw(Texture2D texture, Microsoft.Xna.Framework.Vector2 position, Microsoft.Xna.Framework.Rectangle? sourceRectangle, Color color, float rotation, Microsoft.Xna.Framework.Vector2 origin, Microsoft.Xna.Framework.Vector2 scale, SpriteEffects effects, float worthless = 0f) =>
        EntitySpriteDraw(texture, position, sourceRectangle ?? new Microsoft.Xna.Framework.Rectangle(0, 0, texture.Width, texture.Height), color, rotation, origin, scale, effects, worthless);

    public static IEnumerable<NPC> ActiveNPCs
    {
        get
        {
            for (int i = 0; i < maxNPCs; i++)
            {
                NPC n = npc[i];
                if (n.active) yield return n;
            }
        }
    }

    public static IEnumerable<Projectile> ActiveProjectiles
    {
        get
        {
            for (int i = 0; i < maxProjectiles; i++)
            {
                Projectile p = projectile[i];
                if (p.active) yield return p;
            }
        }
    }
}
