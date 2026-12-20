#include "pch.h"
#include "../Public/FortLootPackage.h"
#include "../../Asterx/Public/Bots.h"
#include "../../Asterx/Public/Configuration.h"
#include "../../Asterx/Public/Items.h"
#include "../Public/BuildingContainer.h"
#include "../Public/FortGameMode.h"
#include "../Public/FortKismetLibrary.h"
#include <algorithm>
#include <unordered_map>


struct FFortLootLevelData
{
public:
    USCRIPTSTRUCT_COMMON_MEMBERS(FFortLootLevelData);

    DEFINE_STRUCT_PROP(Category, FName);
    DEFINE_STRUCT_PROP(category, FName);
    DEFINE_STRUCT_PROP(LootLevel, int32);
    DEFINE_STRUCT_PROP(MinItemLevel, int32);
    DEFINE_STRUCT_PROP(MaxItemLevel, int32);
};

int GetLevel(const FDataTableCategoryHandle& CategoryHandle)
{
    auto GameMode = (AFortGameMode*)UWorld::GetWorld()->AuthorityGameMode;
    auto GameState = (AFortGameStateAthena*)GameMode->GameState;

    if (!CategoryHandle.DataTable)
        return 0;

    if (!CategoryHandle.ColumnName)
        return 0;

    if (!CategoryHandle.RowContents.ComparisonIndex)
        return 0;

    int Level = 0;
    FFortLootLevelData* LootLevelData = nullptr;

    for (auto& LootLevelDataPair : (TMap<FName, FFortLootLevelData*>)CategoryHandle.DataTable->RowMap)
    {
        if (!LootLevelDataPair.Value())
            continue;

        if ((FFortLootLevelData::HasCategory() ? LootLevelDataPair.Value()->Category : LootLevelDataPair.Value()->category) != CategoryHandle.RowContents ||
            LootLevelDataPair.Value()->LootLevel > GameState->WorldLevel || LootLevelDataPair.Value()->LootLevel <= Level)
            continue;

        Level = LootLevelDataPair.Value()->LootLevel;
        LootLevelData = LootLevelDataPair.Value();
    }

    if (LootLevelData)
    {
        auto subbed = LootLevelData->MaxItemLevel - LootLevelData->MinItemLevel;

        if (subbed <= -1)
            subbed = 0;
        else
        {
            auto calc = (int)(((float)rand() / 32767) * (float)(subbed + 1));
            if (calc <= subbed)
                subbed = calc;
        }

        return subbed + LootLevelData->MinItemLevel;
    }

    return 0;
}

struct FWeaponPickupAmmoCountData
{
public:
    USCRIPTSTRUCT_COMMON_MEMBERS(FWeaponPickupAmmoCountData);

    DEFINE_STRUCT_PROP(AmmoItemDefinitionTag, FGameplayTag);
    DEFINE_STRUCT_PROP(SpawnCount, FScalableFloat);
};

struct FHelperGameplayTagToAmmoCountMultiplier
{
public:
    USCRIPTSTRUCT_COMMON_MEMBERS(FHelperGameplayTagToAmmoCountMultiplier);

    DEFINE_STRUCT_PROP(Tag, FGameplayTag);
    DEFINE_STRUCT_PROP(CountMultiplier, FScalableFloat);
};

class UFortWeaponPickupSpawnAmmoData : public UObject
{
public:
    UCLASS_COMMON_MEMBERS(UFortWeaponPickupSpawnAmmoData);

    DEFINE_PROP(WeaponPickupAmmoCountArray, TArray<FWeaponPickupAmmoCountData>);
    DEFINE_PROP(DefaultWeaponAmmoMultiplier, FScalableFloat);
    DEFINE_PROP(WeaponPickupAmmoMultiplierOverrideArray, TArray<FHelperGameplayTagToAmmoCountMultiplier>);
    DEFINE_PROP(SourceToAmmoMultiplierOverrideArray, TArray<FHelperGameplayTagToAmmoCountMultiplier>);
};

static bool RollPercent(float Chance)
{
    return Chance > 0.f && (float)rand() / 32767.f * 100.f < Chance;
}

static UFortItemDefinition* LoadLoot(const wchar_t* Path)
{
    auto Found = (UFortItemDefinition*)FindObject<UFortItemDefinition>(Path);
    Bots::Log("[Loot] %ls: %s\n", wcsrchr(Path, L'.') + 1, Found ? "in the loot" : "NOT FOUND, left out");
    return Found;
}

