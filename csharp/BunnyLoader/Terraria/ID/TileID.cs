using System;
using Terraria.ModLoader;

namespace Terraria.ID;

public readonly partial struct TileID
{
    public static partial class Sets
    {
        static bool[] countsAsHoneyForCrafting = Array.Empty<bool>();

        static bool[] countsAsLavaForCrafting = Array.Empty<bool>();

        static bool[] multiTileSway = Array.Empty<bool>();

        static bool[] clock = Array.Empty<bool>();

        static int[] openDoorID = Array.Empty<int>();

        static int[] closeDoorID = Array.Empty<int>();

        public static bool[] CountsAsHoneyForCrafting => Grow(ref countsAsHoneyForCrafting);

        public static bool[] CountsAsLavaForCrafting => Grow(ref countsAsLavaForCrafting);

        public static bool[] MultiTileSway => Grow(ref multiTileSway);

        public static bool[] Clock => Grow(ref clock, GrandfatherClocks);

        public static int[] OpenDoorID => GrowInt(ref openDoorID);

        public static int[] CloseDoorID => GrowInt(ref closeDoorID);

        static int[] GrowInt(ref int[] set)
        {
            int count = Math.Max(TileLoader.TileCount, Main.tileFrameImportant.Length);
            lock (Gate)
            {
                if (set.Length >= count) return set;
                int old = set.Length;
                Array.Resize(ref set, count);
                Array.Fill(set, -1, old, count - old);
                return set;
            }
        }
    }

    public static partial class Sets
    {
        static readonly object Gate = new();

        public static int[] CountsAsPylon = new int[] { TeleportationPylon };

        static bool[] treeSapling = Array.Empty<bool>();

        static bool[] isValidSpawnPoint = Array.Empty<bool>();

        public static bool[] IsValidSpawnPoint => Grow(ref isValidSpawnPoint, Beds);

        public static bool[] TreeSapling => Grow(ref treeSapling, Saplings, GemSaplings, VanityTreeSakuraSaplings, VanityTreeWillowSaplings);

        static bool[] Grow(ref bool[] set, params int[] vanilla)
        {
            int count = Math.Max(TileLoader.TileCount, Main.tileFrameImportant.Length);
            lock (Gate)
            {
                if (set.Length >= count) return set;
                bool first = set.Length == 0;
                Array.Resize(ref set, count);
                if (first)
                {
                    foreach (int type in vanilla)
                    {
                        if (type < count) set[type] = true;
                    }
                }
                return set;
            }
        }
    }
}
