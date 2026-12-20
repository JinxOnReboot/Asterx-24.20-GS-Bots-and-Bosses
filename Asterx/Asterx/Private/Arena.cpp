#include "pch.h"
#include "../Public/Arena.h"
#include "../Public/Bots.h"
#include "../Public/Configuration.h"
#include "../Public/Console.h"
#include "../Public/Overlay.h"
#include "../Plugins/CrashReporter/Public/CrashReporter.h"
#include "../../FortniteGame/Public/BattleRoyaleGamePhaseLogic.h"
#include "../../FortniteGame/Public/FortGameMode.h"
#include "../../FortniteGame/Public/FortPlayerControllerAthena.h"
#include <algorithm>
#pragma comment(lib, "Advapi32.lib")
#include <map>
#include <share.h>
#include <string>
#include <vector>

static double Now()
{
    return UGameplayStatics::GetTimeSeconds(UWorld::GetWorld());
}

static AFortGameMode* GetGameMode()
{
    auto World = UWorld::GetWorld();
    return World ? (AFortGameMode*)World->AuthorityGameMode : nullptr;
}

// entry fee by division
struct FDivision
{
    int32 From, Fee;
};
static const FDivision Divisions[] = { { 0, 0 }, { 1000, 20 }, { 1500, 30 }, { 2500, 40 }, { 4000, 60 }, { 6000, 80 }, { 9000, 100 } };

static int32 GetFee(int32 Points)
{
    int32 Fee = 0;
    for (auto& Division : Divisions)
        if (Points >= Division.From)
            Fee = Division.Fee;
    return Fee;
}

// Saved points

static std::map<std::string, int32> Saved;
static bool bRead = false;

static std::wstring GetFile(const wchar_t* Name)
{
    HMODULE Module = nullptr;
    wchar_t Path[MAX_PATH]{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)&GetFile, &Module) || !GetModuleFileNameW(Module, Path, MAX_PATH))
        return L"";
    std::wstring Full = Path;
    return Full.substr(0, Full.find_last_of(L"\\/") + 1) + Name;
}

static std::wstring GetPointsFile()
{
    return GetFile(FConfiguration::bTournament ? L"Asterx-24.20-Tournament.txt" : L"Asterx-24.20-Arena.txt");
}

static std::string GetPc()
{
    wchar_t Guid[64]{};
    DWORD Size = sizeof(Guid);
    RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Cryptography", L"MachineGuid", RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, Guid, &Size);
    uint64_t Hash = 14695981039346656037ull;
    for (auto Letter = Guid; *Letter; Letter++)
        Hash = (Hash ^ (uint64_t)*Letter) * 1099511628211ull;
    char Text[24];
    sprintf_s(Text, "%016llx", Hash);
    return Text;
}

static void Read()
{
    if (bRead)
        return;
    bRead = true;
    auto Path = GetPointsFile();
    auto File = Path.empty() ? nullptr : _wfsopen(Path.c_str(), L"r", _SH_DENYNO);
    if (!File)
        return;
    char Line[512];
    while (fgets(Line, sizeof(Line), File))
    {
        std::string Text = Line;
        if (Text.rfind("#pc ", 0) == 0)
        {
            if (Text.compare(4, 16, GetPc()) == 0)
                continue;
            Bots::Log("[Arena] these points were made on another PC: starting from 0\n");
            Saved.clear();
            break;
        }
        auto Space = Text.find(' ');
        if (Space == std::string::npos)
            continue;
        auto Name = Text.substr(Space + 1);
        while (!Name.empty() && (Name.back() == '\n' || Name.back() == '\r'))
            Name.pop_back();
        if (!Name.empty())
            Saved[Name] = (std::max)(0, atoi(Text.c_str()));
    }
    fclose(File);
}

