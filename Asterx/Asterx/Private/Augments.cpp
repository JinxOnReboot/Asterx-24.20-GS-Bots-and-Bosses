#include "pch.h"
#include "../Public/Augments.h"
#include "../Public/Bots.h"
#include "../Public/Configuration.h"
#include "../Public/LateGame.h"
#include "../Plugins/CrashReporter/Public/CrashReporter.h"
#include "../../FortniteGame/Public/BattleRoyaleGamePhaseLogic.h"
#include "../../FortniteGame/Public/FortGameMode.h"
#include "../../FortniteGame/Public/FortInventory.h"
#include "../../FortniteGame/Public/FortPlayerControllerAthena.h"
#include <objbase.h>
#include <random>
#include <string>
#include <unordered_map>
#include <unordered_set>

enum class EAugment : uint8
{
    SplashSquad,
    SiphonSurge,
    CombatMedic,
    AmmoAficionado,
    ShotgunSpecialist,
    AssaultSpecialist,
    TacticalKit,
    BuildersBundle,
    Sprinter,
    FloatyFalls,
    MedicPack,
    LastStand,
    Count
};

struct FAugmentInfo
{
    const wchar_t* Name;
    const wchar_t* Description;
};

static const FAugmentInfo AugmentInfos[] = {
    { L"Splash Squad", L"Get 2 Chug Splashes now and 1 more every 60 seconds" },
    { L"Siphon Surge", L"Eliminations give you +25 shield" },
    { L"Combat Medic", L"Regenerate health after 5 seconds without taking damage" },
    { L"Ammo Aficionado", L"Get an ammo bundle now and a smaller one on every elimination" },
    { L"Shotgun Specialist", L"Get an epic or legendary shotgun with shells" },
    { L"Assault Specialist", L"Get an epic or legendary assault rifle with ammo" },
    { L"Tactical Kit", L"Get a sniper or SMG with ammo" },
    { L"Builder's Bundle", L"Get 300 of each material now and 50 more on every elimination" },
    { L"Sprinter", L"Move 15% faster" },
    { L"Floaty Falls", L"Fall with 25% less gravity" },
    { L"Medic Pack", L"Get two random heals" },
    { L"Last Stand", L"Once per match, dropping to 25 health with no shield gives you 50 shield" },
};
static_assert(sizeof(AugmentInfos) / sizeof(AugmentInfos[0]) == (size_t)EAugment::Count, "every augment needs a name and description");

struct FAugmentPlayer
{
    std::vector<EAugment> Owned;
    std::vector<EAugment> Offer;
    int RerollsLeft = 0;
    float OfferExpireTime = 0.f;
    float NextSplashTime = 0.f;
    float LastDamageTime = 0.f;
    float LastHealth = -1.f;
    float LastShield = -1.f;
    float LastUpdateTime = 0.f;
    bool bLastStandUsed = false;
    AActor* AppliedPawn = nullptr;
};

static std::unordered_map<AActor*, FAugmentPlayer> Players;
static int RoundsGiven = 0;
static int LastStormPhase = -1;

static std::mt19937& Rng()
{
    static std::mt19937 Engine{ std::random_device{}() };
    return Engine;
}

static float GetTime()
{
    return (float)UGameplayStatics::GetTimeSeconds(UWorld::GetWorld());
}

static void Message(AFortPlayerControllerAthena* PlayerController, const std::wstring& Text)
{
    PlayerController->ClientMessage(FString(Text.c_str()), FName(), 1.f);
}

static bool Has(const FAugmentPlayer& State, EAugment Augment)
{
    return std::find(State.Owned.begin(), State.Owned.end(), Augment) != State.Owned.end();
}

static bool IsHuman(AActor* Controller)
{
    if (!Controller || !Controller->IsA<AFortPlayerControllerAthena>() || Bots::IsBotController(Controller))
        return false;

    auto PlayerState = ((AFortPlayerControllerAthena*)Controller)->PlayerState;
    return PlayerState && !PlayerState->bIsABot;
}

static int GetStormPhase()
{
    if (VersionInfo.FortniteVersion < 25.20)
    {
        auto World = UWorld::GetWorld();
        auto GameMode = World ? (AFortGameMode*)World->AuthorityGameMode : nullptr;
        return GameMode && GameMode->SafeZoneIndicator ? GameMode->SafeZoneIndicator->CurrentPhase : -1;
    }

    if (!UFortGameStateComponent_BattleRoyaleGamePhaseLogic::GetDefaultObj())
        return -1;

    auto GamePhaseLogic = UFortGameStateComponent_BattleRoyaleGamePhaseLogic::Get(UWorld::GetWorld());
    if (!GamePhaseLogic || !GamePhaseLogic->SafeZoneIndicator)
        return -1;

    return GamePhaseLogic->SafeZoneIndicator->CurrentPhase;
}

static const UFortWeaponItemDefinition* GetWeaponDefinition(const UFortItemDefinition* Def)
{
    if (Def->IsA<UFortGadgetItemDefinition>())
        return ((UFortGadgetItemDefinition*)Def)->GetWeaponItemDefinition();

    return Def->Cast<UFortWeaponItemDefinition>();
}

static void GivePickup(AFortPlayerControllerAthena* PlayerController, const UFortItemDefinition* Def, int Count)
{
    auto Pawn = PlayerController->MyFortPawn;
    if (!Def || !Pawn || Count <= 0)
        return;

    int LoadedAmmo = -1;
    if (auto Weapon = GetWeaponDefinition(Def))
        if (auto Stats = AFortInventory::GetStats(Weapon))
            LoadedAmmo = Stats->ClipSize;

    AFortInventory::SpawnPickup(Pawn->K2_GetActorLocation(), Def, Count, LoadedAmmo, EFortPickupSourceTypeFlag::GetOther(), EFortPickupSpawnSource::GetUnset());
}

static void GiveWeapon(AFortPlayerControllerAthena* PlayerController, FLateGameItem (*Picker)())
{
    FLateGameItem Item{};
    for (int i = 0; i < 8 && !Item.Item; i++)
        Item = Picker();

    if (!Item.Item)
    {
        Message(PlayerController, L"Couldn't find a weapon for this augment on this build, sorry!");
        return;
    }

    GivePickup(PlayerController, Item.Item, Item.Count);

    auto Weapon = GetWeaponDefinition(Item.Item);
    if (!Weapon)
        return;

    auto Ammo = ((UFortWorldItemDefinition*)Weapon)->GetAmmoWorldItemDefinition_BP();
    auto Stats = AFortInventory::GetStats(Weapon);
    if (Ammo && Ammo != (UFortWorldItemDefinition*)Weapon)
        GivePickup(PlayerController, Ammo, Stats ? (std::max)(Stats->ClipSize * 3, 12) : 30);
}

static void GiveAmmoBundle(AFortPlayerControllerAthena* PlayerController, float Scale)
{
    GivePickup(PlayerController, LateGame::GetAmmo(EAmmoType::Assault), (int)(60 * Scale));
    GivePickup(PlayerController, LateGame::GetAmmo(EAmmoType::Submachine), (int)(60 * Scale));
    GivePickup(PlayerController, LateGame::GetAmmo(EAmmoType::Shotgun), (int)(15 * Scale));
    GivePickup(PlayerController, LateGame::GetAmmo(EAmmoType::Sniper), (int)(6 * Scale));
}

static void GiveMats(AFortPlayerControllerAthena* PlayerController, int Count)
{
    GivePickup(PlayerController, LateGame::GetResource(EFortResourceType::Wood), Count);
    GivePickup(PlayerController, LateGame::GetResource(EFortResourceType::Stone), Count);
    GivePickup(PlayerController, LateGame::GetResource(EFortResourceType::Metal), Count);
}

