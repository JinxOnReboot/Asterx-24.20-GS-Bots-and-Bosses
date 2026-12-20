#include "pch.h"
#include "../Public/Bounties.h"
#include "../Public/Bots.h"
#include "../Public/Configuration.h"
#include "../Public/Items.h"
#include "../Public/Overlay.h"
#include "../Public/Talk.h"
#include "../Plugins/CrashReporter/Public/CrashReporter.h"
#include "../../FortniteGame/Public/FortGameMode.h"
#include "../../FortniteGame/Public/FortInventory.h"
#include "../../FortniteGame/Public/FortKismetLibrary.h"
#include "../../FortniteGame/Public/FortPlayerControllerAthena.h"
#include <algorithm>
#include <random>
#include <string>
#include <vector>

struct FBounty
{
    FWeakObjectPtr Hunter;
    FWeakObjectPtr HunterState;
    FWeakObjectPtr TargetPawn;
    FWeakObjectPtr TargetState;
    FVector LastSeen;
    double Start = 0, End = 0;
    double NextMove = 0;
    double GrantAt = 0;
    int32 MarkerId = 0;
    bool bNative = false;
    int32 GoldBefore = 0;
};

struct FRequest
{
    FWeakObjectPtr Hunter;
    double Time = 0;
    bool bTalking = false, bChose = false;
};

struct FPayment
{
    FWeakObjectPtr Hunter;
    double At = 0;
    int32 GoldBefore = 0, Amount = 0;
};

static std::vector<FBounty> Active;
static std::vector<FRequest> Requests;
static std::vector<FPayment> Payments;
static bool bMatchOver = false;
static std::mt19937 Rng{ std::random_device{}() };

static double Now()
{
    return UGameplayStatics::GetTimeSeconds(UWorld::GetWorld());
}

static AFortGameMode* GetGameMode()
{
    auto World = UWorld::GetWorld();
    return World ? (AFortGameMode*)World->AuthorityGameMode : nullptr;
}

template <typename T = AActor>
static T* GetWeak(const FWeakObjectPtr& Ptr)
{
    auto Actor = (T*)Ptr.Get();
    return Actor && !Actor->bActorIsBeingDestroyed ? Actor : nullptr;
}

static std::string NameOf(const UObject* Object)
{
    return Object ? Object->Name.ToString().c_str() : "nobody";
}

static AFortPlayerStateAthena* GetPawnState(AActor* Pawn)
{
    return Pawn ? (AFortPlayerStateAthena*)((AFortPlayerPawnAthena*)Pawn)->PlayerState : nullptr;
}

template <typename T>
static T* Field(UObject* Object, const char* Name)
{
    auto Offset = Object ? Object->GetOffset(Name) : (uint32)-1;
    return Offset == (uint32)-1 ? nullptr : (T*)(__int64(Object) + Offset);
}

static UObject* GetComponent(AActor* Actor, const UClass* Class)
{
    return Actor && Class ? (UObject*)Actor->GetComponentByClass(Class) : nullptr;
}

static UObject* GetQuestComponent(AActor* Controller)
{
    static auto Class = FindClass("FortControllerComponent_TransientQuests");
    return GetComponent(Controller, Class);
}

// Map markers

struct FMarkerLayout
{
    uint32 Stream = (uint32)-1, Markers = (uint32)-1, Size = 0;
    uint32 MarkerID = (uint32)-1, Owner = (uint32)-1, Type = (uint32)-1, Position = (uint32)-1, Normal = (uint32)-1, DisplayInfo = (uint32)-1, DisplayName = (uint32)-1, TimeToLive = (uint32)-1;
    bool bOk = false;
};