static UFortItemDefinition* SwapWeapon(UFortItemDefinition* Rolled)
{
    if (VersionInfo.FortniteVersion < 24 || VersionInfo.FortniteVersion >= 25 || Rolled->Rarity > 4 || !Rolled->IsA<UFortWeaponRangedItemDefinition>())
        return Rolled;

    static UFortItemDefinition* Thunder[5] = {
        LoadLoot(L"/MusterCoreWeapons/Items/Weapons/MusterPumpShotgun/WID_Shotgun_MusterPump_Athena_C.WID_Shotgun_MusterPump_Athena_C"),
        LoadLoot(L"/MusterCoreWeapons/Items/Weapons/MusterPumpShotgun/WID_Shotgun_MusterPump_Athena_UC.WID_Shotgun_MusterPump_Athena_UC"),
        LoadLoot(L"/MusterCoreWeapons/Items/Weapons/MusterPumpShotgun/WID_Shotgun_MusterPump_Athena_R.WID_Shotgun_MusterPump_Athena_R"),
        LoadLoot(L"/MusterCoreWeapons/Items/Weapons/MusterPumpShotgun/WID_Shotgun_MusterPump_Athena_VR.WID_Shotgun_MusterPump_Athena_VR"),
        LoadLoot(L"/MusterCoreWeapons/Items/Weapons/MusterPumpShotgun/WID_Shotgun_MusterPump_Athena_SR.WID_Shotgun_MusterPump_Athena_SR"),
    };
    static UFortItemDefinition* Blades[3] = {
        LoadLoot(L"/KatanaGameplay/Items/Katana/WID_Melee_Katana_R.WID_Melee_Katana_R"),
        LoadLoot(L"/KatanaGameplay/Items/Katana/WID_Melee_Katana.WID_Melee_Katana"),
        LoadLoot(L"/KatanaGameplay/Items/Katana/WID_Melee_Katana_SR.WID_Melee_Katana_SR"),
    };

    static std::unordered_map<const void*, int> Kinds; // 0 = not a gun, 1 = gun, 2 = shotgun
    auto Kind = Kinds.find(Rolled);
    if (Kind == Kinds.end())
    {
        std::string Name = Rolled->Name.ToString().c_str();
        int Value = Name.find("Shotgun") != std::string::npos ? 2 : 0;
        for (auto Word : { "Assault", "SMG", "Sniper", "DMR", "Pistol", "Revolver", "Bow" })
            if (!Value && Name.find(Word) != std::string::npos)
                Value = 1;
        Kind = Kinds.emplace(Rolled, Value).first;
    }
    if (!Kind->second)
        return Rolled;

    if (RollPercent(FConfiguration::LootKatanaChance))
    {
        int Roll = rand() % 100;
        if (auto Blade = Blades[Roll < 20 ? 0 : Roll < 90 ? 1 : 2])
            return Blade;
    }
    if (Kind->second == 2 && RollPercent(FConfiguration::LootThunderShotgunChance) && Thunder[Rolled->Rarity])
        return Thunder[Rolled->Rarity];
    return Rolled;
}

