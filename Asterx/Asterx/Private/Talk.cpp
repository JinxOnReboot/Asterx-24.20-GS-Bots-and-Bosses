#include "pch.h"
#include "../Public/Talk.h"
#include "../Public/Bots.h"
#include "../Plugins/CrashReporter/Public/CrashReporter.h"
#include "../../FortniteGame/Public/FortGameMode.h"
#include "../../FortniteGame/Public/FortPlayerControllerAthena.h"
#include <algorithm>
#include <list>
#include <map>
#include <random>
#include <string>
#include <vector>

// Network structures

struct FRawArray
{
    const void* Data = nullptr;
    int32 Num = 0, Max = 0;
};
struct FPair
{
    FRawArray Name, Value;
};
struct FReference
{
    FGuid Node;
    FRawArray Parameters;
};
struct FChoiceEntry
{
    FText Text;
    uint8 Tags[0x20];
    uint8 Type;
    uint8 Padding[7];
    FReference Reference;
    FRawArray ExtraData;
};
struct FParticipant
{
    AActor* Actor;
    int32 Tag;
    int32 Padding;
};
struct FPayload
{
    int32 Speaker;
    int32 Padding;
    FText SpeakerName;
    FText Text;
    FRawArray Metadata;
    FRawArray Participants;
    FGuid Node;
    FRawArray Choices;
};
static_assert(sizeof(FPair) == 0x20 && sizeof(FChoiceEntry) == 0x70 && sizeof(FPayload) == 0x78, "conversation messages");
static_assert(offsetof(FChoiceEntry, Type) == 0x38 && offsetof(FChoiceEntry, Reference) == 0x40 && offsetof(FPayload, Participants) == 0x48, "conversation messages");

// Conversation data

struct FChoiceNode
{
    FGuid Node;
    int32 Slot = 0;
    Talk::EKind Kind = Talk::EKind::Sell;
    bool bText = false;
    FText Text;
    uint8 Tags[0x20]{};
};
struct FLine
{
    FText Text;
    bool bAfter = false;
};
struct FDatabase
{
    bool bRead = false;
    std::vector<FChoiceNode> Choices;
    std::vector<FLine> Lines;
    std::vector<std::pair<int32, FLine>> LinesByEntry;
};
static std::map<std::wstring, FDatabase> Databases;
static std::mt19937 Rng{ std::random_device{}() };

static double Now()
{
    return UGameplayStatics::GetTimeSeconds(UWorld::GetWorld());
}

static std::string NameOf(const UObject* Object)
{
    return Object ? Object->Name.ToString().c_str() : "nobody";
}

template <typename T>
static T* Field(const UObject* Object, const char* Name)
{
    auto Offset = Object ? Object->GetOffset(Name) : (uint32)-1;
    return Offset == (uint32)-1 ? nullptr : (T*)(__int64(Object) + Offset);
}

static bool HasWords(FText* Text)
{
    if (!Text || IsBadReadPtr(Text, sizeof(FText)) || !*(void**)Text)
        return false;
    std::string Words = UKismetTextLibrary::Conv_TextToString(*Text).ToString().c_str();
    return !Words.empty() && Words.find('{') == std::string::npos;
}

static void ReadLines(uint8* Config, std::vector<FLine>& Lines)
{
    auto Candidates = (TArray<uint8>*)Config;
    for (int32 i = 0; i < Candidates->Num() && i < 64; i++)
    {
        auto Candidate = Candidates->Data + i * 0xB0;
        if (HasWords((FText*)Candidate))
            Lines.push_back({ *(FText*)Candidate, ((TArray<uint8>*)(Candidate + 0x20))->Num() > 0 });
    }
    if (HasWords((FText*)(Config + 0x10)))
        Lines.push_back({ *(FText*)(Config + 0x10), false });
}

struct FConfigBytes
{
    alignas(8) uint8 Bytes[0x58];
};

static void ReadSpeech(FDatabase& Database, UObject* Holder)
{
    if (auto Config = Field<uint8>(Holder, "GeneralConfig"))
        ReadLines(Config, Database.Lines);
    if (auto ByEntry = Field<TMap<int32, FConfigBytes>>(Holder, "SpeakerEntryTagToConfig"))
        for (auto& Pair : *ByEntry)
        {
            std::vector<FLine> Lines;
            ReadLines(Pair.Value().Bytes, Lines);
            for (auto& Line : Lines)
                Database.LinesByEntry.push_back({ Pair.Key(), Line });
        }
}