static const FMarkerLayout& GetMarkerLayout()
{
    static FMarkerLayout Layout;
    static bool bRead = false;
    if (bRead)
        return Layout;
    bRead = true;

    auto Class = FindClass("AthenaMarkerComponent");
    auto Container = FindStruct("FortWorldMarkerContainer");
    auto Item = FindStruct("FortWorldMarkerData");
    auto Info = FindStruct("MarkedActorDisplayInfo");
    if (Class && Container && Item && Info)
    {
        Layout.Stream = Class->GetOffset("MarkerStream");
        Layout.Markers = Container->GetOffset("Markers");
        Layout.Size = Item->GetPropertiesSize();
        Layout.MarkerID = Item->GetOffset("MarkerID");
        Layout.Owner = Item->GetOffset("Owner");
        Layout.Type = Item->GetOffset("MarkerType");
        Layout.Position = Item->GetOffset("BasePosition");
        Layout.Normal = Item->GetOffset("WorldNormal");
        Layout.DisplayInfo = Item->GetOffset("CustomDisplayInfo");
        Layout.DisplayName = Info->GetOffset("DisplayName");
        Layout.TimeToLive = Info->GetOffset("CustomTimeToLive");
        Layout.bOk = true;
        for (auto Offset : { Layout.Stream, Layout.Markers, Layout.MarkerID, Layout.Owner, Layout.Type, Layout.Position, Layout.Normal, Layout.DisplayInfo, Layout.DisplayName })
            Layout.bOk &= Offset != (uint32)-1;
        Layout.bOk &= Layout.Size > 0x80 && Layout.Size < 0x400;
    }
    Bots::Log("[Bounty] Map markers: %s (item size 0x%x)\n", Layout.bOk ? "ok" : "not available", Layout.Size);
    return Layout;
}

struct FMarkerItem : FFastArraySerializerItem
{
};

static FFastArraySerializer* GetMarkerStream(AActor* Controller, TArray<FMarkerItem>*& Items)
{
    auto& Layout = GetMarkerLayout();
    static auto Class = FindClass("AthenaMarkerComponent");
    auto Component = Layout.bOk ? GetComponent(Controller, Class) : nullptr;
    if (!Component)
        return nullptr;
    auto Stream = __int64(Component) + Layout.Stream;
    Items = (TArray<FMarkerItem>*)(Stream + Layout.Markers);
    return (FFastArraySerializer*)Stream;
}

static int32* MarkerIdOf(FMarkerItem& Item)
{
    return (int32*)(__int64(&Item) + GetMarkerLayout().MarkerID);
}

static void RemoveMarker(AActor* Controller, int32 Id)
{
    TArray<FMarkerItem>* Items = nullptr;
    auto Stream = Id ? GetMarkerStream(Controller, Items) : nullptr;
    if (!Stream)
        return;
    auto Size = (int32)GetMarkerLayout().Size;
    for (int i = Items->Num() - 1; i >= 0; i--)
        if (MarkerIdOf(Items->Get(i, Size))[1] == Id)
        {
            Items->Remove(i, Size);
            Stream->MarkArrayDirty();
        }
}

static bool AddMarker(AActor* Controller, AFortPlayerStateAthena* Owner, int32 Id, const FVector& Where, const std::wstring& Name)
{
    TArray<FMarkerItem>* Items = nullptr;
    auto Stream = GetMarkerStream(Controller, Items);
    if (!Stream || !Owner)
        return false;

    auto& Layout = GetMarkerLayout();
    std::vector<uint8> Buffer(Layout.Size, 0);
    auto Item = (FMarkerItem*)Buffer.data();
    auto Base = __int64(Item);
    Item->ReplicationID = -1;
    Item->ReplicationKey = -1;
    Item->MostRecentArrayReplicationKey = -1;

    auto PlayerId = Field<int32>(Owner, "PlayerId");
    MarkerIdOf(*Item)[0] = PlayerId ? *PlayerId : 0;
    MarkerIdOf(*Item)[1] = Id;
    *(UObject**)(Base + Layout.Owner) = Owner;
    *(uint8*)(Base + Layout.Type) = (uint8)FConfiguration::BountyMarkerType;
    memcpy((void*)(Base + Layout.Position), &Where, FVector::Size());
    *(FVector*)(Base + Layout.Normal) = FVector(0, 0, 1);
    *(FText*)(Base + Layout.DisplayInfo + Layout.DisplayName) = UKismetTextLibrary::Conv_StringToText(FString(Name.c_str()));
    if (Layout.TimeToLive != (uint32)-1)
        *(float*)(Base + Layout.DisplayInfo + Layout.TimeToLive) = FConfiguration::BountyTime + 10.f;

    auto& Added = Items->Add(*Item, Layout.Size);
    Stream->MarkItemDirty(Added);
    return true;
}