void UFortLootPackage::SetupLDSForPackage(TArray<FFortItemEntry*>& LootDrops, SDK::FName Package, int i, FName TierGroup, int WorldLevel, ABuildingContainer* Container)
{
    TArray<FFortLootPackageData*> LPGroups{};

    for (auto const& Val : LootPackageMap[Package.ComparisonIndex])
    {
        if (!Val)
            continue;

        if (i != -1 && Val->LootPackageCategory != i)
            continue;

        if (WorldLevel >= 0)
        {
            if (Val->MaxWorldLevel >= 0 && WorldLevel > Val->MaxWorldLevel)
                continue;

            if (Val->MinWorldLevel >= 0 && WorldLevel < Val->MinWorldLevel)
                continue;
        }

        LPGroups.Add(Val);
    }

    if (LPGroups.Num() == 0)
        return;

    std::vector<float> Weights;
    float TotalWeight = 0.f;
    for (auto& Val : LPGroups)
    {
        float Weight = Val->Weight;
        if (Weight > 0.f && FConfiguration::LootRarityBoost != 1.f)
            if (auto Definition = Val->ItemDefinition.Get())
                Weight *= Definition->Rarity <= 4 ? powf(FConfiguration::LootRarityBoost, (float)Definition->Rarity) : 1.f;
        Weights.push_back(Weight);
        TotalWeight += Weight;
    }

    FFortLootPackageData* LootPackage = nullptr;
    float Roll = ((float)rand() / 32767.f) * TotalWeight;
    for (int Index = 0; Index < LPGroups.Num(); Index++)
    {
        if (Weights[Index] <= 0.f)
            continue;
        if (Roll <= Weights[Index])
        {
            LootPackage = LPGroups[Index];
            break;
        }
        Roll -= Weights[Index];
    }
    if (!LootPackage)
        return;

    if (LootPackage->LootPackageCall.Num() > 1)
    {
        for (int i = 0; i < LootPackage->Count; i++)
            SetupLDSForPackage(LootDrops, UKismetStringLibrary::Conv_StringToName(LootPackage->LootPackageCall), 0, TierGroup, WorldLevel);

        return;
    }

    auto ItemDefinition = (UFortItemDefinition*)LootPackage->ItemDefinition.Get();

    if (!ItemDefinition)
        return;

    if (FConfiguration::bReplaceWitchBroom && ItemDefinition->Name.ToString().find("WitchBroom") != std::string::npos)
    {
        static auto OdmGear = []()
        {
            auto Gear = FindObject<UFortItemDefinition>(L"/DryBox/Items/NyxGlass/AGID_NyxGlass.AGID_NyxGlass");
            if (!Gear)
                Gear = (UFortItemDefinition*)TUObjectArray::FindObject<UFortItemDefinition>("AGID_NyxGlass");
            printf("[Loot] witch broom -> %s\n", Gear ? "ODM gear (AGID_NyxGlass)" : "removed (ODM gear not found on this build)");
            return Gear;
        }();

        if (!OdmGear)
            return;
        ItemDefinition = (UFortItemDefinition*)OdmGear;
    }
    ItemDefinition = SwapWeapon(ItemDefinition);

    FFortItemEntry* AmmoEntry = nullptr;

    if (VersionInfo.FortniteVersion >= 11 && VersionInfo.FortniteVersion != 19.40)
    {
        if (auto WorldItemDefinition = ItemDefinition->Cast<UFortWorldItemDefinition>())
        {
            auto AmmoDef = WorldItemDefinition->GetAmmoWorldItemDefinition_BP();

            if (auto AmmoDefinition = AmmoDef->Cast<UFortAmmoItemDefinition>())
            {
                auto SpawnAmmoData = FindObject<UFortWeaponPickupSpawnAmmoData>(L"/Game/Athena/Balance/Pickups/FortWeaponPickupSpawnAmmoData.FortWeaponPickupSpawnAmmoData");

                FGameplayTagContainer AmmoTags{};

                auto Interface = (IGameplayTagAssetInterface*)AmmoDefinition->GetInterface(IGameplayTagAssetInterface::StaticClass());
                if (Interface)
                {
                    auto GetOwnedGameplayTags = (void (*)(IGameplayTagAssetInterface*, FGameplayTagContainer*))Interface->Vft[0x2];
                    GetOwnedGameplayTags(Interface, &AmmoTags);
                    // Interface->GetOwnedGameplayTags(&TargetTags);
                }

                float AmmoCount = 0.f;
                for (int i = 0; i < SpawnAmmoData->WeaponPickupAmmoCountArray.Num(); i++)
                {
                    auto& AmmoCountData = SpawnAmmoData->WeaponPickupAmmoCountArray.Get(i, FWeaponPickupAmmoCountData::Size());

                    if (AmmoTags.HasTag(AmmoCountData.AmmoItemDefinitionTag))
                    {
                        AmmoCount = AmmoCountData.SpawnCount.Evaluate((float)WorldLevel);
                        break;
                    }
                }

                auto Multiplier = SpawnAmmoData->DefaultWeaponAmmoMultiplier.Evaluate((float)WorldLevel);

                FGameplayTagContainer WeaponTags{};

                auto Interface2 = (IGameplayTagAssetInterface*)ItemDefinition->GetInterface(IGameplayTagAssetInterface::StaticClass());
                if (Interface2)
                {
                    auto GetOwnedGameplayTags = (void (*)(IGameplayTagAssetInterface*, FGameplayTagContainer*))Interface2->Vft[0x2];
                    GetOwnedGameplayTags(Interface2, &WeaponTags);
                    // Interface->GetOwnedGameplayTags(&TargetTags);
                }

                for (int i = 0; i < SpawnAmmoData->WeaponPickupAmmoMultiplierOverrideArray.Num(); i++)
                {
                    auto& MultiplierData = SpawnAmmoData->WeaponPickupAmmoMultiplierOverrideArray.Get(i, FHelperGameplayTagToAmmoCountMultiplier::Size());

                    if (WeaponTags.HasTag(MultiplierData.Tag))
                    {
                        Multiplier = MultiplierData.CountMultiplier.Evaluate((float)WorldLevel);
                        break;
                    }
                }

                float SourceMultiplier = 1.f;

                if (Container)
                {
                    FGameplayTagContainer SourceTags{};

                    auto Interface3 = (IGameplayTagAssetInterface*)Container->GetInterface(IGameplayTagAssetInterface::StaticClass());
                    if (Interface3)
                    {
                        auto GetOwnedGameplayTags = (void (*)(IGameplayTagAssetInterface*, FGameplayTagContainer*))Interface3->Vft[0x2];
                        GetOwnedGameplayTags(Interface3, &SourceTags);
                        // Interface->GetOwnedGameplayTags(&TargetTags);
                    }

                    for (int i = 0; i < SpawnAmmoData->SourceToAmmoMultiplierOverrideArray.Num(); i++)
                    {
                        auto& MultiplierData = SpawnAmmoData->SourceToAmmoMultiplierOverrideArray.Get(i, FHelperGameplayTagToAmmoCountMultiplier::Size());

                        if (SourceTags.HasTag(MultiplierData.Tag))
                        {
                            SourceMultiplier = MultiplierData.CountMultiplier.Evaluate((float)WorldLevel);
                            break;
                        }
                    }
                    SourceTags.GameplayTags.Free();
                    SourceTags.ParentTags.Free();
                }

                auto FinalCount = AmmoCount * Multiplier * SourceMultiplier;

                if (FinalCount > 0.f)
                    AmmoEntry = AFortInventory::MakeItemEntry(
                        AmmoDefinition, (int)FinalCount,
                        AmmoDefinition->IsA(UFortWorldItemDefinition::StaticClass())
                            ? (AmmoDefinition->HasLootLevelData() ? std::clamp(GetLevel(AmmoDefinition->LootLevelData), AmmoDefinition->MinLevel, AmmoDefinition->MaxLevel > 0 ? AmmoDefinition->MaxLevel : 99999) : 0)
                            : 0);

                AmmoTags.GameplayTags.Free();
                AmmoTags.ParentTags.Free();
                WeaponTags.GameplayTags.Free();
                WeaponTags.ParentTags.Free();
            }
        }
    }

    bool found = false;
    bool foundAmmo = false;
    for (int32 DropIndex = 0, DropCount = LootDrops.Num(); DropIndex < DropCount; DropIndex++)
    {
        auto LootDrop = LootDrops[DropIndex];
        if (/*(!AmmoDef || AmmoDef->DropCount) && */ LootDrop->ItemDefinition == ItemDefinition && LootDrop->Count < ItemDefinition->GetMaxStackSize())
        {
            LootDrop->Count += LootPackage->Count;

            if (LootDrop->Count > ItemDefinition->GetMaxStackSize())
            {
                auto OGCount = LootDrop->Count;
                LootDrop->Count = ItemDefinition->GetMaxStackSize();

                // if (Inventory::GetQuickbar(LootDrop.ItemDefinition) == EFortQuickBars::Secondary)
                LootDrops.Add(AFortInventory::MakeItemEntry(
                    ItemDefinition, OGCount - (int32)ItemDefinition->GetMaxStackSize(),
                    ItemDefinition->IsA(UFortWorldItemDefinition::StaticClass())
                        ? (ItemDefinition->HasLootLevelData() ? std::clamp(GetLevel(ItemDefinition->LootLevelData), ItemDefinition->MinLevel, ItemDefinition->MaxLevel > 0 ? ItemDefinition->MaxLevel : 99999) : 0)
                        : 0));
            }

            // if (Inventory::GetQuickbar(LootDrop.ItemDefinition) == EFortQuickBars::Secondary)
            found = true;
            break;
        }

        if (AmmoEntry && AmmoEntry->ItemDefinition && LootDrop->ItemDefinition == AmmoEntry->ItemDefinition)
        {
            LootDrop->Count += AmmoEntry->Count;

            if (LootDrop->Count > AmmoEntry->ItemDefinition->GetMaxStackSize())
            {
                auto OGCount = LootDrop->Count;
                LootDrop->Count = AmmoEntry->ItemDefinition->GetMaxStackSize();

                // if (!AFortInventory::IsPrimaryQuickbar(LootDrop->ItemDefinition))
                LootDrops.Add(AFortInventory::MakeItemEntry(AmmoEntry->ItemDefinition, OGCount - AmmoEntry->ItemDefinition->GetMaxStackSize(),
                                                            AmmoEntry->ItemDefinition->IsA(UFortWorldItemDefinition::StaticClass())
                                                                ? (AmmoEntry->ItemDefinition->HasLootLevelData() ? std::clamp(GetLevel(AmmoEntry->ItemDefinition->LootLevelData), AmmoEntry->ItemDefinition->MinLevel,
                                                                                                                              AmmoEntry->ItemDefinition->MaxLevel > 0 ? AmmoEntry->ItemDefinition->MaxLevel : 99999)
                                                                                                                 : 0)
                                                                : 0));
            }

            // if (Inventory::GetQuickbar(LootDrop.ItemDefinition) == EFortQuickBars::Secondary)
            free(AmmoEntry);
            AmmoEntry = nullptr;
            foundAmmo = true;
        }
    }

    if (!found && LootPackage->Count > 0)
        LootDrops.Add(AFortInventory::MakeItemEntry(
            ItemDefinition, LootPackage->Count,
            ItemDefinition->IsA(UFortWorldItemDefinition::StaticClass())
                ? (ItemDefinition->HasLootLevelData() ? std::clamp(GetLevel(ItemDefinition->LootLevelData), ItemDefinition->MinLevel, ItemDefinition->MaxLevel > 0 ? ItemDefinition->MaxLevel : 99999) : 0)
                : 0));

    if (!foundAmmo && AmmoEntry && LootPackage->Count > 0)
        LootDrops.Add(AmmoEntry);
    LPGroups.Free();
}

