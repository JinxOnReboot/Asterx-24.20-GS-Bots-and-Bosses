#include "pch.h"
#include "../Public/Client.h"
#include "../../../Asterx/Asterx/Public/Configuration.h"
#include "../Public/FortPlayerControllerAthena.h"
#include "../Public/FortPlaylistAthena.h"
#include "../Public/Overlay.h"
#include <share.h>
#include <string>

bool bEOREnabled = false;
bool bDisablePreEdits = false;
inline void* (*SelectResetOG)(void*) = nullptr;
inline void* (*SelectEditOG)(void*) = nullptr;
inline void (*PerformBuildingEditInteractionOG)(void*) = nullptr;
inline void (*CompleteBuildingEditInteraction)(void*) = nullptr;

void* SelectEdit(void* a1)
{
    void* result = SelectEditOG(a1);

    if (bEOREnabled)
        CompleteBuildingEditInteraction(a1);

    return result;
}

void* SelectReset(void* a1)
{
    void* result = SelectResetOG(a1);

    if (bEOREnabled)
        CompleteBuildingEditInteraction(a1);

    return result;
}
void PerformBuildingEditInteraction(AFortPlayerControllerAthena* _this)
{
    if (bDisablePreEdits && _this->TargetedBuilding->IsA<ABuildingPlayerPrimitivePreview>())
        return;

    return PerformBuildingEditInteractionOG(_this);
}

static bool (*IsPlaceDiscoveredOG)(UObject*, UObject*) = nullptr;
void ClientLog(const char* Text)
{
    static FILE* File = []() -> FILE*
    {
        HMODULE Module = nullptr;
        wchar_t Path[MAX_PATH]{};
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)&bEOREnabled, &Module) || !GetModuleFileNameW(Module, Path, MAX_PATH))
            return nullptr;
        std::wstring LogPath = Path;
        return _wfsopen((LogPath.substr(0, LogPath.find_last_of(L"\\/") + 1) + L"AsterxClient-24.20.log").c_str(), L"w", _SH_DENYNO);
    }();
    if (!File)
        return;
    fputs(Text, File);
    fflush(File);
}

static bool IsPlaceDiscovered(UObject* Place, UObject* Controller)
{
    static bool bLogged = false;
    if (!bLogged)
    {
        bLogged = true;
        ClientLog("[Map] the map asked about a place: answered discovered (and will for all of them)\n");
    }
    return true;
}

static void RevealMap()
{
    if (!FConfiguration::bRevealMap || VersionInfo.EngineVersion < 5.1 || VersionInfo.EngineVersion >= 5.2)
        return;
    auto Address = Memcury::Scanner::FindPattern("48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 48 8B DA 48 8B F1 48 85 D2 0F 84 ? ? ? ? 48 8B CA E8 ? ? ? ? 48 8B F8 48 85 C0 74 ? E8 ? ? ? ? "
                                                 "48 8B 4B 10")
                       .Get();
    if (Address)
        Hooking::Hook(Address, IsPlaceDiscovered, IsPlaceDiscoveredOG);
    ClientLog(!Address ? "[Map] the discovery check was NOT FOUND in this build\n" : IsPlaceDiscoveredOG ? "[Map] discovery check replaced: every place counts as discovered\n" : "[Map] hooking the discovery check FAILED\n");
}

static AFortPlayerControllerAthena* GetLocalController()
{
    auto World = UWorld::GetWorld();
    if (!World || !World->OwningGameInstance || World->OwningGameInstance->LocalPlayers.Num() == 0 || !World->OwningGameInstance->LocalPlayers[0])
        return nullptr;
    return (AFortPlayerControllerAthena*)World->OwningGameInstance->LocalPlayers[0]->PlayerController;
}

static void JoinServer(const char* From)
{
    static ULONGLONG Last = 0;
    if (GetTickCount64() - Last < 3000)
        return;
    Last = GetTickCount64();
    auto World = UWorld::GetWorld();
    auto PlayerController = GetLocalController();
    auto Driver = World ? World->GetOffset("NetDriver") : (uint32)-1;
    bool bOnServer = Driver != (uint32)-1 && *(void**)(__int64(World) + Driver);
    char Text[160];
    sprintf_s(Text, "[F5] pressed (%s): %s\n", From, !PlayerController ? "no player yet" : bOnServer ? "already on a server" : "joining the server");
    ClientLog(Text);
    if (PlayerController && !bOnServer)
        UKismetSystemLibrary::ExecuteConsoleCommand(World, FString((std::wstring(L"open ") + FConfiguration::JoinAddress).c_str()), PlayerController);
}