static bool MoveMarker(AActor* Controller, int32 Id, const FVector& Where)
{
    TArray<FMarkerItem>* Items = nullptr;
    auto Stream = Id ? GetMarkerStream(Controller, Items) : nullptr;
    if (!Stream)
        return false;
    auto& Layout = GetMarkerLayout();
    for (int i = 0; i < Items->Num(); i++)
    {
        auto& Item = Items->Get(i, Layout.Size);
        if (MarkerIdOf(Item)[1] != Id)
            continue;
        memcpy((void*)(__int64(&Item) + Layout.Position), &Where, FVector::Size());
        Stream->MarkItemDirty(Item);
        return true;
    }
    return false;
}

static std::vector<AFortPlayerControllerAthena*> GetSquad(const FBounty& Bounty)
{
    std::vector<AFortPlayerControllerAthena*> Squad;
    auto Hunter = GetWeak<AFortPlayerControllerAthena>(Bounty.Hunter);
    auto HunterState = GetWeak<AFortPlayerStateAthena>(Bounty.HunterState);
    if (Hunter)
        Squad.push_back(Hunter);
    for (auto& Player : GetGameMode()->AlivePlayers)
    {
        auto Controller = (AFortPlayerControllerAthena*)Player;
        if (Controller && Controller != Hunter && Controller->PlayerState && HunterState && Controller->PlayerState->TeamIndex == HunterState->TeamIndex)
            Squad.push_back(Controller);
    }
    return Squad;
}

// Gold

static int32 CountGold(AFortPlayerControllerAthena* Controller)
{
    auto Gold = Items::Gold();
    auto Inventory = Controller->WorldInventory;
    if (!Gold || !Inventory)
        return 0;
    auto Entry = Inventory->Inventory.ReplicatedEntries.Search([&](FFortItemEntry& Entry) { return Entry.ItemDefinition == Gold; }, FFortItemEntry::Size());
    return Entry ? Entry->Count : 0;
}

static bool GiveGold(AFortPlayerControllerAthena* Controller, int32 Amount)
{
    auto Gold = Items::Gold();
    auto Inventory = Controller->WorldInventory;
    if (!Gold || !Inventory || Amount <= 0)
        return false;

    auto Entry = Inventory->Inventory.ReplicatedEntries.Search([&](FFortItemEntry& Entry) { return Entry.ItemDefinition == Gold; }, FFortItemEntry::Size());
    if (!Entry)
        return Inventory->GiveItem(Gold, Amount) != nullptr;

    Entry->Count += Amount;
    for (auto& Instance : Inventory->Inventory.ItemInstances)
        if (Instance && Instance->ItemEntry.ItemGuid == Entry->ItemGuid)
            Instance->ItemEntry.Count = Entry->Count;
    Inventory->UpdateEntry(*Entry);
    return true;
}

// Bounty card

static const UObject* GetHunterQuest()
{
    static const UObject* Quest = nullptr;
    if (!Quest)
        Quest = TUObjectArray::FindObject("quest_bounty_hunter_ind", 0, FindClass("FortUrgentQuestItemDefinition"));
    return Quest;
}

static void SetTracked(UObject* Quests, UObject* Target, int32 Distance)
{
    if (auto Tracked = Field<UObject*>(Quests, "TrackedHunterBountyTarget"))
        *Tracked = Target;
    if (auto Price = Field<int32>(Quests, "TrackedHunterBountyTargetPrice"))
        *Price = Target ? FConfiguration::BountyReward : 0;
    if (auto Meters = Field<int32>(Quests, "TrackedHunterBountyTargetDistance"))
        *Meters = Distance;
}

static void CallWithQuest(UObject* Quests, const char* Name, const UObject* Quest)
{
    auto Function = Quests ? Quests->GetFunction(Name) : nullptr;
    if (!Function || !Quest)
        return;
    const UObject* Params[4]{ Quest };
    Quests->ProcessEvent(Function, Params);
}