void UFortLootPackage::ChooseLootForContainer(TArray<FFortItemEntry*>& LootDrops, FName TierGroup, int LootTier, int WorldLevel, ABuildingContainer* Container)
{
    TArray<FFortLootTierData*> TierDataGroups{};

    for (auto const& Val : TierDataMap[TierGroup.ComparisonIndex])
        if (LootTier == -1 ? true : LootTier == Val->LootTier)
            TierDataGroups.Add(Val);

    auto LootTierData = PickWeighted(TierDataGroups, [](float Total) { return ((float)rand() / 32767.f) * Total; });

    if (!LootTierData)
        return;

    // printf("Picked LootTierData %s\n", LootTierData->LootPackage.ToString().c_str());

    if (LootTierData->NumLootPackageDrops <= 0)
        return;

    // printf("Selecting %f loot drops from <unk>\n", LootTierData->NumLootPackageDrops);
    if (VersionInfo.FortniteVersion == 19.40)
    {
        auto& MinArr = LootTierData->LootPackageCategoryMinArray;

        if (MinArr.Num() > 1 && MinArr[1] == 0 && LootTierData->LootPackage.ToString().starts_with("WorldPKG.AthenaLoot.Weapon."))
        {
            MinArr[1] = 1;
            LootTierData->NumLootPackageDrops++;
        }
    }

    int DropCount;
    if (LootTierData->NumLootPackageDrops < 1.f)
        DropCount = 1;
    else
    {
        DropCount = (int)((LootTierData->NumLootPackageDrops * 2.f) - .5f) >> 1;

        float RemainderSomething = LootTierData->NumLootPackageDrops - (float)DropCount;

        if (RemainderSomething > 0.0000099999997f)
            DropCount += RemainderSomething >= ((float)rand() / 32767.f);
    }

    float AmountOfLootDrops = 0;
    float MinLootDrops = 0;

    std::unordered_map<int, int> NumMap;

    for (int i = 0; i < LootTierData->LootPackageCategoryMinArray.Num(); i++)
    {
        NumMap[i] = LootTierData->LootPackageCategoryMinArray[i];
        AmountOfLootDrops += LootTierData->LootPackageCategoryMinArray[i];
    }

    int SumWeights = 0;
    std::unordered_map<int, int> WeightMap;

    for (int i = 0; i < LootTierData->LootPackageCategoryWeightArray.Num(); i++)
    {
        if (LootTierData->LootPackageCategoryWeightArray[i] > 0 && (LootTierData->LootPackageCategoryMaxArray[i] < 0 || NumMap[i] < LootTierData->LootPackageCategoryMaxArray[i]))
        {
            WeightMap[i] = LootTierData->LootPackageCategoryWeightArray[i];
            SumWeights += LootTierData->LootPackageCategoryWeightArray[i];
        }
    }

    if (AmountOfLootDrops < DropCount)
        while (SumWeights > 0)
        {
            auto RandomValue = (float)rand() / 32767.f;
            auto RandomWeight = (int)std::floor(RandomValue * SumWeights);

            int Category = -1;
            for (auto& [DropCategory, Weight] : WeightMap)
            {
                if (RandomWeight <= Weight && RandomWeight <= LootTierData->NumLootPackageDrops)
                {
                    Category = DropCategory;
                    break;
                }

                RandomWeight -= Weight;
            }

            if (Category != -1)
            {
                AmountOfLootDrops++;
                NumMap[Category]++;

                if (LootTierData->LootPackageCategoryMaxArray[Category] >= 0 && NumMap[Category] >= LootTierData->LootPackageCategoryMaxArray[Category])
                {
                    SumWeights -= LootTierData->LootPackageCategoryWeightArray[Category];
                    WeightMap.erase(Category);
                }

                if (AmountOfLootDrops >= DropCount)
                    break;
            }
        }

    /*if (AmountOfLootDrops < DropCount)
            while (SumWeights > 0)
            {
                    AmountOfLootDrops++;

                    if (AmountOfLootDrops >= DropCount)
                    {
                            //AmountOfLootDrops = AmountOfLootDrops;
                            break;
                    }

                    SumWeights--;
            }

    if (!AmountOfLootDrops)
            return {};*/

    LootDrops.Reserve((int)DropCount);

    int SpawnedItems = 0;
    int CurrentCategory = 0;
    while (SpawnedItems < DropCount && CurrentCategory < NumMap.size())
    {
        for (int j = 0; j < NumMap[CurrentCategory]; j++)
            SetupLDSForPackage(LootDrops, LootTierData->LootPackage, CurrentCategory, TierGroup, WorldLevel);

        SpawnedItems += NumMap[CurrentCategory];
        CurrentCategory++;
    }
    TierDataGroups.Free();
}

