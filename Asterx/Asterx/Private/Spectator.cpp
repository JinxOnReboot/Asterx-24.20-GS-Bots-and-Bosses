#include "pch.h"
#include "../Public/Spectator.h"
#include "../Public/SlowMotion.h"
#include "../Public/Bots.h"
#include "../Public/Configuration.h"
#include "../Public/Arena.h"
#include "../Plugins/CrashReporter/Public/CrashReporter.h"
#include "../../FortniteGame/Public/FortGameMode.h"
#include "../../FortniteGame/Public/FortPlayerControllerAthena.h"
#include <algorithm>
#include <string>
#include <vector>

struct FViewer
{
    FWeakObjectPtr Controller;
    FWeakObjectPtr DeadPawn;
    FWeakObjectPtr Target;
    FWeakObjectPtr Next;
    FVector DeathLocation;
    double DeathTime = 0;
    double StartAt = 0;
    double NextAt = 0;
    double NextCheck = 0;
    double ResendUntil = 0;
    double NextResend = 0;
    double NextCycle = 0;
    bool bStarted = false;
};

static std::vector<FViewer> Viewers;
static bool bMatchEnded = false;
static int32 MostPlayers = 0;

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

static FViewer* FindViewer(const AActor* Controller)
{
    for (auto& Viewer : Viewers)
        if (Viewer.Controller.Get() == Controller)
            return &Viewer;
    return nullptr;
}

bool Spectator::IsWatching(const AActor* PlayerController)
{
    auto Viewer = FindViewer(PlayerController);
    return Viewer && Viewer->bStarted;
}

static AFortPlayerStateAthena* GetPawnState(AActor* Pawn)
{
    return Pawn ? (AFortPlayerStateAthena*)((AFortPlayerPawnAthena*)Pawn)->PlayerState : nullptr;
}

static std::vector<AActor*> GetCandidates()
{
    std::vector<AActor*> Pawns;
    for (auto& Player : GetGameMode()->AlivePlayers)
        if (auto Pawn = Player ? (AActor*)((AFortPlayerControllerAthena*)Player)->MyFortPawn : nullptr)
            if (Bots::IsAlivePawn(Pawn))
                Pawns.push_back(Pawn);
    Bots::GetAlivePawns(Pawns, false);
    return Pawns;
}

static AActor* PickTarget(FViewer& Viewer, AFortPlayerControllerAthena* Controller)
{
    auto PlayerState = Controller->PlayerState;
    auto From = Viewer.DeathLocation;
    if (auto Old = GetWeak(Viewer.Target))
        From = Old->K2_GetActorLocation();

    AActor* Best = nullptr;
    double BestScore = 1e18;
    for (auto Pawn : GetCandidates())
    {
        auto TargetState = GetPawnState(Pawn);
        double Score = (Pawn->K2_GetActorLocation() - From).Magnitude();
        if (PlayerState && TargetState && TargetState->TeamIndex == PlayerState->TeamIndex)
            Score -= 1e9;
        if (Score < BestScore)
        {
            BestScore = Score;
            Best = Pawn;
        }
    }
    return Best;
}

static void SendViewTarget(AFortPlayerControllerAthena* Controller, AActor* Pawn)
{
    auto Function = Controller->GetFunction("ClientSetViewTarget");
    if (!Function)
        return;
    struct
    {
        AActor* Target;
        float BlendTime;
        uint8 BlendFunction;
        uint8 Padding[3];
        float BlendExp;
        uint8 bLockOutgoing;
        uint8 Padding2[0x23];
    } Params{};
    Params.Target = Pawn;
    Controller->ProcessEvent(Function, &Params);
}