static bool GuardedQuestCall(UObject* Quests, const char* Name, const UObject* Quest)
{
    bool bOk = true;
    GCrashGuardDepth++;
    __try
    {
        CallWithQuest(Quests, Name, Quest);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        bOk = false;
    }
    GCrashGuardDepth--;
    return bOk;
}

static bool bQuestCard = true;

// Start and end

static FBounty* FindBounty(const AActor* Hunter)
{
    for (auto& Bounty : Active)
        if (Bounty.Hunter.Get() == Hunter)
            return &Bounty;
    return nullptr;
}

static AActor* PickTarget(AFortPlayerControllerAthena* Hunter)
{
    auto HunterPawn = Hunter->MyFortPawn;
    auto HunterState = Hunter->PlayerState;
    std::vector<AActor*> Pawns;
    for (auto& Player : GetGameMode()->AlivePlayers)
        if (auto Pawn = Player ? (AActor*)((AFortPlayerControllerAthena*)Player)->MyFortPawn : nullptr)
            if (Bots::IsAlivePawn(Pawn))
                Pawns.push_back(Pawn);
    Bots::GetAlivePawns(Pawns, true);

    auto From = HunterPawn->K2_GetActorLocation();
    std::vector<std::pair<double, AActor*>> Found;
    for (auto Pawn : Pawns)
    {
        auto State = GetPawnState(Pawn);
        if (!State || State->TeamIndex == HunterState->TeamIndex)
            continue;
        bool bTaken = false;
        for (auto& Bounty : Active)
            if (auto Other = GetWeak<AFortPlayerStateAthena>(Bounty.HunterState))
                bTaken |= Bounty.TargetState.Get() == State && Other->TeamIndex == HunterState->TeamIndex;
        if (bTaken)
            continue;
        double Distance = (Pawn->K2_GetActorLocation() - From).Magnitude();
        Found.push_back({ Distance < FConfiguration::BountyMinDistance ? Distance + 1e9 : Distance, Pawn });
    }
    if (Found.empty())
        return nullptr;

    std::sort(Found.begin(), Found.end(), [](auto& A, auto& B) { return A.first < B.first; });
    int Choices = 0;
    while (Choices < (int)Found.size() && Choices < (std::max)(1, FConfiguration::BountyChoices) && (Choices == 0 || Found[Choices].first < 1e9))
        Choices++;
    return Found[std::uniform_int_distribution<int>(0, Choices - 1)(Rng)].second;
}

static void PlaceMarker(FBounty& Bounty)
{
    static int32 NextId = 9000;
    auto TargetState = GetWeak<AFortPlayerStateAthena>(Bounty.TargetState);
    int32 Id = NextId++;
    int Shown = 0;
    for (auto Controller : GetSquad(Bounty))
        Shown += AddMarker(Controller, Controller->PlayerState, Id, Bounty.LastSeen, L"");
    Bots::Log("[Bounty] Marker on %s shown to %d players\n", NameOf(TargetState).c_str(), Shown);
    Bounty.MarkerId = Id;
}

static void ClearCard(UObject* Quests)
{
    if (bQuestCard && FConfiguration::bBountyQuestCard)
        bQuestCard = GuardedQuestCall(Quests, "CleanupCompletedQuest", GetHunterQuest()) && GuardedQuestCall(Quests, "ServerRemoveSharedQuest", GetHunterQuest()) &&
                     GuardedQuestCall(Quests, "ClientRemoveTransientQuest", GetHunterQuest());
}

static void GrantCard(AFortPlayerControllerAthena* Hunter)
{
    auto Quests = GetQuestComponent(Hunter);
    if (!Quests || !bQuestCard || !FConfiguration::bBountyQuestCard)
        return;
    bQuestCard = GuardedQuestCall(Quests, "GrantTransientQuest", GetHunterQuest());
    Bots::Log("[Bounty] The game's bounty card: %s\n", !GetHunterQuest() ? "quest not loaded" : bQuestCard ? "sent" : "faulted, not used again");
}

