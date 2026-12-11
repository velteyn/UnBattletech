using Godot;
using BattleTechCHI.Data;

namespace BattleTechCHI.Combat;

public static class CombatResolver
{
    // RNG: exact port of `19FC:0BC0` lives in CombatRng (Godot-free, testable).
    // State = 3 bytes at main-DS 0x4FC0; single die = `017D:19F3`
    // (& 7, reject > 5, +1); 2D6 = `017D:19DD`. See docs/t3-differential.md.
    public static byte RngByte() => CombatRng.NextByte();

    public static int Roll2D6() => CombatRng.Roll2D6();

    private static int RngDie() => CombatRng.NextDie();

    // ─── MOVEMENT ───

    public static Direction8 CalcMoveDirection(int srcX, int srcY, int dstX, int dstY)
    {
        int dx = dstX - srcX;
        int dy = srcY - dstY;
        if (dx == 0 && dy == 0)
            return Direction8.None;
        double angle = Math.Atan2(dy, dx) * 4.0 / Math.PI;
        int octant = ((int)Math.Round(angle) + 8) % 8;
        return (Direction8)octant;
    }

    // ─── LINE OF SIGHT ───

    public static bool CheckLoS(int ax, int ay, int bx, int by, byte[] tileProperties, byte skillGate)
    {
        int dx = Math.Abs(bx - ax);
        int dy = -Math.Abs(by - ay);
        int sx = ax < bx ? 1 : -1;
        int sy = ay < by ? 1 : -1;
        int err = dx + dy;
        int x = ax, y = ay;
        while (true)
        {
            int tileIdx = y * 24 + x;
            if (tileIdx >= 0 && tileIdx < tileProperties.Length)
                if (tileProperties[tileIdx] >= skillGate)
                    return false;
            if (x == bx && y == by)
                return true;
            int e2 = 2 * err;
            if (e2 >= dy)
            {
                if (x == bx) return true;
                err += dy;
                x += sx;
            }
            if (e2 <= dx)
            {
                if (y == by) return true;
                err += dx;
                y += sy;
            }
        }
    }

    // ─── TO-HIT ───

    public static int ComputeTargetNumber(
        ActionCode actionCode, int weaponId, int skillMod,
        int terrainMod, int heatPenalty, bool storyPenalty)
    {
        int tn = weaponId == 33 ? 3 : (int)actionCode * 2 + 4;
        tn += skillMod;
        tn += terrainMod;
        tn += heatPenalty;
        if (storyPenalty) tn += 2;
        return tn;
    }

    public static int ComputeHeatPenalty(int heatPool)
    {
        int p = 0;
        if (heatPool >= 8) p++;
        if (heatPool >= 13) p++;
        if (heatPool >= 17) p++;
        if (heatPool >= 24) p++;
        return Math.Min(p, 4);
    }

    public static int ComputeSkillMod(byte byte24, byte byte25)
    {
        return PopCount((byte)(byte24 & 0x07)) + PopCount((byte)(byte25 & 0x07));
    }

    private static int PopCount(byte b)
    {
        int count = 0;
        for (int i = 0; i < 3; i++)
            if ((b & (1 << i)) == 0)
                count++;
        return count;
    }

    // ─── HEAT ───

    public static void AddWeaponHeat(MechState unit, int weaponId)
    {
        var weapons = WeaponData.Weapons;
        if (weaponId >= 1 && weaponId <= weapons.Length)
            unit.HeatPool += weapons[weaponId - 1].HeatGenerated;
    }

    /// <summary>End-of-round: player heat copied to penalty then pool reset; enemy pool never cleared.</summary>
    public static void DissipateHeat(MechState unit)
    {
        unit.HeatPenalty = ComputeHeatPenalty(unit.HeatPool);
        unit.HeatPool = 0;
    }

    // ─── HIT LOCATION ───

    /// <summary>Arc rows in the original table order (values of the `[0x2D11]` selector).</summary>
    public enum HitLocationArc { Left = 0, Front = 1, Rear = 2, Right = 3 }

    // Original location codes (`0x11`..`0x1B`) as stored in the binary and
    // live-verified against the armour array (docs/engine/viewport.md).
    private const byte CodeLeftArm = 0x11;
    private const byte CodeLeftTorso = 0x12;
    private const byte CodeLeftLeg = 0x13;
    private const byte CodeHead = 0x14;
    private const byte CodeCenterTorso = 0x15;
    private const byte CodeRightArm = 0x16;
    private const byte CodeRightTorso = 0x17;
    private const byte CodeRightLeg = 0x18;
    private const byte CodeLeftTorsoRear = 0x19;
    private const byte CodeCenterTorsoRear = 0x1A;
    private const byte CodeRightTorsoRear = 0x1B;

