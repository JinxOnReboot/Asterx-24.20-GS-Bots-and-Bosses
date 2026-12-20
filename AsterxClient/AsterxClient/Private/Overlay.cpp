#include "pch.h"
#include "../Public/Overlay.h"
#include "../../../Asterx/Asterx/Public/Configuration.h"
#include "../Public/FortPlayerControllerAthena.h"
#include "../Public/FortPlaylistAthena.h"
#include <share.h>
#include <string>
#include <vector>

struct FRawString
{
    const wchar_t* Data;
    int32 Num, Max;
};

template <typename T>
static T* Field(const UObject* Object, const char* Name)
{
    auto Offset = Object ? Object->GetOffset(Name) : (uint32)-1;
    return Offset == (uint32)-1 ? nullptr : (T*)(__int64(Object) + Offset);
}

static AActor* GetController()
{
    auto World = UWorld::GetWorld();
    if (!World || !World->OwningGameInstance || World->OwningGameInstance->LocalPlayers.Num() == 0 || !World->OwningGameInstance->LocalPlayers[0])
        return nullptr;
    return (AActor*)World->OwningGameInstance->LocalPlayers[0]->PlayerController;
}

static void Keep(const UObject* Object)
{
    TUObjectArray::GetItemByIndex(Object->Index)->Flags |= 0x40000000;
}

static bool IsLoaded(const UObject* Object, int32 Index)
{
    return Object && TUObjectArray::GetObjectByIndex(Index) == Object;
}

// Arena points widget

static void (*UpdateCounter)(UObject*) = nullptr;
static bool bTournament = false;

static bool ReadTournament()
{
    static std::wstring Path = []() -> std::wstring
    {
        HMODULE Module = nullptr;
        wchar_t Name[MAX_PATH]{};
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)&bTournament, &Module) || !GetModuleFileNameW(Module, Name, MAX_PATH))
            return L"";
        std::wstring Full = Name;
        return Full.substr(0, Full.find_last_of(L"\\/") + 1) + L"Asterx-24.20-Mode.txt";
    }();
    auto File = Path.empty() ? nullptr : _wfsopen(Path.c_str(), L"r", _SH_DENYNO);
    if (!File)
        return FConfiguration::bTournament;
    int Mode = fgetc(File);
    fclose(File);
    return Mode == '2' || (Mode != '1' && bTournament);
}

struct FPoints
{
    std::wstring Kind;
    int32 Count;
    int32 Points;
};
static std::vector<FPoints> Waiting;
static int32 Total = -1;
static ULONGLONG NextScore = 0;

static void CallWith(UObject* Object, const char* Name, void* Params)
{
    auto Function = Object ? Object->GetFunction(Name) : nullptr;
    if (Function)
        Object->ProcessEvent(Function, Params);
}

static void SetWords(UObject* Block, const std::wstring& Words)
{
    auto Text = UKismetTextLibrary::Conv_StringToText(FString(Words.c_str()));
    CallWith(Block, "SetText", &Text);
}

static UObject* Icons[3]{};

static void LoadIcons()
{
    static bool bDone = false;
    auto Pawn = Field<AActor*>(GetController(), "MyFortPawn");
    static const UClass* Class = FindClass("Texture2D");
    if (bDone || !FConfiguration::bArenaHud || !Pawn || !*Pawn || !Class)
        return;
    bDone = true;
    static const wchar_t* Paths[] = { L"/Game/Athena/HUD/Art/killsico_alt.KillsIco_Alt", L"/Game/UI/Foundation/Textures/Icons/Quest/T-Icon-Trophy-32.T-Icon-Trophy-32",
                                      L"/Game/UI/Events/Icons/T-Icon-Bus-Fare-Flat.T-Icon-Bus-Fare-Flat" };
    int Found = 0;
    for (int i = 0; i < 3; i++)
        if ((Icons[i] = (UObject*)FindObject(Paths[i], Class)) != nullptr)
        {
            Keep(Icons[i]);
            Found++;
        }
    ClientLog(("[Arena] " + std::to_string(Found) + " of 3 icons loaded\n").c_str());
}