static uint8* FindPicture(AActor* Pawn)
{
    auto Loadout = Field<FFortAthenaLoadout>(Pawn, "BaseCosmeticLoadout");
    auto Character = Loadout && FFortAthenaLoadout::HasCharacter() ? (UObject*)Loadout->Character : nullptr;
    auto Hero = Field<UObject*>(Character, "HeroDefinition");
    for (auto Item : { Character, Hero ? *Hero : nullptr })
        for (auto Name : { "SmallPreviewImage", "LargePreviewImage" })
            if (auto Picture = Field<uint8>(Item, Name); Picture && *(int32*)(Picture + 0x10) && *(int32*)(Picture + 0x14))
                return Picture;
    return nullptr;
}

static void SendPicture(UObject* Quests, const uint8* Picture)
{
    auto Function = Quests->GetFunction("ClientSetBountyTargetNPCIcon");
    if (!Function)
        return;
    alignas(8) uint8 Params[0x40]{};
    if (Picture)
        memcpy(Params + 0x10, Picture + 0x10, 8);
    Quests->ProcessEvent(Function, Params);
}

static void StartBounty(AFortPlayerControllerAthena* Hunter, AActor* TargetPawn, bool bNative)
{
    auto Time = Now();
    auto TargetState = GetPawnState(TargetPawn);
    auto Distance = (TargetPawn->K2_GetActorLocation() - Hunter->MyFortPawn->K2_GetActorLocation()).Magnitude();

    FBounty Bounty;
    Bounty.Hunter = FWeakObjectPtr(Hunter);
    Bounty.HunterState = FWeakObjectPtr(Hunter->PlayerState);
    Bounty.TargetPawn = FWeakObjectPtr(TargetPawn);
    Bounty.TargetState = FWeakObjectPtr(TargetState);
    Bounty.LastSeen = TargetPawn->K2_GetActorLocation();
    Bounty.Start = Time;
    Bounty.End = Time + FConfiguration::BountyTime;
    Bounty.bNative = bNative;
    Bounty.GoldBefore = CountGold(Hunter);

    if (auto Quests = GetQuestComponent(Hunter); Quests && !bNative)
    {
        SetTracked(Quests, TargetState, (int32)(Distance / 100.0));
        static bool bCardUsed = false;
        if (bCardUsed)
            ClearCard(Quests);
        bCardUsed = true;
        auto Picture = FindPicture(TargetPawn);
        std::wstring Path;
        if (Picture)
            Path = std::wstring(L" ") + ((FName*)(Picture + 0x10))->ToWString().c_str() + L"." + ((FName*)(Picture + 0x14))->ToWString().c_str();
        Bots::Log("[Bounty] Picture of the target:%ls\n", Picture ? Path.c_str() : L" none");
        if (auto Id = Field<int32>(TargetState, "PlayerId"))
            Overlay::Send(Hunter, EOverlay::Track, std::to_wstring(*Id) + Path);
        SendPicture(Quests, Picture);
        Bounty.GrantAt = Time + 1.0;
    }

    PlaceMarker(Bounty);
    Active.push_back(Bounty);
    Bots::Log("[Bounty] %s hunts %s, %.0fm away, %.0fs (%s)\n", NameOf(Hunter).c_str(), NameOf(TargetState).c_str(), Distance / 100.0, (double)FConfiguration::BountyTime,
              bNative ? "given by the game" : "given by the server");
}

static void EndBounty(size_t Index, int32 Gold, const char* Why)
{
    auto Bounty = Active[Index];
    Active.erase(Active.begin() + Index);

    for (auto Controller : GetSquad(Bounty))
        RemoveMarker(Controller, Bounty.MarkerId);

    auto Hunter = GetWeak<AFortPlayerControllerAthena>(Bounty.Hunter);
    Bots::Log("[Bounty] Over: %s (%s), %d gold for %s\n", Why, NameOf(GetWeak(Bounty.TargetState)).c_str(), Gold, NameOf(Hunter).c_str());
    if (!Hunter)
        return;

    if (Bounty.bNative && Gold > 0)
        Payments.push_back({ Bounty.Hunter, Now() + 3.0, Bounty.GoldBefore, Gold });
    else if (Gold > 0 && !GiveGold(Hunter, Gold))
        Bots::Log("[Bounty] Couldn't give the gold\n");

    if (auto Quests = GetQuestComponent(Hunter); Quests && !Bounty.bNative)
    {
        SetTracked(Quests, nullptr, 0);
        ClearCard(Quests);
    }
}

