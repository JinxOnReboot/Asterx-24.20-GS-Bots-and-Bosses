#include "pch.h"
#include "../Public/Stations.h"
#include "../Public/Bots.h"
#include "../Public/Configuration.h"
#include "../Public/Items.h"
#include "../Public/Talk.h"
#include "../Plugins/CrashReporter/Public/CrashReporter.h"
#include "../../FortniteGame/Public/FortInventory.h"
#include "../../FortniteGame/Public/FortLootPackage.h"
#include "../../FortniteGame/Public/FortPlayerControllerAthena.h"
#include <algorithm>
#include <random>
#include <unordered_map>
#include <unordered_set>
#include <vector>

static std::mt19937 Rng{ std::random_device{}() };

static double Now()
{
    return UGameplayStatics::GetTimeSeconds(UWorld::GetWorld());
}

static std::string AssetName(const UObject* Object)
{
    return Object ? Object->Name.ToString().c_str() : "";
}

static bool Has(const std::string& Text, const char* Word)
{
    return Text.find(Word) != std::string::npos;
}

enum class EStation : uint8
{
    None,
    Bench,
    Vending
};

static EStation GetStation(AActor* Actor)
{
    if (!Actor || !Actor->Class)
        return EStation::None;
    static std::unordered_map<const void*, EStation> Cache;
    auto Found = Cache.find(Actor->Class);
    if (Found != Cache.end())
        return Found->second;

    auto Name = AssetName(Actor->Class);
    auto Station = EStation::None;
    static auto OldBench = FindClass("BuildingItemWeaponUpgradeActor");
    if (Has(Name, "StationProp_UpgradeBench") || (OldBench && Actor->IsA(OldBench)))
        Station = EStation::Bench;
    else if (Has(Name, "StationProp_VendingMachine"))
        Station = EStation::Vending;
    return Cache[Actor->Class] = Station;
}

bool Stations::IsUpgradeBench(AActor* Actor)
{
    return GetStation(Actor) == EStation::Bench;
}

bool Stations::IsVendingMachine(AActor* Actor)
{
    return GetStation(Actor) == EStation::Vending;
}

// Vending machines

struct FOffer
{
    const UFortItemDefinition* Item = nullptr;
    int32 Count = 1;
    int32 Price = 0;
    int32 Stock = 0;
};

struct FMachine
{
    std::vector<FOffer> Offers;
};
static std::unordered_map<std::string, FMachine> Machines;

static const std::vector<const UFortItemDefinition*>& GetLootWeapons()
{
    static std::vector<const UFortItemDefinition*> Weapons;
    static bool bRead = false;
    if (bRead)
        return Weapons;
    bRead = true;
    std::unordered_set<const void*> Seen;
    for (auto& Package : LootPackageMap)
        for (auto& Row : Package.second)
        {
            if (!Row || Row->Weight <= 0.f || Row->LootPackageCall.Num() > 1)
                continue;
            auto Definition = Row->ItemDefinition.Get();
            if (Definition && Definition->IsA<UFortWeaponRangedItemDefinition>() && Definition->Rarity <= 4 && Seen.insert(Definition).second)
                Weapons.push_back(Definition);
        }
    for (auto Path : { L"/MusterCoreWeapons/Items/Weapons/MusterPumpShotgun/WID_Shotgun_MusterPump_Athena_R.WID_Shotgun_MusterPump_Athena_R",
                       L"/MusterCoreWeapons/Items/Weapons/MusterPumpShotgun/WID_Shotgun_MusterPump_Athena_VR.WID_Shotgun_MusterPump_Athena_VR",
                       L"/KatanaGameplay/Items/Katana/WID_Melee_Katana.WID_Melee_Katana" })
        if (auto Definition = FindObject<UFortItemDefinition>(Path); Definition && Seen.insert(Definition).second)
            Weapons.push_back(Definition);
    Bots::Log("[Vending] %d weapons of this match's loot can be sold\n", (int)Weapons.size());
    return Weapons;
}

static int32 WeaponPrice(const UFortItemDefinition* Definition)
{
    return (std::max)(0, FConfiguration::VendingPrices[(std::clamp)((int)Definition->Rarity, 0, 4)]);
}