static void AddAmmoBoxExtras(TArray<FFortItemEntry*>& LootDrops, ABuildingContainer* Container, const FName& TierGroup)
{
    static std::unordered_map<int32, bool> Known;
    auto Found = Known.find(TierGroup.ComparisonIndex);
    if (Found == Known.end())
    {
        std::string Name = TierGroup.ToString().c_str();
        bool bAmmo = Name.find("Ammo") != std::string::npos || Name.find("ammo") != std::string::npos;
        Found = Known.emplace(TierGroup.ComparisonIndex, bAmmo).first;
    }
    if (!Found->second)
        return;

    static auto Sniper = FindObject<UFortItemDefinition>(L"/Game/Athena/Items/Ammo/AthenaAmmoDataBulletsHeavy.AthenaAmmoDataBulletsHeavy");
    static auto Arrows = FindObject<UFortItemDefinition>(L"/PrimalGameplay/Items/Ammo/AthenaAmmoDataArrows.AthenaAmmoDataArrows");

    auto Roll = [&](const UFortItemDefinition* Ammo, int Chance, int Min, int Max)
    {
        if (!Ammo || rand() % 100 >= Chance)
            return 0;
        int Count = Min + rand() % ((std::max)(Max - Min, 0) + 1);
        for (int32 i = 0; i < LootDrops.Num(); i++)
            if (LootDrops[i]->ItemDefinition == Ammo)
            {
                LootDrops[i]->Count += Count;
                return Count;
            }
        LootDrops.Add(AFortInventory::MakeItemEntry(Ammo, Count, 0));
        return Count;
    };
    int SniperCount = Roll(Sniper, FConfiguration::AmmoBoxSniperChance, FConfiguration::AmmoBoxSniperMin, FConfiguration::AmmoBoxSniperMax);
    int ArrowCount = Roll(Arrows, FConfiguration::AmmoBoxArrowChance, FConfiguration::AmmoBoxArrowMin, FConfiguration::AmmoBoxArrowMax);

    static int Logged = 0;
    if (Logged++ < 12)
        Bots::Log("[Loot] ammo box %s: +%d sniper ammo, +%d arrows (%d kinds in it)%s%s\n", TierGroup.ToString().c_str(), SniperCount, ArrowCount, LootDrops.Num(), Sniper ? "" : ", sniper ammo not found",
                  Arrows ? "" : ", arrows not found");
}