static void GetOffers(AActor*, AActor*, std::vector<Talk::FOption>& Options)
{
    Talk::FOption Accept, Decline;
    Accept.Kind = Talk::EKind::Bounty;
    Decline.Kind = Talk::EKind::Leave;
    Options = { Accept, Decline };
}

static void TakeBounty(AFortPlayerControllerAthena* Hunter)
{
    if (bMatchOver || !Hunter->MyFortPawn || !Hunter->PlayerState || FindBounty(Hunter))
        return;
    if (auto Target = PickTarget(Hunter))
        StartBounty(Hunter, Target, false);
    else
        Bots::Log("[Bounty] Nobody left to put a bounty on\n");
}

static bool Choose(AActor* PlayerController, AActor*, int32 Option)
{
    if (Option == 0)
        TakeBounty((AFortPlayerControllerAthena*)PlayerController);
    else
        Bots::Log("[Bounty] %s declined\n", NameOf(PlayerController).c_str());
    return false;
}

static bool HandleInteract(AActor* PlayerController, AActor* ReceivingActor)
{
    static auto BoardClass = FindClass("BuildingProp_BountyBoard");
    if (!FConfiguration::bBountyBoards || !BoardClass || !ReceivingActor || !ReceivingActor->IsA(BoardClass))
        return false;

    auto Hunter = (AFortPlayerControllerAthena*)PlayerController;
    if (bMatchOver || !Hunter->MyFortPawn || !Hunter->PlayerState)
        return true;
    if (FindBounty(Hunter))
        return true;
    for (auto& Request : Requests)
        if (Request.Hunter.Get() == Hunter)
            return true;
    static auto Words = L"Hunt down another player for a reward of " + std::to_wstring(FConfiguration::BountyReward) + L" gold.";
    if (Talk::Start(Hunter, ReceivingActor, L"/Bounties/HuntingPlayer/Conversations/Conversation_BountyBoard.Conversation_BountyBoard", GetOffers, Choose, Words.c_str()))
        return true;
    Bots::Log("[Bounty] The board's screen didn't open: the bounty is given without it\n");
    FRequest Request;
    Request.Hunter = FWeakObjectPtr(Hunter);
    Request.Time = Now();
    Requests.push_back(Request);
    return true;
}

static void HandleElimination(AActor* VictimPlayerState, AActor* KillerPlayerState)
{
    auto Killer = (AFortPlayerStateAthena*)KillerPlayerState;
    for (size_t i = Active.size(); i-- > 0;)
    {
        if (i >= Active.size())
            continue;
        auto HunterState = GetWeak<AFortPlayerStateAthena>(Active[i].HunterState);
        if (Active[i].HunterState.Get() == VictimPlayerState)
            EndBounty(i, 0, "the hunter was eliminated");
        else if (Active[i].TargetState.Get() == VictimPlayerState)
        {
            if (Killer && HunterState && Killer->TeamIndex == HunterState->TeamIndex)
                EndBounty(i, FConfiguration::BountyReward, "target eliminated by the hunter's team");
            else
                EndBounty(i, FConfiguration::BountyPoachedReward, Killer ? "target eliminated by someone else" : "target died on their own");
        }
    }
}

static void HandleEnd()
{
    bMatchOver = true;
    Requests.clear();
    while (!Active.empty())
        EndBounty(Active.size() - 1, 0, "match over");
}

enum class EEvent
{
    Interact,
    Elimination,
    End
};