static FDatabase& GetDatabase(const wchar_t* Path)
{
    auto& Database = Databases[Path];
    if (Database.bRead)
        return Database;
    Database.bRead = true;

    auto Class = FindClass("ConversationDatabase");
    auto Asset = Class ? (UObject*)FindObject(Path, Class) : nullptr;
    auto Nodes = Field<TMap<FGuid, UObject*>>(Asset, "ReachableNodeMap");
    if (!Nodes)
    {
        Bots::Log("[Talk] %ls: NOT FOUND in the game files\n", Path);
        return Database;
    }
    TUObjectArray::GetItemByIndex(Asset->Index)->Flags |= 0x40000000;

    int32 Count = 0;
    std::vector<const void*> Collections;
    for (auto& Pair : *Nodes)
    {
        auto Node = Pair.Value();
        if (!Node || !Node->Class)
            continue;
        Count++;
        auto Kind = NameOf(Node->Class);
        if (Kind.find("Speech") != std::string::npos)
        {
            ReadSpeech(Database, Node);
            auto Collection = Field<UObject*>(Node, "ExternalContextualMessageCollection");
            if (Collection && *Collection && std::find(Collections.begin(), Collections.end(), *Collection) == Collections.end())
            {
                Collections.push_back(*Collection);
                ReadSpeech(Database, *Collection);
            }
            continue;
        }
        FChoiceNode Choice;
        Choice.Node = Pair.Key();
        if (Kind.find("UpgradeItem") != std::string::npos)
            Choice.Kind = Talk::EKind::Upgrade;
        else if (Kind.find("GrantPlayerBounty") != std::string::npos)
            Choice.Kind = Talk::EKind::Bounty;
        else if (Kind == "Continue_C" || Kind == "Back_C")
            Choice.Kind = Talk::EKind::Leave;
        else if (Kind.find("SellLoot") == std::string::npos && Kind.find("SellItem") == std::string::npos)
            continue;
        if (auto Slot = Field<int32>(Node, "SellSlot"))
            Choice.Slot = *Slot;
        if (auto SubNodes = Field<TArray<UObject*>>(Node, "SubNodes"))
            for (int32 i = 0; i < SubNodes->Num(); i++)
            {
                auto Text = Field<FText>((*SubNodes)[i], "DefaultChoiceDisplayText");
                if (!Text || Choice.bText)
                    continue;
                if (HasWords(Text))
                {
                    Choice.Text = *Text;
                    Choice.bText = true;
                }
                if (auto Tags = Field<uint8>((*SubNodes)[i], "ChoiceTags"))
                    memcpy(Choice.Tags, Tags, sizeof(Choice.Tags));
            }
        bool bKnown = false;
        for (auto& Other : Database.Choices)
            if (Other.Kind == Choice.Kind && Other.Slot == Choice.Slot)
            {
                bKnown = true;
                if (Choice.Kind == Talk::EKind::Upgrade && Choice.bText && UKismetTextLibrary::Conv_TextToString(Choice.Text).ToString().find("CONFIRM") == std::string::npos)
                    Other = Choice;
            }
        if (!bKnown)
            Database.Choices.push_back(Choice);
    }
    std::sort(Database.Choices.begin(), Database.Choices.end(), [](auto& A, auto& B) { return A.Kind != B.Kind ? A.Kind < B.Kind : A.Slot < B.Slot; });
    Bots::Log("[Talk] %s: %d nodes, %d choices, %d lines (+%d for some stations)\n", NameOf(Asset).c_str(), Count, (int)Database.Choices.size(), (int)Database.Lines.size(),
              (int)Database.LinesByEntry.size());
    return Database;
}

// Open screens

struct FSession
{
    FWeakObjectPtr Controller, Station, Component;
    std::wstring Database;
    Talk::FOffers Offers = nullptr;
    Talk::FChoose Choose = nullptr;
    std::wstring Words;
    FVector Start;
    double StartTime = 0;
    std::vector<FGuid> Nodes;
};
static std::list<FSession> Sessions;

static FSession* FindSession(const UObject* Component)
{
    for (auto& Session : Sessions)
        if (Session.Component.Get() == Component)
            return &Session;
    return nullptr;
}

