#include "pch.h"
#include "../Public/Island.h"
#include "../Public/Bots.h"
#include "../Public/Configuration.h"
#include "../Plugins/CrashReporter/Public/CrashReporter.h"
#include "../../FortniteGame/Public/BuildingSMActor.h"
#include "../../FortniteGame/Public/FortGameMode.h"
#include <algorithm>
#include <vector>

struct FRift
{
    FWeakObjectPtr Actor;
    FVector Location;
    double ActiveAt = 0;
    int32 Counts = 0, FirstCount = 0;
};

static std::vector<FRift> Rifts;

template <typename T>
static T* Field(const UObject* Object, const char* Name)
{
    auto Offset = Object ? Object->GetOffset(Name) : -1;
    return Offset == -1 ? nullptr : (T*)(__int64(Object) + Offset);
}

static const wchar_t* RiftPath = L"/MidMatchRiftPoiGameplay/Gameplay/SpawnRift/B_MMObj_POISpawnRiftIndicator.B_MMObj_POISpawnRiftIndicator_C";

static bool TurnSwitchOn(UObject* Rift)
{
    auto Switch = Field<uint8>(Rift, "Hotfix_SkipDestroyBuildingsPostDataLayerActive");
    if (!Switch)
        return false;
    if (*(float*)Switch == 1.f && *(void**)(Switch + 8) == nullptr)
        return false;
    memset(Switch, 0, 0x28);
    *(float*)Switch = 1.f;
    return true;
}

static int32 CountBuildings(const FVector& Location)
{
    TArray<ABuildingSMActor*> Buildings;
    Utils::GetAll<ABuildingSMActor>(Buildings);
    int32 Count = 0;
    for (auto& Building : Buildings)
    {
        if (!Building || Building->bActorIsBeingDestroyed || Building->bPlayerPlaced)
            continue;
        auto Away = Building->K2_GetActorLocation() - Location;
        Away.Z = 0;
        Count += Away.Magnitude() < 12000.0;
    }
    Buildings.Free();
    return Count;
}

static void TickImpl()
{
    auto World = UWorld::GetWorld();
    auto GameMode = World ? (AFortGameMode*)World->AuthorityGameMode : nullptr;
    if (!GameMode || !GameMode->HasWarmupRequiredPlayerCount())
        return;

    double Time = UGameplayStatics::GetTimeSeconds(World);
    static double NextLook = 0;
    if (Time < NextLook - 5.0)
    {
        NextLook = 0;
        Rifts.clear();
    }

    if (Time >= NextLook)
    {
        NextLook = Time + 1.0;
        auto RiftClass = (const UClass*)StaticFindObject(RiftPath, UClass::StaticClass());
        if (RiftClass)
        {
            if (auto Default = RiftClass->GetDefaultObj())
                if (TurnSwitchOn(Default))
                    Bots::Log("[Island] the rift that brings the island is loaded: it will leave the island's buildings alone\n");

            TArray<AActor*> Live;
            Utils::GetAll<AActor>(RiftClass, Live);
            for (auto& Actor : Live)
            {
                if (!Actor || Actor->bActorIsBeingDestroyed)
                    continue;
                TurnSwitchOn(Actor);
                if (std::any_of(Rifts.begin(), Rifts.end(), [&](const FRift& Rift) { return Rift.Actor.Get() == Actor; }))
                    continue;
                FRift Rift;
                Rift.Actor = FWeakObjectPtr(Actor);
                Rift.Location = Actor->K2_GetActorLocation();
                Rifts.push_back(Rift);
                Bots::Log("[Island] a rift opened at (%.0f, %.0f, %.0f), the island is on its way\n", (double)Rift.Location.X, (double)Rift.Location.Y, (double)Rift.Location.Z);
            }
            Live.Free();
        }
    }

    for (size_t i = 0; i < Rifts.size();)
    {
        auto& Rift = Rifts[i];
        auto Actor = Rift.Actor.Get();
        if (Rift.ActiveAt == 0)
        {
            auto Activated = Actor ? Field<bool>(Actor, "bNotifiedDataLayerActivate") : nullptr;
            if (!Actor)
            {
                Rifts.erase(Rifts.begin() + i);
                continue;
            }
            if (Activated && *Activated)
            {
                auto Told = Field<bool>(Actor, "bNotifiedLevelPreSpawn");
                bool bWasTold = Told && *Told;
                if (Told)
                    *Told = true;
                Rift.ActiveAt = Time;
                Bots::Log("[Island] the island is appearing (rift told beforehand: %s)\n", bWasTold ? "yes" : "no, done now");
            }
        }
        else
        {
            static const double At[] = { 10.0, 60.0, 180.0 };
            if (Time - Rift.ActiveAt >= At[Rift.Counts])
            {
                int32 Count = CountBuildings(Rift.Location);
                if (Rift.Counts == 0)
                    Rift.FirstCount = Count;
                Bots::Log("[Island] %.0fs after it appeared: %d buildings and props standing there%s\n", At[Rift.Counts], Count,
                          Rift.Counts > 0 && Count < Rift.FirstCount * 0.5 ? " - MORE THAN HALF ARE GONE" : "");
                if (++Rift.Counts >= 3)
                {
                    Rifts.erase(Rifts.begin() + i);
                    continue;
                }
            }
        }
        i++;
    }
}

void Island::Tick()
{
    if (!FConfiguration::bFixIsland || VersionInfo.EngineVersion < 5.1 || VersionInfo.EngineVersion >= 5.2)
        return;

    static int Faults = 0;
    if (Faults >= 10)
        return;

    bool bOk = true;
    GCrashGuardDepth++;
    __try
    {
        TickImpl();
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        bOk = false;
    }
    GCrashGuardDepth--;

    if (!bOk)
        Bots::Log("[Island] tick faulted (%d), skipped it.\n", ++Faults);
}