static bool GuardedEvent(EEvent Event, AActor* First, AActor* Second)
{
    if (!FConfiguration::bBountyBoards)
        return false;
    static int Faults = 0;
    bool bOk = true, bResult = false;
    GCrashGuardDepth++;
    __try
    {
        if (Event == EEvent::Interact)
            bResult = HandleInteract(First, Second);
        else if (Event == EEvent::Elimination)
            HandleElimination(First, Second);
        else
            HandleEnd();
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        bOk = false;
    }
    GCrashGuardDepth--;
    if (!bOk && Faults++ < 5)
        Bots::Log("[Bounty] Event %d faulted (%d)\n", (int)Event, Faults);
    return bResult;
}

bool Bounties::OnInteract(AActor* PlayerController, AActor* ReceivingActor)
{
    return GuardedEvent(EEvent::Interact, PlayerController, ReceivingActor);
}

void Bounties::OnElimination(AActor* VictimPlayerState, AActor* KillerPlayerState)
{
    GuardedEvent(EEvent::Elimination, VictimPlayerState, KillerPlayerState);
}

void Bounties::EndAll()
{
    GuardedEvent(EEvent::End, nullptr, nullptr);
}

// Board conversation

static bool IsTalking(AFortPlayerControllerAthena* Hunter)
{
    static auto Helpers = DefaultObjImpl("ConversationContextHelpers");
    static auto Find = Helpers ? Helpers->GetFunction("FindConversationComponent") : nullptr;
    if (!Find)
        return false;
    for (AActor* Owner : { (AActor*)Hunter, (AActor*)Hunter->PlayerState, (AActor*)Hunter->MyFortPawn })
    {
        struct
        {
            AActor* Actor;
            UObject* Component;
        } Params{ Owner, nullptr };
        if (Owner)
            Helpers->ProcessEvent(Find, &Params);
        if (!Params.Component)
            continue;
        auto IsActive = Params.Component->GetFunction("IsInActiveConversation");
        if (IsActive && Params.Component->Call<bool>(IsActive))
            return true;
    }
    return false;
}

static void (*ServerAdvanceConversationOG)(UObject*, FFrame&) = nullptr;
static void ServerAdvanceConversation(UObject* Context, FFrame& Stack)
{
    auto Owner = ((UActorComponent*)Context)->GetOwner();
    for (auto& Request : Requests)
        if (auto Hunter = GetWeak<AFortPlayerControllerAthena>(Request.Hunter))
            if (Owner == Hunter || Owner == (UObject*)Hunter->PlayerState || Owner == (UObject*)Hunter->MyFortPawn)
                Request.bChose = true;
    ServerAdvanceConversationOG(Context, Stack);
}

static void TickRequest(size_t Index, double Time)
{
    auto& Request = Requests[Index];
    auto Hunter = GetWeak<AFortPlayerControllerAthena>(Request.Hunter);
    bool bGone = !Hunter || !Hunter->MyFortPawn || !Hunter->PlayerState || !Bots::IsAlivePawn(Hunter->MyFortPawn);

    UObject* Quests = bGone ? nullptr : GetQuestComponent(Hunter);
    auto Tracked = Field<AFortPlayerStateAthena*>(Quests, "TrackedHunterBountyTarget");
    if (Tracked && *Tracked)
    {
        auto Target = *Tracked;
        std::vector<AActor*> Pawns;
        for (auto& Player : GetGameMode()->AlivePlayers)
            if (auto Pawn = Player ? (AActor*)((AFortPlayerControllerAthena*)Player)->MyFortPawn : nullptr)
                Pawns.push_back(Pawn);
        Bots::GetAlivePawns(Pawns, false);
        for (auto Pawn : Pawns)
            if (GetPawnState(Pawn) == Target && Bots::IsAlivePawn(Pawn))
            {
                Requests.erase(Requests.begin() + Index);
                StartBounty(Hunter, Pawn, true);
                return;
            }
    }

    bool bTalking = !bGone && IsTalking(Hunter);
    if (bTalking && !Request.bTalking)
        Bots::Log("[Bounty] The board's conversation opened for %s\n", NameOf(Hunter).c_str());
    Request.bTalking |= bTalking;

    if (bGone || Time - Request.Time > 60.0)
    {
        Requests.erase(Requests.begin() + Index);
        return;
    }
    if (bTalking || Time - Request.Time < 1.0)
        return;

    bool bAccepted = !Request.bTalking || Request.bChose;
    Requests.erase(Requests.begin() + Index);
    if (!bAccepted)
    {
        Bots::Log("[Bounty] %s closed the board without taking one\n", NameOf(Hunter).c_str());
        return;
    }
    TakeBounty(Hunter);
}