static void GiveChugSplash(AFortPlayerControllerAthena* PlayerController, int Count)
{
    static auto ChugSplash = FindObject<UFortItemDefinition>(L"/Game/Athena/Items/Consumables/ChillBronco/Athena_ChillBronco.Athena_ChillBronco");
    GivePickup(PlayerController, ChugSplash, Count);
}

static void ApplyMovementAugments(AFortPlayerControllerAthena* PlayerController, FAugmentPlayer& State)
{
    auto Pawn = PlayerController->MyFortPawn;
    if (!Pawn || State.AppliedPawn == Pawn)
        return;

    State.AppliedPawn = Pawn;

    if (Has(State, EAugment::Sprinter))
    {
        static auto SetMovementSpeedFn = Pawn->GetFunction("SetMovementSpeed");
        if (!SetMovementSpeedFn)
            SetMovementSpeedFn = Pawn->GetFunction("SetMovementSpeedMultiplier");

        if (SetMovementSpeedFn)
        {
            float Speed = 1.15f;
            Pawn->ProcessEvent(SetMovementSpeedFn, &Speed);
        }
    }

    if (Has(State, EAugment::FloatyFalls))
    {
        float Gravity = 0.75f;
        Pawn->SetGravityMultiplier(Gravity);
    }
}

static void OnSelected(AFortPlayerControllerAthena* PlayerController, FAugmentPlayer& State, EAugment Augment)
{
    auto Now = GetTime();

    switch (Augment)
    {
    case EAugment::SplashSquad:
        GiveChugSplash(PlayerController, 2);
        State.NextSplashTime = Now + 60.f;
        break;
    case EAugment::CombatMedic:
        State.LastDamageTime = Now;
        break;
    case EAugment::AmmoAficionado:
        GiveAmmoBundle(PlayerController, 1.f);
        break;
    case EAugment::ShotgunSpecialist:
        GiveWeapon(PlayerController, LateGame::GetShotgun);
        break;
    case EAugment::AssaultSpecialist:
        GiveWeapon(PlayerController, LateGame::GetAssaultRifle);
        break;
    case EAugment::TacticalKit:
        GiveWeapon(PlayerController, LateGame::GetUtility);
        break;
    case EAugment::BuildersBundle:
        GiveMats(PlayerController, 300);
        break;
    case EAugment::MedicPack:
        for (int i = 0; i < 2; i++)
        {
            auto Heal = LateGame::GetHeal();
            GivePickup(PlayerController, Heal.Item, Heal.Count);
        }
        break;
    case EAugment::Sprinter:
    case EAugment::FloatyFalls:
        State.AppliedPawn = nullptr;
        ApplyMovementAugments(PlayerController, State);
        break;
    default:
        break;
    }
}

static void Select(AFortPlayerControllerAthena* PlayerController, FAugmentPlayer& State, size_t Index, bool bAuto)
{
    if (Index >= State.Offer.size())
        return;

    auto Augment = State.Offer[Index];
    State.Offer.clear();
    State.Owned.push_back(Augment);

    auto& Info = AugmentInfos[(int)Augment];
    Message(PlayerController, std::wstring(bAuto ? L"Augment auto-selected: " : L"Augment selected: ") + Info.Name + L" - " + Info.Description);
    printf("[Augments] %s got %ls\n", PlayerController->Name.ToString().c_str(), Info.Name);

    OnSelected(PlayerController, State, Augment);
}

static void MakeOffer(FAugmentPlayer& State)
{
    std::vector<EAugment> Pool;
    std::vector<EAugment> Fallback;

    for (int i = 0; i < (int)EAugment::Count; i++)
    {
        auto Augment = (EAugment)i;
        if (Has(State, Augment))
            continue;

        Fallback.push_back(Augment);

        if (std::find(State.Offer.begin(), State.Offer.end(), Augment) == State.Offer.end())
            Pool.push_back(Augment);
    }

    if (Pool.size() < 2)
        Pool = Fallback;

    std::shuffle(Pool.begin(), Pool.end(), Rng());
    if (Pool.size() > 2)
        Pool.resize(2);

    State.Offer = Pool;
}

static void ShowOffer(AFortPlayerControllerAthena* PlayerController, const FAugmentPlayer& State)
{
    if (State.Offer.empty())
    {
        Message(PlayerController, L"You already have every augment!");
        return;
    }

    auto Text = L"Reality Augment " + std::to_wstring(RoundsGiven) + L"/" + std::to_wstring(FConfiguration::AugmentRounds) + L" - pick one:";

    for (size_t i = 0; i < State.Offer.size(); i++)
    {
        auto& Info = AugmentInfos[(int)State.Offer[i]];
        Text += L"\n  [" + std::to_wstring(i + 1) + L"] " + Info.Name + L" - " + Info.Description;
    }

    Text += L"\nType \"cheat augment 1\" or \"cheat augment 2\"";
    if (State.RerollsLeft > 0)
        Text += L", or \"cheat augment reroll\" (" + std::to_wstring(State.RerollsLeft) + L" left)";

    auto SecondsLeft = (int)(State.OfferExpireTime - GetTime());
    if (SecondsLeft > 0)
        Text += L". Auto-picks in " + std::to_wstring(SecondsLeft) + L"s.";

    Message(PlayerController, Text);
}

static void StartRound(AFortGameMode* GameMode)
{
    RoundsGiven++;
    auto Now = GetTime();

    for (auto& UncastedPlayer : GameMode->AlivePlayers)
    {
        if (!IsHuman(UncastedPlayer))
            continue;

        auto PlayerController = (AFortPlayerControllerAthena*)UncastedPlayer;
        auto& State = Players[UncastedPlayer];

        if (!State.Offer.empty())
            Select(PlayerController, State, Rng()() % State.Offer.size(), true);

        State.RerollsLeft = FConfiguration::AugmentRerolls;
        MakeOffer(State);
        State.OfferExpireTime = Now + FConfiguration::AugmentChoiceTime;
        ShowOffer(PlayerController, State);
    }

    printf("[Augments] started round %d\n", RoundsGiven);
}

// Native augments

static bool IsReadable(const void* Address, size_t Size)
{
    if ((uintptr_t)Address < 0x10000 || ((uintptr_t)Address & 7) != 0)
        return false;

    MEMORY_BASIC_INFORMATION Info{};
    if (!VirtualQuery(Address, &Info, sizeof(Info)) || Info.State != MEM_COMMIT || (Info.Protect & (PAGE_NOACCESS | PAGE_GUARD)) != 0)
        return false;

    return (uintptr_t)Address + Size <= (uintptr_t)Info.BaseAddress + Info.RegionSize;
}

static int GuardedReadPtr(const void* Address, void** Out)
{
    __try
    {
        *Out = *(void* const*)Address;
        return 1;
    }
    __except (1)
    {
        return 0;
    }
}

static int ReadPtrSafe(const void* Address, void** Out)
{
    if (!IsReadable(Address, sizeof(void*)))
        return 0;

    GCrashGuardDepth++;
    auto bRead = GuardedReadPtr(Address, Out);
    GCrashGuardDepth--;
    return bRead;
}

static const void* GetArrayInner(const UStruct* Owner, const char* Name, int* OutOffset = nullptr)
{
    auto Prop = Owner ? Owner->GetProperty(Name) : nullptr;
    if (!Prop)
        return nullptr;

    auto ArrayName = *(uint64*)&Prop->FField_GetName();

    for (int Offset = 0x58; Offset <= 0x88; Offset += 8)
    {
        void* Candidate = nullptr;
        if (!ReadPtrSafe((char*)Prop + Offset, &Candidate) || (uintptr_t)Candidate < 0x10000 || Candidate == Prop)
            continue;

        void* CandidateName = nullptr;
        if (!ReadPtrSafe((char*)Candidate + Offsets::FField_Name, &CandidateName) || (uint64)CandidateName != ArrayName)
            continue;

        if (OutOffset)
            *OutOffset = Offset;
        return Candidate;
    }

    return nullptr;
}