    // `0x3858:0x2E40`, 11 bytes per row, column = 2D6 (2..12).
    // Row order is the arc code returned by the `[0x2D11]` selector table.
    private static readonly byte[][] HitLocationTable =
    {
        // left : 2D6 = 2..12
        new byte[] { 0x12, 0x13, 0x11, 0x11, 0x13, 0x12, 0x15, 0x17, 0x16, 0x18, 0x14 },
        // front
        new byte[] { 0x15, 0x16, 0x16, 0x18, 0x17, 0x15, 0x12, 0x13, 0x11, 0x11, 0x14 },
        // rear
        new byte[] { 0x1A, 0x16, 0x16, 0x18, 0x1B, 0x1A, 0x19, 0x13, 0x11, 0x11, 0x14 },
        // right
        new byte[] { 0x17, 0x18, 0x16, 0x16, 0x18, 0x17, 0x15, 0x12, 0x11, 0x13, 0x14 },
    };

    private static HitLocation DecodeLocation(byte code) => code switch
    {
        CodeLeftArm => HitLocation.LeftArm,
        CodeLeftTorso => HitLocation.LeftTorso,
        CodeLeftLeg => HitLocation.LeftLeg,
        CodeHead => HitLocation.Head,
        CodeCenterTorso => HitLocation.CenterTorso,
        CodeRightArm => HitLocation.RightArm,
        CodeRightTorso => HitLocation.RightTorso,
        CodeRightLeg => HitLocation.RightLeg,
        CodeLeftTorsoRear => HitLocation.LeftTorsoRear,
        CodeCenterTorsoRear => HitLocation.CenterTorsoRear,
        CodeRightTorsoRear => HitLocation.RightTorsoRear,
        _ => HitLocation.CenterTorso,
    };

    /// <summary>
    /// Port of `1465:14F6D`: `2D6`, column = roll, row = arc → original location
    /// code → enum. The arc selector itself (`[0x2D11]` indexed by the target's
    /// linked-location field minus a base returned by `fn0971`) is not modelled
    /// by the rebuild, so callers default to the front row.
    /// </summary>
    public static HitLocation RollHitLocation(HitLocationArc arc = HitLocationArc.Front)
    {
        int roll = Roll2D6();
        return LocationForRoll(roll, arc);
    }

    /// <summary>Pure table lookup (no RNG) — exposed for deterministic tests.</summary>
    public static HitLocation LocationForRoll(int roll, HitLocationArc arc = HitLocationArc.Front)
    {
        if (roll < 2) roll = 2;
        if (roll > 12) roll = 12;
        return DecodeLocation(HitLocationTable[(int)arc][roll - 2]);
    }

    /// <summary>
    /// Port of `1465:15029` (kick override): `[0x2E43 + (RNG &amp; 8)]`, i.e. the
    /// byte at table offsets 3/11 = `0x13` (left leg) or `0x18` (right leg).
    /// No 2D6 is drawn on this path.
    /// </summary>
    public static HitLocation RollKickLocation()
        => (RngByte() & 8) == 0 ? HitLocation.LeftLeg : HitLocation.RightLeg;

    // ─── CRITICALS ───

    public static int CheckCritical(int roll)
    {
        if (roll >= 8)
            return (roll - 8) / 2 + 1;
        return 0;
    }

    /// <summary>Apply critical damage to a location's components.</summary>
    public static void ApplyCriticalDamage(MechState target, HitLocation loc, int multiplier)
    {
        if (!target.IsMech) return;
        int idx = (int)loc;
        if (idx < 0 || idx >= target.CriticalFlags.Length) return;
        target.CriticalFlags[idx] = (byte)Math.Min(target.CriticalFlags[idx] + multiplier, 3);
    }

    // ─── WEAPON LOOKUP ───

    public static int GetWeaponDamage(int weaponId)
    {
        var weapons = WeaponData.Weapons;
        if (weaponId >= 1 && weaponId <= weapons.Length)
            return weapons[weaponId - 1].Damage;
        return 0;
    }

    public static int GetWeaponHeat(int weaponId)
    {
        var weapons = WeaponData.Weapons;
        if (weaponId >= 1 && weaponId <= weapons.Length)
            return weapons[weaponId - 1].HeatGenerated;
        return 0;
    }

    /// <summary>
    /// Cluster class code from the original weapon record's byte 1
    /// (`0x3858:0x2EE4`), mapped from the rebuild's weapon IDs.
    /// Encoding (verified against the live-captured table plus the name skew):
    /// 2=SRM-2, 3=SRM-4, 4=LRM-5, 5=SRM-6, 6=LRM-10, 7=LRM-15, 8=LRM-20.
    /// 0/1 = no cluster; bit 7 set = non-mech-fire path.
    /// </summary>
    public static int ClusterFlag(int weaponId) => weaponId switch
    {
        9 or 26 => 2,   // SRM-2
        10 or 27 => 3,  // SRM-4
        12 or 29 => 4,  // LRM-5
        11 or 28 => 5,  // SRM-6
        13 or 30 => 6,  // LRM-10
        14 or 31 => 7,  // LRM-15
        15 or 32 => 8,  // LRM-20
        _ => 0,
    };

    /// <summary>True if the weapon uses the shared cluster-hits table.</summary>
    public static bool IsClusterWeapon(int weaponId) => ClusterFlag(weaponId) >= 2;