static void TickBounty(size_t Index, double Time)
{
    auto& Bounty = Active[Index];
    auto Hunter = GetWeak<AFortPlayerControllerAthena>(Bounty.Hunter);
    auto TargetState = GetWeak<AFortPlayerStateAthena>(Bounty.TargetState);
    if (!Hunter || !Hunter->PlayerState)
        return EndBounty(Index, 0, "the hunter left");
    if (!TargetState)
        return EndBounty(Index, 0, "the target left");
    if (Time >= Bounty.End)
        return EndBounty(Index, 0, "out of time");

    if (Bounty.GrantAt > 0 && Time >= Bounty.GrantAt)
    {
        Bounty.GrantAt = 0;
        GrantCard(Hunter);
    }

    auto TargetPawn = GetWeak(Bounty.TargetPawn);
    if (Time < Bounty.NextMove || !TargetPawn)
        return;
    Bounty.NextMove = Time + (std::max)(0.1f, FConfiguration::BountyMarkerInterval);
    Bounty.LastSeen = TargetPawn->K2_GetActorLocation();

    for (auto Controller : GetSquad(Bounty))
        MoveMarker(Controller, Bounty.MarkerId, Bounty.LastSeen);

    if (!Bounty.bNative && Hunter->MyFortPawn)
        if (auto Quests = GetQuestComponent(Hunter))
            SetTracked(Quests, TargetState, (int32)((Bounty.LastSeen - Hunter->MyFortPawn->K2_GetActorLocation()).Magnitude() / 100.0));
}

static void TickAll()
{
    static double NextTime = 0;
    auto Time = Now();
    if (Time < NextTime)
        return;
    NextTime = Time + 0.2;

    for (size_t i = Requests.size(); i-- > 0;)
        TickRequest(i, Time);
    for (size_t i = Active.size(); i-- > 0;)
        TickBounty(i, Time);
    for (size_t i = Payments.size(); i-- > 0;)
    {
        if (Time < Payments[i].At)
            continue;
        auto Payment = Payments[i];
        Payments.erase(Payments.begin() + i);
        if (auto Hunter = GetWeak<AFortPlayerControllerAthena>(Payment.Hunter))
        {
            bool bPaid = CountGold(Hunter) >= Payment.GoldBefore + Payment.Amount;
            Bots::Log("[Bounty] The game %s the reward\n", bPaid ? "gave" : "didn't give");
            if (!bPaid)
                GiveGold(Hunter, Payment.Amount);
        }
    }
}

static void Install()
{
    auto Participant = DefaultObjImpl("ConversationParticipantComponent");
    auto Advance = Participant ? Participant->GetFunction("ServerAdvanceConversation") : nullptr;
    Hooking::ExecHook(Advance, ServerAdvanceConversation, ServerAdvanceConversationOG);
    Bots::Log("[Bounty] Boards ready (conversation choices: %s, bounty card: %s)\n", Advance ? "hooked" : "not found", GetHunterQuest() ? "loaded" : "not loaded yet");
}

void Bounties::Tick()
{
    if (!FConfiguration::bBountyBoards || (Requests.empty() && Active.empty() && Payments.empty()))
        return;

    static bool bInstalled = false;
    static int Faults = 0;
    bool bOk = true;
    GCrashGuardDepth++;
    __try
    {
        if (!bInstalled)
        {
            bInstalled = true;
            Install();
        }
        TickAll();
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        bOk = false;
    }
    GCrashGuardDepth--;
    if (!bOk && Faults++ < 5)
        Bots::Log("[Bounty] Tick faulted (%d)\n", Faults);
    if (Faults >= 5)
    {
        Requests.clear();
        Active.clear();
        Payments.clear();
    }
}