static void AddHeals(std::vector<FOffer>& Pool)
{
    static const std::pair<const wchar_t*, int32> Heals[] = {
        { L"/Game/Athena/Items/Consumables/ShieldSmall/Athena_ShieldSmall.Athena_ShieldSmall", 3 },
        { L"/Game/Athena/Items/Consumables/Shields/Athena_Shields.Athena_Shields", 1 },
        { L"/Game/Athena/Items/Consumables/Medkit/Athena_Medkit.Athena_Medkit", 1 },
        { L"/Game/Athena/Items/Consumables/Bandage/Athena_Bandage.Athena_Bandage", 5 },
        { L"/Game/Athena/Items/Consumables/ChillBronco/Athena_ChillBronco.Athena_ChillBronco", 2 },
        { L"/Game/Athena/Items/Consumables/PurpleStuff/Athena_PurpleStuff.Athena_PurpleStuff", 1 },
    };
    for (auto& Heal : Heals)
        if (auto Definition = FindObject<UFortItemDefinition>(Heal.first))
            Pool.push_back({ Definition, Heal.second, (std::max)(0, FConfiguration::VendingHealPrices[(std::clamp)((int)Definition->Rarity, 0, 4)]) });
}

static void AddExotics(std::vector<FOffer>& Pool)
{
    for (auto Path : { L"/MusterCoreWeapons/Items/Weapons/Exotics/WID_Shotgun_Breach_Athena_X.WID_Shotgun_Breach_Athena_X",
                       L"/MusterCoreWeapons/Items/Weapons/Exotics/WID_Shotgun_Stack_Athena_X.WID_Shotgun_Stack_Athena_X",
                       L"/MusterCoreWeapons/Items/Weapons/Exotics/WID_Athena_SMG_Slap_X.WID_Athena_SMG_Slap_X" })
        if (auto Definition = FindObject<UFortItemDefinition>(Path))
            Pool.push_back({ Definition, 1, FConfiguration::VendingExoticPrice });
}

static void Stock(FMachine& Machine, AActor* Actor)
{
    auto Kind = AssetName(Actor->Class);
    std::vector<FOffer> Pool;
    if (Has(Kind, "Mending") || Has(Kind, "Malfunctioning"))
        AddHeals(Pool);
    else if (Has(Kind, "Exotic"))
        AddExotics(Pool);
    else
    {
        static const std::pair<const char*, std::vector<const char*>> Filters[] = {
            { "_Assault", { "Assault" } },     { "_DMR", { "DMR" } },         { "_Sniper", { "Sniper" } },         { "_SMG", { "SMG", "Scavenger" } },
            { "_Shotgun", { "Shotgun" } },     { "_Pistol", { "Pistol", "Revolver" } },
            { "_Special", { "Bow", "Launcher", "Katana", "Grenade" } },
        };
        const std::vector<const char*>* Words = nullptr;
        for (auto& Filter : Filters)
            if (Has(Kind, Filter.first))
                Words = &Filter.second;
        static const std::vector<const char*> Any = { "Assault", "DMR", "Sniper", "SMG", "Scavenger", "Shotgun", "Pistol", "Revolver", "Katana" };
        for (int Pass = 0; Pass < 2 && Pool.empty(); Pass++)
            for (auto Weapon : GetLootWeapons())
            {
                auto Name = AssetName(Weapon);
                for (auto Word : Pass == 0 && Words ? *Words : Any)
                    if (Has(Name, Word) && Weapon->Rarity >= 1)
                    {
                        Pool.push_back({ Weapon, 1, WeaponPrice(Weapon) });
                        break;
                    }
            }
    }
    if (Pool.empty())
        AddHeals(Pool);
    std::shuffle(Pool.begin(), Pool.end(), Rng);
    int32 Places = (std::clamp)(FConfiguration::VendingOffers, 1, 5);
    if ((int)Pool.size() > Places)
        Pool.resize(Places);
    for (auto& Offer : Pool)
        Offer.Stock = (std::max)(1, FConfiguration::VendingStock);
    std::sort(Pool.begin(), Pool.end(), [](auto& A, auto& B) { return A.Price < B.Price; });
    Machine.Offers = Pool;
    Bots::Log("[Vending] %s sells %d things\n", Kind.c_str(), (int)Pool.size());
}