    // `0x3858:0x2E5E`, 93 bytes. Read as a flat array: `[7*2D6 + flag]`.
    // Classes 7/8 (LRM-15/20) deliberately spill one cell into the next row's
    // column 0/1, so the table carries two extra trailing cells (indices 91/92).
    private static readonly byte[] ClusterHitsTable =
    {
        0x19, 0x13, 0x11, 0x11, 0x14, 0x17, 0x18,
        0x16, 0x16, 0x18, 0x17, 0x15, 0x12, 0x11,
        0x13, 0x14, 0x01, 0x01, 0x01, 0x02, 0x03,
        0x05, 0x06, 0x01, 0x02, 0x02, 0x02, 0x03,
        0x05, 0x06, 0x01, 0x02, 0x02, 0x03, 0x04,
        0x06, 0x09, 0x01, 0x02, 0x03, 0x03, 0x06,
        0x09, 0x0C, 0x01, 0x02, 0x03, 0x04, 0x06,
        0x09, 0x0C, 0x01, 0x03, 0x03, 0x04, 0x06,
        0x09, 0x0C, 0x02, 0x03, 0x03, 0x04, 0x06,
        0x09, 0x0C, 0x02, 0x03, 0x04, 0x05, 0x08,
        0x0C, 0x10, 0x02, 0x03, 0x04, 0x05, 0x08,
        0x0C, 0x10, 0x02, 0x04, 0x05, 0x06, 0x0A,
        0x0F, 0x14, 0x02, 0x04, 0x05, 0x06, 0x0A,
        0x0F, 0x14,
    };

    /// <summary>
    /// Port of `1465:1506A`: one `2D6`, then `hits = table[7*roll + flag]`.
    /// Flags ≤ 1 never reach this path in the original (single hit of byte-0
    /// damage); this helper mirrors that by returning 1.
    /// </summary>
    public static int RollClusterHitsForFlag(int flag)
    {
        if (flag <= 1) return 1;
        int roll = Roll2D6();
        return ClusterHitsForRoll(roll, flag);
    }

    /// <summary>Pure table lookup (no RNG) — exposed for deterministic tests.</summary>
    public static int ClusterHitsForRoll(int roll, int flag)
    {
        if (flag <= 1) return 1;
        if (roll < 2) roll = 2;
        if (roll > 12) roll = 12;
        return ClusterHitsTable[7 * roll + flag];
    }

    /// <summary>Cluster hits for a rebuild weapon id (see <see cref="ClusterFlag"/>).</summary>
    public static int RollClusterHits(int weaponId) => RollClusterHitsForFlag(ClusterFlag(weaponId));

    // ─── DAMAGE APPLICATION ───

    /// <summary>Apply damage to a mech at a hit location. Returns true if location destroyed.</summary>
    public static bool ApplyLocationDamage(MechState target, HitLocation loc, int damage)
    {
        if (!target.IsMech) return false;
        int idx = (int)loc;
        if (idx < 0 || idx >= target.CurrentArmour.Length) return false;

        int remaining = damage;

        // Apply armour first
        if (target.CurrentArmour[idx] > 0)
        {
            int armourDamage = Math.Min(remaining, target.CurrentArmour[idx]);
            target.CurrentArmour[idx] -= armourDamage;
            remaining -= armourDamage;
        }

        // Remaining damage goes to structure
        if (remaining > 0)
        {
            int structDamage = Math.Min(remaining, target.CurrentStructure[idx]);
            target.CurrentStructure[idx] -= structDamage;
            remaining -= structDamage;
        }

        return target.CurrentStructure[idx] <= 0;
    }

    /// <summary>Check if a mech is destroyed (all critical locations zero).</summary>
    public static bool IsMechDestroyed(MechState target)
    {
        if (!target.IsMech) return !target.Alive;
        return target.CurrentStructure[(int)HitLocation.CenterTorso] <= 0 ||
               target.CurrentStructure[(int)HitLocation.Head] <= 0;
    }

    /// <summary>Ammo explosion check: 2D6 >= 8, multiplier = (roll-8)/2+1.</summary>
    public static int CheckAmmoExplosion(int roll)
    {
        if (roll >= 8)
            return (roll - 8) / 2 + 1;
        return 0;
    }

    // ─── KILL CHAIN ───

    /// <summary>Process the 4-phase kill chain for a destroyed unit.</summary>
    public static void ProcessKillChain(CombatState state, int targetSlot)
    {
        if (targetSlot < 0 || targetSlot >= 24) return;
        var target = state.Units[targetSlot];

        // Phase 1: Mark combat slot with bit 7 (destroyed)
        state.KillUnit(targetSlot);

        // Phase 2: Overkill handling — zero all structure
        if (target.IsMech)
        {
            for (int i = 0; i < target.CurrentStructure.Length; i++)
                target.CurrentStructure[i] = 0;
        }

        // Phase 3: Clear fog for destroyed unit
        state.ResetFogForUnit(targetSlot);

        // Phase 4: Death message via GD.Print
        GD.Print($"  Unit {targetSlot} destroyed!");
    }
}