static UObject* GetComponent(AFortPlayerControllerAthena* Controller)
{
    static const UClass* Class = nullptr;
    if (!Class)
        Class = FindClass("FortPlayerConversationComponent");
    if (!Class)
        return nullptr;
    for (AActor* Owner : { (AActor*)Controller, (AActor*)Controller->PlayerState, (AActor*)Controller->MyFortPawn })
        if (auto Component = Owner ? (UObject*)Owner->GetComponentByClass(Class) : nullptr)
            return Component;
    return nullptr;
}

static void AddComponent(AFortPlayerControllerAthena* Controller)
{
    static auto Class = FindObject<UClass>(L"/FortniteConversation/Conversation/FortPlayerConversationComponent.FortPlayerConversationComponent_C");
    auto Function = Class ? Controller->GetFunction("AddComponentByClass") : nullptr;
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
    Params.Class = Class;
    Params.Transform[3] = 1.0;
    Params.Transform[8] = Params.Transform[9] = Params.Transform[10] = 1.0;
    if (Function)
        Controller->ProcessEvent(Function, &Params);
    Controller->ForceNetUpdate();
    Bots::Log("[Talk] %s had no conversation component: %s\n", NameOf(Controller).c_str(), !Class ? "its class is NOT in this build" : Params.Result ? "added" : "NOT added");
}

static void CheckPlayers()
{
    static double NextTime = 0;
    static std::vector<FWeakObjectPtr> Checked;
    auto Time = Now();
    auto GameMode = (AFortGameMode*)UWorld::GetWorld()->AuthorityGameMode;
    if (Time < NextTime || !GameMode)
        return;
    NextTime = Time + 3.0;
    for (auto& Player : GameMode->AlivePlayers)
    {
        auto Controller = (AFortPlayerControllerAthena*)Player;
        if (!Controller || !Controller->MyFortPawn)
            continue;
        bool bKnown = false;
        for (auto& Known : Checked)
            bKnown |= Known.Get() == Controller;
        if (bKnown)
            continue;
        Checked.push_back(FWeakObjectPtr(Controller));
        if (auto Component = GetComponent(Controller))
            Bots::Log("[Talk] %s is ready for the game's conversation screen (%s)\n", NameOf(Controller).c_str(), NameOf(Component->Class).c_str());
        else
            AddComponent(Controller);
    }
}

static UObject* GetStationComponent(AActor* Station)
{
    static const UClass* Class = nullptr;
    if (!Class)
        Class = FindClass("FortNonPlayerConversationParticipantComponent");
    return Class ? (UObject*)Station->GetComponentByClass(Class) : nullptr;
}

static int32 GetTag(UObject* Component, const char* Name, const wchar_t* Otherwise)
{
    auto Tag = Field<int32>(Component, Name);
    return Tag && *Tag ? *Tag : (int32)FName(Otherwise).ComparisonIndex;
}

static void SetActive(UObject* Component, int32 Active)
{
    if (auto Current = Field<int32>(Component, "ConversationsActive"))
        *Current = Active;
    if (auto Function = Component->GetFunction("ClientUpdateConversations"))
        Component->ProcessEvent(Function, &Active);
}

static std::wstring PathOf(const UObject* Object)
{
    if (!Object || !Object->Outer)
        return L"";
    std::string Path = std::string(Object->Outer->Name.ToString().c_str()) + "." + Object->Name.ToString().c_str();
    return std::wstring(Path.begin(), Path.end());
}

static FRawArray ToArray(const std::wstring& Text)
{
    return { Text.c_str(), (int32)Text.size() + 1, (int32)Text.size() + 1 };
}

template <typename T>
static FRawArray ToArray(const std::vector<T>& List)
{
    return { List.data(), (int32)List.size(), (int32)List.size() };
}

struct FCard
{
    std::list<std::wstring> Texts;
    std::vector<FPair> Extra, Parameters;

    void Add(std::vector<FPair>& Where, const wchar_t* Name, const std::wstring& Value)
    {
        Texts.push_back(Name);
        auto Key = ToArray(Texts.back());
        Texts.push_back(Value);
        Where.push_back({ Key, ToArray(Texts.back()) });
    }
};

static const FLine* PickLine(FDatabase& Database, int32 EntryTag, bool bAfter)
{
    std::vector<const FLine*> Own, Common;
    for (auto& Line : Database.LinesByEntry)
        if (Line.first == EntryTag && Line.second.bAfter == bAfter)
            Own.push_back(&Line.second);
    for (auto& Line : Database.Lines)
        if (Line.bAfter == bAfter)
            Common.push_back(&Line);
    auto& From = Own.empty() ? Common : Own;
    if (From.empty())
        return bAfter ? PickLine(Database, EntryTag, false) : nullptr;
    return From[std::uniform_int_distribution<size_t>(0, From.size() - 1)(Rng)];
}