static UObject* FindPointsWidget()
{
    static UObject* Widget = nullptr;
    static int32 Index = 0;
    static ULONGLONG NextSearch = 0;
    if (IsLoaded(Widget, Index))
        return Widget;
    Widget = nullptr;
    auto Time = GetTickCount64();
    if (Time < NextSearch)
        return nullptr;
    NextSearch = Time + 2500;
    static const UClass* Class = nullptr;
    if (!Class)
        Class = FindClass("FortHUDScoringAlert");
    if (!Class)
        return nullptr;
    for (int32 i = 0; i < TUObjectArray::Num(); i++)
    {
        auto Object = (UObject*)TUObjectArray::GetObjectByIndex(i);
        if (!Object || (Object->ObjectFlags & 0x30) || !Object->IsA(Class))
            continue;
        auto Counter = Field<UObject*>(Object, "HUDPointCounter");
        if (!Counter || !*Counter)
            continue;
        Widget = Object;
        Index = i;
        ClientLog("[Arena] the game's points widget is on the HUD\n");
    }
    return Widget;
}

static void ShowPoints(UObject* Widget, const FPoints& Points)
{
    int Icon = Points.Kind == L"Eliminations" ? 0 : Points.Kind == L"MatchEntryFee" ? 2 : 1;
    auto Words = Icon == 0 ? L"ELIMINATION" : Icon == 2 ? L"BUS FARE" : Points.Count == 1 ? std::wstring(L"VICTORY ROYALE") : L"TOP " + std::to_wstring(Points.Count);
    auto Description = Field<UObject*>(Widget, "Text_ScoreDesc"), Amount = Field<UObject*>(Widget, "Text_PointCount"), Image = Field<UObject*>(Widget, "Icon_Scoring");
    SetWords(Description ? *Description : nullptr, Words);
    SetWords(Amount ? *Amount : nullptr, (Points.Points > 0 ? L"+" : L"") + std::to_wstring(Points.Points) + (!bTournament ? L" HYPE" : Points.Points == 1 ? L" POINT" : L" POINTS"));
    if (Image && Icons[Icon])
    {
        struct
        {
            UObject* Texture;
            bool bMatchSize;
        } Params{ Icons[Icon], false };
        CallWith(*Image, "SetBrushFromTexture", &Params);
    }
    *(bool*)(__int64(Widget) + 0x308) = true;
    CallWith(Widget, "OnPointScored", nullptr);

    static int Logged = 0;
    if (Logged++ < 40)
        ClientLog(("[Arena] shown: " + std::string(Words.begin(), Words.end()) + " " + std::to_string(Points.Points) + (Description && Amount ? "\n" : " (the widget's texts were NOT FOUND)\n")).c_str());
}

static void TickScore(ULONGLONG Time)
{
    if (Total < 0 || Time < NextScore || !UpdateCounter)
        return;
    NextScore = Time + 250;
    auto Widget = FindPointsWidget();
    if (!Widget)
        return;
    auto Counter = *Field<UObject*>(Widget, "HUDPointCounter");
    auto& Base = *(int32*)(__int64(Counter) + 0x290);
    auto& Added = *(int32*)(__int64(Counter) + 0x294);
    auto& bPlaying = *(bool*)(__int64(Widget) + 0x308);
    static ULONGLONG PlayingSince = 0;

    static UObject* Last = nullptr;
    if (Last != Widget)
    {
        Last = Widget;
        int32 Coming = 0;
        for (auto& Points : Waiting)
            Coming += Points.Points;
        Base = Total - Coming - Added;
        UpdateCounter(Counter);
        NextScore = Time + 2000;
        return;
    }
    if (bPlaying)
    {
        if (Time - PlayingSince < 8000)
            return;
        bPlaying = false;
    }
    if (!Waiting.empty())
    {
        auto Points = Waiting.front();
        Waiting.erase(Waiting.begin());
        PlayingSince = Time;
        ShowPoints(Widget, Points);
        Added += Points.Points;
        UpdateCounter(Counter);
    }
    else if (Base + Added != Total)
    {
        Base = Total - Added;
        UpdateCounter(Counter);
    }
}