static LRESULT CALLBACK SpectateKeys(int Code, WPARAM Removed, LPARAM Param)
{
    auto Message = (MSG*)Param;
    if (Code == HC_ACTION && Removed == PM_REMOVE)
    {
        static ULONGLONG NextInstall = 0;
        static bool bInstalled = false;
        if (!bInstalled && GetTickCount64() >= NextInstall)
        {
            NextInstall = GetTickCount64() + 500;
            bInstalled = ClientOverlay::Install();
        }
        ClientOverlay::Prepare();

        static bool bWasDown = false;
        bool bDown = (GetAsyncKeyState(VK_F5) & 0x8000) != 0;
        if (bDown && !bWasDown && FConfiguration::bJoinWithF5)
        {
            DWORD Process = 0;
            GetWindowThreadProcessId(GetForegroundWindow(), &Process);
            if (Process == GetCurrentProcessId())
                JoinServer("key");
        }
        bWasDown = bDown;

        bool bKey = Message->message == WM_KEYDOWN && !(Message->lParam & (1 << 30));
        int Step = bKey && Message->wParam == VK_RIGHT ? 1 : bKey && Message->wParam == VK_LEFT ? -1 : 0;
        if (Message->message == WM_LBUTTONDOWN)
            Step = 1;
        else if (Message->message == WM_RBUTTONDOWN)
            Step = -1;

        if (bKey && Message->wParam == VK_F5 && FConfiguration::bJoinWithF5)
            JoinServer("message");
        else if (Step)
        {
            static auto SpectatingName = FName(L"Spectating");
            auto PlayerController = GetLocalController();
            if (PlayerController && PlayerController->HasStateName() && PlayerController->StateName == SpectatingName)
            {
                if (Step > 0)
                    PlayerController->ServerViewNextPlayer();
                else
                    PlayerController->ServerViewPrevPlayer();
            }
        }
    }
    return CallNextHookEx(nullptr, Code, Removed, Param);
}

static BOOL CALLBACK FindGameWindow(HWND Window, LPARAM Result)
{
    DWORD Process = 0;
    auto Thread = GetWindowThreadProcessId(Window, &Process);
    wchar_t Class[32]{};
    if (Process != GetCurrentProcessId() || !IsWindowVisible(Window) || !GetClassNameW(Window, Class, 32) || wcscmp(Class, L"UnrealWindow"))
        return TRUE;
    *(DWORD*)Result = Thread;
    return FALSE;
}

static void InstallSpectateKeys()
{
    static HHOOK Hook = nullptr;
    static int Wait = 0;
    if (Hook || Wait-- > 0)
        return;
    Wait = 30;

    DWORD Thread = 0;
    EnumWindows(FindGameWindow, (LPARAM)&Thread);
    if (Thread)
        Hook = SetWindowsHookExW(WH_GETMESSAGE, SpectateKeys, nullptr, Thread);
}

void ClientThread()
{
    bool bPressed = false;
    while (true)
    {
        if (UWorld::GetWorld() && UWorld::GetWorld()->OwningGameInstance)
        {
            auto& LocalPlayers = UWorld::GetWorld()->OwningGameInstance->LocalPlayers;

            if (LocalPlayers.Num() > 0)
            {
                auto PlayerController = (AFortPlayerControllerAthena*)LocalPlayers[0]->PlayerController;

                if (PlayerController && !PlayerController->CheatManager)
                {
                    PlayerController->CheatManager = (UFortCheatManager*)UGameplayStatics::SpawnObject(PlayerController->CheatClass.Get(), PlayerController);
                    PlayerController->CheatManager->ObjectFlags &= ~0x1000000;
                    TUObjectArray::GetItemByIndex(PlayerController->CheatManager->Index)->Flags &= ~0x4000000;
                }

                if (PlayerController && PlayerController->HasbCanSpectateBot() && !PlayerController->bCanSpectateBot)
                    PlayerController->bCanSpectateBot = true;
            }
        }

        InstallSpectateKeys();

        if (!bPressed && GetAsyncKeyState(VK_F3))
        {
            bPressed = true;

            bEOREnabled ^= 1;
        }
        else if (!bPressed && GetAsyncKeyState(VK_F4))
        {
            bPressed = true;

            bDisablePreEdits ^= 1;
        }
        /*else if (!bPressed && GetAsyncKeyState(VK_F2))
        {
                bPressed = true;
                //bEnableResetOnRelease ^= 1;
        }*/
        else if (!GetAsyncKeyState(VK_F3) && !GetAsyncKeyState(VK_F4))
            bPressed = false;

        Sleep(33); // thread runs at 30tps
    }
}