static bool Send(FSession& Session, bool bAfter)
{
    auto Controller = (AFortPlayerControllerAthena*)Session.Controller.Get();
    auto Station = (AActor*)Session.Station.Get();
    auto Component = (UObject*)Session.Component.Get();
    if (!Controller || !Station || !Component)
        return false;
    auto Update = Component->GetFunction("ClientUpdateConversation");
    if (!Update)
        return false;

    auto& Database = GetDatabase(Session.Database.c_str());
    auto StationComponent = GetStationComponent(Station);
    int32 NpcTag = GetTag(StationComponent, "SelfParticipantTag", L"Conversation.Participant.NPC");
    int32 PlayerTag = GetTag(StationComponent, "InteractorParticipantTag", L"Conversation.Participant.Player");
    static FText Empty = UKismetTextLibrary::Conv_StringToText(FString(L""));

    std::vector<Talk::FOption> Options;
    Session.Offers(Controller, Station, Options);

    std::list<FCard> Cards;
    std::vector<FChoiceEntry> Entries;
    Session.Nodes.clear();
    size_t NextNode = 0;
    for (size_t i = 0; i < Options.size(); i++)
    {
        auto& Option = Options[i];
        while (NextNode < Database.Choices.size() && Database.Choices[NextNode].Kind != Option.Kind)
            NextNode++;
        if (NextNode >= Database.Choices.size())
            break;
        auto& Choice = Database.Choices[NextNode++];

        Cards.emplace_back();
        auto& Card = Cards.back();
        bool bStock = Option.Kind != Talk::EKind::Sell || Option.Stock > 0;
        bool bItem = Option.Kind == Talk::EKind::Sell || Option.Kind == Talk::EKind::Upgrade;
        if (bItem)
        {
            Card.Add(Card.Extra, L"Type", Option.Kind == Talk::EKind::Upgrade ? L"UpgradeItem" : L"SellItem");
            Card.Add(Card.Extra, L"cost", std::to_wstring(Option.Cost));
            Card.Add(Card.Extra, L"item", PathOf(Option.Item));
        }
        if (Option.Kind == Talk::EKind::Upgrade)
        {
            Card.Add(Card.Extra, L"currentitem", PathOf(Option.Item));
            Card.Add(Card.Extra, L"upgradetoitem", PathOf(Option.Next));
            if (!Option.bAfford)
                Card.Add(Card.Extra, L"cannotupgradereason", L"EFortWeaponUpgradeInteractionResult::NotEnoughResources");
        }
        else if (bItem)
        {
            Card.Add(Card.Extra, L"stacksize", std::to_wstring(Option.Count));
            Card.Add(Card.Extra, L"remaining", std::to_wstring((std::max)(0, Option.Stock)));
            if (!bStock || !Option.bAfford)
                Card.Add(Card.Extra, L"cannotpurchasereason", bStock ? L"0" : L"1");
        }
        Card.Add(Card.Parameters, L"option", std::to_wstring(i));

        FChoiceEntry Entry;
        memset(&Entry, 0, sizeof(Entry));
        Entry.Text = Choice.bText ? Choice.Text : Empty;
        memcpy(Entry.Tags, Choice.Tags, sizeof(Entry.Tags));
        Entry.Type = bStock && Option.bAfford ? 1 : 2;
        Entry.Reference.Node = Choice.Node;
        Entry.Reference.Parameters = ToArray(Card.Parameters);
        Entry.ExtraData = ToArray(Card.Extra);
        Entries.push_back(Entry);
        Session.Nodes.push_back(Choice.Node);
    }

    std::vector<FParticipant> Participants = { { Station, NpcTag, 0 }, { (AActor*)Controller->MyFortPawn, PlayerTag, 0 } };
    auto EntryTag = Field<int32>(StationComponent, "ConversationEntryTag");
    auto Line = PickLine(Database, EntryTag ? *EntryTag : 0, bAfter);

    FPayload Payload;
    memset(&Payload, 0, sizeof(Payload));
    Payload.Speaker = NpcTag;
    Payload.SpeakerName = Empty;
    Payload.Text = Line ? Line->Text : Session.Words.empty() ? Empty : UKismetTextLibrary::Conv_StringToText(FString(Session.Words.c_str()));
    if (auto GetName = StationComponent ? StationComponent->GetFunction("GetParticipantDisplayName") : nullptr)
    {
        FText Name = Empty;
        StationComponent->ProcessEvent(GetName, &Name);
        if (*(void**)&Name)
            Payload.SpeakerName = Name;
    }
    Payload.Participants = ToArray(Participants);
    if (!Entries.empty())
        Payload.Node = Entries[0].Reference.Node;
    Payload.Choices = ToArray(Entries);

    if (!bAfter)
    {
        if (auto Function = Component->GetFunction("ClientStartConversation"))
            Component->ProcessEvent(Function, &PlayerTag);
        auto List = ToArray(Participants);
        if (auto Function = Component->GetFunction("ClientUpdateParticipants"))
            Component->ProcessEvent(Function, &List);
        SetActive(Component, 1);
    }
    Component->ProcessEvent(Update, &Payload);

    static int32 Logged = 0;
    if (Logged++ < 12)
        Bots::Log("[Talk] %s at %s: %d of %d offers sent%s\n", NameOf(Controller).c_str(), NameOf(Station).c_str(), (int)Entries.size(), (int)Options.size(), bAfter ? " again" : "");
    return true;
}