static void SendEndOfMatch(AFortPlayerControllerAthena* Controller)
{
    auto PlayerState = Controller->PlayerState;
    if (!FConfiguration::bEndOfMatchScreen || !PlayerState)
        return;
    int32 Kills = PlayerState->HasKillScore() ? PlayerState->KillScore : PlayerState->Kills;

    struct
    {
        int32 Place, TotalPlayers;
    } Team{ PlayerState->HasPlace() ? PlayerState->Place : 0, MostPlayers };
    struct
    {
        FString Texts[4];
        int32 Stats[20];
        uint8 More[0x44];
        bool bValid;
        uint8 Padding[3];
        FString Faction;
    } Match{};
    static_assert(sizeof(Match) == 0xE8, "FAthenaMatchStats");
    Match.Stats[3] = Kills;
    Match.Stats[8] = PlayerState->TeamIndex;
    Match.bValid = true;
    struct
    {
        bool bSuccess;
        uint8 Padding[7];
        uint8 Rewards[0x38];
        float Multiplier;
        uint8 Padding2[4];
    } End{};
    static_assert(sizeof(End) == 0x48, "ClientSendEndBattleRoyaleMatchForPlayer");
    End.bSuccess = true;
    End.Multiplier = 1.f;

    int32 Sent = 0;
    auto Call = [&](const char* Name, void* Params)
    {
        if (auto Function = Controller->GetFunction(Name))
        {
            Controller->ProcessEvent(Function, Params);
            Sent++;
        }
    };
    Call("ClientSendTeamStatsForPlayer", &Team);
    Call("ClientSendMatchStatsForPlayer", &Match);
    Call("ClientSendEndBattleRoyaleMatchForPlayer", &End);
    Bots::Log("[Spectate] Result sent to %s: place %d of %d, %d eliminations (%d of 3 messages)\n", NameOf(Controller).c_str(), Team.Place, Team.TotalPlayers, Kills, Sent);
}

static void Watch(FViewer& Viewer, AFortPlayerControllerAthena* Controller, AActor* Pawn, const char* Why)
{
    static auto SpectatingName = FName(L"Spectating");
    auto Time = Now();
    auto TargetState = GetPawnState(Pawn);

    bool bNew = Viewer.Target.Get() != Pawn;
    Viewer.Target = FWeakObjectPtr(Pawn);
    Viewer.NextAt = 0;
    Viewer.Next = FWeakObjectPtr();
    if (bNew)
        Viewer.ResendUntil = Time + 8.0;
    Viewer.NextResend = Time + 1.5;

    if (!(Controller->StateName == SpectatingName))
        Controller->StateName = SpectatingName;
    if (!Viewer.bStarted)
        Controller->ClientGotoState(SpectatingName);
    Viewer.bStarted = true;

    static UFunction* SetViewTarget = Controller->GetFunction("SetViewTargetWithBlend");
    Controller->Call(SetViewTarget, Pawn, 0.f, (uint8)0, 0.f, false);
    if (Controller->HasLastSpectatorSyncLocation())
        Controller->LastSpectatorSyncLocation = Pawn->K2_GetActorLocation();

    if (auto PlayerState = Controller->PlayerState)
    {
        static auto Offset = PlayerState->GetOffset("SpectatingTarget");
        static auto OnRep = PlayerState->GetFunction("OnRep_SpectatingTarget");
        if (Offset != (uint32)-1 && TargetState != PlayerState)
        {
            *(FWeakObjectPtr*)(__int64(PlayerState) + Offset) = FWeakObjectPtr(TargetState);
            if (OnRep)
                PlayerState->ProcessEvent(OnRep, nullptr);
            PlayerState->ForceNetUpdate();
        }
    }

    if (bNew)
        Bots::Log("[Spectate] %s watches %s (%s), server view target %s\n", NameOf(Controller).c_str(), NameOf(TargetState).c_str(), Why, Controller->GetViewTarget() == Pawn ? "ok" : "not set");
}

static void Cycle(AFortPlayerControllerAthena* Controller, int Step)
{
    auto Viewer = FindViewer(Controller);
    if (!Viewer || !Viewer->bStarted || Now() < Viewer->NextCycle)
        return;
    Viewer->NextCycle = Now() + 0.15;
    auto Pawns = GetCandidates();
    if (Pawns.empty())
        return;

    int Index = -1;
    for (int i = 0; i < (int)Pawns.size(); i++)
        if (Pawns[i] == Viewer->Target.Get())
            Index = i;
    int Count = (int)Pawns.size();
    Index = Index < 0 ? 0 : (Index + Step + Count) % Count;
    Watch(*Viewer, Controller, Pawns[Index], Step > 0 ? "next" : "previous");
}