static void TakeScore(const std::wstring& Body)
{
    int NewTotal = 0, Points = 0, Count = 0;
    wchar_t Kind[32]{}, Mode[32]{};
    int Read = swscanf_s(Body.c_str(), L"%d %d %d %31s %31s", &NewTotal, &Points, &Count, Kind, 32u, Mode, 32u);
    if (Read < 4)
        return;
    if (Read > 4)
        bTournament = wcscmp(Mode, L"tournament") == 0;
    Total = NewTotal;
    if (!Points)
        return;
    Waiting.push_back({ Kind, Count, Points });
    if (Waiting.size() > 12)
        Waiting.erase(Waiting.begin());
    static int Logged = 0;
    if (Logged++ < 40)
        ClientLog(("[Arena] " + std::to_string(NewTotal) + " points (" + std::to_string(Points) + ")\n").c_str());
}

static void FindScoreFunctions()
{
    UpdateCounter = (void (*)(UObject*))Memcury::Scanner::FindPattern("4C 8B DC 49 89 5B 10 49 89 6B 18 49 89 73 20 57 41 56 41 57 48 83 EC 70 4C 8B B1 98 02 00 00").Get();
    ClientLog(UpdateCounter ? "[Arena] the widget's counter was found\n" : "[Arena] the widget's counter was NOT FOUND in this build\n");
}

static void AddArenaHud()
{
    static const UObject* Done = nullptr;
    static int32 DoneIndex = 0, Slot = 0;
    static bool bShown = false;
    if (!FConfiguration::bArenaHud)
        return;
    bool bWanted = ReadTournament(), bAdded = IsLoaded(Done, DoneIndex);
    if (bAdded && bShown == bWanted)
        return;
    auto Playlist = bAdded ? (UFortPlaylistAthena*)Done : (UFortPlaylistAthena*)FindObject<UFortPlaylistAthena>(FConfiguration::Playlist);
    if (!Playlist || !Playlist->HasUIExtensions())
        return;

    if (!bAdded)
    {
        Done = Playlist;
        DoneIndex = Playlist->Index;
        Keep(Playlist);
        FUIExtension Extension{};
        Extension.Slot = uint8_t(EPlaylistUIExtensionSlot::StaticEnum() ? EPlaylistUIExtensionSlot::GetPrimary() : EUIExtensionSlot::GetPrimary());
        Slot = Playlist->UIExtensions.Num();
        Playlist->UIExtensions.Add(Extension);
    }
    bShown = bTournament = bWanted;

    auto WidgetClass = __int64(&Playlist->UIExtensions[Slot].WidgetClass);
    *(FWeakObjectPtr*)WidgetClass = FWeakObjectPtr();
    *(int32*)(WidgetClass + 0x8) = 0;
    *(FName*)(WidgetClass + 0x10) = FName(bWanted ? L"/Game/UI/Frontend/Showdown/ShowdownScoringHUD" : L"/Game/UI/Competitive/Arena/ArenaScoringHUD");
    *(int32*)(WidgetClass + 0x14) = FName(bWanted ? L"ShowdownScoringHUD_C" : L"ArenaScoringHUD_C").ComparisonIndex;

    auto Mode = FindObject<UFortPlaylistAthena>(bWanted ? L"/Game/Athena/Playlists/Showdown/Tournament/Playlist_ShowdownTournament_Squads.Playlist_ShowdownTournament_Squads"
                                                        : L"/Game/Athena/Playlists/Showdown/Playlist_ShowdownAlt_Squads.Playlist_ShowdownAlt_Squads");
    for (auto Name : { "UIDisplayName", "UIDescription" })
        if (auto From = Field<FText>(Mode, bWanted ? "UIDescription" : Name), To = Field<FText>(Playlist, Name); From && To && *(void**)From)
            *To = UKismetTextLibrary::Conv_StringToText(UKismetTextLibrary::Conv_TextToString(*From));
    ClientLog(bWanted ? "[Arena] mode: tournament\n" : "[Arena] mode: arena\n");
    ClientLog(Mode ? "[Arena] widget and name added to the playlist\n" : "[Arena] widget added to the playlist (the mode's own playlist wasn't found for its name)\n");
}