static void End(const UObject* Component, const char* Why)
{
    for (auto It = Sessions.begin(); It != Sessions.end(); ++It)
        if (It->Component.Get() == Component)
        {
            Sessions.erase(It);
            break;
        }
    if (Component)
        SetActive((UObject*)Component, 0);
    static int32 Logged = 0;
    if (Logged++ < 12)
        Bots::Log("[Talk] Closed: %s\n", Why);
}

// Client choices

enum class ERequest
{
    Start,
    Choose,
    Abort,
    Tick
};

struct FRequest
{
    ERequest Kind;
    UObject* Component = nullptr;
    const FReference* Choice = nullptr;
    FSession* Session = nullptr;
    bool bResult = false;
};

static void HandleChoice(UObject* Component, const FReference& Choice)
{
    auto Session = FindSession(Component);
    if (!Session)
        return;
    int32 Option = -1;
    auto Parameters = (const FPair*)Choice.Parameters.Data;
    for (int32 i = 0; i < Choice.Parameters.Num && i < 16; i++)
        if (Parameters[i].Name.Data && Parameters[i].Value.Data && !_wcsicmp((const wchar_t*)Parameters[i].Name.Data, L"option"))
            Option = _wtoi((const wchar_t*)Parameters[i].Value.Data);
    if (Option < 0)
        for (size_t i = 0; i < Session->Nodes.size(); i++)
            if (!memcmp(&Session->Nodes[i], &Choice.Node, sizeof(FGuid)))
                Option = (int32)i;
    Bots::Log("[Talk] %s picked option %d\n", NameOf(Session->Controller.Get()).c_str(), Option);
    if (Option < 0 || Option >= (int32)Session->Nodes.size())
        return End(Component, "the choice isn't one of the offers (the exit button)");

    auto Controller = (AFortPlayerControllerAthena*)Session->Controller.Get();
    auto Station = (AActor*)Session->Station.Get();
    if (!Controller || !Station || !Controller->MyFortPawn || !Bots::IsAlivePawn(Controller->MyFortPawn))
        return End(Component, "gone");
    if (!Session->Choose(Controller, Station, Option) || !Send(*Session, true))
        End(Component, "done");
}

static void HandleTick()
{
    CheckPlayers();
    static double NextTime = 0;
    auto Time = Now();
    if (Time < NextTime)
        return;
    NextTime = Time + 0.2;
    for (auto& Session : Sessions)
    {
        auto Controller = (AFortPlayerControllerAthena*)Session.Controller.Get();
        auto Pawn = Controller ? Controller->MyFortPawn : nullptr;
        bool bGone = !Pawn || !Session.Station.Get() || !Bots::IsAlivePawn(Pawn);
        if (bGone || (Pawn->K2_GetActorLocation() - Session.Start).Magnitude() > 350.0)
            return End((UObject*)Session.Component.Get(), bGone ? "the player or the station is gone" : "the player walked away");
    }
}