static int32 GetArrayInnerSize(const UStruct* Owner, const char* Name)
{
    int Offset = 0;
    auto Inner = GetArrayInner(Owner, Name, &Offset);
    if (!Inner)
        return -1;

    auto Size = GetFromOffset<int32>(Inner, Offsets::ElementSize);
    Bots::Log("[Augments] %s element size %d (inner property at +0x%x)\n", Name, Size, Offset);
    return Size;
}

static const UClass* GetArrayInnerObjectClass(const UStruct* Owner, const char* Name)
{
    int InnerOffset = 0;
    auto Inner = GetArrayInner(Owner, Name, &InnerOffset);
    if (!Inner)
        return nullptr;

    static const FName ClassName(L"Class");
    static const FName BlueprintClassName(L"BlueprintGeneratedClass");
    for (int Offset = 0x60; Offset <= 0x78; Offset += 8)
    {
        void* Candidate = nullptr;
        if (!ReadPtrSafe((char*)Inner + Offset, &Candidate) || !IsReadable(Candidate, 0x30))
            continue;

        auto Object = (const UObject*)Candidate;
        void* ObjectClass = nullptr;
        if (!ReadPtrSafe(&Object->Class, &ObjectClass) || !IsReadable(ObjectClass, 0x30))
            continue;

        if (Object->Class->Name == ClassName || Object->Class->Name == BlueprintClassName)
        {
            Bots::Log("[Augments] %s holds %s\n", Name, Object->Name.ToString().c_str());
            return (const UClass*)Object;
        }
    }

    return nullptr;
}

struct FRawArray
{
    void* Data = nullptr;
    int32 Num = 0;
    int32 Max = 0;
};

template <typename T>
static T* Field(const UObject* Object, const char* Name)
{
    auto Offset = Object->GetOffset(Name);
    return Offset == (uint32)-1 ? nullptr : (T*)(__int64(Object) + Offset);
}

static const UClass* GrantingClass()
{
    static auto Class = FindClass("FortControllerComponent_AugmentGrantingSystem");
    return Class;
}

static const UClass* AugmentItemClass()
{
    static auto Class = FindClass("FortPlayerAugmentItemDefinition");
    return Class;
}

static UObject* GetGrantingComponent(AActor* Controller)
{
    auto Class = GrantingClass();
    if (!Class)
        return nullptr;

    auto Default = Class->GetDefaultObj();
    static auto Fn = Default->GetFunction("GetAugmentGrantingComponentFromController");
    if (!Fn)
        return nullptr;

    struct
    {
        AActor* Controller;
        UObject* ReturnValue;
    } Params{ Controller, nullptr };
    Default->ProcessEvent(Fn, &Params);
    return Params.ReturnValue;
}

static UObject* GetPlayerAugmentComponent(AFortPlayerControllerAthena* Controller)
{
    static auto Class = FindClass("FortPlayerStateComponent_PlayerAugmentSystem");
    if (!Class)
        return nullptr;

    auto Default = Class->GetDefaultObj();
    static auto Fn = Default->GetFunction("GetAugmentComponent");
    if (!Fn)
        return nullptr;

    for (AActor* Context : { (AActor*)Controller, (AActor*)Controller->PlayerState })
    {
        struct
        {
            AActor* PlayerContextActor;
            UObject* ReturnValue;
        } Params{ Context, nullptr };
        Default->ProcessEvent(Fn, &Params);
        if (Params.ReturnValue)
            return Params.ReturnValue;
    }

    return nullptr;
}

static int8 GetPending(UObject* Grant)
{
    auto Pending = Field<int8>(Grant, "ReplicatedNumPendingAugmentsToGrant");
    return Pending ? *Pending : 0;
}

static int32 GetChoiceCount(UObject* Grant)
{
    auto Choices = Field<FRawArray>(Grant, "ReplicatedAugmentChoices");
    return Choices ? Choices->Num : 0;
}

static std::vector<void*> GetActiveAugmentDefs(UObject* PlayerAugments)
{
    std::vector<void*> Result;
    if (!PlayerAugments)
        return Result;

    static auto InnerSize = GetArrayInnerSize(PlayerAugments->Class, "ActiveAugments");
    auto Active = Field<FRawArray>(PlayerAugments, "ActiveAugments");
    if (!Active || InnerSize <= 0)
        return Result;

    for (int32 i = 0; i < Active->Num; i++)
    {
        auto Element = *(UObject**)((char*)Active->Data + i * InnerSize);
        if (InnerSize == 8 && Element && Element->IsA<UFortWorldItem>())
            Result.push_back((void*)((UFortWorldItem*)Element)->ItemEntry.ItemDefinition);
        else
            Result.push_back(Element);
    }
    return Result;
}

static std::vector<UObject*>& GetAugmentDefinitions()
{
    static std::vector<UObject*> Definitions;
    if (!Definitions.empty() || !AugmentItemClass())
        return Definitions;

    for (int32 i = 0; i < TUObjectArray::Num(); i++)
    {
        auto Obj = (UObject*)TUObjectArray::GetObjectByIndex(i);
        if (!Obj || Obj->IsDefaultObject() || !Obj->IsA(AugmentItemClass()))
            continue;

        auto Disabled = Field<bool>(Obj, "bIsDisabledViaHotfix");
        if (Disabled && *Disabled)
            continue;

        Definitions.push_back(Obj);
    }

    Bots::Log("[Augments] found %d augment item definitions\n", (int)Definitions.size());
    return Definitions;
}

static void SetChoices(UObject* Grant, const std::vector<UObject*>& Choices)
{
    static auto Fn = Grant->GetFunction("AuthoritySetAvailableAugmentChoices");
    static auto InnerSize = Fn ? GetArrayInnerSize((const UStruct*)Fn, "AvailableAugmentsToGrant") : -1;
    if (!Fn || InnerSize <= 0)
    {
        Bots::Log("[Augments] can't set choices (function %p, element size %d)\n", Fn, InnerSize);
        return;
    }

    FRawArray Array{};
    if (!Choices.empty())
    {
        Array.Data = FMemory::Malloc(InnerSize * Choices.size());
        memset(Array.Data, 0, InnerSize * Choices.size());
        for (size_t i = 0; i < Choices.size(); i++)
            *(UObject**)((char*)Array.Data + i * InnerSize) = Choices[i];
        Array.Num = Array.Max = (int32)Choices.size();
    }

    auto ParamsSize = ((const UStruct*)Fn)->GetPropertiesSize();
    auto Params = (uint8*)malloc((std::max)(ParamsSize, (int32)sizeof(FRawArray)));
    memset(Params, 0, (std::max)(ParamsSize, (int32)sizeof(FRawArray)));
    *(FRawArray*)Params = Array;

    Grant->ProcessEvent(Fn, Params);

    free(Params);
    if (Array.Data)
        FMemory::Free(Array.Data);
}

static FFortItemEntry* GetSelectorEntry(UObject* Grant)
{
    return Field<FFortItemEntry>(Grant, "SelectorItemEntry");
}

