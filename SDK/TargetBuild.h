#pragma once
#include <cstdint>

namespace TargetBuild
{
    inline constexpr double FortniteVersion = 24.20;
    inline constexpr uint64_t Changelist = 25156858;
    inline constexpr wchar_t TerrainCommand[] = L"open Asteria_Terrain";

    constexpr bool IsSupported(double Version, uint64_t CL)
    {
        return Version == FortniteVersion && CL == Changelist;
    }

    constexpr int DesiredBots(int Count, bool FillLobby, int Humans, int Capacity)
    {
        Humans = Humans < 0 ? 0 : Humans;
        Capacity = Capacity < 0 ? 0 : Capacity;
        int Available = Capacity > Humans ? Capacity - Humans : 0;
        int Wanted = FillLobby ? Count - Humans : Count;
        return Wanted < 0 ? 0 : (Wanted > Available ? Available : Wanted);
    }
}