static void Handle(FRequest& Request)
{
    if (Request.Kind == ERequest::Tick)
        HandleTick();
    else if (Request.Kind == ERequest::Abort)
        End(Request.Component, "by the player");
    else if (Request.Kind == ERequest::Choose)
        HandleChoice(Request.Component, *Request.Choice);
    else
        Request.bResult = Send(*Request.Session, false);
}

static bool Guarded(FRequest& Request)
{
    static int Faults = 0;
    bool bOk = true;
    GCrashGuardDepth++;
    __try
    {
        Handle(Request);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        bOk = false;
    }
    GCrashGuardDepth--;
    if (!bOk && Faults++ < 5)
        Bots::Log("[Talk] Request %d faulted (%d)\n", (int)Request.Kind, Faults);
    return bOk;
}

static void (*AdvanceOG)(UObject*, FFrame&) = nullptr;
static void Advance(UObject* Context, FFrame& Stack)
{
    if (!FindSession(Context) || !Stack.Locals)
        return AdvanceOG(Context, Stack);
    FRequest Request{ ERequest::Choose, Context, (const FReference*)Stack.Locals };
    Guarded(Request);
}

static void (*AbortOG)(UObject*, FFrame&) = nullptr;
static void Abort(UObject* Context, FFrame& Stack)
{
    if (!FindSession(Context))
        return AbortOG(Context, Stack);
    FRequest Request{ ERequest::Abort, Context };
    Guarded(Request);
}

static void (*AbortWithOG)(UObject*, FFrame&) = nullptr;
static void AbortWith(UObject* Context, FFrame& Stack)
{
    if (!FindSession(Context))
        return AbortWithOG(Context, Stack);
    FRequest Request{ ERequest::Abort, Context };
    Guarded(Request);
}

static void Install(UObject* Component)
{
    static bool bDone = false;
    if (bDone)
        return;
    bDone = true;
    auto AdvanceFunction = Component->GetFunction("ServerAdvanceConversation");
    auto AbortFunction = Component->GetFunction("RequestServerAbortConversation");
    auto AbortWithFunction = Component->GetFunction("RequestServerAbortConversationWithParticipant");
    if (AdvanceFunction)
        Hooking::ExecHook(AdvanceFunction, Advance, AdvanceOG);
    if (AbortFunction)
        Hooking::ExecHook(AbortFunction, Abort, AbortOG);
    if (AbortWithFunction)
        Hooking::ExecHook(AbortWithFunction, AbortWith, AbortWithOG);
    Bots::Log("[Talk] %s: choices %s, leaving %s / %s\n", NameOf(Component).c_str(), AdvanceFunction ? "hooked" : "NOT FOUND", AbortFunction ? "hooked" : "NOT FOUND",
              AbortWithFunction ? "hooked" : "NOT FOUND");
}

bool Talk::Start(AActor* PlayerController, AActor* Station, const wchar_t* Database, FOffers Offers, FChoose Choose, const wchar_t* Words)
{
    auto Controller = (AFortPlayerControllerAthena*)PlayerController;
    if (!Controller || !Station || !Controller->MyFortPawn || !Bots::IsAlivePawn(Controller->MyFortPawn))
        return false;
    auto Component = GetComponent(Controller);
    if (!Component)
    {
        static bool bLogged = false;
        if (!bLogged)
            Bots::Log("[Talk] %s has NO conversation component: the game's screen can't open\n", NameOf(Controller).c_str());
        bLogged = true;
        return false;
    }
    Install(Component);

    if (auto Old = FindSession(Component))
    {
        if (Now() - Old->StartTime < 0.5)
            return true;
        End(Component, "opened again");
    }

    FSession Session;
    Session.Controller = FWeakObjectPtr(Controller);
    Session.Station = FWeakObjectPtr(Station);
    Session.Component = FWeakObjectPtr(Component);
    Session.Database = Database;
    Session.Offers = Offers;
    Session.Choose = Choose;
    Session.Words = Words;
    Session.Start = Controller->MyFortPawn->K2_GetActorLocation();
    Session.StartTime = Now();
    Sessions.push_back(Session);

    FRequest Request{ ERequest::Start, Component, nullptr, &Sessions.back() };
    if (Guarded(Request) && Request.bResult)
        return true;
    End(Component, "it didn't open");
    return false;
}

void Talk::Tick()
{
    static int Faults = 0;
    if (Faults >= 5 || !UWorld::GetWorld())
        return;
    FRequest Request{ ERequest::Tick };
    Faults += !Guarded(Request);
}