static void EnsureSelectorItem(AFortPlayerControllerAthena* Controller, UObject* Grant)
{
    auto SelectionItem = Field<UObject*>(Grant, "SelectionModeWorldItem");
    auto Entry = GetSelectorEntry(Grant);
    if ((SelectionItem && *SelectionItem) || (Entry && Entry->ItemDefinition))
        return;

    static auto Fn = Grant->GetFunction("AuthorityRequestSelectionToolItemGrant");
    if (Fn)
    {
        struct
        {
            AActor* Instigator;
        } Params{ Controller->MyFortPawn ? (AActor*)Controller->MyFortPawn : (AActor*)Controller };
        Grant->ProcessEvent(Fn, &Params);
    }

    auto ModeItem = Field<UFortItemDefinition*>(Grant, "AugmentSelectionModeItem");

    if (Entry && !Entry->ItemDefinition && ModeItem && *ModeItem && Controller->WorldInventory)
    {
        UFortWorldItem* Item = nullptr;
        for (auto& Instance : Controller->WorldInventory->Inventory.ItemInstances)
            if (Instance && Instance->ItemEntry.ItemDefinition == *ModeItem)
                Item = Instance;
        if (!Item)
            Item = Controller->WorldInventory->GiveItem(*ModeItem, 1, 0, 0, false);
        if (Item)
        {
            if (SelectionItem)
                *SelectionItem = Item;

            auto NewEntry = AFortInventory::MakeItemEntry(*ModeItem, 1, 0);
            if (FFortItemEntry::HasWeaponModSlots())
                memset((void*)&NewEntry->WeaponModSlots, 0, sizeof(FRawArray));
            NewEntry->ItemGuid = Item->ItemEntry.ItemGuid;
            if (FFortItemEntry::HasTrackerGuid())
                NewEntry->TrackerGuid = Item->ItemEntry.TrackerGuid;

            memcpy((void*)Entry, NewEntry, FFortItemEntry::Size());
            free(NewEntry);

            if (auto OnRep = Grant->GetFunction("OnRep_SelectorItemEntry"))
                Grant->ProcessEvent(OnRep, nullptr);
            Controller->ForceNetUpdate();
        }
    }

    Bots::Log("[Augments] selector item for %s: mode item %s, world item %p, selector entry %s\n", Controller->Name.ToString().c_str(),
              ModeItem && *ModeItem ? (*ModeItem)->Name.ToString().c_str() : "none", SelectionItem ? *SelectionItem : nullptr,
              Entry && Entry->ItemDefinition ? Entry->ItemDefinition->Name.ToString().c_str() : "empty");
}

bool Augments::TryEquipSelector(AActor* Actor, const void* ItemGuidPtr)
{
    if (!FConfiguration::bAugments || !Actor || !Actor->IsA<AFortPlayerControllerAthena>())
        return false;

    auto Controller = (AFortPlayerControllerAthena*)Actor;
    auto Pawn = Controller->MyFortPawn;
    auto Grant = GetGrantingComponent(Controller);
    if (!Pawn || !Grant)
        return false;

    auto ItemGuid = *(FGuid*)ItemGuidPtr;
    auto Entry = GetSelectorEntry(Grant);

    const UFortItemDefinition* Definition = nullptr;
    FGuid TrackerGuid{};
    if (Entry && Entry->ItemDefinition && Entry->ItemGuid == ItemGuid)
    {
        Definition = Entry->ItemDefinition;
        TrackerGuid = Entry->TrackerGuid;
    }
    else if (auto WorldItem = Field<UFortWorldItem*>(Grant, "SelectionModeWorldItem"); WorldItem && *WorldItem && (*WorldItem)->ItemEntry.ItemGuid == ItemGuid)
    {
        Definition = (*WorldItem)->ItemEntry.ItemDefinition;
        TrackerGuid = (*WorldItem)->ItemEntry.TrackerGuid;
    }

    if (!Definition)
    {
        Bots::Log("[Augments] %s tried to equip an item that's not in their inventory and isn't the selector (selector entry %s)\n", Controller->Name.ToString().c_str(),
                  Entry && Entry->ItemDefinition ? Entry->ItemDefinition->Name.ToString().c_str() : "empty");
        return false;
    }

    const UFortItemDefinition* WeaponDefinition = Definition;
    if (Definition->IsA<UFortGadgetItemDefinition>())
        WeaponDefinition = ((UFortGadgetItemDefinition*)Definition)->GetWeaponItemDefinition();

    if (!WeaponDefinition || !WeaponDefinition->IsA<UFortWeaponItemDefinition>())
    {
        Bots::Log("[Augments] selector %s (%s) isn't something a pawn can equip\n", Definition->Name.ToString().c_str(), Definition->Class->Name.ToString().c_str());
        return false;
    }

    auto Weapon = Pawn->EquipWeaponDefinition(WeaponDefinition, ItemGuid, TrackerGuid, false);
    Bots::Log("[Augments] %s equipped the selector %s: %s\n", Controller->Name.ToString().c_str(), Definition->Name.ToString().c_str(), Weapon ? "ok" : "failed");
    return Weapon != nullptr;
}

static std::string WantedAugment;
static std::string ToLower(std::string Text)
{
    std::transform(Text.begin(), Text.end(), Text.begin(), [](unsigned char Char) { return (char)tolower(Char); });
    return Text;
}

static void RollChoices(AFortPlayerControllerAthena* Controller, UObject* Grant)
{
    auto& Definitions = GetAugmentDefinitions();
    auto Active = GetActiveAugmentDefs(GetPlayerAugmentComponent(Controller));

    std::vector<UObject*> Pool;
    for (auto Definition : Definitions)
        if (std::find(Active.begin(), Active.end(), (void*)Definition) == Active.end())
            Pool.push_back(Definition);

    if (Pool.empty())
    {
        Bots::Log("[Augments] no augments to offer %s (%d loaded, %d active)\n", Controller->Name.ToString().c_str(), (int)Definitions.size(), (int)Active.size());
        return;
    }

    std::shuffle(Pool.begin(), Pool.end(), Rng());
    if (!WantedAugment.empty())
    {
        auto Wanted = std::find_if(Pool.begin(), Pool.end(), [](UObject* Definition) { return ToLower(Definition->Name.ToString().c_str()).find(WantedAugment) != std::string::npos; });
        if (Wanted != Pool.end())
            std::swap(*Pool.begin(), *Wanted);
        WantedAugment.clear();
    }
    if ((int)Pool.size() > FConfiguration::AugmentChoices)
        Pool.resize(FConfiguration::AugmentChoices);

    SetChoices(Grant, Pool);
    EnsureSelectorItem(Controller, Grant);

    auto SelectionItem = Field<UObject*>(Grant, "SelectionModeWorldItem");
    Bots::Log("[Augments] offered %d augments to %s (%s%s), choices now %d, pending %d, selection item %p\n", (int)Pool.size(), Controller->Name.ToString().c_str(),
              Pool[0]->Name.ToString().c_str(), Pool.size() > 1 ? (", " + Pool[1]->Name.ToString()).c_str() : "", GetChoiceCount(Grant), GetPending(Grant), SelectionItem ? *SelectionItem : nullptr);
}

static void ApplyPendingUsed(UObject* Grant)
{
    if (auto Pending = Field<int8>(Grant, "ReplicatedNumPendingAugmentsToGrant"); Pending && *Pending > 0)
    {
        (*Pending)--;
        if (auto OnRep = Grant->GetFunction("OnRep_ReplicatedNumPendingAugmentsToGrant"))
            Grant->ProcessEvent(OnRep, nullptr);
    }

    SetChoices(Grant, {});
}

static int GuardedProcessEvent(UObject* Object, UFunction* Function, void* Params)
{
    __try
    {
        Object->ProcessEvent(Function, Params);
        return 1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return 0;
    }
}