void Client::Init()
{
    RevealMap();

    UEngine::GetEngine()->GameViewport->ViewportConsole = UGameplayStatics::SpawnObject(UEngine::GetEngine()->ConsoleClass, UEngine::GetEngine()->GameViewport);

    if (VersionInfo.FortniteVersion >= 10 || FConfiguration::bForceRespawns)
    {
        auto PrimarySlot = uint8_t(EPlaylistUIExtensionSlot::StaticEnum() ? EPlaylistUIExtensionSlot::GetPrimary() : EUIExtensionSlot::GetPrimary());

        TArray<FUIExtension> ArenaExtensions, ShowdownExtensions;

        FUIExtension ArenaUIExtension{};
        ArenaUIExtension.Slot = PrimarySlot;
        if (VersionInfo.FortniteVersion < 23)
            ArenaUIExtension.WidgetClass.ObjectID.AssetPathName = FName(L"/Game/UI/Competitive/Arena/ArenaScoringHUD.ArenaScoringHUD_C");
        else
        {
            auto& PackageName = *(FName*)(__int64(&ArenaUIExtension.WidgetClass) + (VersionInfo.EngineVersion < 5.3 ? 0x10 : 0x8));
            auto& AssetName = *(FName*)(__int64(&ArenaUIExtension.WidgetClass) + (VersionInfo.EngineVersion < 5.3 ? 0x14 : 0xC));
            auto& SubPathString = *(FString*)(__int64(&ArenaUIExtension.WidgetClass) + (VersionInfo.EngineVersion < 5.3 ? 0x18 : 0x10));

            PackageName = FName(L"/Game/UI/Competitive/Arena/ArenaScoringHUD");
            AssetName = FName(L"ArenaScoringHUD_C");
            SubPathString = FString();
        }

        FUIExtension ShowdownUIExtension{};
        ShowdownUIExtension.Slot = PrimarySlot;
        if (VersionInfo.FortniteVersion < 23)
            ShowdownUIExtension.WidgetClass.ObjectID.AssetPathName = FName(L"/Game/UI/Frontend/Showdown/ShowdownScoringHUD.ShowdownScoringHUD_C");
        else
        {
            auto& PackageName = *(FName*)(__int64(&ShowdownUIExtension.WidgetClass) + (VersionInfo.EngineVersion < 5.3 ? 0x10 : 0x8));
            auto& AssetName = *(FName*)(__int64(&ShowdownUIExtension.WidgetClass) + (VersionInfo.EngineVersion < 5.3 ? 0x14 : 0xC));
            auto& SubPathString = *(FString*)(__int64(&ShowdownUIExtension.WidgetClass) + (VersionInfo.EngineVersion < 5.3 ? 0x18 : 0x10));

            PackageName.ComparisonIndex = FName(L"/Game/UI/Frontend/Showdown/ShowdownScoringHUD").ComparisonIndex;
            AssetName.ComparisonIndex = FName(L"ShowdownScoringHUD_C").ComparisonIndex;
            SubPathString = FString();
        }

        auto PlaylistClass = FindClass("FortPlaylistAthena");

        for (int i = 0; i < TUObjectArray::Num(); i++)
        {
            auto Object = TUObjectArray::GetObjectByIndex(i);

            if (Object && Object->IsA((UClass*)PlaylistClass))
            {
                auto Playlist = (UFortPlaylistAthena*)Object;

                if (FConfiguration::bForceRespawns)
                {
                    if (Playlist->HasbRespawnInAir())
                        Playlist->bRespawnInAir = true;
                    if (Playlist->HasRespawnHeight())
                    {
                        Playlist->RespawnHeight.Curve.CurveTable = nullptr;
                        Playlist->RespawnHeight.Curve.RowName = FName();
                        Playlist->RespawnHeight.Value = 20000;
                    }
                    if (Playlist->HasRespawnTime())
                    {
                        Playlist->RespawnTime.Curve.CurveTable = nullptr;
                        Playlist->RespawnTime.Curve.RowName = FName();
                        Playlist->RespawnTime.Value = 3;
                    }
                    Playlist->RespawnType = 1; // InfiniteRespawnExceptStorm
                    if (Playlist->HasbAllowJoinInProgress())
                        Playlist->bAllowJoinInProgress = true;
                    // if (Playlist->HasbForceRespawnLocationInsideOfVolume())
                    //	Playlist->bForceRespawnLocationInsideOfVolume = true;
                    if (Playlist->HasbForceCameraFadeOnRespawn())
                        Playlist->bForceCameraFadeOnRespawn = true;
                }
                if (VersionInfo.FortniteVersion >= 10)
                {
                    auto Name = Object->Name.ToString();
                    if (Name.contains("Showdown"))
                        Playlist->UIExtensions.Add(Name.contains("ShowdownAlt") ? ArenaUIExtension : ShowdownUIExtension);
                }
            }
        }
    }

    if (VersionInfo.FortniteVersion < 24.30)
    {
        auto EditModeInputComponent = Memcury::Scanner::FindStringRef<const wchar_t*>(L"EditModeInputComponent0");

        auto rdataSect = Memcury::PE::Section::GetSection(".rdata");
        for (int i = 1; i < 0x5000; i++)
        {
            auto Addr = (uint8_t*)EditModeInputComponent.Get() + i;

            if (*Addr == 0x48 && *(Addr + 1) == 0x8D)
            {
                auto Rel = Memcury::Scanner(Addr).RelativeOffset(3);

                if (rdataSect.isInSection(Rel.Get()) && strcmp((char*)Rel.Get(), "CompleteBuildingEditInteraction") == 0)
                {
                    CompleteBuildingEditInteraction = Memcury::Scanner(Addr).ScanFor({ 0x48, 0x8D }, false).RelativeOffset(3).GetAs<void (*)(void*)>();
                    break;
                }
            }
        }

        auto SelectEditScanner = EditModeInputComponent;
        SelectEditScanner.ScanFor({ 0x48, 0x8D, 0x05 }, true, 1);

        if (VersionInfo.FortniteVersion < 24.30)
        {
            auto SelectResetScanner = SelectEditScanner;
            auto SelectResetAddr = SelectResetScanner.ScanFor({ 0x48, 0x8D, 0x05 }, true).RelativeOffset(3).Get();

            Hooking::Hook(SelectResetAddr, SelectReset, SelectResetOG);
        }

        if (VersionInfo.FortniteVersion < 11)
        {
            auto SelectEditAddr = SelectEditScanner.RelativeOffset(3).Get();

            Hooking::Hook(SelectEditAddr, SelectEdit, SelectEditOG);
        }

        if (VersionInfo.FortniteVersion < 15.20)
        {
            auto rdataSect = Memcury::PE::Section::GetSection(".rdata");
            for (int i = 1; i < 0x5000; i++)
            {
                auto Addr = (uint8_t*)EditModeInputComponent.Get() - i;

                if (*Addr == 0x48 && *(Addr + 1) == 0x8D)
                {
                    auto Rel = Memcury::Scanner(Addr).RelativeOffset(3);

                    if (rdataSect.isInSection(Rel.Get()) && strcmp((char*)Rel.Get(), "PerformBuildingEditInteraction") == 0)
                    {
                        auto PerformBuildingEditInteractionAddr = Memcury::Scanner(Addr).ScanFor({ 0x48, 0x8D }, false).RelativeOffset(3).Get();

                        Hooking::Hook(PerformBuildingEditInteractionAddr, PerformBuildingEditInteraction, PerformBuildingEditInteractionOG);
                        break;
                    }
                }
            }
        }
        // MH_EnableHook(MH_ALL_HOOKS);
    }

    CreateThread(0, 0, (LPTHREAD_START_ROUTINE)ClientThread, 0, 0, 0);
}
