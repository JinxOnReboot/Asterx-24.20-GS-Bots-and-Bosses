#include "pch.h"
#include "../Public/BuildingSMActor.h"
#include "../../Engine/Public/DataTableFunctionLibrary.h"
#include "../../Asterx/Public/Configuration.h"
#include "../Public/BattleRoyaleGamePhaseLogic.h"
#include "../Public/FortGameMode.h"
#include "../Public/FortGameStateAthena.h"
#include "../Public/FortKismetLibrary.h"
#include "../Public/FortPlayerControllerAthena.h"
#include "../Public/FortWeapon.h"
#include "../../Asterx/Public/Bots.h"
#include "../../Asterx/Plugins/CrashReporter/Public/CrashReporter.h"
#include <unordered_map>

static int HarvestAmount(AActor* Controller, const UFortItemDefinition* Resource, float PerHit)
{
    if (!(PerHit > 0.f) || PerHit > 10000.f)
        return 0;

    static std::unordered_map<const void*, std::unordered_map<const void*, double>> Kept;
    auto& Rest = Kept[Controller][Resource];

    double Base = PerHit >= 1.f ? round(PerHit) : PerHit;
    double Total = Base * FConfiguration::HarvestMultiplier + Rest;
    int Amount = (int)floor(Total + 0.0001);
    Rest = (std::max)(0.0, Total - Amount);

    static int Logged = 0;
    if (Logged++ < 12)
        Bots::Log("[Mats] hit on %s: %.1f x %.2f = %d, %.2f kept\n", Resource->Name.ToString().c_str(), Base, FConfiguration::HarvestMultiplier, Amount, Rest);
    return Amount;
}

// Weak spots on the warmup island
static void (*SpawnWeakSpot)(AActor* Controller, const IInterface* Provider) = nullptr;

static bool IsWarmupPickaxeHit(ABuildingSMActor* Actor, AActor* InstigatedBy, AActor* DamageCauser)
{
    if (!FConfiguration::bWarmupWeakSpots || !SpawnWeakSpot || !Actor || !InstigatedBy || !DamageCauser || !Actor->HasbAllowWeakSpots())
        return false;
    auto GameState = (AFortGameStateAthena*)UWorld::GetWorld()->GameState;
    return GameState && (EAthenaGamePhase)GameState->GamePhase <= EAthenaGamePhase::Warmup && Actor->IsA<ABuildingSMActor>() && InstigatedBy->IsA<AFortPlayerControllerAthena>() &&
           DamageCauser->IsA<AFortWeapon>() && ((AFortWeapon*)DamageCauser)->WeaponData && ((AFortWeapon*)DamageCauser)->WeaponData->IsA(UFortWeaponMeleeItemDefinition::StaticClass());
}

static bool HasWeakSpot(const AActor* Controller, const AActor* Building)
{
    static auto Offset = Controller->GetOffset("ActiveWeakSpots");
    if (Offset == (uint32)-1)
        return true;
    struct FSpots
    {
        uint8* Data;
        int32 Num, Max;
    };
    auto& Spots = *(FSpots*)(__int64(Controller) + Offset);
    for (int i = 0; i < Spots.Num; i++)
        if (((FWeakObjectPtr*)(Spots.Data + i * 0x50))->Get() == Building)
            return true;
    return false;
}

struct FWeakSpotView
{
    FVector Location;
    FRotator Rotation;
};
static FWeakSpotView ForcedView;

static void GetForcedView(AActor*, FVector* Location, FRotator* Rotation)
{
    *Location = ForcedView.Location;
    *Rotation = ForcedView.Rotation;
}

constexpr int ViewPointVft = 0x7d8 / 8;