static UObject* GiveAugmentNatively(AFortPlayerControllerAthena* Controller, UObject* Definition)
{
    static auto Library = FindClass("AugmentFuctionLibrary");
    auto Default = Library ? Library->GetDefaultObj() : nullptr;
    static auto Fn = Default ? Default->GetFunction("GiveAugmentWithPreventDropping") : nullptr;
    if (!Fn)
        return nullptr;

    struct
    {
        UObject* ChosenAugmentDef;
        UObject* InventoryOwnerObject;
        const void* InventoryOwnerInterface;
        UObject* ReturnValue;
    } Params{ Definition, Controller, Controller->GetInterface(IFortInventoryOwnerInterface::StaticClass()), nullptr };

    GCrashGuardDepth++;
    auto bOk = GuardedProcessEvent(Default, Fn, &Params);
    GCrashGuardDepth--;

    if (!bOk)
        Bots::Log("[Augments] GiveAugmentWithPreventDropping faulted for %s\n", Definition->Name.ToString().c_str());
    return bOk ? Params.ReturnValue : nullptr;
}

static float ReadSwitch(UObject* Object, const char* Name)
{
    auto Switch = Object ? Field<FScalableFloat>(Object, Name) : nullptr;
    return Switch ? Switch->Evaluate() : -1.f;
}

static void ForceSwitch(UObject* Object, const char* Name, float Value)
{
    auto Switch = Object ? Field<FScalableFloat>(Object, Name) : nullptr;
    if (!Switch)
        return;

    Switch->Value = Value;
    Switch->Curve.CurveTable = nullptr;
    memset((void*)&Switch->Curve.RowName, 0, sizeof(Switch->Curve.RowName));
    memset(Switch->_Padding2, 0, sizeof(Switch->_Padding2));
}

static UObject* GetComponent(AActor* Actor, const char* ClassName)
{
    auto Class = FindClass(ClassName);
    return Class ? (UObject*)Actor->GetComponentByClass(Class) : nullptr;
}

static int IsAugmentLocked(UObject* Persistence, UObject* Definition)
{
    static auto Fn = Persistence ? Persistence->GetFunction("GetLockStatus") : nullptr;
    if (!Fn)
        return -1;

    struct
    {
        UObject* PlayerAugmentItemDefinition;
        UObject* ReturnDefinition;
        bool bIsLocked;
        bool bWasCollectedInThisMatch;
        uint8 Pad[6];
        UObject* SharedFromPlayer;
    } Params{ Definition };

    GCrashGuardDepth++;
    auto bOk = GuardedProcessEvent(Persistence, Fn, &Params);
    GCrashGuardDepth--;
    return bOk ? (Params.bIsLocked ? 1 : 0) : -1;
}

static void UnlockAugment(AFortPlayerControllerAthena* Controller, UObject* Definition)
{
    auto Persistence = GetComponent(Controller, "FortControllerComponent_PlayerAugmentPersistence");
    if (!Persistence || IsAugmentLocked(Persistence, Definition) != 1)
        return;

    static auto Fn = Persistence->GetFunction("AuthorityUnlockPlayerAugment");
    if (!Fn)
        return;

    UObject* Params = Definition;
    GCrashGuardDepth++;
    auto bOk = GuardedProcessEvent(Persistence, Fn, &Params);
    GCrashGuardDepth--;
    Bots::Log("[Augments] %s was locked (no account collection), unlock %s, locked now %d\n", Definition->Name.ToString().c_str(), bOk ? "ran" : "faulted",
              IsAugmentLocked(Persistence, Definition));
}

static void EnableAugmentSystems(AFortPlayerControllerAthena* Controller, UObject* Grant)
{
    auto PlayerAugments = GetPlayerAugmentComponent(Controller);
    auto BRSystem = GetComponent(Controller, "FortBattleRoyalePlayerAugmentSystem");
    auto Persistence = GetComponent(Controller, "FortControllerComponent_PlayerAugmentPersistence");

    Bots::Log("[Augments] switches for %s: granting Enabled %.2f, EnableAugmentsFeature %.2f, EnableBRAugmentSystem %.2f, persistence Enabled %.2f, "
              "LockMissingCollectionAugmentsEnabled %.2f (components: player %p, br %p, persistence %p)\n",
              Controller->Name.ToString().c_str(), ReadSwitch(Grant, "Enabled"), ReadSwitch(PlayerAugments, "EnableAugmentsFeature"), ReadSwitch(BRSystem, "EnableBRAugmentSystem"),
              ReadSwitch(Persistence, "Enabled"), ReadSwitch(Persistence, "LockMissingCollectionAugmentsEnabled"), PlayerAugments, BRSystem, Persistence);

    ForceSwitch(Grant, "Enabled", 1.f);
    ForceSwitch(PlayerAugments, "EnableAugmentsFeature", 1.f);
    ForceSwitch(BRSystem, "EnableBRAugmentSystem", 1.f);
    ForceSwitch(Persistence, "LockMissingCollectionAugmentsEnabled", 0.f);
}

static UFortWorldItem* FindInventoryItem(AFortPlayerControllerAthena* Controller, UObject* Definition)
{
    if (!Controller->WorldInventory)
        return nullptr;
    for (auto& Instance : Controller->WorldInventory->Inventory.ItemInstances)
        if (Instance && Instance->ItemEntry.ItemDefinition == Definition)
            return Instance;
    return nullptr;
}

static void ApplyAugment(AFortPlayerControllerAthena* Controller, UObject* Grant, UObject* Definition, bool bUsePending)
{
    auto PlayerState = Controller->PlayerState;
    auto AbilitySystem = PlayerState ? PlayerState->AbilitySystemComponent : nullptr;

    if (AbilitySystem)
    {
        if (auto AbilitySet = Field<TSoftObjectPtr<UFortAbilitySet>>(Definition, "AbilitySet"))
            if (auto Set = AbilitySet->Get())
                AbilitySystem->GiveAbilitySet(Set);

        if (auto Effect = Field<TSoftClassPtr<UClass>>(Definition, "GameplayEffect"))
        {
            static auto ApplyFn = AbilitySystem->GetFunction("BP_ApplyGameplayEffectToSelf");
            auto EffectClass = Effect->Get();
            if (EffectClass && ApplyFn)
            {
                auto Size = ((const UStruct*)ApplyFn)->GetPropertiesSize();
                auto Params = (uint8*)malloc(Size);
                memset(Params, 0, Size);
                for (auto& Param : ApplyFn->GetParamsNamed().NameOffsetMap)
                {
                    if (Param.Name == "GameplayEffectClass")
                        *(UClass**)(Params + Param.Offset) = EffectClass;
                    else if (Param.Name == "Level")
                        *(float*)(Params + Param.Offset) = 1.f;
                }
                AbilitySystem->ProcessEvent(ApplyFn, Params);
                free(Params);
            }
        }
    }

    Bots::Log("[Augments] gave %s's abilities directly, it won't show in the sidebar\n", Definition->Name.ToString().c_str());

    if (bUsePending)
        ApplyPendingUsed(Grant);
    else
        SetChoices(Grant, {});
}

static AActor* GetComponentOwner(UObject* Component)
{
    static auto Fn = Component->GetFunction("GetOwner");
    struct
    {
        AActor* ReturnValue;
    } Params{ nullptr };
    if (Fn)
        Component->ProcessEvent(Fn, &Params);
    return Params.ReturnValue;
}

// Weapon augments
struct FAugmentWeapon
{
    const char* Name;
    const wchar_t* Path;
};

struct FWeaponAugment
{
    const char* Augment;
    std::vector<FAugmentWeapon> Weapons;
    const wchar_t* Ammo;
};