static void PlayUsedEffects(AActor* Station, AActor* PlayerController)
{
    auto Function = Station->GetFunction("PlayServiceUsedEffects");
    if (!Function)
        return;
    void* Params[4]{ PlayerController };
    Station->ProcessEvent(Function, Params);
}

static const wchar_t* GetConversation(AActor* Actor)
{
    auto Kind = AssetName(Actor->Class);
    if (Has(Kind, "Mending"))
        return L"/NPCLibrary/NPCs/NPCLibrary_Conversation_VendingMachine_Medical.NPCLibrary_Conversation_VendingMachine_Medical";
    if (Has(Kind, "Malfunctioning"))
        return L"/NPCLibrary/NPCs/NPCLibrary_Conversation_VendingMachine_Malfunctioning.NPCLibrary_Conversation_VendingMachine_Malfunctioning";
    if (Has(Kind, "Exotic"))
        return L"/NPCLibrary/NPCs/NPCLibrary_Conversation_VendingMachine_Exotic.NPCLibrary_Conversation_VendingMachine_Exotic";
    if (Has(Kind, "Special"))
        return L"/NPCLibrary/NPCs/NPCLibrary_Conversation_VendingMachine_Special.NPCLibrary_Conversation_VendingMachine_Special";
    if (Has(Kind, "Universal"))
        return L"/NPCLibrary/NPCs/NPCLibrary_Conversation_VendingMachine_Universal.NPCLibrary_Conversation_VendingMachine_Universal";
    return L"/NPCLibrary/NPCs/NPCLibrary_Conversation_VendingMachine_Weapons.NPCLibrary_Conversation_VendingMachine_Weapons";
}

static void GetOffers(AActor* Controller, AActor* Actor, std::vector<Talk::FOption>& Options)
{
    int32 Gold = Items::Count(Controller, Items::Gold());
    for (auto& Offer : Machines[AssetName(Actor)].Offers)
    {
        Talk::FOption Option;
        Option.Item = Offer.Item;
        Option.Cost = Offer.Price;
        Option.Count = Offer.Count;
        Option.Stock = Offer.Stock;
        Option.bAfford = Gold >= Offer.Price;
        Options.push_back(Option);
    }
}

static bool Buy(AActor* PlayerController, AActor* Actor, int32 Index)
{
    auto Controller = (AFortPlayerControllerAthena*)PlayerController;
    auto& Offers = Machines[AssetName(Actor)].Offers;
    if (Index < 0 || Index >= (int32)Offers.size())
        return false;
    auto& Offer = Offers[Index];
    if (Offer.Stock <= 0 || !Items::Take(Controller, Items::Gold(), Offer.Price))
        return true;

    Offer.Stock--;
    auto Where = Controller->MyFortPawn->K2_GetActorLocation();
    auto Dropped = AFortInventory::SpawnPickup(Where, Offer.Item, Offer.Count, -1, EFortPickupSourceTypeFlag::GetOther(), EFortPickupSpawnSource::GetLootDrop());
    if (auto Weapon = Offer.Item->Cast<UFortWorldItemDefinition>())
        if (auto Ammo = Offer.Item->IsA<UFortWeaponRangedItemDefinition>() ? Weapon->GetAmmoWorldItemDefinition_BP() : nullptr)
        {
            auto Stats = AFortInventory::GetStats((UFortWeaponItemDefinition*)Offer.Item);
            AFortInventory::SpawnPickup(Where, Ammo, (std::clamp)(Stats ? Stats->ClipSize * 2 : 20, 6, 60), 0, EFortPickupSourceTypeFlag::GetOther(), EFortPickupSpawnSource::GetLootDrop());
        }
    PlayUsedEffects(Actor, Controller);
    Bots::Log("[Vending] %s bought %s x%d for %d gold (%s, %d left)\n", AssetName(Controller).c_str(), AssetName(Offer.Item).c_str(), Offer.Count, Offer.Price, Dropped ? "dropped" : "NOT dropped",
              Offer.Stock);
    return true;
}

static void HandleVending(AFortPlayerControllerAthena* Controller, AActor* Actor)
{
    if (!Controller->MyFortPawn || !Controller->WorldInventory || !Bots::IsAlivePawn(Controller->MyFortPawn))
        return;
    auto& Machine = Machines[AssetName(Actor)];
    if (Machine.Offers.empty())
        Stock(Machine, Actor);
    if (!Talk::Start(Controller, Actor, GetConversation(Actor), GetOffers, Buy))
        Bots::Log("[Vending] The game's screen didn't open\n");
}