static std::string DescribeContainer(ABuildingContainer* Container)
{
    std::string Name = std::string(Container->Class->Name.ToString().c_str()) + " " + Container->SearchLootTierGroup.ToString().c_str();
    std::transform(Name.begin(), Name.end(), Name.begin(), [](unsigned char c) { return (char)tolower(c); });
    return Name;
}

static void SetGold(TArray<FFortItemEntry*>& LootDrops, ABuildingContainer* Container)
{
    auto Name = DescribeContainer(Container);
    auto Has = [&](const char* Word) { return Name.find(Word) != std::string::npos; };
    int32 Wanted = 0;
    if (Has("cashregister") || Has("wadstash") || Has("safe"))
        Wanted = (int32)FConfiguration::CashRegisterGold;
    else if (!Has("ammo") && (Has("chest") || Has("treasure")))
        Wanted = (int32)FConfiguration::ChestGold;
    auto Gold = Items::Gold();
    if (Wanted <= 0 || !Gold)
        return;

    FFortItemEntry* First = nullptr;
    int32 Before = 0;
    int32 None = 0;
    for (auto& LootDrop : LootDrops)
    {
        if (LootDrop->ItemDefinition != Gold)
            continue;
        Before += LootDrop->Count;
        if (First)
            LootDrop->Count = None;
        else
            First = LootDrop;
    }
    int32 After = (std::max)(Before, Wanted);
    if (First)
        First->Count = After;
    else
        LootDrops.Add(AFortInventory::MakeItemEntry(Gold, After, 0));

    static int Logged = 0;
    if (Logged++ < 20)
        Bots::Log("[Loot] %s: %d gold -> %d\n", Name.c_str(), Before, After);
}

bool UFortLootPackage::SpawnLootHook(ABuildingContainer* Container)
{
    if (Container->bAlreadySearched)
        return false;

    auto RealTierGroup = Container->SearchLootTierGroup;
    auto GameMode = ((AFortGameMode*)UWorld::GetWorld()->AuthorityGameMode);
    if (GameMode->HasRedirectAthenaLootTierGroups())
    {
        static auto RedirectAthenaLootTierGroupsOff = GameMode->GetOffset("RedirectAthenaLootTierGroups");

        if (VersionInfo.FortniteVersion >= 20)
        {
            auto& RedirectAthenaLootTierGroups = *(TMap<int32, int32>*)(__int64(GameMode) + RedirectAthenaLootTierGroupsOff);

            for (const auto& [OldTierGroup, RedirectedTierGroup] : RedirectAthenaLootTierGroups)
            {
                if (OldTierGroup == Container->SearchLootTierGroup.ComparisonIndex)
                {
                    RealTierGroup.ComparisonIndex = RedirectedTierGroup;
                    break;
                }
            }
        }
        else
        {
            auto& RedirectAthenaLootTierGroups = *(TMap<FName, FName>*)(__int64(GameMode) + RedirectAthenaLootTierGroupsOff);

            for (const auto& [OldTierGroup, RedirectedTierGroup] : RedirectAthenaLootTierGroups)
            {
                if (OldTierGroup == Container->SearchLootTierGroup)
                {
                    RealTierGroup = RedirectedTierGroup;
                    break;
                }
            }
        }
    }
    else
    {
        static auto Loot_Treasure = FName(L"Loot_Treasure");
        static auto Loot_Ammo = FName(L"Loot_Ammo");
        static auto Loot_AthenaTreasure = FName(L"Loot_AthenaTreasure");
        static auto Loot_AthenaAmmoLarge = FName(L"Loot_AthenaAmmoLarge");

        if (Container->SearchLootTierGroup == Loot_Treasure)
            RealTierGroup = Loot_AthenaTreasure;
        else if (Container->SearchLootTierGroup == Loot_Ammo)
            RealTierGroup = Loot_AthenaAmmoLarge;
    }

    TArray<FFortItemEntry*> LootDrops{};

    UFortLootPackage::ChooseLootForContainer(LootDrops, RealTierGroup, -1, GameMode->GameState->WorldLevel, Container);
    AddAmmoBoxExtras(LootDrops, Container, RealTierGroup);
    SetGold(LootDrops, Container);

    for (auto& LootDrop : LootDrops)
    {
        if (LootDrop->Count > 0)
            AFortInventory::SpawnPickup(Container, *LootDrop);
        free(LootDrop);
    }

    Container->bAlreadySearched = true;
    Container->OnRep_bAlreadySearched();
    Container->SearchBounceData.SearchAnimationCount++;
    Container->BounceContainer();
    // if (Container->bDestroyContainerOnSearch)
    //	Container->K2_DestroyActor();

    return true;
}

