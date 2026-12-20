#include "pch.h"
#include "../Public/Items.h"
#include "../../FortniteGame/Public/FortInventory.h"
#include "../../FortniteGame/Public/FortKismetLibrary.h"
#include "../../FortniteGame/Public/FortPlayerControllerAthena.h"
#include <algorithm>

static AFortInventory* GetInventory(AActor* PlayerController)
{
    if (!PlayerController || !PlayerController->IsA<AFortPlayerControllerAthena>())
        return nullptr;
    return ((AFortPlayerControllerAthena*)PlayerController)->WorldInventory;
}

static FFortItemEntry* FindEntry(AFortInventory* Inventory, const UFortItemDefinition* Definition)
{
    if (!Inventory || !Definition)
        return nullptr;
    return Inventory->Inventory.ReplicatedEntries.Search([&](FFortItemEntry& Entry) { return Entry.ItemDefinition == Definition; }, FFortItemEntry::Size());
}

static void SetCount(AFortInventory* Inventory, FFortItemEntry* Entry, int32 Count)
{
    Entry->Count = Count;
    for (auto& Instance : Inventory->Inventory.ItemInstances)
        if (Instance && Instance->ItemEntry.ItemGuid == Entry->ItemGuid)
            Instance->ItemEntry.Count = Count;
    Inventory->UpdateEntry(*Entry);
}

int32 Items::Count(AActor* PlayerController, const UFortItemDefinition* Definition)
{
    auto Entry = FindEntry(GetInventory(PlayerController), Definition);
    return Entry ? Entry->Count : 0;
}

int32 Items::Give(AActor* PlayerController, const UFortItemDefinition* Definition, int32 Amount)
{
    auto Inventory = GetInventory(PlayerController);
    if (!Inventory || !Definition || Amount <= 0)
        return 0;

    auto Entry = FindEntry(Inventory, Definition);
    int32 Have = Entry ? Entry->Count : 0;
    int32 Limit = AFortInventory::GetStackLimit(Definition);
    if (Limit > 0)
        Amount = (std::min)(Amount, Limit - Have);
    if (Amount <= 0)
        return 0;
    if (!Entry)
        return Inventory->GiveItem(Definition, Amount) ? Amount : 0;
    SetCount(Inventory, Entry, Have + Amount);
    return Amount;
}

bool Items::Take(AActor* PlayerController, const UFortItemDefinition* Definition, int32 Amount)
{
    if (Amount <= 0)
        return true;
    auto Inventory = GetInventory(PlayerController);
    auto Entry = FindEntry(Inventory, Definition);
    if (!Entry || Entry->Count < Amount)
        return false;
    if (Entry->Count == Amount)
        Inventory->Remove(Entry->ItemGuid);
    else
        SetCount(Inventory, Entry, Entry->Count - Amount);
    return true;
}

const UFortItemDefinition* Items::Gold()
{
    static const UFortItemDefinition* Bars = nullptr;
    if (!Bars)
        Bars = FindObject<UFortItemDefinition>(L"/Game/Items/ResourcePickups/Athena_WadsItemData.Athena_WadsItemData");
    return Bars;
}

const UFortItemDefinition* Items::LlamaCoin()
{
    return UFortKismetLibrary::K2_GetResourceItemDefinition(EFortResourceType::GoldCurrency);
}