static const std::vector<FWeaponAugment>& WeaponAugments()
{
    static const wchar_t* Sniper = L"/Game/Athena/Items/Ammo/AthenaAmmoDataBulletsHeavy.AthenaAmmoDataBulletsHeavy";
    static const wchar_t* Arrows = L"/PrimalGameplay/Items/Ammo/AthenaAmmoDataArrows.AthenaAmmoDataArrows";
    static const std::vector<FAugmentWeapon> Bows = {
        { "WID_Bow_ClusterBomb", L"/PrimalGameplay/Items/Bows/ClusterBomb/WID_Bow_ClusterBomb_Athena_R.WID_Bow_ClusterBomb_Athena_R" },
        { "WID_Bow_Shockwave", L"/PrimalGameplay/Items/Bows/Shockwave/WID_Bow_Shockwave_Athena_R.WID_Bow_Shockwave_Athena_R" }
    };
    static const std::vector<FWeaponAugment> List = {
        { "PAID_ChargeKnockArmory",
          { { "WID_Pistol_Flintlock", L"/Game/Athena/Items/Weapons/WID_Pistol_Flintlock_Athena_UC.WID_Pistol_Flintlock_Athena_UC" },
            { "WID_Shotgun_Charge", L"/Game/Athena/Items/Weapons/WID_Shotgun_Charge_Athena_R_Ore_T03.WID_Shotgun_Charge_Athena_R_Ore_T03" } },
          Sniper },
        { "PAID_MechArcher", Bows, Arrows },
        { "PAID_BowSpec", Bows, Arrows },
    };
    return List;
}

struct FPendingWeapons
{
    FWeakObjectPtr Controller;
    const FWeaponAugment* Augment;
    float At;
};
static std::vector<FPendingWeapons> PendingWeapons;

static void QueueAugmentWeapons(AFortPlayerControllerAthena* Controller, UObject* Definition)
{
    auto Name = Definition->Name.ToString();
    for (auto& Augment : WeaponAugments())
        if (Name.find(Augment.Augment) != std::string::npos)
            PendingWeapons.push_back({ FWeakObjectPtr(Controller), &Augment, GetTime() + 1.f });
}

static UFortWorldItem* FindInventoryItemNamed(AFortPlayerControllerAthena* Controller, const char* Part)
{
    for (auto& Instance : Controller->WorldInventory->Inventory.ItemInstances)
        if (Instance && Instance->ItemEntry.ItemDefinition && Instance->ItemEntry.ItemDefinition->Name.ToString().find(Part) != std::string::npos)
            return Instance;
    return nullptr;
}

static bool IsLyingNear(AFortPlayerControllerAthena* Controller, const char* Part)
{
    if (!Controller->MyFortPawn)
        return false;
    auto Location = Controller->MyFortPawn->K2_GetActorLocation();
    TArray<AFortPickupAthena*> Pickups;
    Utils::GetAll<AFortPickupAthena>(Pickups);
    bool bFound = false;
    for (auto& Pickup : Pickups)
        if (Pickup && !Pickup->bActorIsBeingDestroyed && Pickup->PrimaryPickupItemEntry.ItemDefinition && (Pickup->K2_GetActorLocation() - Location).Magnitude() < 500.0 &&
            Pickup->PrimaryPickupItemEntry.ItemDefinition->Name.ToString().find(Part) != std::string::npos)
        {
            bFound = true;
            break;
        }
    Pickups.Free();
    return bFound;
}

static int32 CountUsedSlots(AFortPlayerControllerAthena* Controller)
{
    int32 Used = 0;
    auto Grant = GetGrantingComponent(Controller);
    auto Selector = Grant ? GetSelectorEntry(Grant) : nullptr;
    for (auto& Instance : Controller->WorldInventory->Inventory.ItemInstances)
    {
        auto Definition = Instance ? Instance->ItemEntry.ItemDefinition : nullptr;
        if (!Definition || !AFortInventory::IsPrimaryQuickbar(Definition) || (Definition->HasbForceIntoOverflow() && Definition->bForceIntoOverflow) || Definition->IsA(AugmentItemClass()) ||
            (Selector && Selector->ItemDefinition == Definition) || Definition->Name.ToString().find("AugmentSelector") != std::string::npos)
            continue;
        Used += Definition->HasNumberOfSlotsToTake() ? (std::max)((int32)Definition->NumberOfSlotsToTake, 1) : 1;
    }
    return Used;
}

static bool DropWorstGun(AFortPlayerControllerAthena* Controller, const FWeaponAugment& Augment)
{
    auto Pawn = Controller->MyFortPawn;
    if (!Pawn)
        return false;
    auto Held = Pawn->CurrentWeapon ? Field<FGuid>(Pawn->CurrentWeapon, "ItemEntryGuid") : nullptr;

    UFortWorldItem* Worst = nullptr;
    for (auto& Instance : Controller->WorldInventory->Inventory.ItemInstances)
    {
        auto Definition = Instance ? Instance->ItemEntry.ItemDefinition : nullptr;
        if (!Definition || !Definition->IsA<UFortWeaponRangedItemDefinition>() || !AFortInventory::IsPrimaryQuickbar(Definition) || (Held && Instance->ItemEntry.ItemGuid == *Held))
            continue;
        auto Name = Definition->Name.ToString();
        bool bOwn = Name.find("AugmentSelector") != std::string::npos;
        for (auto& Weapon : Augment.Weapons)
            bOwn |= Name.find(Weapon.Name) != std::string::npos;
        if (!bOwn && (!Worst || Definition->Rarity < Worst->ItemEntry.ItemDefinition->Rarity))
            Worst = Instance;
    }
    if (!Worst)
        return false;

    auto Guid = Worst->ItemEntry.ItemGuid;
    auto Entry = Controller->WorldInventory->Inventory.ReplicatedEntries.Search([&](FFortItemEntry& Other) { return Other.ItemGuid == Guid; }, FFortItemEntry::Size());
    if (!Entry)
        return false;
    auto Name = Entry->ItemDefinition->Name.ToString();
    if (!AFortInventory::SpawnPickup(Pawn->K2_GetActorLocation() + Pawn->GetActorForwardVector() * 70.f + FVector(0, 0, 50), *Entry, EFortPickupSourceTypeFlag::GetPlayer(),
                                     EFortPickupSpawnSource::GetUnset(), Pawn))
        return false;
    Controller->WorldInventory->Remove(Guid);
    Bots::Log("[Augments] inventory full: %s goes to the ground to make room\n", Name.c_str());
    return true;
}

static void GiveAugmentWeapons(AFortPlayerControllerAthena* Controller, const FWeaponAugment& Augment)
{
    if (!Controller->WorldInventory)
        return;

    bool bSwapped = false;

    for (auto& Weapon : Augment.Weapons)
    {
        const char* Result = "already in the inventory";
        if (!FindInventoryItemNamed(Controller, Weapon.Name))
        {
            auto Definition = FindObject<UFortItemDefinition>(Weapon.Path);
            if (!Definition)
                Result = "NOT FOUND on this build";
            else if (IsLyingNear(Controller, Weapon.Name))
                Result = "already on the ground, dropped by the game";
            else if (CountUsedSlots(Controller) >= 5 && (bSwapped || !(bSwapped = DropWorstGun(Controller, Augment))))
            {
                GivePickup(Controller, Definition, 1);
                Result = IsLyingNear(Controller, Weapon.Name) ? "inventory full, it's at the player's feet" : "inventory full, dropping it FAILED";
            }
            else
            {
                auto Stats = AFortInventory::GetStats(GetWeaponDefinition(Definition));
                Controller->WorldInventory->GiveItem(Definition, 1, Stats ? Stats->ClipSize : 0, 0, true);
                Result = FindInventoryItem(Controller, (UObject*)Definition) ? "added, it's in the inventory" : "adding it FAILED";
            }
        }
        Bots::Log("[Augments] %s: %s %s\n", Augment.Augment, Weapon.Name, Result);
    }

    if (auto Ammo = FindObject<UFortItemDefinition>(Augment.Ammo))
    {
        auto Before = FindInventoryItem(Controller, (UObject*)Ammo);
        int32 CountBefore = Before ? Before->ItemEntry.Count : 0;
        if (Before)
        {
            auto Entry = AFortInventory::MakeItemEntry(Ammo, FConfiguration::AugmentAmmo, 0);
            Controller->InternalPickup(Entry);
            free(Entry);
        }
        else
            Controller->WorldInventory->GiveItem(Ammo, FConfiguration::AugmentAmmo, 0, 0, true);
        auto After = FindInventoryItem(Controller, (UObject*)Ammo);
        Bots::Log("[Augments] %s: %s %d -> %d\n", Augment.Augment, Ammo->Name.ToString().c_str(), CountBefore, After ? After->ItemEntry.Count : 0);
    }
    else
        Bots::Log("[Augments] %s: ammo not found on this build\n", Augment.Augment);
}