void UFortLootPackage::SpawnLoot(FName& TierGroup, FVector Loc)
{
    auto& RealTierGroup = TierGroup;

    auto GameMode = ((AFortGameMode*)UWorld::GetWorld()->AuthorityGameMode);
    if (GameMode->HasRedirectAthenaLootTierGroups())
    {
        for (const auto& [OldTierGroup, RedirectedTierGroup] : GameMode->RedirectAthenaLootTierGroups)
        {
            if (OldTierGroup == TierGroup)
            {
                RealTierGroup = RedirectedTierGroup;
                break;
            }
        }
    }
    else
    {
        static auto Loot_Treasure = FName(L"Loot_Treasure");
        static auto Loot_Ammo = FName(L"Loot_Ammo");
        static auto Loot_AthenaTreasure = FName(L"Loot_AthenaTreasure");
        static auto Loot_AthenaAmmoLarge = FName(L"Loot_AthenaAmmoLarge");

        if (TierGroup == Loot_Treasure)
            RealTierGroup = Loot_AthenaTreasure;
        else if (TierGroup == Loot_Ammo)
            RealTierGroup = Loot_AthenaAmmoLarge;
    }

    TArray<FFortItemEntry*> LootDrops{};

    UFortLootPackage::ChooseLootForContainer(LootDrops, RealTierGroup);

    for (auto& LootDrop : LootDrops)
    {
        AFortInventory::SpawnPickup(Loc, *LootDrop);
        free(LootDrop);
    }
}

bool ServerOnAttemptInteract(ABuildingContainer* BuildingContainer, AFortPlayerPawnAthena*)
{

    if (!BuildingContainer)
        return false;

    if (BuildingContainer->bAlreadySearched)
        return true;

    // SpawnLoot(BuildingContainer->SearchLootTierGroup, BuildingContainer->K2_GetActorLocation() + BuildingContainer->GetActorRightVector() * 70.f + FVector{ 0, 0, 50 });
    UFortLootPackage::SpawnLootHook(BuildingContainer);

    /*BuildingContainer->bAlreadySearched = true;
    BuildingContainer->OnRep_bAlreadySearched();
    BuildingContainer->SearchBounceData.SearchAnimationCount++;
    BuildingContainer->BounceContainer();*/

    return true;
}

void UFortLootPackage::SpawnFloorLootForContainer(const UClass* ContainerType)
{
    TArray<ABuildingContainer*> Containers;
    Utils::GetAll<ABuildingContainer>(ContainerType, Containers);

    for (auto& BuildingContainer : Containers)
    {
        if (VersionInfo.FortniteVersion >= 11.00)
        {
            BuildingContainer->K2_DestroyActor();
        }
        // SpawnLootHook(BuildingContainer);
        else
        {
            SpawnLootHook(BuildingContainer);
            // SpawnLoot(BuildingContainer->SearchLootTierGroup, BuildingContainer->K2_GetActorLocation() + BuildingContainer->GetActorForwardVector() *
            // BuildingContainer->LootSpawnLocation_Athena.X + BuildingContainer->GetActorRightVector() * BuildingContainer->LootSpawnLocation_Athena.Y +
            // BuildingContainer->GetActorUpVector() * BuildingContainer->LootSpawnLocation_Athena.Z);

            if (VersionInfo.FortniteVersion > 3.3)
                BuildingContainer->K2_DestroyActor();
            else
            {
                BuildingContainer->bAlreadySearched = true;
                BuildingContainer->OnRep_bAlreadySearched();
            }
        }
    }

    Containers.Free();
}