// Conversations

static void LoadConversations()
{
    static size_t Next = 0;
#define NPC_CONVERSATION(Name) L"/NPCLibrary/NPCs/NPCLibrary_Conversation_" Name L".NPCLibrary_Conversation_" Name
    static const wchar_t* Paths[] = { L"/Bounties/HuntingPlayer/Conversations/Conversation_BountyBoard.Conversation_BountyBoard",
                                      NPC_CONVERSATION(L"UpgradeBench"),
                                      NPC_CONVERSATION(L"VendingMachine_Weapons"),
                                      NPC_CONVERSATION(L"VendingMachine_Medical"),
                                      NPC_CONVERSATION(L"VendingMachine_Exotic"),
                                      NPC_CONVERSATION(L"VendingMachine_Special"),
                                      NPC_CONVERSATION(L"VendingMachine_Universal"),
                                      NPC_CONVERSATION(L"VendingMachine_Malfunctioning") };
#undef NPC_CONVERSATION
    auto Pawn = Field<AActor*>(GetController(), "MyFortPawn");
    if (Next >= std::size(Paths) || !Pawn || !*Pawn)
        return;
    std::wstring Path = Paths[Next++];
    static const UClass* Class = FindClass("ConversationDatabase");
    auto Database = Class ? FindObject(Path.c_str(), Class) : nullptr;
    if (Database)
        Keep(Database);
    auto Name = Path.substr(Path.find(L'.') + 1);
    ClientLog((std::string("[Talk] ") + std::string(Name.begin(), Name.end()) + (Database ? ": loaded\n" : ": NOT FOUND\n")).c_str());
}

// Bounty portrait

static int32 TrackedId = 0;
static ULONGLONG TrackUntil = 0, NextTrack = 0;
static std::wstring PortraitPath;
static int PortraitsLeft = 0;

static void ShowPortrait()
{
    if (PortraitPath.empty() || PortraitsLeft <= 0 || GetTickCount64() > TrackUntil)
        return;
    static const UClass* TextureClass = FindClass("Texture2D");
    static std::wstring LoadedPath;
    static UObject* Texture = nullptr;
    static int32 TextureIndex = 0;
    if (LoadedPath != PortraitPath || !IsLoaded(Texture, TextureIndex))
    {
        LoadedPath = PortraitPath;
        Texture = TextureClass ? (UObject*)FindObject(PortraitPath.c_str(), TextureClass) : nullptr;
        ClientLog(("[Bounty] portrait " + std::string(PortraitPath.begin(), PortraitPath.end()) + (Texture ? ": loaded\n" : ": NOT FOUND\n")).c_str());
        if (!Texture)
        {
            PortraitPath.clear();
            return;
        }
        TextureIndex = Texture->Index;
    }

    auto Class = FindClass("AthenaSpecialEventChallengeEntry_C");
    if (!Class)
        return;
    int Cards = 0;
    for (int32 i = 0; i < TUObjectArray::Num(); i++)
    {
        auto Card = (UObject*)TUObjectArray::GetObjectByIndex(i);
        if (!Card || (Card->ObjectFlags & 0x30) || !Card->IsA(Class))
            continue;
        auto Image = Field<UObject*>(Card, "Image_PlayerPortrait");
        struct
        {
            UObject* Result;
        } Material{};
        CallWith(Image ? *Image : nullptr, "GetDynamicMaterial", &Material);
        if (!Material.Result)
            continue;
        struct
        {
            int32 Name;
            int32 Padding;
            UObject* Texture;
        } Params{ (int32)FName(L"SmallPreview").ComparisonIndex, 0, Texture };
        CallWith(Material.Result, "SetTextureParameterValue", &Params);
        auto Switcher = Field<UObject*>(Card, "CommonWidgetSwitcher_IconType"), Portrait = Field<UObject*>(Card, "Overlay_SocialIcon");
        if (Switcher && Portrait && *Portrait)
        {
            UObject* Shown = *Portrait;
            CallWith(*Switcher, "SetActiveWidget", &Shown);
        }
        Cards++;
    }
    if (!Cards)
        return;
    PortraitsLeft--;
    static int Logged = 0;
    if (Logged++ < 10)
        ClientLog(("[Bounty] portrait put on " + std::to_string(Cards) + " card(s)\n").c_str());
}

