#include "pch.h"
#include "../Public/UpgradeBench.h"
#include "../Public/Bots.h"
#include "../Public/Configuration.h"
#include "../Public/Items.h"
#include "../Public/Stations.h"
#include "../Public/Talk.h"
#include "../../FortniteGame/Public/FortInventory.h"
#include "../../FortniteGame/Public/FortKismetLibrary.h"
#include "../../FortniteGame/Public/FortPlayerControllerAthena.h"
#include "../../FortniteGame/Public/FortWeapon.h"
#include <string>
#include <vector>

static const UFortItemDefinition* FindNextRarity(const UFortItemDefinition* Definition)
{
    static const char* Rarities[] = { "C", "UC", "R", "VR", "SR" };

    std::string Name = Definition->Name.ToString().c_str();
    if (Name == "WID_Melee_Katana_R")
        return FindObject<UFortItemDefinition>(L"/KatanaGameplay/Items/Katana/WID_Melee_Katana.WID_Melee_Katana");
    if (Name == "WID_Melee_Katana")
        return FindObject<UFortItemDefinition>(L"/KatanaGameplay/Items/Katana/WID_Melee_Katana_SR.WID_Melee_Katana_SR");
    std::vector<std::string> Parts;
    size_t Start = 0, End;
    while ((End = Name.find('_', Start)) != std::string::npos)
    {
        Parts.push_back(Name.substr(Start, End - Start));
        Start = End + 1;
    }
    Parts.push_back(Name.substr(Start));

    for (int i = (int)Parts.size() - 1; i >= 0; i--)
    {
        for (int Rarity = 0; Rarity < 4; Rarity++)
        {
            if (Parts[i] != Rarities[Rarity])
                continue;

            Parts[i] = Rarities[Rarity + 1];
            std::string NewName;
            for (size_t j = 0; j < Parts.size(); j++)
                NewName += (j ? "_" : "") + Parts[j];

            if (auto Found = TUObjectArray::FindObject<UFortItemDefinition>(NewName.c_str()))
                return Found;

            if (auto Package = Definition->Outer)
            {
                std::string Path = Package->Name.ToString().c_str();
                auto Slash = Path.find_last_of('/');
                if (Slash != std::string::npos)
                {
                    Path = Path.substr(0, Slash + 1) + NewName + "." + NewName;
                    return FindObject<UFortItemDefinition>(std::wstring(Path.begin(), Path.end()).c_str());
                }
            }
            return nullptr;
        }
    }

    return nullptr;
}

static FFortItemEntry* GetHeldEntry(AFortPlayerControllerAthena* Controller)
{
    auto Pawn = Controller->MyFortPawn;
    auto Weapon = Pawn ? (AFortWeapon*)Pawn->CurrentWeapon : nullptr;
    if (!Controller->WorldInventory || !Weapon || !Weapon->WeaponData)
        return nullptr;
    auto Guid = Weapon->ItemEntryGuid;
    auto Entry = Controller->WorldInventory->Inventory.ReplicatedEntries.Search([&](FFortItemEntry& Entry) { return Entry.ItemGuid == Guid; }, FFortItemEntry::Size());
    return Entry && Entry->ItemDefinition ? Entry : nullptr;
}

static int32 GetCost(const UFortItemDefinition* Definition)
{
    return (std::max)(0, FConfiguration::UpgradeBenchGoldCost[(std::clamp)((int)Definition->Rarity, 0, 3)]);
}

static void GetOffers(AActor* Controller, AActor* Bench, std::vector<Talk::FOption>& Options)
{
    auto Entry = GetHeldEntry((AFortPlayerControllerAthena*)Controller);
    auto Next = Entry ? FindNextRarity(Entry->ItemDefinition) : nullptr;
    if (!Next)
    {
        Bots::Log("[Bench] no upgrade for %s\n", Entry ? Entry->ItemDefinition->Name.ToString().c_str() : "what's in hand");
        return;
    }
    Talk::FOption Option;
    Option.Kind = Talk::EKind::Upgrade;
    Option.Item = Entry->ItemDefinition;
    Option.Next = Next;
    Option.Cost = GetCost(Entry->ItemDefinition);
    Option.bAfford = Items::Count(Controller, Items::Gold()) >= Option.Cost;
    Options.push_back(Option);
}

static bool Upgrade(AActor* Controller, AActor* ReceivingActor, int32 Option)
{
    auto PlayerController = (AFortPlayerControllerAthena*)Controller;
    auto Inventory = PlayerController->WorldInventory;
    auto Entry = GetHeldEntry(PlayerController);
    auto Definition = Entry ? Entry->ItemDefinition : nullptr;
    auto Next = Definition ? FindNextRarity(Definition) : nullptr;
    if (!Next)
        return false;
    auto WeaponGuid = Entry->ItemGuid;
    int Cost = GetCost(Definition);
    if (!Items::Take(PlayerController, Items::Gold(), Cost))
        return true;

    Entry = Inventory->Inventory.ReplicatedEntries.Search([&](FFortItemEntry& Entry) { return Entry.ItemGuid == WeaponGuid; }, FFortItemEntry::Size());
    int LoadedAmmo = Entry ? Entry->LoadedAmmo : 0;
    Inventory->Remove(WeaponGuid);

    auto NewItem = Inventory->GiveItem(Next, 1, LoadedAmmo);
    if (NewItem)
    {
        auto NewGuid = NewItem->ItemEntry.ItemGuid;
        PlayerController->ServerExecuteInventoryItem(NewGuid);
        PlayerController->ClientEquipItem(NewGuid, true);
    }

    Bots::Log("[Bench] %s upgraded %s -> %s for %d gold\n", PlayerController->Name.ToString().c_str(), Definition->Name.ToString().c_str(), Next->Name.ToString().c_str(), Cost);
    if (auto Effects = ReceivingActor->GetFunction("PlayServiceUsedEffects"))
    {
        void* Params[4]{ PlayerController };
        ReceivingActor->ProcessEvent(Effects, Params);
    }
    return false;
}

bool UpgradeBench::TryUpgrade(AActor* PlayerController, AActor* ReceivingActor)
{
    if (!FConfiguration::bUpgradeBenches || !Stations::IsUpgradeBench(ReceivingActor))
        return false;
    if (!Talk::Start(PlayerController, ReceivingActor, L"/NPCLibrary/NPCs/NPCLibrary_Conversation_UpgradeBench.NPCLibrary_Conversation_UpgradeBench", GetOffers, Upgrade))
        Bots::Log("[Bench] The game's screen didn't open\n");
    return true;
}