static void TickAugmentWeapons()
{
    auto Now = GetTime();
    for (size_t i = 0; i < PendingWeapons.size();)
    {
        if (Now < PendingWeapons[i].At && PendingWeapons[i].At - Now < 5.f)
        {
            i++;
            continue;
        }
        auto Pending = PendingWeapons[i];
        PendingWeapons.erase(PendingWeapons.begin() + i);
        auto Controller = (AFortPlayerControllerAthena*)Pending.Controller.Get();
        if (Controller && !Controller->bActorIsBeingDestroyed)
            GiveAugmentWeapons(Controller, *Pending.Augment);
    }
}

static UFunction* ServerGrantAugmentFn = nullptr;
static void (*ServerGrantAugmentOG)(UObject*, FFrame&, void*) = nullptr;

static void ServerGrantAugmentHook(UObject* Context, FFrame& Stack, void* Result)
{
    UObject* Definition = Stack.Locals ? *(UObject**)Stack.Locals : nullptr;

    auto Grant = Context;
    auto Controller = GetComponentOwner(Grant);
    auto PendingBefore = GetPending(Grant);
    auto PlayerController = Controller && Controller->IsA<AFortPlayerControllerAthena>() ? (AFortPlayerControllerAthena*)Controller : nullptr;
    auto ActiveBefore = PlayerController ? GetActiveAugmentDefs(GetPlayerAugmentComponent(PlayerController)).size() : 0;

    if (PlayerController && Definition && Definition->IsA(AugmentItemClass()))
        UnlockAugment(PlayerController, Definition);

    ServerGrantAugmentOG(Context, Stack, Result);

    auto PendingAfter = GetPending(Grant);
    auto ActiveAfter = PlayerController ? GetActiveAugmentDefs(GetPlayerAugmentComponent(PlayerController)).size() : 0;

    bool bActive = ActiveAfter > ActiveBefore;
    Bots::Log("[Augments] %s picked %s: pending %d -> %d, active %d -> %d\n", PlayerController ? PlayerController->Name.ToString().c_str() : "?", Definition ? Definition->Name.ToString().c_str() : "null",
              PendingBefore, PendingAfter, (int)ActiveBefore, (int)ActiveAfter);

    if (!bActive && PlayerController && Definition && Definition->IsA(AugmentItemClass()))
    {
        bool bHadItem = FindInventoryItem(PlayerController, Definition) != nullptr;
        UObject* NativeItem = nullptr;
        if (!bHadItem)
            NativeItem = GiveAugmentNatively(PlayerController, Definition);

        auto ActiveNow = GetActiveAugmentDefs(GetPlayerAugmentComponent(PlayerController)).size();

        if (ActiveNow <= ActiveBefore && !FindInventoryItem(PlayerController, Definition) && PlayerController->WorldInventory)
        {
            PlayerController->WorldInventory->GiveItem((const UFortItemDefinition*)Definition, 1, 0, 0, false);
            ActiveNow = GetActiveAugmentDefs(GetPlayerAugmentComponent(PlayerController)).size();
        }

        Bots::Log("[Augments] %s for %s (game's give returned %p), active now %d\n", bHadItem ? "already had the augment item" : "gave the augment", Definition->Name.ToString().c_str(),
                  NativeItem, (int)ActiveNow);

        if (ActiveNow <= ActiveBefore)
            ApplyAugment(PlayerController, Grant, Definition, PendingAfter >= PendingBefore);
        else if (PendingAfter >= PendingBefore)
            ApplyPendingUsed(Grant);
    }

    if (PlayerController && Definition && PendingBefore > 0 && Definition->IsA(AugmentItemClass()))
        QueueAugmentWeapons(PlayerController, Definition);
}

static std::unordered_map<UFunction*, void*> RequestOriginals;
static std::unordered_map<UFunction*, int> RequestLogCount;

static void RequestLogger(UObject* Context, FFrame& Stack, void* Result)
{
    auto Function = Stack.GetCurrentNativeFunction();
    auto It = RequestOriginals.find(Function);

    if (It != RequestOriginals.end() && RequestLogCount[Function]++ < 3)
        Bots::Log("[Requests] %s on %s\n", Function->GetName().ToString().c_str(), Context && Context->Class ? Context->Class->Name.ToString().c_str() : "?");

    if (It != RequestOriginals.end() && It->second)
        ((void (*)(UObject*, FFrame&, void*))It->second)(Context, Stack, Result);
}

static void InstallRequestLogger()
{
    const char* ClassNames[] = { "FortControllerComponent_AugmentGrantingSystem", "FortControllerComponent_AugmentUIEvents", "FortBattleRoyalePlayerAugmentSystem",
                                 "FortPlayerStateComponent_PlayerAugmentSystem" };

    int Wrapped = 0;
    for (auto ClassName : ClassNames)
    {
        if (const UStruct* Class = FindClass(ClassName))
        {
            for (auto Child = Class->GetChildren(); Child; Child = Child->GetNext())
            {
                if (!(Child->Class->GetCastFlags() & 0x80000))
                    continue;

                auto Function = (UFunction*)Child;
                auto Name = Child->GetName().ToString();
                if (Name.rfind("Server", 0) != 0 || Name.find("Move") != std::string::npos || Name.find("Camera") != std::string::npos ||
                    RequestOriginals.count(Function) || !Function->ExecFunction)
                    continue;

                RequestOriginals[Function] = (void*)Function->ExecFunction;
                Function->ExecFunction = (decltype(Function->ExecFunction))RequestLogger;
                Wrapped++;
            }
        }
    }

    Bots::Log("[Requests] logging %d client request functions\n", Wrapped);
}

static void NativeTick(AFortGameMode* GameMode)
{
    if (!GrantingClass())
        return;

    static bool bLoggerInstalled = false;
    if (!bLoggerInstalled && FConfiguration::bLogClientRequests)
    {
        bLoggerInstalled = true;
        InstallRequestLogger();
    }

    if (!ServerGrantAugmentFn)
    {
        ServerGrantAugmentFn = GrantingClass()->GetDefaultObj()->GetFunction("ServerGrantAugment");
        if (ServerGrantAugmentFn)
        {
            Hooking::ExecHook(ServerGrantAugmentFn, ServerGrantAugmentHook, ServerGrantAugmentOG);
            Bots::Log("[Augments] hooked ServerGrantAugment\n");
        }
    }

    TickAugmentWeapons();

    auto Now = GetTime();
    static float NextCheckTime = 0.f;
    if (Now < NextCheckTime)
        return;
    NextCheckTime = Now + 0.5f;

    static std::unordered_map<AActor*, float> NextRollTime;

    for (auto& UncastedPlayer : GameMode->AlivePlayers)
    {
        if (!IsHuman(UncastedPlayer))
            continue;

        auto Controller = (AFortPlayerControllerAthena*)UncastedPlayer;
        auto Grant = GetGrantingComponent(Controller);
        if (!Grant)
            continue;

        static std::unordered_set<AActor*> Enabled;
        if (Enabled.insert(UncastedPlayer).second)
            EnableAugmentSystems(Controller, Grant);

        if (GetPending(Grant) > 0 && GetChoiceCount(Grant) == 0 && Now >= NextRollTime[UncastedPlayer])
        {
            NextRollTime[UncastedPlayer] = Now + 3.f;
            RollChoices(Controller, Grant);
        }
        else if (GetPending(Grant) > 0 && GetChoiceCount(Grant) > 0 && Now >= NextRollTime[UncastedPlayer])
        {
            auto Entry = GetSelectorEntry(Grant);
            if (Entry && !Entry->ItemDefinition)
            {
                NextRollTime[UncastedPlayer] = Now + 3.f;
                EnsureSelectorItem(Controller, Grant);
            }
        }
    }
}