static void Write()
{
    auto Path = GetPointsFile();
    auto File = Path.empty() ? nullptr : _wfsopen(Path.c_str(), L"w", _SH_DENYNO);
    if (!File)
        return;
    fprintf(File, "#pc %s\n", GetPc().c_str());
    for (auto& Player : Saved)
        fprintf(File, "%d %s\n", Player.second, Player.first.c_str());
    fclose(File);
}

// Mode

void Arena::AskMode()
{
    if (FConfiguration::bAskMode && GetConsoleWindow())
    {
        const wchar_t* Question = L"\n\n   1 = ARENA\n\n   2 = TOURNAMENT\n";
        printf("%ls", Question);
        fflush(stdout);
        Console::Show(Question);
        if (auto Key = Console::AskKey(L"12", FConfiguration::AskModeTime))
            FConfiguration::bTournament = Key == L'2';
    }
    Console::Show(FConfiguration::bTournament ? L"\n\n   TOURNAMENT\n\n   Loading...\n" : L"\n\n   ARENA\n\n   Loading...\n");

    auto Path = GetFile(L"Asterx-24.20-Mode.txt");
    if (auto File = Path.empty() ? nullptr : _wfsopen(Path.c_str(), L"w", _SH_DENYNO))
    {
        fputs(FConfiguration::bTournament ? "2 tournament\n" : "1 arena\n", File);
        fclose(File);
    }
}

void Arena::ShowReady()
{
    Console::Show(FConfiguration::bTournament ? L"\n\n   TOURNAMENT\n\n   Press F5 to join a game\n" : L"\n\n   ARENA\n\n   Press F5 to join a game\n");
}

// Current match

struct FEntrant
{
    FWeakObjectPtr Controller;
    std::string Name;
    size_t Places = 0;
    double NextSend = 0;
};
static std::vector<FEntrant> Entrants;
static bool bStarted = false, bWon = false;
static int32 MostPlayers = 0;

static std::string GetName(AFortPlayerControllerAthena* Controller)
{
    auto PlayerState = (AActor*)Controller->PlayerState;
    auto Function = PlayerState ? PlayerState->GetFunction("GetPlayerName") : nullptr;
    return Function ? std::string(PlayerState->Call<FString>(Function).ToString().c_str()) : std::string();
}

static void Show(FEntrant& Entrant, int32 Points = 0, int32 Count = 0, const wchar_t* Kind = L"-")
{
    auto Controller = (AActor*)Entrant.Controller.Get();
    if (!Controller)
        return;
    Overlay::Send(Controller, EOverlay::Score, std::to_wstring(Saved[Entrant.Name]) + L" " + std::to_wstring(Points) + L" " + std::to_wstring(Count) + L" " + Kind + (FConfiguration::bTournament ? L" tournament" : L" arena"));
    Entrant.NextSend = Now() + 20.0;
}

static void Add(FEntrant& Entrant, int32 Points, int32 Count, const wchar_t* Kind)
{
    int32 Before = Saved[Entrant.Name];
    int32 After = (std::max)(0, Before + Points);
    Saved[Entrant.Name] = After;
    Show(Entrant, After - Before, Count, Kind);
    Write();
    Bots::Log("[Arena] %+d points (%ls), %d now\n", After - Before, Kind, After);
}

static FEntrant* Find(const AActor* Controller)
{
    for (auto& Entrant : Entrants)
        if (Entrant.Controller.Get() == Controller)
            return &Entrant;
    return nullptr;
}

static void Enter(AFortPlayerControllerAthena* Controller)
{
    FEntrant Entrant;
    Entrant.Controller = FWeakObjectPtr(Controller);
    Entrant.Name = GetName(Controller);
    if (Entrant.Name.empty())
        return;
    Entrants.push_back(Entrant);
    if (int32 Fee = FConfiguration::bTournament ? 0 : GetFee(Saved[Entrant.Name]))
        Add(Entrants.back(), -Fee, 1, L"MatchEntryFee");
    else
        Show(Entrants.back());
}