static bool GuardedPrepare()
{
    __try
    {
        AddArenaHud();
        LoadConversations();
        LoadIcons();
        ShowPortrait();
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
    return true;
}

void ClientOverlay::Prepare()
{
    static ULONGLONG Next = 0;
    static int Faults = 0;
    auto Time = GetTickCount64();
    if (Time < Next || Faults >= 3 || !GetController())
        return;
    Next = Time + 1000;
    if (!GuardedPrepare())
    {
        Faults++;
        ClientLog("[Prepare] loading faulted\n");
    }
}

// Weapon charges

static int32 Charges = -1;
static ULONGLONG ChargesUntil = 0;

static void TickCharges(ULONGLONG Time)
{
    if (Charges < 0)
        return;
    auto Pawn = Field<UObject*>(GetController(), "MyFortPawn");
    auto Weapon = Pawn ? Field<UObject*>(*Pawn, "CurrentWeapon") : nullptr;
    auto Data = Weapon ? Field<UObject*>(*Weapon, "WeaponData") : nullptr;
    auto Count = Weapon ? Field<int32>(*Weapon, "AmmoCount") : nullptr;
    if (Data && *Data && Count && (*Data)->Name.ToString().find("Melee_Katana") != std::string::npos)
    {
        int32 Old = *Count;
        if (Old < Charges)
        {
            if (auto Function = (*Weapon)->GetFunction("ModAmmo"))
            {
                int32 Change = Charges - Old;
                (*Weapon)->ProcessEvent(Function, &Change);
            }
            if (*Count != Charges)
            {
                *Count = Charges;
                if (auto Function = (*Weapon)->GetFunction("OnRep_AmmoCount"))
                    (*Weapon)->ProcessEvent(Function, &Old);
            }
            static int Logged = 0;
            if (Logged++ < 10)
                ClientLog(("[Blade] charges " + std::to_string(Old) + " -> " + std::to_string(Charges) + "\n").c_str());
        }
        Charges = -1;
    }
    else if (Time > ChargesUntil)
        Charges = -1;
}

// Bounty target

static void TickTrack(ULONGLONG Time)
{
    if (!TrackedId || Time > TrackUntil || Time < NextTrack)
        return;
    NextTrack = Time + 100;
    static auto Class = FindClass("FortControllerComponent_TransientQuests");
    auto Controller = GetController();
    auto Quests = Controller && Class ? (UObject*)Controller->GetComponentByClass(Class) : nullptr;
    auto Target = Field<UObject*>(Quests, "TrackedHunterBountyTarget");
    auto Players = Field<TArray<UObject*>>(UWorld::GetWorld()->GameState, "PlayerArray");
    if (!Target || !Players)
        return;
    for (int i = 0; i < Players->Num(); i++)
    {
        auto Id = Field<int32>((*Players)[i], "PlayerId");
        if (!Id || *Id != TrackedId)
            continue;
        if (*Target == (*Players)[i])
            return;
        *Target = (*Players)[i];
        static bool bLogged = false;
        if (!bLogged)
            ClientLog("[Bounty] target set on the game's bounty card\n");
        bLogged = true;
        return;
    }
}

// Server messages

static void (*ClientMessageOG)(UObject*, void*, void*) = nullptr;

static bool TakeMessage(const wchar_t* Data, int32 Num)
{
    if (!Data || Num < 2)
        return false;
    std::wstring Text(Data, wcsnlen(Data, Num));
    if (Text.rfind(L"@AX:", 0) != 0)
        return false;
    auto First = Text.find(L':', 4);
    auto Second = First == std::wstring::npos ? First : Text.find(L':', First + 1);
    if (Second == std::wstring::npos)
        return true;
    auto Name = Text.substr(4, First - 4);
    auto Body = Text.substr(Second + 1);
    if (Name == L"track")
    {
        TrackedId = _wtoi(Body.c_str());
        TrackUntil = GetTickCount64() + 20000;
        NextTrack = 0;
        auto Space = Body.find(L' ');
        PortraitPath = Space == std::wstring::npos ? L"" : Body.substr(Space + 1);
        PortraitsLeft = 6;
    }
    else if (Name == L"score")
        TakeScore(Body);
    else if (Name == L"charges")
    {
        Charges = _wtoi(Body.c_str());
        ChargesUntil = GetTickCount64() + 1500;
    }
    return true;
}

static void ClientMessage(UObject* Context, FFrame& Stack, void* Result)
{
    if (!Stack.Code && Stack.Locals)
    {
        auto Text = (FRawString*)Stack.Locals;
        if (TakeMessage(Text->Data, Text->Num))
            return;
    }
    ClientMessageOG(Context, &Stack, Result);
}

static void ShowNames()
{
    static ULONGLONG Next = 0;
    auto Time = GetTickCount64();
    if (!FConfiguration::bShowRealNames || Time < Next)
        return;
    Next = Time + 2000;
    auto World = UWorld::GetWorld();
    auto Player = World && World->OwningGameInstance && World->OwningGameInstance->LocalPlayers.Num() > 0 ? (UObject*)World->OwningGameInstance->LocalPlayers[0] : nullptr;
    auto Settings = Field<UObject*>(Player, "ClientSettingsRecord");
    auto bHide = Settings ? Field<bool>(*Settings, "bHideOtherPlayerNames") : nullptr;
    if (!bHide || !*bHide)
        return;
    *bHide = false;
    static int Logged = 0;
    if (Logged++ < 3)
        ClientLog("[Names] \"hide other players' names\" was on in the game's settings: off for this session\n");
}

static void (*PostRenderOG)(UObject*, UObject*) = nullptr;

static bool GuardedTick()
{
    __try
    {
        auto Time = GetTickCount64();
        ShowNames();
        TickTrack(Time);
        TickScore(Time);
        TickCharges(Time);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
    return true;
}

static void PostRender(UObject* Viewport, UObject* Canvas)
{
    PostRenderOG(Viewport, Canvas);
    static int Faults = 0;
    if (Faults >= 3)
        return;
    if (!GuardedTick())
    {
        Faults++;
        ClientLog("[Overlay] tick faulted\n");
    }
}

static bool HookPostRender(void** Table)
{
    static const uint8 Expected[] = { 0x48, 0x8B, 0x01, 0x48, 0xFF, 0xA0 };
    for (int Index = 100; Index < 120; Index++)
    {
        auto Code = (uint8*)Table[Index];
        if (IsBadReadPtr(Code, 10) || memcmp(Code, Expected, sizeof(Expected)) || *(int32*)(Code + 6) != (Index + 1) * 8)
            continue;
        PostRenderOG = (void (*)(UObject*, UObject*))Table[Index];
        DWORD Protection;
        VirtualProtect(&Table[Index], sizeof(void*), PAGE_EXECUTE_READWRITE, &Protection);
        Table[Index] = PostRender;
        VirtualProtect(&Table[Index], sizeof(void*), Protection, &Protection);
        char Text[96];
        sprintf_s(Text, "[Overlay] frame hooked (slot %d)\n", Index);
        ClientLog(Text);
        return true;
    }
    ClientLog("[Overlay] PostRender NOT FOUND in this build: no arena points, bounty portrait nor blade charges\n");
    return false;
}

bool ClientOverlay::Install()
{
    static bool bDone = false;
    if (bDone || !FConfiguration::bOverlay)
        return true;
    auto Engine = UEngine::GetEngine();
    auto Controller = GetController();
    if (!Engine || !Engine->GameViewport || !Controller)
        return false;
    bDone = true;
    if (FConfiguration::bArenaHud)
        FindScoreFunctions();

    if (HookPostRender((void**)Engine->GameViewport->Vft))
    {
        auto Message = Controller->GetFunction("ClientMessage");
        if (Message)
            Hooking::ExecHook(Message, ClientMessage, ClientMessageOG);
        ClientLog(Message ? "[Overlay] ready\n" : "[Overlay] ClientMessage NOT FOUND\n");
    }
    return true;
}