static void HandlePlayerDied(AActor* PlayerController, AActor* KillerPawn)
{
    auto Controller = (AFortPlayerControllerAthena*)PlayerController;
    if (!FConfiguration::bSpectateAfterDeath || !Controller || FindViewer(Controller))
        return;

    static auto CanSpectateBotOffset = Controller->GetOffset("bCanSpectateBot");
    if (CanSpectateBotOffset != (uint32)-1)
        *(bool*)(__int64(Controller) + CanSpectateBotOffset) = true;

    auto Pawn = Controller->Pawn ? Controller->Pawn : Controller->MyFortPawn;
    FViewer Viewer;
    Viewer.Controller = FWeakObjectPtr(Controller);
    Viewer.DeadPawn = FWeakObjectPtr(Pawn);
    Viewer.DeathLocation = Pawn ? Pawn->K2_GetActorLocation() : FVector();
    Viewer.DeathTime = Now();
    Viewer.StartAt = Viewer.DeathTime + FConfiguration::SpectateDelay;
    if (KillerPawn && KillerPawn != Pawn)
        Viewer.Next = FWeakObjectPtr(KillerPawn);
    Viewers.push_back(Viewer);
    Bots::Log("[Spectate] %s is out (killer: %s), spectating in %.0fs\n", NameOf(Controller).c_str(), NameOf(GetPawnState(KillerPawn)).c_str(), (double)FConfiguration::SpectateDelay);
}

static void HandleElimination(AActor* VictimPawn, AActor* KillerPawn)
{
    if (!VictimPawn)
        return;
    for (auto& Viewer : Viewers)
    {
        if (Viewer.bStarted && Viewer.Target.Get() == VictimPawn)
        {
            Viewer.Next = KillerPawn && KillerPawn != VictimPawn ? FWeakObjectPtr(KillerPawn) : FWeakObjectPtr();
            Viewer.NextAt = Now() + FConfiguration::SpectateSwitchDelay;
        }
        else if (Viewer.Next.Get() == VictimPawn)
            Viewer.Next = KillerPawn ? FWeakObjectPtr(KillerPawn) : FWeakObjectPtr();
    }
}

static void HandleMatchEnded(AActor* WinnerPawn, uint8 Team)
{
    if (bMatchEnded)
        return;
    bMatchEnded = true;
    for (auto& Pawn : GetCandidates())
        if (auto State = GetPawnState(Pawn); !WinnerPawn && State && State->TeamIndex == Team)
            WinnerPawn = Pawn;

    for (auto& Viewer : Viewers)
    {
        auto Controller = GetWeak<AFortPlayerControllerAthena>(Viewer.Controller);
        if (!Controller || !Controller->PlayerState)
            continue;
        if (Viewer.bStarted && WinnerPawn)
            Watch(Viewer, Controller, WinnerPawn, "winner");

        if (Controller->PlayerState->TeamIndex == Team)
        {
            if (Controller->PlayerState->HasPlace())
            {
                Controller->PlayerState->Place = 1;
                Controller->PlayerState->OnRep_Place();
            }
            Controller->ClientNotifyTeamWon(WinnerPawn, (UObject*)nullptr, (uint8)0);
        }
    }
    if (!Viewers.empty())
        Bots::Log("[Spectate] Match over, %d spectators get the end screen\n", (int)Viewers.size());
}