static void TickMatch(double Time)
{
    auto GameMode = GetGameMode();
    if (!GameMode || !GameMode->GameState)
        return;
    auto Phase = (EAthenaGamePhase)GameMode->GameState->GamePhase;
    if (Phase < EAthenaGamePhase::Aircraft)
        return;
    if (!bStarted)
    {
        bStarted = true;
        Read();
        Bots::Log("[Arena] mode: %s\n", FConfiguration::bTournament ? "tournament" : "arena");
    }
    if (!FConfiguration::bArenaPoints)
        return;

    for (auto& Player : GameMode->AlivePlayers)
        if (Player && Player->IsA<AFortPlayerControllerAthena>() && ((AFortPlayerControllerAthena*)Player)->PlayerState && !Find(Player))
            Enter((AFortPlayerControllerAthena*)Player);

    int32 Left = Bots::GetTotalPlayersLeft();
    MostPlayers = (std::max)(MostPlayers, Left);
    constexpr size_t Count = sizeof(FConfiguration::ArenaPlaces) / sizeof(FConfiguration::ArenaPlaces[0]);
    for (auto& Entrant : Entrants)
    {
        auto Controller = (AFortPlayerControllerAthena*)Entrant.Controller.Get();
        if (!Controller)
            continue;
        bool bAlive = Controller->MyFortPawn && Bots::IsAlivePawn(Controller->MyFortPawn);
        while (bAlive && !bWon && Phase >= EAthenaGamePhase::SafeZones && Entrant.Places < Count && Left > 0 && Left <= FConfiguration::ArenaPlaces[Entrant.Places])
        {
            int32 Place = FConfiguration::ArenaPlaces[Entrant.Places];
            int32 Points = FConfiguration::ArenaPlacePoints[Entrant.Places];
            Entrant.Places++;
            if (MostPlayers > Place)
                Add(Entrant, Points, Place, L"Placement");
        }
        if (Time >= Entrant.NextSend)
            Show(Entrant);
    }
}

enum class EEvent
{
    Tick,
    Elimination,
    Victory
};

static void Handle(EEvent Event, AActor* Controller, uint8 Team)
{
    if (Event == EEvent::Tick)
        return TickMatch(Now());
    if (Event == EEvent::Elimination)
    {
        if (auto Entrant = Find(Controller))
            Add(*Entrant, FConfiguration::ArenaElimination, 1, L"Eliminations");
        return;
    }
    if (bWon)
        return;
    bWon = true;
    for (auto& Entrant : Entrants)
    {
        auto Player = (AFortPlayerControllerAthena*)Entrant.Controller.Get();
        if (Player && Player->PlayerState && Player->PlayerState->TeamIndex == Team)
            Add(Entrant, FConfiguration::ArenaVictory, 1, L"Placement");
    }
}

static void Guarded(EEvent Event, AActor* Controller, uint8 Team)
{
    static int Faults = 0;
    if (Faults >= 5 || !UWorld::GetWorld())
        return;
    bool bOk = true;
    GCrashGuardDepth++;
    __try
    {
        Handle(Event, Controller, Team);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        bOk = false;
    }
    GCrashGuardDepth--;
    if (!bOk)
        Bots::Log("[Arena] Event %d faulted (%d)\n", (int)Event, ++Faults);
}

void Arena::OnElimination(AActor* KillerController)
{
    if (FConfiguration::bArenaPoints && KillerController)
        Guarded(EEvent::Elimination, KillerController, 0);
}

void Arena::OnVictory(uint8 Team)
{
    if (FConfiguration::bArenaPoints)
        Guarded(EEvent::Victory, nullptr, Team);
}

void Arena::Tick()
{
    static double NextTime = 0;
    if (!UWorld::GetWorld())
        return;
    auto Time = Now();
    if (Time < NextTime)
        return;
    NextTime = Time + 0.5;
    Guarded(EEvent::Tick, nullptr, 0);
}