static void GuardedNativeTick(AFortGameMode* GameMode)
{
    static int Faults = 0;
    bool bOk = true;
    GCrashGuardDepth++;
    __try
    {
        NativeTick(GameMode);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        bOk = false;
    }
    GCrashGuardDepth--;

    if (!bOk && Faults++ < 5)
        Bots::Log("[Augments] augment tick faulted (%d), skipped it.\n", Faults);
}

void Augments::Tick()
{
    auto World = UWorld::GetWorld();
    auto GameMode = World ? (AFortGameMode*)World->AuthorityGameMode : nullptr;
    if (!GameMode)
        return;

    if (FConfiguration::bAugments)
        GuardedNativeTick(GameMode);

    if (!FConfiguration::bConsoleAugments)
        return;

    auto StormPhase = GetStormPhase();
    if (StormPhase > LastStormPhase)
    {
        LastStormPhase = StormPhase;

        if (StormPhase >= 1 && RoundsGiven < FConfiguration::AugmentRounds)
            StartRound(GameMode);
    }

    auto Now = GetTime();
    static float NextUpdateTime = 0.f;
    if (Now < NextUpdateTime)
        return;
    NextUpdateTime = Now + 0.2f;

    for (auto& UncastedPlayer : GameMode->AlivePlayers)
    {
        auto It = Players.find(UncastedPlayer);
        if (It == Players.end() || !IsHuman(UncastedPlayer))
            continue;

        auto PlayerController = (AFortPlayerControllerAthena*)UncastedPlayer;
        auto& State = It->second;

        if (!State.Offer.empty() && Now >= State.OfferExpireTime)
            Select(PlayerController, State, Rng()() % State.Offer.size(), true);

        auto Pawn = PlayerController->MyFortPawn;
        auto DeltaTime = State.LastUpdateTime > 0.f ? (std::min)(Now - State.LastUpdateTime, 1.f) : 0.f;
        State.LastUpdateTime = Now;

        if (!Pawn)
        {
            State.LastHealth = State.LastShield = -1.f;
            continue;
        }

        ApplyMovementAugments(PlayerController, State);

        auto Health = Pawn->GetHealth();
        auto Shield = Pawn->GetShield();

        if (State.LastHealth >= 0.f && Health + Shield < State.LastHealth + State.LastShield - 0.5f)
            State.LastDamageTime = Now;

        if (Health > 0.f)
        {
            if (Has(State, EAugment::SplashSquad) && Now >= State.NextSplashTime && !Pawn->bIsSkydiving)
            {
                GiveChugSplash(PlayerController, 1);
                State.NextSplashTime = Now + 60.f;
            }

            if (Has(State, EAugment::CombatMedic) && Health < 100.f && Now - State.LastDamageTime >= 5.f)
            {
                Health = (std::min)(Health + 2.f * DeltaTime, 100.f);
                Pawn->SetHealth(Health);
            }

            if (Has(State, EAugment::LastStand) && !State.bLastStandUsed && Health <= 25.f && Shield <= 0.f)
            {
                State.bLastStandUsed = true;
                Shield = 50.f;
                Pawn->SetShield(Shield);
                Message(PlayerController, L"Last Stand activated: +50 shield!");
            }
        }

        State.LastHealth = Health;
        State.LastShield = Shield;
    }
}

void Augments::OnElimination(AActor* KillerController)
{
    if (!FConfiguration::bConsoleAugments || !IsHuman(KillerController))
        return;

    auto It = Players.find(KillerController);
    if (It == Players.end())
        return;

    auto PlayerController = (AFortPlayerControllerAthena*)KillerController;
    auto& State = It->second;
    auto Pawn = PlayerController->MyFortPawn;
    if (!Pawn)
        return;

    if (Has(State, EAugment::SiphonSurge))
    {
        float Shield = (std::min)(Pawn->GetShield() + 25.f, 100.f);
        Pawn->SetShield(Shield);
    }

    if (Has(State, EAugment::AmmoAficionado))
        GiveAmmoBundle(PlayerController, 0.34f);

    if (Has(State, EAugment::BuildersBundle))
        GiveMats(PlayerController, 50);

    State.LastHealth = Pawn->GetHealth();
    State.LastShield = Pawn->GetShield();
}

void Augments::HandleCommand(AActor* Controller, const std::vector<UEAllocatedString>& Args)
{
    auto PlayerController = (AFortPlayerControllerAthena*)Controller;

    if (!FConfiguration::bConsoleAugments && FConfiguration::bEnableCheats && Args.size() > 1)
    {
        auto Name = ToLower(Args[1].c_str());
        for (auto Definition : GetAugmentDefinitions())
            if (!Name.empty() && ToLower(Definition->Name.ToString().c_str()).find(Name) != std::string::npos)
            {
                WantedAugment = Name;
                auto Full = std::string(Definition->Name.ToString().c_str());
                Bots::Log("[Augments] %s asked for %s in the next choices\n", PlayerController->Name.ToString().c_str(), Full.c_str());
                Message(PlayerController, std::wstring(Full.begin(), Full.end()) + L" will be in your next augment choices (a reroll counts too).");
                return;
            }
        Message(PlayerController, L"No augment with that name.");
        return;
    }

    if (!FConfiguration::bConsoleAugments)
    {
        Message(PlayerController, L"Use the augment selector (Augments tab in your inventory) to pick augments.");
        return;
    }

    auto& State = Players[Controller];

    std::string Sub = Args.size() > 1 ? Args[1].c_str() : "";
    std::transform(Sub.begin(), Sub.end(), Sub.begin(), tolower);

    if (Sub == "1" || Sub == "2")
    {
        size_t Index = Sub == "1" ? 0 : 1;

        if (State.Offer.empty())
            Message(PlayerController, L"You don't have an augment to pick right now. New ones come with each storm phase.");
        else if (Index >= State.Offer.size())
            Message(PlayerController, L"There's only one augment to pick, use \"cheat augment 1\".");
        else
            Select(PlayerController, State, Index, false);
    }
    else if (Sub == "reroll" || Sub == "r")
    {
        if (State.Offer.empty())
            Message(PlayerController, L"You don't have an augment to reroll right now.");
        else if (State.RerollsLeft <= 0)
            Message(PlayerController, L"No rerolls left this round.");
        else
        {
            State.RerollsLeft--;
            MakeOffer(State);
            ShowOffer(PlayerController, State);
        }
    }
    else if (!State.Offer.empty())
        ShowOffer(PlayerController, State);
    else
    {
        std::wstring Text = L"Your augments:";
        if (State.Owned.empty())
            Text += L" none yet";

        for (auto Augment : State.Owned)
        {
            auto& Info = AugmentInfos[(int)Augment];
            Text += L"\n  " + std::wstring(Info.Name) + L" - " + Info.Description;
        }

        Text += L"\nAugment rounds given: " + std::to_wstring(RoundsGiven) + L"/" + std::to_wstring(FConfiguration::AugmentRounds) + L" (one per storm phase)";
        Message(PlayerController, Text);
    }
}
