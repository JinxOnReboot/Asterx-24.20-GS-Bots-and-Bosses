#include "pch.h"
#include "../Public/MapReveal.h"
#include "../Public/Bots.h"
#include "../Public/Configuration.h"
#include "../Plugins/CrashReporter/Public/CrashReporter.h"
#include "../../FortniteGame/Public/FortGameMode.h"
#include "../../FortniteGame/Public/FortPlayerControllerAthena.h"
#include <unordered_map>
#include <unordered_set>

struct FRevealState
{
    double FirstSeen = 0;
    int32 LoggedPlaces = -1;
    int32 Tries = 0;
    int32 Fills = 0;
    double NextFill = 0;
    bool bLoggedEmpty = false;
};

static std::unordered_map<const void*, FRevealState> States;

// 0x108 byte fast array base, 0x18 byte entries, state at 0x10
static TArray<uint8>* GetPlaces(const UObject* Component)
{
    auto Offset = Component->GetOffset("DiscoveredData");
    if (Offset == -1)
        return nullptr;
    auto Places = (TArray<uint8>*)(__int64(Component) + Offset + 0x108);
    return Places->Num() >= 0 && Places->Num() < 5000 && (Places->Num() == 0 || Places->Data) ? Places : nullptr;
}

static int32 CountHidden(const TArray<uint8>* Places)
{
    int32 Hidden = 0;
    for (int32 i = 0; i < Places->Num(); i++)
        Hidden += *((const uint8*)Places->Data + i * 0x18 + 0x10) == 0;
    return Hidden;
}

static int32 FillPlaces(TArray<uint8>* Places)
{
    static auto VolumeClass = FindClass("FortPoiVolume");
    TArray<AActor*> Volumes;
    Utils::GetAll<AActor>(VolumeClass, Volumes);

    std::unordered_set<int32> Known;
    int32 Skipped = 0;
    static bool bLogged = false;
    for (auto& Volume : Volumes)
    {
        auto Offset = Volume ? Volume->GetOffset("LocationTags") : -1;
        if (Offset == -1)
            continue;
        auto& Tags = *(TArray<int32>*)(__int64(Volume) + Offset);
        if (Tags.Num() <= 0 || Tags.Num() > 64 || !Tags.Data)
            continue;
        for (auto& Tag : Tags)
        {
            if (Tag <= 0 || Known.contains(Tag))
                continue;
            std::string Name = FName(Tag).ToString().c_str();
            if (Name.find("Location") == std::string::npos || (Name.find("POI") == std::string::npos && Name.find("Landmark") == std::string::npos))
            {
                Skipped++;
                continue;
            }
            Known.insert(Tag);

            alignas(8) uint8 Entry[0x18]{};
            memset(Entry, 0xFF, 0xC);
            *(int32*)(Entry + 0xC) = Tag;
            Entry[0x10] = 2;
            Entry[0x11] = 1;
            Places->Add(*Entry, sizeof(Entry));
            if (!bLogged && Known.size() <= 3)
                Bots::Log("[Map] place: %s\n", Name.c_str());
        }
    }
    if (!bLogged || Known.empty())
        Bots::Log("[Map] %d areas on the map, %d places added to the list, %d other tags\n", Volumes.Num(), (int)Known.size(), Skipped);
    bLogged |= !Known.empty();
    Volumes.Free();
    return (int32)Known.size();
}

static void Reveal(AFortPlayerControllerAthena* Controller, double Time)
{
    static auto Class = FindClass("FortControllerComponent_MapDiscoverability");
    auto Component = Class ? (UObject*)Controller->GetComponentByClass(Class) : nullptr;
    auto Places = Component ? GetPlaces(Component) : nullptr;

    auto& State = States[Controller];
    if (State.FirstSeen == 0 || Time < State.FirstSeen)
        State = { Time };

    if (Places && Places->Num() == 0 && Controller->MyFortPawn && State.Fills < 10 && Time >= State.NextFill)
    {
        State.Fills++;
        State.NextFill = Time + 5.0;
        if (FillPlaces(Places) > 0)
        {
            uint8 Params[16]{};
            if (auto Fn = Component->GetFunction("DiscoverAllAreas"))
                Component->ProcessEvent(Fn, Params);
            Controller->ForceNetUpdate();
        }
    }

    if (!Places || Places->Num() == 0)
    {
        if (!State.bLoggedEmpty && Time - State.FirstSeen > 60.0)
        {
            State.bLoggedEmpty = true;
            Bots::Log("[Map] %s: %s after 60s\n", Controller->Name.ToString().c_str(), !Component ? "no discovery component" : "the game still hasn't listed any place");
        }
        return;
    }

    int32 Total = Places->Num(), Hidden = CountHidden(Places);
    if (Hidden == 0 && State.LoggedPlaces == Total)
        return;

    if (Hidden > 0)
    {
        if (State.Tries >= 30)
            return;
        State.Tries++;

        uint8 Params[16]{};
        for (auto Name : { "DiscoverAllPois", "DiscoverAllLandmarks", "DiscoverAllAreas" })
            if (auto Fn = Component->GetFunction(Name))
                Component->ProcessEvent(Fn, Params);
        Controller->ForceNetUpdate();
    }

    if (State.LoggedPlaces != Total)
        Bots::Log("[Map] %s: %d places, %d were hidden, %d still are\n", Controller->Name.ToString().c_str(), Total, Hidden, CountHidden(Places));
    State.LoggedPlaces = Total;
}

static void TickImpl()
{
    auto World = UWorld::GetWorld();
    auto GameMode = World ? (AFortGameMode*)World->AuthorityGameMode : nullptr;
    if (!GameMode || !GameMode->HasWarmupRequiredPlayerCount())
        return;

    double Time = UGameplayStatics::GetTimeSeconds(World);
    static double Next = 0;
    if (Time < Next && Next - Time < 5.0)
        return;
    Next = Time + 1.0;

    for (auto& Player : GameMode->AlivePlayers)
        if (Player && Player->IsA<AFortPlayerControllerAthena>())
            Reveal((AFortPlayerControllerAthena*)Player, Time);
}

void MapReveal::Tick()
{
    if (!FConfiguration::bRevealMap || VersionInfo.EngineVersion < 5.1 || VersionInfo.EngineVersion >= 5.2)
        return;

    static int Faults = 0;
    if (Faults >= 5)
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
        Bots::Log("[Map] revealing the map faulted (%d), skipped it.\n", ++Faults);
}