void UFortLootPackage::SpawnConsumableActor(ABGAConsumableSpawner* Spawner)
{
    return;
    TArray<FFortItemEntry*> LootDrops{};

    UFortLootPackage::ChooseLootForContainer(LootDrops, Spawner->SpawnLootTierGroup);
    if (LootDrops.Num() == 0)
        return;

    auto ItemDefinition = (UBGAConsumableWrapperItemDefinition*)LootDrops[0]->ItemDefinition;

    auto GroundLoc = UFortKismetLibrary::FindGroundLocationAt(UWorld::GetWorld(), nullptr, Spawner->K2_GetActorLocation(), -1000.f, 2500.f, FName(L"FortDynamicMeshPhysics"));
    auto SpawnTransform = FTransform(GroundLoc, Spawner->K2_GetActorRotation());

    auto Class = ItemDefinition->ConsumableClass.Get();
    if (Class)
        UWorld::SpawnActor(Class, SpawnTransform);

    for (auto& LootDrop : LootDrops)
        free(LootDrop);
}

void (*OnAuthorityRandomUpgradeAppliedOG)(ABuildingContainer*, FName&);
void OnAuthorityRandomUpgradeApplied(ABuildingContainer* Container, FName& UpgradeTierGroup)
{
    if (!Container->HasChosenRandomUpgrade()) // 15.10 what
        return OnAuthorityRandomUpgradeAppliedOG(Container, UpgradeTierGroup);

    auto ChosenRandomUpgrade = Container->ChosenRandomUpgrade;

    if (Container->HasAlternateMeshes())
    {
        if (ChosenRandomUpgrade < 0 || ChosenRandomUpgrade >= Container->AlternateMeshes.Num())
            return OnAuthorityRandomUpgradeAppliedOG(Container, UpgradeTierGroup);

        auto& AlternateMeshSet = Container->AlternateMeshes[ChosenRandomUpgrade];

        Container->ReplicatedLootTier = AlternateMeshSet.Tier;
        Container->OnRep_LootTier();
    }
    else
    {
        auto ClassData = Container->GetClassData();
        if (ChosenRandomUpgrade < 0 || ChosenRandomUpgrade >= ClassData->AlternateMeshes.Num())
            return OnAuthorityRandomUpgradeAppliedOG(Container, UpgradeTierGroup);

        auto& AlternateMeshSet = ClassData->AlternateMeshes[ChosenRandomUpgrade];

        Container->ReplicatedLootTier = AlternateMeshSet.Tier;
        Container->OnRep_LootTier();
    }

    return OnAuthorityRandomUpgradeAppliedOG(Container, UpgradeTierGroup);
}

void PostUpdate(ABuildingSMActor* BuildingSMActor)
{
    static auto Chest = FindObject<UClass>(L"/Game/Building/ActorBlueprints/Containers/Tiered_Chest_6_Parent.Tiered_Chest_6_Parent_C");
    static auto AmmoCrate = FindObject<UClass>(L"/Game/Building/ActorBlueprints/Containers/Tiered_Short_Ammo_3_Parent.Tiered_Short_Ammo_3_Parent_C");

    if (auto Container = BuildingSMActor->Cast<ABuildingContainer>())
    {
        if (Container->IsA(Chest) || Container->IsA(AmmoCrate))
            return;

        if (!Container->bStartAlreadySearched_Athena)
        {
            Container->bAlreadySearched = true;
            Container->OnRep_bAlreadySearched();
        }
    }
}

bool bDidntFind = false;
void UFortLootPackage::Hook()
{
    /*if (VersionInfo.FortniteVersion < 3)
    {
        auto PostUpdate_ = Memcury::Scanner::FindStringRef(L"ABuildingSMActor::PostUpdate() Building: %s, AltMeshIdx: %d", false, 0, VersionInfo.FortniteVersion >= 19)
                               .ScanFor({ 0x40, 0x53 }, false)
                               .Get();

        Hooking::Hook(PostUpdate_, PostUpdate);
    }*/

    if (VersionInfo.FortniteVersion >= 11.00)
    {
        Hooking::Hook(FindSpawnLoot(), SpawnLootHook);

        auto OnAuthorityRandomUpgradeAppliedAddr = FindFunctionCall(L"OnAuthorityRandomUpgradeApplied", std::vector<uint8_t>{ 0x48, 0x89, 0x5C });
        Hooking::Hook(OnAuthorityRandomUpgradeAppliedAddr, OnAuthorityRandomUpgradeApplied, OnAuthorityRandomUpgradeAppliedOG);
        return;
    }
    else
    {
        auto ServerOnAttemptInteractRef = Memcury::Scanner::FindStringRef(L"ABuildingContainer::ServerOnAttemptInteract %s failed for %s");

        if (ServerOnAttemptInteractRef.Get())
        {
            auto UnderlyingCall = ServerOnAttemptInteractRef;
            UnderlyingCall.ScanFor({ 0x41, 0xFF }, false);

            if (UnderlyingCall.Get() != ServerOnAttemptInteractRef.Get())
            {
                auto VFTIndex = *(uint32*)(UnderlyingCall.Get() + 3);

                if (VFTIndex != 0)
                {
                    Hooking::Hook<ABuildingContainer>(VFTIndex / 8, ServerOnAttemptInteract);

                    return;
                }
            }
        }
    }

    // if we cant find serveronattemptinteract
    bDidntFind = true;
    return;
}