bool Stations::OnInteract(AActor* PlayerController, AActor* Actor)
{
    if (!FConfiguration::bVendingMachines || !IsVendingMachine(Actor))
        return false;
    static int Faults = 0;
    bool bOk = true;
    GCrashGuardDepth++;
    __try
    {
        HandleVending((AFortPlayerControllerAthena*)PlayerController, Actor);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        bOk = false;
    }
    GCrashGuardDepth--;
    if (!bOk && Faults++ < 5)
        Bots::Log("[Vending] faulted (%d)\n", Faults);
    return true;
}

// Map icons

static bool AddIcon(AActor* Actor, const UClass* Component)
{
    static auto Base = FindClass("AthenaSpecialActorComponent");
    if (!Base || Actor->GetComponentByClass(Base))
        return false;
    auto Function = Actor->GetFunction("AddComponentByClass");
    if (!Function)
        return false;

    struct alignas(16)
    {
        const UClass* Class;
        bool bManualAttachment;
        uint8 Padding[7];
        double Transform[12];
        bool bDeferredFinish;
        uint8 Padding2[7];
        UObject* Result;
    } Params{};
    static_assert(offsetof(decltype(Params), Transform) == 0x10 && offsetof(decltype(Params), Result) == 0x78, "AddComponentByClass parameters");
    Params.Class = Component;
    Params.Transform[3] = 1.0;
    Params.Transform[8] = Params.Transform[9] = Params.Transform[10] = 1.0;
    Actor->ProcessEvent(Function, &Params);
    Actor->ForceNetUpdate();
    return Params.Result != nullptr;
}

static void AddIcons()
{
    struct FKind
    {
        const char* Class;
        const wchar_t* Component;
        const char* Name;
        int32 Shown = 0;
        bool bTried = false;
        const UClass* Loaded = nullptr;
        std::unordered_set<const void*> Done;
    };
    static FKind Kinds[] = {
        { "BP_StationProp_UpgradeBench_C", L"/Game/Blueprints/Components/StationProps/UpgradeStationSpecialActorComponent.UpgradeStationSpecialActorComponent_C", "upgrade benches" },
        { "BP_StationProp_VendingMachineBase_C", L"/Game/Blueprints/Components/StationProps/VendingMachineSpecialActorComponent.VendingMachineSpecialActorComponent_C", "vending machines" },
        { "BuildingProp_BountyBoard", L"/Bounties/General/Items/BountyBoardSpecialActorComponent.BountyBoardSpecialActorComponent_C", "bounty boards" },
    };
    for (auto& Kind : Kinds)
    {
        auto Class = FindClass(Kind.Class);
        if (!Class)
            continue;
        if (!Kind.bTried)
        {
            Kind.bTried = true;
            Kind.Loaded = FindObject<UClass>(Kind.Component);
            if (!Kind.Loaded)
                Bots::Log("[Stations] No map icon for the %s in this build\n", Kind.Name);
        }
        if (!Kind.Loaded)
            continue;
        TArray<AActor*> Actors;
        Utils::GetAll<AActor>(Class, Actors);
        int32 Before = Kind.Shown;
        for (auto Actor : Actors)
            if (Actor && Kind.Done.insert(Actor).second)
                Kind.Shown += AddIcon(Actor, Kind.Loaded);
        if (Kind.Shown != Before)
            Bots::Log("[Stations] Map icon on %d %s (%d in the world)\n", Kind.Shown, Kind.Name, Actors.Num());
        Actors.Free();
    }
}

void Stations::Tick()
{
    static double NextTime = 0;
    static int Faults = 0;
    if (!FConfiguration::bStationIcons || Faults >= 3 || !UWorld::GetWorld())
        return;
    auto Time = Now();
    if (Time < NextTime)
        return;
    NextTime = Time + 15.0;

    bool bOk = true;
    GCrashGuardDepth++;
    __try
    {
        AddIcons();
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        bOk = false;
    }
    GCrashGuardDepth--;
    if (!bOk)
        Bots::Log("[Stations] Map icons faulted (%d)\n", ++Faults);
}