static void TickViewer(FViewer& Viewer, AFortPlayerControllerAthena* Controller, double Time)
{
    auto Target = GetWeak(Viewer.Target);
    bool bTargetAlive = Target && Bots::IsAlivePawn(Target);

    if (!Viewer.bStarted)
    {
        if (Time < Viewer.StartAt)
            return;

        auto& Alive = GetGameMode()->AlivePlayers;
        for (int i = Alive.Num() - 1; i >= 0; i--)
            if (Alive[i] == Controller)
            {
                Alive.Remove(i);
                Bots::Log("[Spectate] %s was still listed as alive, removed\n", NameOf(Controller).c_str());
            }

        auto Next = GetWeak(Viewer.Next);
        auto Pawn = Next && Bots::IsAlivePawn(Next) ? Next : PickTarget(Viewer, Controller);
        if (Pawn)
        {
            SendEndOfMatch(Controller);
            Watch(Viewer, Controller, Pawn, Pawn == Next ? "killer" : "closest");
        }
        else
            Viewer.StartAt = Time + 1.0;
        return;
    }

    if (!bTargetAlive)
    {
        if (bMatchEnded)
            return;
        if (Viewer.NextAt <= 0)
            Viewer.NextAt = Time + (Target ? FConfiguration::SpectateSwitchDelay : 0.0);
        if (Time < Viewer.NextAt)
            return;
        auto Next = GetWeak(Viewer.Next);
        bool bKiller = Next && Bots::IsAlivePawn(Next);
        if (auto Pawn = bKiller ? Next : PickTarget(Viewer, Controller))
            Watch(Viewer, Controller, Pawn, bKiller ? "its killer" : "closest");
        else
            Viewer.NextAt = Time + 1.0;
        return;
    }

    if (Time < Viewer.NextCheck)
        return;
    Viewer.NextCheck = Time + 0.5;
    if (Controller->HasLastSpectatorSyncLocation())
        Controller->LastSpectatorSyncLocation = Target->K2_GetActorLocation();

    if (Controller->GetViewTarget() != Target)
        Watch(Viewer, Controller, Target, "again");
    static auto SpectatingName = FName(L"Spectating");
    if (!(Controller->StateName == SpectatingName))
    {
        Controller->StateName = SpectatingName;
        Controller->ClientGotoState(SpectatingName);
        SendViewTarget(Controller, Target);
    }
    if (Time < Viewer.ResendUntil && Time >= Viewer.NextResend)
    {
        Viewer.NextResend = Time + 1.5;
        SendViewTarget(Controller, Target);
    }
}

static void TickAll()
{
    auto Time = Now();
    for (size_t i = 0; i < Viewers.size();)
    {
        auto Controller = GetWeak<AFortPlayerControllerAthena>(Viewers[i].Controller);
        bool bLeft = !Controller || !Controller->PlayerState;
        auto Pawn = bLeft ? nullptr : (AActor*)Controller->MyFortPawn;
        bool bAlive = Pawn && Time - Viewers[i].DeathTime > 1.0 && Bots::IsAlivePawn(Pawn);
        if (bLeft || bAlive)
        {
            Bots::Log("[Spectate] A spectator %s\n", bLeft ? "left" : "is back in the game");
            Viewers.erase(Viewers.begin() + i);
            continue;
        }
        TickViewer(Viewers[i], Controller, Time);
        i++;
    }
}

static int Faults = 0;

static void LogFault(const char* Where)
{
    if (Faults++ < 5)
        Bots::Log("[Spectate] %s faulted (%d)\n", Where, Faults);
}

enum class EEvent
{
    PlayerDied,
    Elimination,
    MatchEnded
};

static void GuardedEvent(EEvent Event, AActor* First, AActor* Second, uint8 Team)
{
    if (!FConfiguration::bSpectateAfterDeath)
        return;
    bool bOk = true;
    GCrashGuardDepth++;
    __try
    {
        if (Event == EEvent::PlayerDied)
            HandlePlayerDied(First, Second);
        else if (Event == EEvent::Elimination)
            HandleElimination(First, Second);
        else
            HandleMatchEnded(First, Team);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        bOk = false;
    }
    GCrashGuardDepth--;
    if (!bOk)
        LogFault("A spectate event");
}

void Spectator::OnPlayerDied(AActor* PlayerController, AActor* KillerPawn)
{
    GuardedEvent(EEvent::PlayerDied, PlayerController, KillerPawn, 0);
}

void Spectator::OnElimination(AActor* VictimPawn, AActor* KillerPawn)
{
    GuardedEvent(EEvent::Elimination, VictimPawn, KillerPawn, 0);
}