static bool GetServerView(AActor* Controller, FWeakSpotView* View)
{
    __try
    {
        ((void (*)(AActor*, FVector*, FRotator*))Controller->Vft[ViewPointVft])(Controller, &View->Location, &View->Rotation);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
    return true;
}

static bool CopyImpact(__int64 HitInfo, uint32 Offset, FVector* Out)
{
    __try
    {
        *Out = *(FVector*)(HitInfo + Offset);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
    return true;
}

static bool AskForWeakSpot(AActor* Controller, const IInterface* Provider, const FGameplayTagContainer* Tags, bool* bAllowed, const FWeakSpotView* View)
{
    static void* Table[0x800];
    auto Vft = Controller->Vft;
    bool bOk = true;
    __try
    {
        if (View)
        {
            memcpy(&ForcedView, View, sizeof(ForcedView));
            memcpy(Table, Vft, sizeof(Table));
            Table[ViewPointVft] = (void*)&GetForcedView;
            Controller->Vft = Table;
        }
        *bAllowed = ((bool (*)(const IInterface*, const FGameplayTagContainer*, AActor*))Provider->Vft[4])(Provider, Tags, Controller);
        if (*bAllowed)
            SpawnWeakSpot(Controller, Provider);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        bOk = false;
    }
    Controller->Vft = Vft;
    return bOk;
}

static void FinishWeakSpot(ABuildingSMActor* Actor, const FGameplayTagContainer& Tags, __int64 HitInfo, AActor* Controller, bool bGameAllowed)
{
    static int Faults = 0, Logged = 0;
    if (Faults >= 3 || Actor->bActorIsBeingDestroyed || Actor->GetHealth() <= 0.f)
        return;

    const char* Result = "made by the game";
    if (!HasWeakSpot(Controller, Actor))
    {
        static auto ProviderClass = FindClass("FortWeakPointProviderInterface");
        auto Provider = ProviderClass ? Actor->GetInterface(ProviderClass) : nullptr;
        bool bAllowed = false;
        auto Pawn = (AActor*)((AFortPlayerControllerAthena*)Controller)->MyFortPawn;
        Result = Provider ? "" : "NO PROVIDER";
        if (Provider)
        {
            auto Try = [&](const char* Name, const FWeakSpotView* View, bool bComplex) {
                if (*Result || Faults >= 3)
                    return;
                bool bBefore = Actor->bUseComplexForWeakSpots;
                Actor->bUseComplexForWeakSpots = bComplex;
                GCrashGuardDepth++;
                bool bOk = AskForWeakSpot(Controller, Provider, &Tags, &bAllowed, View);
                GCrashGuardDepth--;
                Actor->bUseComplexForWeakSpots = bBefore;
                Faults += !bOk;
                if (!bOk)
                    Bots::Log("[WeakSpot] faulted (%d)\n", Faults);
                if (HasWeakSpot(Controller, Actor))
                    Result = Name;
            };
            bool bComplex = Actor->bUseComplexForWeakSpots;
            Try("made with the other collision", nullptr, !bComplex);
            if (Pawn)
            {
                FWeakSpotView View{};
                View.Location = Pawn->K2_GetActorLocation() + FVector(0, 0, 60);
                static auto HitStruct = FindStruct("HitResult");
                static auto ImpactOffset = HitStruct ? HitStruct->GetOffset("ImpactPoint") : (uint32)-1;
                FVector Impact{};
                if (HitInfo && ImpactOffset != (uint32)-1 && CopyImpact(HitInfo, ImpactOffset, &Impact))
                {
                    auto To = Impact - View.Location;
                    double Flat = sqrt((double)To.X * To.X + (double)To.Y * To.Y), Distance = sqrt(Flat * Flat + (double)To.Z * To.Z);
                    if (Distance > 5.0 && Distance < 700.0)
                    {
                        View.Rotation.Pitch = atan2((double)To.Z, Flat) * 57.29577951308232;
                        View.Rotation.Yaw = atan2((double)To.Y, (double)To.X) * 57.29577951308232;
                        View.Rotation.Roll = 0;
                        Try("made from the eyes to the hit", &View, bComplex);
                        Try("made from the eyes to the hit, other collision", &View, !bComplex);
                    }
                }
                View.Rotation = ((AFortPlayerControllerAthena*)Controller)->GetControlRotation();
                Try("made from the eyes", &View, bComplex);
                Try("made from the eyes, other collision", &View, !bComplex);
            }
            if (!*Result)
                Result = bAllowed ? "NONE, no point in reach" : "NONE, not allowed for this hit";
        }

        static int LoggedViews = 0;
        FWeakSpotView Camera{};
        if (Pawn && LoggedViews++ < 40 && GetServerView(Controller, &Camera))
            Bots::Log("[WeakSpot] %s: %s (the server's camera is %.0f from the player, the building allowed it: %s)\n", Actor->Class->Name.ToString().c_str(), Result,
                      (double)(Camera.Location - Pawn->K2_GetActorLocation()).Magnitude(), bGameAllowed ? "yes" : "no");
        return;
    }
    if (Logged++ < 25)
        Bots::Log("[WeakSpot] %s: %s (the building allowed it: %s)\n", Actor->Class->Name.ToString().c_str(), Result, bGameAllowed ? "yes" : "no");
}

static void HarvestAndDamage(ABuildingSMActor* Actor, float Damage, FGameplayTagContainer DamageTags, FVector Momentum, __int64 HitInfo, AActor* InstigatedBy, AActor* DamageCauser, __int64 EffectContext);

void ABuildingSMActor::OnDamageServer(ABuildingSMActor* Actor, float Damage, FGameplayTagContainer DamageTags, FVector Momentum, __int64 HitInfo, AActor* InstigatedBy, AActor* DamageCauser, __int64 EffectContext)
{
    if (!IsWarmupPickaxeHit(Actor, InstigatedBy, DamageCauser))
        return HarvestAndDamage(Actor, Damage, DamageTags, Momentum, HitInfo, InstigatedBy, DamageCauser, EffectContext);

    bool bGameAllowed = Actor->bAllowWeakSpots;
    Actor->bAllowWeakSpots = true;
    HarvestAndDamage(Actor, Damage, DamageTags, Momentum, HitInfo, InstigatedBy, DamageCauser, EffectContext);
    FinishWeakSpot(Actor, DamageTags, HitInfo, InstigatedBy, bGameAllowed);
}

static void HarvestAndDamage(ABuildingSMActor* Actor, float Damage, FGameplayTagContainer DamageTags, FVector Momentum, __int64 HitInfo, AActor* InstigatedBy, AActor* DamageCauser, __int64 EffectContext)
{
    auto& OnDamageServerOG = ABuildingSMActor::OnDamageServerOG;
    auto GameState = ((AFortGameStateAthena*)UWorld::GetWorld()->GameState);
    auto GameMode = ((AFortGameMode*)UWorld::GetWorld()->AuthorityGameMode);
    auto Controller = (AFortPlayerControllerAthena*)InstigatedBy;

    /*auto bIsWeakspot = Damage == 100.f && Actor->IsA<ABuildingSMActor>() && DamageCauser->IsA<AFortWeapon>() &&
    ((AFortWeapon*)DamageCauser)->WeaponData->IsA(UFortWeaponMeleeItemDefinition::StaticClass());

    if (bIsWeakspot)
    {
            FGameplayTagContainer TargetTags{};

            auto Interface = (IGameplayTagAssetInterface*)Actor->GetInterface(IGameplayTagAssetInterface::StaticClass());
            if (Interface)
            {
                    auto GetOwnedGameplayTags = (void(*)(IGameplayTagAssetInterface*, FGameplayTagContainer*))Interface->Vft[0x2];
                    GetOwnedGameplayTags(Interface, &TargetTags);
                    //Interface->GetOwnedGameplayTags(&TargetTags);
            }

            // add Quest.MetaData.HitWeakSpot to source tags

            if (Controller)
                    Controller->GetQuestManager(1)->SendStatEvent(Controller, EFortQuestObjectiveStatEvent::GetComplexCustom(), 1, Actor, TargetTags);
    }*/

    if (!InstigatedBy || !InstigatedBy->IsA<AFortPlayerControllerAthena>() || !Controller->WorldInventory || !Actor->IsA<ABuildingSMActor>() || Actor->bPlayerPlaced || Actor->GetHealth() == 1 || (Actor->HasbAllowResourceDrop() && !Actor->bAllowResourceDrop))
        return OnDamageServerOG(Actor, Damage, DamageTags, Momentum, HitInfo, InstigatedBy, DamageCauser, EffectContext);
    if (!DamageCauser || !DamageCauser->IsA<AFortWeapon>() || !((AFortWeapon*)DamageCauser)->WeaponData->IsA(UFortWeaponMeleeItemDefinition::StaticClass()))
        return OnDamageServerOG(Actor, Damage, DamageTags, Momentum, HitInfo, InstigatedBy, DamageCauser, EffectContext);

    auto Resource = UFortKismetLibrary::K2_GetResourceItemDefinition(Actor->ResourceType);
    if (!Resource)
        return OnDamageServerOG(Actor, Damage, DamageTags, Momentum, HitInfo, InstigatedBy, DamageCauser, EffectContext);
    auto MaxMat = AFortInventory::GetStackLimit(Resource);

    static auto Playlist = VersionInfo.FortniteVersion >= 3.5 && GameMode->HasWarmupRequiredPlayerCount()
                               ? (GameMode->GameState->HasCurrentPlaylistInfo() ? GameMode->GameState->CurrentPlaylistInfo.BasePlaylist : GameMode->GameState->CurrentPlaylistData)
                               : nullptr;
    static auto GameData = Playlist ? Playlist->ResourceRates.Get() : nullptr;
    if (!GameData)
        GameData =
            FindObject<UCurveTable>(GameMode->HasWarmupRequiredPlayerCount() ? L"/Game/Athena/Balance/DataTables/AthenaResourceRates.AthenaResourceRates" : L"/Game/Balance/DataTables/ResourceRates.ResourceRates");

    int ResCount = 0;
    if (Actor->HasBuildingResourceAmountOverride())
    {
        FCurveTableRowHandle& BuildingResourceAmountOverride = Actor->BuildingResourceAmountOverride;

        if (BuildingResourceAmountOverride.RowName.ComparisonIndex > 0)
        {
            float Out = 0.f;
            UDataTableFunctionLibrary::EvaluateCurveTableRow(GameData, BuildingResourceAmountOverride.RowName, 0.f, nullptr, &Out, FString());

            float RC = Out / (Actor->GetMaxHealth() / Damage);

            ResCount = HarvestAmount(Controller, Resource, RC);
        }
    }
    else
    {
        auto ClassData = Actor->GetClassData();
        FCurveTableRowHandle& BuildingResourceAmountOverride = ClassData->BuildingResourceAmountOverride;

        if (BuildingResourceAmountOverride.RowName.ComparisonIndex > 0)
        {
            float Out = 0.f;
            UDataTableFunctionLibrary::EvaluateCurveTableRow(GameData, BuildingResourceAmountOverride.RowName, 0.f, nullptr, &Out, FString());

            float RC = Out / (Actor->GetMaxHealth() / Damage);

            ResCount = HarvestAmount(Controller, Resource, RC);
        }
    }

    if (ResCount > 0)
    {
        auto ItemP = Controller->WorldInventory->Inventory.ItemInstances.Search([&](UFortWorldItem* entry) { return entry->ItemEntry.ItemDefinition == Resource; });
        auto itemEntry = Controller->WorldInventory->Inventory.ReplicatedEntries.Search([&](FFortItemEntry& entry) { return entry.ItemDefinition == Resource; }, FFortItemEntry::Size());

        if (ItemP && itemEntry)
        {
            auto Item = *ItemP;

            /*for (int i = 0; i < Item->ItemEntry.StateValues.Num(); i++)
            {
                    auto& StateValue = Item->ItemEntry.StateValues.Get(i, FFortItemEntryStateValue::Size());

                    if (StateValue.StateType != 2)
                            continue;

                    StateValue.IntValue = 0;
            }*/

            itemEntry->Count += ResCount;
            if (itemEntry->Count > MaxMat)
            {
                AFortInventory::SpawnPickup(Controller->Pawn->K2_GetActorLocation(), Item->ItemEntry.ItemDefinition, itemEntry->Count - MaxMat, 0, EFortPickupSourceTypeFlag::GetTossed(),
                                            EFortPickupSpawnSource::GetUnset(), Controller->MyFortPawn);
                itemEntry->Count = MaxMat;
            }

            for (int i = 0; i < itemEntry->StateValues.Num(); i++)
            {
                auto& StateValue = itemEntry->StateValues.Get(i, FFortItemEntryStateValue::Size());

                if (StateValue.StateType != 2)
                    continue;

                StateValue.IntValue = 0;
                break;
            }

            Item->ItemEntry.Count = itemEntry->Count;
            Controller->WorldInventory->UpdateEntry(*itemEntry);
            Item->ItemEntry.bIsDirty = true;
        }
        else
        {
            if (ResCount > MaxMat)
            {
                AFortInventory::SpawnPickup(Controller->Pawn->K2_GetActorLocation(), Resource, ResCount - MaxMat, 0, EFortPickupSourceTypeFlag::GetTossed(), EFortPickupSpawnSource::GetUnset(),
                                            Controller->MyFortPawn);
                ResCount = MaxMat;
            }

            Controller->WorldInventory->GiveItem(Resource, ResCount, 0, 0, false);
        }
    }

    if (ResCount > 0)
        Controller->ClientReportDamagedResourceBuilding(Actor, ResCount == 0 ? EFortResourceType(EFortResourceType__Enum::GetNone()) : Actor->ResourceType, ResCount, Actor->GetHealth() - Damage <= 0,
                                                        Damage == 100.f);

    Actor->ForceNetUpdate();
    return OnDamageServerOG(Actor, Damage, DamageTags, Momentum, HitInfo, InstigatedBy, DamageCauser, EffectContext);
}

uint32 SpawnDecoVft = 0;
uint32 ShouldAllowServerSpawnDecoVft = 0;
void AFortDecoTool::ServerSpawnDeco_(UObject* Context, FFrame& Stack)
{
    FVector Location;
    FRotator Rotation;
    ABuildingSMActor* AttachedActor;
    uint8_t InBuildingAttachmentType;
    Stack.StepCompiledIn(&Location);
    Stack.StepCompiledIn(&Rotation);
    Stack.StepCompiledIn(&AttachedActor);
    Stack.StepCompiledIn(&InBuildingAttachmentType);
    Stack.IncrementCode();
    auto DecoTool = (AFortDecoTool*)Context;

    auto Pawn = (AFortPlayerPawnAthena*)DecoTool->Owner;
    if (!Pawn)
        return;
    auto PlayerController = (AFortPlayerControllerAthena*)Pawn->Controller;
    if (!PlayerController)
        return;

    if (VersionInfo.FortniteVersion >= 18) // idk when they stripped it, guessing s18
    {
        auto ItemDefinition = (UFortDecoItemDefinition*)DecoTool->ItemDefinition;

        if (auto ContextTrapTool = DecoTool->Cast<AFortDecoTool_ContextTrap>())
        {
            switch ((int)InBuildingAttachmentType)
            {
            case 0:
            case 6:
                ItemDefinition = (UFortDecoItemDefinition*)ContextTrapTool->ContextTrapItemDefinition->FloorTrap;
                break;
            case 7:
            case 2:
                ItemDefinition = (UFortDecoItemDefinition*)ContextTrapTool->ContextTrapItemDefinition->CeilingTrap;
                break;
            case 1:
                ItemDefinition = (UFortDecoItemDefinition*)ContextTrapTool->ContextTrapItemDefinition->WallTrap;
                break;
            case 8:
                ItemDefinition = (UFortDecoItemDefinition*)ContextTrapTool->ContextTrapItemDefinition->StairTrap;
                break;
            }
        }

        if (!ItemDefinition)
            return;

        auto ShouldAllowServerSpawnDeco = (bool (*)(AFortDecoTool*, FVector&, FRotator&, ABuildingSMActor*, uint8_t))DecoTool->Vft[ShouldAllowServerSpawnDecoVft];

        if (ShouldAllowServerSpawnDecoVft && !ShouldAllowServerSpawnDeco(DecoTool, Location, Rotation, AttachedActor, InBuildingAttachmentType))
            return;

        ABuildingSMActor* NewTrap = nullptr;
        if (VersionInfo.FortniteVersion >= 27)
        {
            auto SpawnDeco = (ABuildingSMActor * (*)(AFortDecoTool*, TSubclassOf<ABuildingSMActor>&, FVector&, FRotator&, ABuildingSMActor*, uint8_t, int)) DecoTool->Vft[SpawnDecoVft];

            TSubclassOf<ABuildingSMActor> SubclassOf;
            SubclassOf.ClassPtr = ItemDefinition->BlueprintClass.Get();
            NewTrap = SpawnDecoVft && SpawnDeco ? SpawnDeco(DecoTool, SubclassOf, Location, Rotation, AttachedActor, InBuildingAttachmentType, 0) : nullptr;
        }
        else
        {
            auto SpawnDeco = (ABuildingSMActor * (*)(AFortDecoTool*, UClass*, FVector&, FRotator&, ABuildingSMActor*, uint8_t, int)) DecoTool->Vft[SpawnDecoVft];

            NewTrap = SpawnDecoVft && SpawnDeco ? SpawnDeco(DecoTool, ItemDefinition->BlueprintClass.Get(), Location, Rotation, AttachedActor, InBuildingAttachmentType, 0) : nullptr;
        }

        auto item = PlayerController->WorldInventory->Inventory.ItemInstances.Search([&](UFortWorldItem* Item) { return Item->ItemEntry.ItemDefinition == DecoTool->ItemDefinition; });
        auto itemEntry = PlayerController->WorldInventory->Inventory.ReplicatedEntries.Search([&](FFortItemEntry& entry) { return entry.ItemDefinition == DecoTool->ItemDefinition; }, FFortItemEntry::Size());
        if (!itemEntry)
            return;

        itemEntry->Count--;
        if (itemEntry->Count <= 0)
            PlayerController->WorldInventory->Remove(itemEntry->ItemGuid);
        else
        {
            (*item)->ItemEntry.Count = itemEntry->Count;
            PlayerController->WorldInventory->UpdateEntry(*itemEntry);
            (*item)->ItemEntry.bIsDirty = true;
        }

        /*if (NewTrap && NewTrap->TeamIndex != ((AFortPlayerStateAthena*)PlayerController->PlayerState)->TeamIndex)
        {
                NewTrap->TeamIndex = ((AFortPlayerStateAthena*)PlayerController->PlayerState)->TeamIndex;
                NewTrap->Team = NewTrap->TeamIndex;
        }*/
    }

    if (VersionInfo.FortniteVersion < 18)
    {
        callOG(DecoTool, Stack.GetCurrentNativeFunction(), ServerSpawnDeco, Location, Rotation, AttachedActor, InBuildingAttachmentType);

        /*static auto TrapClass = FindClass("BuildingTrap");
        auto trapPtr = AttachedActor->AttachedBuildingActors.Search([&](ABuildingSMActor*& actor) {
                return actor->IsA(TrapClass) && actor->Team != ((AFortPlayerStateAthena*)PlayerController->PlayerState)->TeamIndex;
                });

        auto trap = trapPtr ? *trapPtr : nullptr;
        *if (trap) {
                trap->Team = ((AFortPlayerStateAthena*)PlayerController->PlayerState)->TeamIndex;

                if (trap->HasTeamIndex())
                        trap->TeamIndex = trap->Team;
        }*/
    }
}

void AFortDecoTool_ContextTrap::ServerSpawnDeco_Implementation(UObject* Context, FFrame& Stack)
{
    auto& Location = *(FVector*)Stack.Locals;
    auto& Rotation = *(FRotator*)(__int64(Stack.Locals) + FVector::Size());
    auto& AttachedActor = *(ABuildingSMActor**)(__int64(Stack.Locals) + FVector::Size() + FRotator::Size());
    auto& InBuildingAttachmentType = *(uint8_t*)(__int64(Stack.Locals) + FVector::Size() + FRotator::Size() + 8);
    auto DecoTool = (AFortDecoTool_ContextTrap*)Context;

    auto Pawn = (AFortPlayerPawnAthena*)DecoTool->Owner;
    if (!Pawn)
        return;
    auto PlayerController = (AFortPlayerControllerAthena*)Pawn->Controller;
    if (!PlayerController)
        return;

    if (VersionInfo.FortniteVersion >= 18) // idk when they stripped it, guessing s18
    {
        auto ItemDefinition = (UFortDecoItemDefinition*)DecoTool->ItemDefinition;

        if (auto ContextTrapTool = DecoTool->Cast<AFortDecoTool_ContextTrap>())
        {
            switch ((int)InBuildingAttachmentType)
            {
            case 0:
            case 6:
                ItemDefinition = (UFortDecoItemDefinition*)ContextTrapTool->ContextTrapItemDefinition->FloorTrap;
                break;
            case 7:
            case 2:
                ItemDefinition = (UFortDecoItemDefinition*)ContextTrapTool->ContextTrapItemDefinition->CeilingTrap;
                break;
            case 1:
                ItemDefinition = (UFortDecoItemDefinition*)ContextTrapTool->ContextTrapItemDefinition->WallTrap;
                break;
            case 8:
                ItemDefinition = (UFortDecoItemDefinition*)ContextTrapTool->ContextTrapItemDefinition->StairTrap;
                break;
            }
        }

        if (!ItemDefinition)
            return;

        auto ShouldAllowServerSpawnDeco = (bool (*)(AFortDecoTool*, FVector&, FRotator&, ABuildingSMActor*, uint8_t))DecoTool->Vft[ShouldAllowServerSpawnDecoVft];

        if (ShouldAllowServerSpawnDecoVft && !ShouldAllowServerSpawnDeco(DecoTool, Location, Rotation, AttachedActor, InBuildingAttachmentType))
            return;

        ABuildingSMActor* NewTrap = nullptr;
        if (VersionInfo.FortniteVersion >= 27)
        {
            auto SpawnDeco = (ABuildingSMActor * (*)(AFortDecoTool*, TSubclassOf<ABuildingSMActor>&, FVector&, FRotator&, ABuildingSMActor*, uint8_t, int)) DecoTool->Vft[SpawnDecoVft];

            TSubclassOf<ABuildingSMActor> SubclassOf;
            SubclassOf.ClassPtr = ItemDefinition->BlueprintClass.Get();
            NewTrap = SpawnDecoVft ? SpawnDeco(DecoTool, SubclassOf, Location, Rotation, AttachedActor, InBuildingAttachmentType, 0) : nullptr;
        }
        else
        {
            auto SpawnDeco = (ABuildingSMActor * (*)(AFortDecoTool*, UClass*, FVector&, FRotator&, ABuildingSMActor*, uint8_t, int)) DecoTool->Vft[SpawnDecoVft];

            NewTrap = SpawnDecoVft ? SpawnDeco(DecoTool, ItemDefinition->BlueprintClass.Get(), Location, Rotation, AttachedActor, InBuildingAttachmentType, 0) : nullptr;
        }

        auto item = PlayerController->WorldInventory->Inventory.ItemInstances.Search([&](UFortWorldItem* Item) { return Item->ItemEntry.ItemDefinition == DecoTool->ItemDefinition; });
        auto itemEntry = PlayerController->WorldInventory->Inventory.ReplicatedEntries.Search([&](FFortItemEntry& entry) { return entry.ItemDefinition == DecoTool->ItemDefinition; }, FFortItemEntry::Size());
        if (!itemEntry)
            return;

        itemEntry->Count--;
        if (itemEntry->Count <= 0)
            PlayerController->WorldInventory->Remove(itemEntry->ItemGuid);
        else
        {
            (*item)->ItemEntry.Count = itemEntry->Count;
            PlayerController->WorldInventory->UpdateEntry(*itemEntry);
            (*item)->ItemEntry.bIsDirty = true;
        }

        /*if (NewTrap && NewTrap->TeamIndex != ((AFortPlayerStateAthena*)PlayerController->PlayerState)->TeamIndex)
        {
                NewTrap->TeamIndex = ((AFortPlayerStateAthena*)PlayerController->PlayerState)->TeamIndex;
                NewTrap->Team = NewTrap->TeamIndex;
        }*/
    }

    if (VersionInfo.FortniteVersion < 18)
    {
        ServerSpawnDeco_ImplementationOG(Context, Stack);

        /*static auto TrapClass = FindClass("BuildingTrap");
        auto trapPtr = AttachedActor->AttachedBuildingActors.Search([&](ABuildingSMActor*& actor) {
                return actor->IsA(TrapClass) && actor->Team != ((AFortPlayerStateAthena*)PlayerController->PlayerState)->TeamIndex;
                });

        auto trap = trapPtr ? *trapPtr : nullptr;
        if (trap) {
                trap->Team = ((AFortPlayerStateAthena*)PlayerController->PlayerState)->TeamIndex;

                if (trap->HasTeamIndex())
                        trap->TeamIndex = trap->Team;
        }*/
    }
}

uint8 GetBuildingTypeFromBuildingAttachmentType(uint8 BuildingAttachmentType)
{
    if (uint8(BuildingAttachmentType) <= 7)
    {
        LONG Val = 0xC5;
        if (BitTest(&Val, uint8(BuildingAttachmentType)))
            return 1;
    }
    if (BuildingAttachmentType == 1)
        return 0;
    return 12;
}

void PayForBuild(AFortPlayerControllerAthena* PlayerController, FBuildingClassData& BuildingClassData, const UFortItemDefinition* Resource);
extern uint64_t CanAffordToPlaceBuildableClass_;
extern uint64_t CantBuild_;
void AFortDecoTool::ServerCreateBuildingAndSpawnDeco(UObject* Context, FFrame& Stack)
{
    FVector BuildingLocation;
    FRotator BuildingRotation;
    FVector Location;
    FRotator Rotation;
    uint8_t InBuildingAttachmentType;
    bool bSpawnDecoOnExtraPiece;
    FVector BuildingExtraPieceLocation;
    Stack.StepCompiledIn(&BuildingLocation);
    Stack.StepCompiledIn(&BuildingRotation);
    Stack.StepCompiledIn(&Location);
    Stack.StepCompiledIn(&Rotation);
    Stack.StepCompiledIn(&InBuildingAttachmentType);
    Stack.StepCompiledIn(&bSpawnDecoOnExtraPiece);
    Stack.StepCompiledIn(&BuildingExtraPieceLocation);
    Stack.IncrementCode();
    auto Tool = (AFortDecoTool*)Context;

    auto Pawn = (AFortPlayerPawnAthena*)Tool->Owner;
    if (!Pawn)
        return;

    auto PlayerController = (AFortPlayerControllerAthena*)Pawn->Controller;
    if (!PlayerController)
        return;

    auto ItemDefinition = (UFortDecoItemDefinition*)Tool->ItemDefinition;

    if (auto ContextTrapTool = Tool->Cast<AFortDecoTool_ContextTrap>())
    {
        switch ((int)InBuildingAttachmentType)
        {
        case 0:
        case 6:
            ItemDefinition = (UFortDecoItemDefinition*)ContextTrapTool->ContextTrapItemDefinition->FloorTrap;
            break;
        case 7:
        case 2:
            ItemDefinition = (UFortDecoItemDefinition*)ContextTrapTool->ContextTrapItemDefinition->CeilingTrap;
            break;
        case 1:
            ItemDefinition = (UFortDecoItemDefinition*)ContextTrapTool->ContextTrapItemDefinition->WallTrap;
            break;
        case 8:
            ItemDefinition = (UFortDecoItemDefinition*)ContextTrapTool->ContextTrapItemDefinition->StairTrap;
            break;
        }
    }

    TArray<const UObject*> AutoCreateAttachmentBuildingShapes;
    for (auto& AutoCreateAttachmentBuildingShape : ItemDefinition->AutoCreateAttachmentBuildingShapes)
    {
        AutoCreateAttachmentBuildingShapes.Add(AutoCreateAttachmentBuildingShape);
    }

    auto GameState = (AFortGameStateAthena*)UWorld::GetWorld()->GameState;
    auto bIgnoreCanAffordCheck = UFortKismetLibrary::DoesItemDefinitionHaveGameplayTag(ItemDefinition, FGameplayTag(FName(L"Trap.ExtraPiece.Cost.Ignore")));
    TSubclassOf<AActor> BuildingClass{};
    EFortResourceType ResourceType = PlayerController->CurrentResourceType;

    if (ItemDefinition->HasAutoCreateAttachmentBuildingResourceType() && ItemDefinition->AutoCreateAttachmentBuildingResourceType != EFortResourceType(EFortResourceType__Enum::GetNone()))
        ResourceType = ItemDefinition->AutoCreateAttachmentBuildingResourceType;
    auto BuildingType = GetBuildingTypeFromBuildingAttachmentType(InBuildingAttachmentType);

    for (auto Shape : AutoCreateAttachmentBuildingShapes)
    {
        for (auto& Class : GameState->AllPlayerBuildableClasses)
        {
            auto Default = (ABuildingSMActor*)Class->GetDefaultObj();

            UObject* EditModePatternData = nullptr;

            if (Default->HasEditModePatternData())
                EditModePatternData = Default->EditModePatternData;
            else
            {
                auto ClassData = Default->GetClassData();

                EditModePatternData = ClassData->EditModePatternData;
            }

            if (Default->ResourceType == ResourceType && Default->BuildingType == BuildingType && EditModePatternData == Shape)
            {
                BuildingClass = Class;
                goto _out;
            }
        }
    }

    return;
_out:

    FBuildingClassData BuildingClassData;
    BuildingClassData.BuildingClass = BuildingClass;
    BuildingClassData.PreviousBuildingLevel = -1;

    static auto UpgradeLevelOffset = FBuildingClassData::StaticStruct()->GetOffset("UpgradeLevel");
    if (VersionInfo.EngineVersion >= 5.3)
        *(uint8*)(__int64(&BuildingClassData) + UpgradeLevelOffset) = 0;
    else
        *(uint32*)(__int64(&BuildingClassData) + UpgradeLevelOffset) = 0;

    UFortWorldItem* Item = nullptr;
    if (!FConfiguration::bInfiniteMats)
    {
        auto CanAffordToPlaceBuildableClass = (bool (*)(AFortPlayerControllerAthena*, FBuildingClassData))CanAffordToPlaceBuildableClass_;

        if (CanAffordToPlaceBuildableClass)
        {
            if (!CanAffordToPlaceBuildableClass(PlayerController, BuildingClassData))
                return;
        }
        else if (!PlayerController->bBuildFree)
        {
            auto Resource = UFortKismetLibrary::K2_GetResourceItemDefinition(((ABuildingSMActor*)BuildingClass->GetDefaultObj())->ResourceType);

            auto ItemP = PlayerController->WorldInventory->Inventory.ItemInstances.Search([&](UFortWorldItem* entry) { return entry->ItemEntry.ItemDefinition == Resource; });

            if (!ItemP)
                return;

            Item = *ItemP;

            if (Item->ItemEntry.Count < 10)
                return;
        }
    }

    struct _Pad_0xC
    {
        uint8_t Padding[0xC];
    };
    struct _Pad_0x18
    {
        uint8_t Padding[0x18];
    };

    TArray<ABuildingSMActor*> RemoveBuildings;
    if (VersionInfo.FortniteVersion >= 27)
    {
        char _Unk_OutVar1;
        auto CantBuild = (__int64 (*)(UWorld*, TSubclassOf<AActor>&, _Pad_0x18, _Pad_0x18, bool, TArray<ABuildingSMActor*>*, char*))CantBuild_;

        if (CantBuild(UWorld::GetWorld(), BuildingClass, *(_Pad_0x18*)&BuildingLocation, *(_Pad_0x18*)&BuildingRotation, false, &RemoveBuildings, &_Unk_OutVar1))
            return;
    }
    else
    {
        char _Unk_OutVar1;
        auto CantBuild = (__int64 (*)(UWorld*, const UClass*, _Pad_0xC, _Pad_0xC, bool, TArray<ABuildingSMActor*>*, char*))CantBuild_;
        auto CantBuildNew = (__int64 (*)(UWorld*, const UClass*, _Pad_0x18, _Pad_0x18, bool, TArray<ABuildingSMActor*>*, char*))CantBuild_;

        if (VersionInfo.FortniteVersion >= 20.00 ? CantBuildNew(UWorld::GetWorld(), BuildingClass, *(_Pad_0x18*)&BuildingLocation, *(_Pad_0x18*)&BuildingRotation, false, &RemoveBuildings, &_Unk_OutVar1)
                                                 : CantBuild(UWorld::GetWorld(), BuildingClass, *(_Pad_0xC*)&BuildingLocation, *(_Pad_0xC*)&BuildingRotation, false, &RemoveBuildings, &_Unk_OutVar1))
            return;
    }

    for (auto& RemoveBuilding : RemoveBuildings)
        RemoveBuilding->K2_DestroyActor();
    RemoveBuildings.Free();

    static auto K2_SpawnBuildingActor = ABuildingSMActor::GetDefaultObj()->GetFunction("K2_SpawnBuildingActor");

    ABuildingSMActor* Building = nullptr;
    /*if (K2_SpawnBuildingActor)
    {
        FTransform SpawnTransform(BuildLoc, BuildRot);
        Building = ABuildingSMActor::K2_SpawnBuildingActor(PlayerController, BuildingClass, SpawnTransform, PlayerController, nullptr, false, false);
    }
    else*/
    Building = UWorld::SpawnActorUnfinished<ABuildingSMActor>(BuildingClass, BuildingLocation, BuildingRotation, PlayerController);

    Building->InitializeKismetSpawnedBuildingActor(Building, PlayerController, true, nullptr, false);
    UWorld::FinishSpawnActor(Building, BuildingLocation, BuildingRotation);

    if (!Building)
        return;

    Building->bPlayerPlaced = true;

    if (((AFortPlayerStateAthena*)PlayerController->PlayerState)->HasTeamIndex())
        Building->Team = ((AFortPlayerStateAthena*)PlayerController->PlayerState)->TeamIndex;

    if (Building->HasTeamIndex())
        Building->TeamIndex = Building->Team;

    // UWorld::FinishSpawnActor(Building, BuildLoc, BuildRot);

    if (!PlayerController->bBuildFree && !FConfiguration::bInfiniteMats)
    {
        PayForBuild(PlayerController, BuildingClassData, UFortKismetLibrary::K2_GetResourceItemDefinition(((ABuildingSMActor*)BuildingClass->GetDefaultObj())->ResourceType));
    }

    /*Building->Team = ((AFortPlayerStateAthena*)PlayerController->PlayerState)->TeamIndex;
    if (Building->HasTeamIndex())
            Building->TeamIndex = Building->Team;*/
    Tool->ServerSpawnDeco(Location, Rotation, Building, InBuildingAttachmentType);
}

void ABuildingSMActor::PostLoadHook()
{
    if (!GetDefaultObj()->HasBuildingResourceAmountOverride())
    {
        GetSparseClassData_ = Memcury::Scanner::FindPattern("48 83 EC ? 48 8B 81 ? ? ? ? 45 33 C0 4C 8B C9").Get();

        if (!GetSparseClassData_)
            GetSparseClassData_ = Memcury::Scanner::FindPattern("48 83 EC ? 48 8B 81 ? ? ? ? 48 85 C0 74 ? 48 83 C4 ? C3").Get();

        if (!GetSparseClassData_)
            GetSparseClassData_ = Memcury::Scanner::FindPattern("48 83 EC ? 48 8B 81 ? ? ? ? 45 33 C0 48 85 C0 75").Get();
    }
    if (VersionInfo.FortniteVersion >= 18)
    {
        SpawnDecoVft = FindSpawnDecoVft();
        ShouldAllowServerSpawnDecoVft = FindShouldAllowServerSpawnDecoVft();
    }

    auto OnDamageServerAddr = FindFunctionCall(L"OnDamageServer", VersionInfo.EngineVersion == 4.16                                        ? std::vector<uint8_t>{ 0x4C, 0x89, 0x4C }
                                                                  : VersionInfo.EngineVersion == 4.19 || VersionInfo.EngineVersion >= 4.27 ? std::vector<uint8_t>{ 0x48, 0x8B, 0xC4 }
                                                                                                                                           : std::vector<uint8_t>{ 0x40, 0x55 });

    Hooking::Hook(OnDamageServerAddr, OnDamageServer, OnDamageServerOG);

    if (FConfiguration::bWarmupWeakSpots && VersionInfo.EngineVersion >= 5.1 && VersionInfo.EngineVersion < 5.2)
    {
        SpawnWeakSpot = (void (*)(AActor*, const IInterface*))Memcury::Scanner::FindPattern("48 85 D2 0F 84 ? ? ? ? 48 8B C4 48 89 58 18 48 89 70 20 55 57 41 54 41 56 41 57 48 8D A8 78 FE FF FF").Get();
        Bots::Log(SpawnWeakSpot ? "[WeakSpot] found the game's weak spots\n" : "[WeakSpot] the game's weak spots were NOT FOUND in this build\n");
    }

    if (VersionInfo.FortniteVersion >= 18)
        Hooking::ExecHook(AFortDecoTool::GetDefaultObj()->GetFunction("ServerSpawnDeco"), AFortDecoTool::ServerSpawnDeco_, AFortDecoTool::ServerSpawnDeco_OG);
    Hooking::ExecHook(AFortDecoTool::GetDefaultObj()->GetFunction("ServerCreateBuildingAndSpawnDeco"), AFortDecoTool::ServerCreateBuildingAndSpawnDeco, AFortDecoTool::ServerCreateBuildingAndSpawnDecoOG);
    if (AFortDecoTool_ContextTrap::StaticClass())
    {
        auto Func = AFortDecoTool_ContextTrap::GetDefaultObj()->GetFunction("ServerSpawnDeco");

        if (!Func)
            Func = AFortDecoTool_ContextTrap::GetDefaultObj()->GetFunction("ServerSpawnDeco_Implementation");

        if (VersionInfo.FortniteVersion >= 18)
            Hooking::ExecHook(Func, AFortDecoTool_ContextTrap::ServerSpawnDeco_Implementation, AFortDecoTool_ContextTrap::ServerSpawnDeco_ImplementationOG);

        auto Func2 = AFortDecoTool_ContextTrap::GetDefaultObj()->GetFunction("ServerCreateBuildingAndSpawnDeco_Implementation");

        if (!Func2)
            Func2 = AFortDecoTool_ContextTrap::GetDefaultObj()->GetFunction("ServerCreateBuildingAndSpawnDeco");

        Hooking::ExecHook(Func2, AFortDecoTool::ServerCreateBuildingAndSpawnDeco, AFortDecoTool::ServerCreateBuildingAndSpawnDecoOG);
    }
}