void Spectator::OnMatchEnded(AActor* WinnerPawn, uint8 Team)
{
    SlowMotion::OnVictory();
    Arena::OnVictory(Team);
    GuardedEvent(EEvent::MatchEnded, WinnerPawn, nullptr, Team);
}

void Spectator::Tick()
{
    if (!FConfiguration::bSpectateAfterDeath)
        return;

    static bool bHooked = false;
    if (!bHooked)
    {
        auto GameMode = GetGameMode();
        if (!GameMode || !GameMode->GameState)
            return;
        bHooked = true;
        Hook();
    }
    MostPlayers = (std::max)(MostPlayers, Bots::GetTotalPlayersLeft());
    if (Viewers.empty())
        return;

    bool bOk = true;
    GCrashGuardDepth++;
    __try
    {
        TickAll();
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        bOk = false;
    }
    GCrashGuardDepth--;
    if (!bOk)
        LogFault("Spectating");
}

// Client requests

static void HandleSpectateActor(AFortPlayerControllerAthena* Controller, AActor* Actor)
{
    auto Viewer = FindViewer(Controller);
    static auto PawnClass = FindClass("FortPlayerPawn");
    if (!Viewer || !Actor || !Actor->IsA(PawnClass) || !Bots::IsAlivePawn(Actor))
        return;
    Watch(*Viewer, Controller, Actor, "asked by the game");
}

static void GuardedRequest(AFortPlayerControllerAthena* Controller, AActor* Actor, int Step)
{
    bool bOk = true;
    GCrashGuardDepth++;
    __try
    {
        if (Step)
            Cycle(Controller, Step);
        else
            HandleSpectateActor(Controller, Actor);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        bOk = false;
    }
    GCrashGuardDepth--;
    if (!bOk)
        LogFault("A spectate request");
}

static void (*ServerViewNextPlayerOG)(UObject*, FFrame&) = nullptr;
static void (*ServerViewPrevPlayerOG)(UObject*, FFrame&) = nullptr;

static void ServerSpectateActor(UObject* Context, FFrame& Stack)
{
    AActor* Actor = nullptr;
    uint32 bAllowStateChange = 0;
    Stack.StepCompiledIn(&Actor);
    Stack.StepCompiledIn(&bAllowStateChange);
    Stack.IncrementCode();
    GuardedRequest((AFortPlayerControllerAthena*)Context, Actor, 0);
}

static void ServerViewNextPlayer(UObject* Context, FFrame& Stack)
{
    if (!Spectator::IsWatching((AActor*)Context))
        return ServerViewNextPlayerOG(Context, Stack);
    Stack.IncrementCode();
    GuardedRequest((AFortPlayerControllerAthena*)Context, nullptr, 1);
}

static void ServerViewPrevPlayer(UObject* Context, FFrame& Stack)
{
    if (!Spectator::IsWatching((AActor*)Context))
        return ServerViewPrevPlayerOG(Context, Stack);
    Stack.IncrementCode();
    GuardedRequest((AFortPlayerControllerAthena*)Context, nullptr, -1);
}

void Spectator::Hook()
{
    auto GameMode = GetGameMode();
    if (GameMode->HasbAllowSpectateAfterDeath())
        GameMode->bAllowSpectateAfterDeath = true;

    auto Default = AFortPlayerControllerAthena::GetDefaultObj();
    auto SpectateActor = Default->GetFunction("ServerSpectateActor");
    auto Next = Default->GetFunction("ServerViewNextPlayer");
    auto Previous = Default->GetFunction("ServerViewPrevPlayer");
    Hooking::ExecHook(SpectateActor, ServerSpectateActor);
    Hooking::ExecHook(Next, ServerViewNextPlayer, ServerViewNextPlayerOG);
    Hooking::ExecHook(Previous, ServerViewPrevPlayer, ServerViewPrevPlayerOG);
    Bots::Log("[Spectate] Ready (allowed by the game mode: %s, requests hooked: %d of 3)\n", GameMode->HasbAllowSpectateAfterDeath() ? "yes" : "no such setting",
              (SpectateActor != nullptr) + (Next != nullptr) + (Previous != nullptr));
}
