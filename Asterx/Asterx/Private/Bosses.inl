// Bosses

enum EGuardRole : uint8
{
    RoleNone,
    RoleBoss,
    RoleGuard
};

struct FBossGroup
{
    FVector Home;
    std::vector<FVector> Points;
    std::wstring Place;
    uint8 Team = 0;
    int32 Guards = 0;
    bool bKnowsWater = false;
};
static std::vector<FBossGroup> BossGroups;

struct FPendingGuard
{
    FVector Location;
    uint8 Role;
    int32 Group;
    double AskedAt;
    bool bStandIn;
};
static std::vector<FPendingGuard> PendingGuards;

struct FGuardLoot
{
    FVector Location;
    uint8 Role;
    const UFortItemDefinition* Gun;
    double At;
};
static std::vector<FGuardLoot> GuardLoot;

static const wchar_t* BossDataPath = L"/MidMatchBunkerGameplay/AI/NPCs/Boss/BP_AIBSD_NPC_BunkerGuardGameplay_Boss.BP_AIBSD_NPC_BunkerGuardGameplay_Boss_C";
static const wchar_t* GuardDataPath = L"/MidmatchBunkerGuards/AI/NPCs/BunkerGuardHenchman/BP_AIBSD_NPC_BunkerGuard_Henchman.BP_AIBSD_NPC_BunkerGuard_Henchman_C";
static const wchar_t* BossGunPath = L"/RadicalWeaponsGameplay/Weapons/RadicalCoreAR/BossWID/WID_Assault_Radical_CoreAR_Athena_UR_CloneBoss.WID_Assault_Radical_CoreAR_Athena_UR_CloneBoss";
static const wchar_t* KeycardPath = L"/MidMatchBunkerGameplay/Items/AGID_MMObj_BunkerKeycard.AGID_MMObj_BunkerKeycard";
static const wchar_t* BossSkinPath = L"/Game/Athena/Items/Cosmetics/Characters/Character_BlingHearts_NPC.Character_BlingHearts_NPC";
static const wchar_t* GuardSkinPath = L"/Game/Athena/Items/Cosmetics/Characters/CID_206_Athena_Commando_M_Bling.CID_206_Athena_Commando_M_Bling";

static const UFortItemDefinition* GetKeycard()
{
    static const UFortItemDefinition* Keycard = nullptr;
    if (!Keycard)
        Keycard = FindObject<UFortItemDefinition>(KeycardPath);
    return Keycard;
}

// Native pawns

static std::wstring NativeTryPath()
{
    HMODULE Module = nullptr;
    wchar_t Path[MAX_PATH]{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)&BotLog, &Module) || !GetModuleFileNameW(Module, Path, MAX_PATH))
        return L"";
    std::wstring Full = Path;
    return Full.substr(0, Full.find_last_of(L"\\/") + 1) + L"Asterx-24.20-Boss.txt";
}

static bool CanUseNativeGuards()
{
    static int32 Known = -1;
    if (Known < 0)
    {
        auto Path = NativeTryPath();
        Known = FConfiguration::bBossNativePawns && !Path.empty() && GetFileAttributesW(Path.c_str()) == INVALID_FILE_ATTRIBUTES;
        if (FConfiguration::bBossNativePawns && !Known)
            BotLog("[Boss] The server stopped right after the last boss spawn: using stand-ins. Delete Asterx-24.20-Boss.txt to try the game's own pawns again.\n");
    }
    return Known != 0;
}

static void MarkNativeTry(bool bTrying)
{
    auto Path = NativeTryPath();
    if (Path.empty())
        return;
    if (!bTrying)
    {
        DeleteFileW(Path.c_str());
        return;
    }
    if (auto File = _wfsopen(Path.c_str(), L"w", _SH_DENYNO))
    {
        fputs("Asterx was spawning Highcard when the server stopped. While this file is here, bots stand in for the boss and the guards. Delete it to try the game's own ones again.\n", File);
        fclose(File);
    }
}

// Setup

static const UFortItemDefinition* PickGuardGun()
{
    static const UFortItemDefinition* Gun = nullptr;
    if (Gun)
        return Gun;
    const UFortItemDefinition* Any = nullptr;
    for (auto& Package : LootPackageMap)
        for (auto& Row : Package.second)
        {
            if (!Row || Row->Weight <= 0.f || Row->LootPackageCall.Num() > 1)
                continue;
            auto Definition = Row->ItemDefinition.Get();
            auto Kind = Definition && IsRangedWeapon(Definition) && Definition->Rarity <= 4 ? ClassifyItem(Definition) : EItemKind::None;
            if (Kind == EItemKind::SMG && (!Gun || abs((int)Definition->Rarity - 3) < abs((int)Gun->Rarity - 3)))
                Gun = Definition;
            else if (Kind == EItemKind::AR)
                Any = Definition;
        }
    if (!Gun)
        Gun = Any;
    return Gun;
}

static const UFortItemDefinition* GunOf(uint8 Role)
{
    static const UFortItemDefinition* BossGun = nullptr;
    if (Role != RoleBoss)
        return PickGuardGun();
    if (!BossGun)
        BossGun = FindObject<UFortItemDefinition>(BossGunPath);
    return BossGun ? BossGun : PickGuardGun();
}

static void ArmGuard(FBotSetupContext& C)
{
    if (!C.Controller->Inventory)
        if (auto InventoryClass = FindClass("FortInventory"))
            C.Controller->Inventory = (AFortInventory*)UWorld::SpawnActor(InventoryClass, FVector{}, FRotator{}, C.Controller);

    auto Gun = GunOf(C.Role);
    if (!Gun || !C.Controller->Inventory)
        return;
    auto& Entries = C.Controller->Inventory->Inventory.ReplicatedEntries;
    FFortItemEntry* Entry = nullptr;
    for (int i = 0; i < Entries.Num(); i++)
        if (Entries.Get(i, FFortItemEntry::Size()).ItemDefinition == Gun)
            Entry = &Entries.Get(i, FFortItemEntry::Size());
    auto Stats = GetGunStats(Gun);
    if (!Entry)
        Entry = AddBotItem(C.Controller, Gun, 1, Stats ? Stats->ClipSize : 30);
    if (!Entry)
        return;
    EquipEntry(C.Pawn, Entry);
    if (auto Ammo = ((UFortWorldItemDefinition*)Gun)->GetAmmoWorldItemDefinition_BP(); Ammo && Ammo != Gun)
        AddBotItem(C.Controller, Ammo, 999, 0);
}

static void SetupGuard(AFortGameMode* GameMode, FBot& Bot, ABotController* Controller, ABotPawn* Pawn, AFortPlayerStateAthena* PlayerState, uint8 Role, int32 Group, bool bStandIn)
{
    Bot.Role = Role;
    Bot.Group = Group;
    Bot.Skill = Role == RoleBoss ? EBotSkill::Strong : EBotSkill::Good;
    Bot.Style = Bot.ActiveStyle = EBotStyle::Aggressive;
    for (auto& Offset : Bot.TraitOffsets)
        Offset = 0.f;
    UpdateTraits(Bot);
    Bot.bSkinDone = true;
    Bot.PatrolIndex = Role == RoleGuard ? BossGroups[Group].Guards++ : 0;
    Bot.LastHealthSeen = -1.f;

    FBotSetupContext Context{ GameMode, Controller, Pawn, PlayerState, Role, Group };
    if (PlayerState)
        GuardedStep("guard team", [](FBotSetupContext& C) {
            auto& Side = BossGroups[C.Group];
            if (C.PlayerState->HasbIsABot())
                C.PlayerState->bIsABot = true;
            auto OldTeam = C.PlayerState->TeamIndex;
            if (!Side.Team)
            {
                C.PlayerState->TeamIndex = 0;
                FixTeam(C.GameMode, C.PlayerState, C.Controller);
                Side.Team = C.PlayerState->TeamIndex;
                return;
            }
            C.PlayerState->TeamIndex = Side.Team;
            ((AFortPlayerStateAthenaBot*)C.PlayerState)->OnRep_TeamIndex(OldTeam);
            if (C.PlayerState->HasSquadId())
            {
                C.PlayerState->SquadId = Side.Team - 3;
                C.PlayerState->OnRep_SquadId();
            }
            AddGameMemberInfo(C.GameMode->GameState, C.PlayerState);
        }, Context, true);
    if (PlayerState && !bStandIn)
        GuardedStep("guard abilities", [](FBotSetupContext& C) {
            if (C.Pawn->GetHealth() <= 0.f)
                InitBotAbilities(C.PlayerState);
        }, Context, true);
    GuardedStep("guard health", [](FBotSetupContext& C) {
        bool bBoss = C.Role == RoleBoss;
        float Health = bBoss ? FConfiguration::BossHealth : FConfiguration::BossGuardHealth, Shield = bBoss ? FConfiguration::BossShield : FConfiguration::BossGuardShield;
        C.Pawn->SetMaxHealth(Health);
        C.Pawn->SetHealth(Health);
        C.Pawn->SetMaxShield(Shield);
        C.Pawn->SetShield(Shield);
    }, Context, true);
    GuardedStep("guard weapon", ArmGuard, Context, true);
    GuardedStep("guard brain", [](FBotSetupContext& C) { SetBrainActive(C.Controller, false); }, Context, true);
    if (bStandIn && PlayerState)
        GuardedStep("guard name", [](FBotSetupContext& C) {
            C.GameMode->ChangeName(C.Controller, FString(C.Role == RoleBoss ? L"Highcard" : L"Henchman"), true);
            C.PlayerState->OnRep_PlayerName();
        }, Context, true);
    if (PlayerState)
        GuardedStep("guard outfit", [](FBotSetupContext& C) {
            auto Outfit = FindObject<UAthenaCharacterItemDefinition>(C.Role == RoleBoss ? BossSkinPath : GuardSkinPath);
            bool bApplied = Outfit && ApplySkin(const_cast<UAthenaCharacterItemDefinition*>(Outfit), C.Controller, C.Pawn, C.PlayerState);
            BotLog("[Boss] Outfit of %s: %s\n", C.Role == RoleBoss ? "Highcard" : "a guard", bApplied ? "applied" : Outfit ? "has no usable parts" : "NOT FOUND in the game files");
        }, Context, true);
    else
        BotLog("[Boss] %s has no player state: no outfit\n", Role == RoleBoss ? "Highcard" : "A guard");

    auto Location = Pawn->K2_GetActorLocation();
    BotLog("[Boss] %s is here (%s, pawn %s) at (%.0f, %.0f, %.0f): %.0f health, %.0f shield, %d guns, team %d\n", Role == RoleBoss ? "Highcard" : "A guard", bStandIn ? "stand-in" : "the game's own",
           Pawn->Class->Name.ToString().c_str(), (double)Location.X, (double)Location.Y, (double)Location.Z, Pawn->GetHealth(), Pawn->GetShield(), CountGuns(Controller), (int)BossGroups[Group].Team);
}

static bool AdoptGuard(AFortGameMode* GameMode, ABotController* Controller, ABotPawn* Pawn, AFortPlayerStateAthena* PlayerState)
{
    auto PawnName = LowerName(Pawn->Class);
    if (PawnName.find("bunkerguard") == std::string::npos)
        return NameHas(PawnName, { "nonparticipant" }) || NameHas(LowerName(Controller->Class), { "nonparticipant" });
    if (!FConfiguration::bBosses)
        return true;

    auto Time = Now();
    static std::unordered_map<const void*, double> FirstSeen;
    auto Seen = FirstSeen.emplace(Pawn, Time).first->second;
    if (Time - Seen < 0.5 || (!PlayerState && Time - Seen < 3.0))
        return true;
    if (IsPawnDead(Pawn) && Time - Seen > 5.0)
        return true;

    uint8 Role = PawnName.find("_boss") != std::string::npos ? RoleBoss : RoleGuard;
    auto Location = Pawn->K2_GetActorLocation();
    int32 Group = -1;
    for (size_t i = 0; i < PendingGuards.size(); i++)
        if (!PendingGuards[i].bStandIn && PendingGuards[i].Role == Role && Dist2D(PendingGuards[i].Location, Location) < 3000.0)
        {
            Group = PendingGuards[i].Group;
            PendingGuards.erase(PendingGuards.begin() + i);
            break;
        }
    if (Group < 0)
    {
        if (!BossGroups.empty())
        {
            Pawn->K2_DestroyActor();
            return true;
        }
        BossGroups.push_back({ Location, { Location }, L"" });
        Group = 0;
    }

    FBot Bot;
    Bot.Controller = FWeakObjectPtr(Controller);
    Bot.Pawn = FWeakObjectPtr(Pawn);
    Bot.PlayerState = FWeakObjectPtr(PlayerState);
    AllBots.push_back(Bot);
    SetupGuard(GameMode, AllBots.back(), Controller, Pawn, PlayerState, Role, Group, false);
    return true;
}

static void PromoteStandIn(AFortGameMode* GameMode, ABotController* Controller, ABotPawn* Pawn, AFortPlayerStateAthena* PlayerState)
{
    auto Location = Pawn->K2_GetActorLocation();
    for (size_t i = 0; i < PendingGuards.size(); i++)
    {
        auto Pending = PendingGuards[i];
        if (!Pending.bStandIn || Dist2D(Pending.Location, Location) > 1500.0)
            continue;
        PendingGuards.erase(PendingGuards.begin() + i);
        SetupGuard(GameMode, AllBots.back(), Controller, Pawn, PlayerState, Pending.Role, Pending.Group, true);
        return;
    }
}

// Water

static FVector OnGround(AActor* Ignore, FVector Spot);

static bool TouchesWater(const FVector& Center, float Radius)
{
    static auto Library = (UObject*)UKismetSystemLibrary::GetDefaultObj();
    static auto Function = Library ? Library->GetFunction("SphereOverlapActors") : nullptr;
    static auto WaterClass = FindClass("WaterBody");
    if (!Function || !WaterClass || VersionInfo.EngineVersion < 5.0)
        return false;

    static uint8 ObjectTypes[32];
    for (int i = 0; i < 32; i++)
        ObjectTypes[i] = (uint8)i;
    struct FParams
    {
        UObject* World;
        double X, Y, Z;
        float Radius;
        uint8 Pad[4];
        void* Types;
        int32 NumTypes, MaxTypes;
        const UClass* Filter;
        void* Ignore;
        int32 NumIgnore, MaxIgnore;
        TArray<AActor*> Found;
        bool ReturnValue;
        uint8 Pad2[7];
    } Params{};
    static_assert(offsetof(FParams, Types) == 0x28 && offsetof(FParams, Found) == 0x50);
    Params.World = UWorld::GetWorld();
    Params.X = Center.X;
    Params.Y = Center.Y;
    Params.Z = Center.Z;
    Params.Radius = Radius;
    Params.Types = ObjectTypes;
    Params.NumTypes = Params.MaxTypes = 32;
    Params.Filter = WaterClass;
    Library->ProcessEvent(Function, &Params);
    bool bFound = Params.Found.Num() > 0;
    Params.Found.Free();
    return bFound;
}

static bool IsWet(AActor* Ignore, const FVector& Spot, float Radius = 45.f)
{
    FVector Ground;
    bool bGround = TraceWorld(Ignore, Spot + FVector(0, 0, 150), Spot - FVector(0, 0, 1500), &Ground);
    return TouchesWater(bGround ? Ground + FVector(0, 0, 20) : Spot, Radius);
}

static bool IsInWaterNow(ABotPawn* Pawn, UBotMovement* Movement)
{
    static auto InWater = Pawn->GetFunction("IsInWater");
    return (InWater && Pawn->Call<bool>(InWater)) || (Movement && ReadByteProp(Movement, "MovementMode") == 4 /* MOVE_Swimming */);
}

static bool KeepDry(FBot& Bot, ABotPawn* Pawn, UBotMovement* Movement, const FVector& Location, double Time)
{
    if (Time < Bot.NextWaterLook)
        return false;
    Bot.NextWaterLook = Time + 0.1;
    auto& Group = BossGroups[Bot.Group];
    static int32 Logged = 0;

    if (IsInWaterNow(Pawn, Movement))
    {
        bool bAgain = Time - Bot.LastRescue < 3.0;
        Bot.LastRescue = Time;
        auto Back = Bot.bHasDryPlace && !bAgain ? Bot.DryPlace : OnGround(Pawn, Group.Points.empty() ? Group.Home : Group.Points[Bot.PatrolIndex++ % Group.Points.size()]);
        Pawn->K2_SetActorLocation(Back, false, nullptr, true);
        if (Movement)
        {
            Movement->Velocity = FVector(0, 0, 0);
            Movement->SetMovementMode((uint8)1 /* MOVE_Walking */, (uint8)0);
        }
        Bot.bHasMoveGoal = false;
        Bot.SearchUntil = Bot.DodgeUntil = 0;
        Bot.PatrolWaitUntil = Time + 1.0;
        if (Logged++ < 20)
            BotLog("[Boss] %s was in the water at (%.0f, %.0f, %.0f): back on land at (%.0f, %.0f, %.0f)\n", Bot.Role == RoleBoss ? "Highcard" : "A guard", (double)Location.X, (double)Location.Y,
                   (double)Location.Z, (double)Back.X, (double)Back.Y, (double)Back.Z);
        return true;
    }

    if (Movement && Movement->IsMovingOnGround() && (!Group.bKnowsWater || !IsWet(Pawn, Location, 250.f)))
    {
        auto Here = Location;
        Bot.DryPlace = Here;
        Bot.bHasDryPlace = true;
    }
    if (!Group.bKnowsWater || !Bot.bHasMoveGoal)
        return false;

    auto ToGoal = Bot.MoveGoal - Location;
    ToGoal.Z = 0;
    double Distance = ToGoal.Magnitude();
    if (Distance < 1.0)
        return false;
    auto Direction = ToGoal / Distance;
    auto IsWetWay = [&](const FVector& Way) { return IsWet(Pawn, Location + Way * 220.0) || IsWet(Pawn, Location + Way * 420.0); };
    auto Speed = Movement ? FVector(Movement->Velocity) : FVector(0, 0, 0);
    Speed.Z = 0;
    if (!IsWetWay(Direction) && (Speed.Magnitude() < 200.0 || !IsWet(Pawn, Location + Speed * 0.4)))
        return false;
    for (double Angle : { 35.0, -35.0, 70.0, -70.0, 110.0, -110.0, 180.0 })
    {
        auto Way = Rotate2D(Direction, Angle);
        if (IsWetWay(Way))
            continue;
        SetGoal(Bot, Location + Way * 600.0, Time);
        Bot.DetourUntil = Time + 0.8;
        return false;
    }
    Bot.bHasMoveGoal = false;
    return false;
}

// Spawn location

static std::vector<FVector> ReadPatrol(AActor* Spawner)
{
    std::vector<FVector> Points;
    auto PathsOffset = Spawner->GetOffset("BossPatrolPaths");
    if (PathsOffset == -1)
        return Points;
    for (auto& Path : *(TArray<AActor*>*)(__int64(Spawner) + PathsOffset))
    {
        if (!Path)
            continue;
        auto PointsOffset = Path->GetOffset("PatrolPoints");
        if (PointsOffset == -1)
            continue;
        for (auto& Point : *(TArray<AActor*>*)(__int64(Path) + PointsOffset))
            if (Point)
                Points.push_back(Point->K2_GetActorLocation());
    }
    return Points;
}

static FVector OnGround(AActor* Ignore, FVector Spot)
{
    FVector Hit;
    if (TraceWorld(Ignore, Spot + FVector(0, 0, 150), Spot - FVector(0, 0, 3000), &Hit))
        Spot.Z = Hit.Z;
    Spot.Z += 100.0;
    return Spot;
}

static AActor* CallForActor(AActor* Actor, const char* Name)
{
    auto Function = Actor ? Actor->GetFunction(Name) : nullptr;
    if (!Function)
        return nullptr;
    void* Params[16]{};
    Actor->ProcessEvent(Function, Params);
    return (AActor*)Params[0];
}

static AActor* FindVaultDoor(AActor* Near)
{
    if (auto Door = CallForActor(Near, "GetBunkerDoor"))
        return Door;
    auto Location = Near->K2_GetActorLocation();
    auto TagOf = [](AActor* Actor) {
        auto Offset = Actor->GetOffset("BunkerTag");
        return Offset == (uint32)-1 ? 0 : *(int32*)(__int64(Actor) + Offset);
    };
    int32 Tag = TagOf(Near);
    AActor* Best = nullptr;
    double BestScore = 1e9, BestDistance = 0;
    int32 Seen = 0;
    auto Look = [&](const UClass* Class, bool bAny) {
        if (!Class)
            return;
        auto Actors = GetActorsOfClass(Class);
        for (auto& Actor : Actors)
        {
            if (!Actor || Actor->bActorIsBeingDestroyed)
                continue;
            double Distance = (Actor->K2_GetActorLocation() - Location).Magnitude();
            if (bAny && (Distance > 10000.0 || !NameHas(LowerName(Actor->Class), { "vault", "bunkerdoor" })))
                continue;
            if (!Actor->GetFunction("VaultOpen"))
                continue;
            Seen++;
            bool bSame = Tag && TagOf(Actor) == Tag;
            double Score = Distance - (bSame ? 1e6 : 0.0);
            if ((bSame || Distance < 10000.0) && Score < BestScore)
            {
                Best = Actor;
                BestScore = Score;
                BestDistance = Distance;
            }
        }
        Actors.Free();
    };
    Look(FindClass("Vault_Door_C"), false);
    if (!Best)
        Look(AActor::StaticClass(), true);
    static int Logged = 0;
    if (Logged++ < 10)
        BotLog("[Boss] Vault door for %s: %s, %.0fm away (%d doors seen, state %d)\n", Near->Name.ToString().c_str(), Best ? Best->Name.ToString().c_str() : "NOT FOUND", BestDistance / 100.0, Seen,
               Best ? (int)ReadByteProp(Best, "VaultState") : -1);
    return Best;
}

static void ShowVault(AActor* Spawner)
{
    AActor* Closest = nullptr;
    double Distance = 20000.0;
    auto Kiosks = GetActorsOfClass(FindClass("BGA_MMObj_BunkerKeycardKiosk_C"));
    for (auto& Kiosk : Kiosks)
    {
        double Away = Kiosk ? (Kiosk->K2_GetActorLocation() - Spawner->K2_GetActorLocation()).Magnitude() : 1e9;
        if (Away < Distance)
        {
            Closest = Kiosk;
            Distance = Away;
        }
    }
    Kiosks.Free();
    auto Door = Closest ? FindVaultDoor(Closest) : nullptr;
    auto Function = Door ? Door->GetFunction("SpawnMapIcon") : nullptr;
    if (Function)
        Door->ProcessEvent(Function, nullptr);
    BotLog("[Boss] Vault kiosk %s, door %s, map icon %s\n", Closest ? "found" : "NOT FOUND", Door ? "found" : "NOT FOUND", Function ? "asked for" : "missing");
}

enum class EBossPlan
{
    NoPlace,
    Native,
    StandIns
};

static EBossPlan PlanBosses(AFortGameMode* GameMode, AFortSafeZoneIndicator* SafeZone, double Time)
{
    struct FPlace
    {
        AActor* Spawner;
        std::vector<FVector> Points;
        double Outside;
        float Roll;
    };
    std::vector<FPlace> Places;
    auto Spawners = GetActorsOfClass(FindClass("B_MMObj_BunkerGuardSpawner_C"));
    for (auto& Spawner : Spawners)
    {
        if (!Spawner || Spawner->bActorIsBeingDestroyed)
            continue;
        auto Points = ReadPatrol(Spawner);
        bool bPatrol = !Points.empty();
        if (!bPatrol)
            Points.push_back(Spawner->K2_GetActorLocation());
        double Outside = (std::max)(0.0, (double)Dist2D(Points[0], SafeZone->NextCenter) - SafeZone->NextRadius * 0.9);
        BotLog("[Boss] %s: %d patrol points, %s\n", Spawner->Name.ToString().c_str(), bPatrol ? (int)Points.size() : 0, Outside > 0 ? "outside the next circle" : "inside the next circle");
        Places.push_back({ Spawner, Points, Outside, RandRange(0.f, 1.f) });
    }
    Spawners.Free();
    if (Places.empty())
        return EBossPlan::NoPlace;

    std::sort(Places.begin(), Places.end(), [](const FPlace& A, const FPlace& B) { return A.Outside != B.Outside ? A.Outside < B.Outside : A.Roll < B.Roll; });
    int32 Count = std::clamp(FConfiguration::BossCount, 1, (int)Places.size());
    bool bNative = CanUseNativeGuards();
    auto BossData = bNative ? FindObject<UClass>(BossDataPath) : nullptr;
    auto GuardData = bNative ? FindObject<UClass>(GuardDataPath) : nullptr;
    if (bNative && (!BossData || !GuardData))
        BotLog("[Boss] The game's own boss couldn't be loaded, using stand-ins\n");
    bNative = BossData && GuardData;
    if (bNative)
        MarkNativeTry(true);

    for (int32 i = 0; i < Count; i++)
    {
        auto& Place = Places[i];
        std::vector<FVector> Dry;
        for (auto& Point : Place.Points)
            if (!IsWet(Place.Spawner, Point, 150.f))
                Dry.push_back(Point);
        BotLog("[Boss] %d of these %d patrol points are on dry land\n", (int)Dry.size(), (int)Place.Points.size());
        bool bKnowsWater = !Dry.empty();
        if (bKnowsWater)
            Place.Points = Dry;
        std::shuffle(Place.Points.begin(), Place.Points.end(), Rng);
        auto Start = Place.Points[0];
        double Best = -1;
        for (auto& Point : Place.Points)
        {
            double Distance = 0;
            FindNearestHuman(GameMode, Point, Distance);
            if (Distance > Best)
            {
                Best = Distance;
                Start = Point;
            }
            if (Distance >= FConfiguration::BossSpawnMinDistance)
                break;
        }

        auto Name = LowerName(Place.Spawner);
        std::wstring Where = NameHas(Name, { "neon" }) ? L"Mega City" : NameHas(Name, { "slab" }) ? L"Shattered Slabs" : NameHas(Name, { "brutal" }) ? L"Brutal Bastion" : L"";
        BossGroups.push_back({ Start, Place.Points, Where });
        auto Group = (int32)BossGroups.size() - 1;
        BossGroups[Group].bKnowsWater = bKnowsWater;

        int32 Guards = std::clamp(FConfiguration::BossGuards, 0, 4);
        for (int32 Index = 0; Index <= Guards; Index++)
        {
            auto Beside = Start;
            for (int32 Turn = 0; Index && Turn < 12; Turn++)
            {
                auto Side = Start + Rotate2D(FVector(260.0, 0, 0), Index * 120.0 + Turn * 30.0);
                if (bKnowsWater && IsWet(Place.Spawner, Side))
                    continue;
                Beside = Side;
                break;
            }
            auto Spot = OnGround(Place.Spawner, Beside);
            if (!RequestSpawnOf(bNative ? (Index ? GuardData : BossData) : GetPhoebeSpawnerData(), Spot))
                BotLog("[Boss] The spawner refused %s\n", Index ? "a guard" : "Highcard");
            PendingGuards.push_back({ Spot, (uint8)(Index ? RoleGuard : RoleBoss), Group, Time, !bNative });
        }
        BotLog("[Boss] Highcard and %d guards asked for at (%.0f, %.0f, %.0f), %s\n", Guards, (double)Start.X, (double)Start.Y, (double)Start.Z, bNative ? "the game's own pawns" : "stand-ins");
        ShowVault(Place.Spawner);
    }
    return bNative ? EBossPlan::Native : EBossPlan::StandIns;
}

// Loot

static void DropGuardLoot(const FGuardLoot& Loot)
{
    std::vector<const UFortItemDefinition*> There;
    auto Pickups = GetActorsOfClass(AFortPickupAthena::StaticClass());
    int32 Coins = 0;
    for (auto& Actor : Pickups)
    {
        double Distance = Actor && !Actor->bActorIsBeingDestroyed ? (Actor->K2_GetActorLocation() - Loot.Location).Magnitude() : 1e9;
        if (Distance > 900.0)
            continue;
        auto Definition = ((AFortPickupAthena*)Actor)->PrimaryPickupItemEntry.ItemDefinition;
        if (Definition && Definition == Items::LlamaCoin() && Distance < 250.0)
        {
            Actor->K2_DestroyActor();
            Coins++;
            continue;
        }
        There.push_back(Definition);
    }
    Pickups.Free();

    int32 Dropped = 0, Skipped = 0;
    auto Drop = [&](const UFortItemDefinition* Definition, int32 Count, int32 Loaded) {
        if (!Definition || Count <= 0)
            return;
        if (std::find(There.begin(), There.end(), Definition) != There.end())
        {
            Skipped++;
            return;
        }
        Dropped += AFortInventory::SpawnPickup(Loot.Location, Definition, Count, Loaded, EFortPickupSourceTypeFlag::GetOther(), EFortPickupSpawnSource::GetLootDrop()) != nullptr;
    };
    bool bBoss = Loot.Role == RoleBoss;
    if (bBoss)
        Drop(GetKeycard(), 1, 0);
    if (Loot.Gun)
    {
        auto Stats = GetGunStats(Loot.Gun);
        Drop(Loot.Gun, 1, Stats ? Stats->ClipSize : 0);
        Drop(((UFortWorldItemDefinition*)Loot.Gun)->GetAmmoWorldItemDefinition_BP(), bBoss ? 60 : 30, 0);
    }
    BotLog("[Boss] %s dropped %d things (%d were on the ground already, %d piles of coins removed), keycard %s\n", bBoss ? "Highcard" : "A guard", Dropped, Skipped, Coins, !bBoss ? "not his" : GetKeycard() ? "included" : "NOT FOUND in the game files");
}

static void HandleGuardElimination(FBot& Bot, ABotPawn* Pawn)
{
    auto KillerController = FindKiller(Bot, Pawn);
    auto Killer = KillerController ? GetControllerPlayerState(KillerController) : nullptr;
    GuardLoot.push_back({ Pawn ? Pawn->K2_GetActorLocation() : Bot.LastPlace, Bot.Role, GunOf(Bot.Role), Now() + 0.8 });
    if (Killer)
        QueueTaunt(KillerController, false);
    BotLog("[Boss] %s was eliminated by %s\n", Bot.Role == RoleBoss ? "Highcard" : "A guard", !Killer ? "nobody" : IsTracked(KillerController) ? "a bot" : "a player");
}

// The vault

struct FVaultTry
{
    FWeakObjectPtr Player, Kiosk;
    double At;
};
static std::vector<FVaultTry> VaultTries;

static std::vector<FWeakObjectPtr> OpenedVaults;

static bool IsVaultOpen(AActor* Door)
{
    if (!Door)
        return false;
    for (auto& Opened : OpenedVaults)
        if (Opened.Get() == Door)
            return true;
    return ReadByteProp(Door, "VaultState") == 4;
}

static void HandleKiosk(AActor* PlayerController, AActor* Kiosk)
{
    if (LowerName(Kiosk->Class).find("bunkerkeycardkiosk") == std::string::npos || Items::Count(PlayerController, GetKeycard()) <= 0)
        return;
    for (auto& Try : VaultTries)
        if (Try.Kiosk.Get() == Kiosk)
            return;
    VaultTries.push_back({ FWeakObjectPtr(PlayerController), FWeakObjectPtr(Kiosk), Now() + 1.8 });
}

void Bots::OnInteract(AActor* PlayerController, AActor* Actor)
{
    if (!FConfiguration::bBosses || !PlayerController || !Actor)
        return;
    static int Faults = 0;
    bool bOk = true;
    GCrashGuardDepth++;
    __try
    {
        HandleKiosk(PlayerController, Actor);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        bOk = false;
    }
    GCrashGuardDepth--;
    if (!bOk && Faults++ < 5)
        BotLog("[Boss] The vault kiosk faulted (%d)\n", Faults);
}

static void OpenVault(AActor* PlayerController, AActor* Kiosk)
{
    auto Door = FindVaultDoor(Kiosk);
    if (!Door || IsVaultOpen(Door))
    {
        BotLog("[Boss] %s\n", Door ? "The vault is open already" : "This kiosk has no vault door");
        return;
    }
    bool bTaken = Items::Count(PlayerController, GetKeycard()) <= 0;
    if (!bTaken)
        Items::Take(PlayerController, GetKeycard(), 1);
    if (auto Attached = Kiosk->GetOffset("AttachedLockActor"); Attached != (uint32)-1)
        *(AActor**)(__int64(Kiosk) + Attached) = Door;
    if (auto Function = Door->GetFunction("VaultOpen"))
        Door->ProcessEvent(Function, nullptr);
    OpenedVaults.push_back(FWeakObjectPtr(Door));
    Door->ForceNetUpdate();
    Kiosk->ForceNetUpdate();
    BotLog("[Boss] Vault opened from here (%s), state %d, card taken by %s\n", Door->Name.ToString().c_str(), (int)ReadByteProp(Door, "VaultState"), bTaken ? "the kiosk" : "the server");
}

static void TickVaults(AFortGameMode* GameMode, double Time)
{
    for (size_t i = 0; i < VaultTries.size(); i++)
        if (Time >= VaultTries[i].At)
        {
            auto Player = GetWeak(VaultTries[i].Player), Kiosk = GetWeak(VaultTries[i].Kiosk);
            VaultTries.erase(VaultTries.begin() + i);
            if (Player && Kiosk)
                OpenVault(Player, Kiosk);
            return;
        }

    static double NextLook = 0;
    static std::unordered_map<const void*, double> Since;
    if (Time < NextLook || BossGroups.empty() || !GetKeycard())
        return;
    NextLook = Time + 0.5;
    std::vector<AActor*> Holders;
    for (auto& Player : GameMode->AlivePlayers)
        if (Player && ((AFortPlayerControllerAthena*)Player)->MyFortPawn && Items::Count((AActor*)Player, GetKeycard()) > 0)
            Holders.push_back((AActor*)Player);
    if (Holders.empty())
    {
        Since.clear();
        return;
    }
    auto Kiosks = GetActorsOfClass(FindClass("BGA_MMObj_BunkerKeycardKiosk_C"));
    for (auto Holder : Holders)
    {
        auto Location = ((AFortPlayerControllerAthena*)Holder)->MyFortPawn->K2_GetActorLocation();
        AActor* At = nullptr;
        for (auto& Kiosk : Kiosks)
            if (Kiosk && (Kiosk->K2_GetActorLocation() - Location).Magnitude() < 260.0 && !IsVaultOpen(FindVaultDoor(Kiosk)))
                At = Kiosk;
        if (!At)
            Since.erase(Holder);
        else if (Since.find(Holder) == Since.end())
            Since[Holder] = Time;
        else if (Time - Since[Holder] > 5.0)
        {
            Since[Holder] = Time + 1e6;
            OpenVault(Holder, At);
        }
    }
    Kiosks.Free();
}

// Tick

static void TickBossesImpl(AFortGameMode* GameMode, uint8 GamePhase, double Time)
{
    static bool bPlanned = false, bMarked = false;
    static int32 Tries = 0;
    static double NextTry = 0, AskedAt = 0;

    for (size_t i = 0; i < GuardLoot.size(); i++)
        if (Time >= GuardLoot[i].At)
        {
            auto Loot = GuardLoot[i];
            GuardLoot.erase(GuardLoot.begin() + i);
            DropGuardLoot(Loot);
            return;
        }

    if ((EAthenaGamePhase)GamePhase != EAthenaGamePhase::SafeZones || bDeclaredWinner)
        return;
    TickVaults(GameMode, Time);

    auto SafeZone = GetSafeZoneIndicator();
    if (!bPlanned && Time >= NextTry && BossGroups.empty() && SafeZone && SafeZone->CurrentPhase >= FConfiguration::BossSpawnPhase)
    {
        NextTry = Time + 5.0;
        if (!EnsureBotSystems(GameMode))
            return;
        bPlanned = ++Tries >= 3;
        auto Plan = PlanBosses(GameMode, SafeZone, Time);
        if (Plan != EBossPlan::NoPlace)
        {
            bPlanned = true;
            AskedAt = Time;
            bMarked = Plan == EBossPlan::Native;
        }
        else if (bPlanned)
            BotLog("[Boss] No boss spawner on this map, no boss this match\n");
    }

    for (auto& Pending : PendingGuards)
        if (!Pending.bStandIn && Time - Pending.AskedAt > 12.0)
        {
            BotLog("[Boss] The game didn't spawn %s, a bot stands in\n", Pending.Role == RoleBoss ? "Highcard" : "a guard");
            Pending.bStandIn = true;
            Pending.AskedAt = Time;
            RequestSpawnOf(GetPhoebeSpawnerData(), Pending.Location);
            return;
        }

    if (bMarked && PendingGuards.empty() && Time - AskedAt > 25.0)
    {
        bMarked = false;
        MarkNativeTry(false);
    }
}

static void TickBosses(AFortGameMode* GameMode, uint8 GamePhase, double Time)
{
    static int Faults = 0;
    if (!FConfiguration::bBosses || Faults >= 5)
        return;
    bool bOk = true;
    GCrashGuardDepth++;
    __try
    {
        TickBossesImpl(GameMode, GamePhase, Time);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        bOk = false;
    }
    GCrashGuardDepth--;
    if (!bOk)
        BotLog("[Boss] Faulted (%d)\n", ++Faults);
}

// Brain

static void KeepOnLeash(FBot& Bot, const FVector& Home, double Leash)
{
    if (!Bot.bHasMoveGoal)
        return;
    auto Out = Bot.MoveGoal - Home;
    Out.Z = 0;
    double Distance = Out.Magnitude();
    if (Distance > Leash)
    {
        auto Goal = Home + Out * (Leash / Distance);
        Goal.Z = Bot.MoveGoal.Z;
        Bot.MoveGoal = Goal;
    }
}

static void TickGuard(AFortGameMode* GameMode, FBot& Bot, ABotController* Controller, ABotPawn* Pawn, double Time)
{
    auto Brain = (UBotBrain*)Controller->BrainComponent;
    if (Brain && Brain->IsRunning())
        SetBrainActive(Controller, false);

    auto& Group = BossGroups[Bot.Group];
    auto Location = Pawn->K2_GetActorLocation();
    Bot.LastPlace = Location;
    float HealthNow = Pawn->GetHealth() + Pawn->GetShield();
    bool bHit = Bot.LastHealthSeen >= 0.f && HealthNow < Bot.LastHealthSeen - 0.5f;
    if (bHit)
        Bot.LastDamageTime = Time;
    Bot.LastHealthSeen = HealthNow;
    Bot.bWantSprint = Bot.bWantTactical = Bot.bRetreating = Bot.bRotating = false;
    auto Movement = (UBotMovement*)Pawn->CharacterMovement;
    bool bHeard = Listen(Bot, Pawn, Time);

    double Leash = (std::max)(1500.f, FConfiguration::BossLeash);
    double FromHome = Dist2D(Location, Group.Home);
    if (FromHome > Leash * 1.15 && Time >= Bot.GoHomeUntil)
        Bot.GoHomeUntil = Time + 6.0;
    bool bGoingHome = Time < Bot.GoHomeUntil && FromHome > Leash * 0.5 && Time - Bot.LastDamageTime > 2.0;

    bool bFighting = false;
    if (bGoingHome)
    {
        Bot.Target = FWeakObjectPtr();
        StopFiring(Bot, Pawn);
        if (Time >= Bot.DetourUntil)
            SetGoalOnce(Bot, Group.Home, Time);
        Bot.bWantSprint = true;
    }
    else
    {
        if (bHit)
            ReactToHit(Bot, Controller, Pawn, GetWeak<ABotPawn>(Bot.Target), Time);
        bFighting = TickCombat(GameMode, Bot, Controller, Pawn, Time);
    }

    if (bFighting)
    {
        if (auto Target = GetWeak(Bot.Target))
        {
            Bot.SearchSpot = Target->K2_GetActorLocation();
            Bot.SearchUntil = Time + 6.0;
        }
        KeepOnLeash(Bot, Group.Home, Leash);
    }
    else if (!bGoingHome)
    {
        SetCrouch(Bot, Pawn, false);
        auto Heard = bHeard ? GetWeak<ABotPawn>(Bot.HeardSource) : nullptr;
        auto HeardBot = Heard ? FindBotByPawn(Heard) : nullptr;
        if (Heard && !IsPawnDead(Heard) && !(HeardBot && HeardBot->Role) && Time >= Bot.NextNoiseReactTime)
        {
            Bot.NextNoiseReactTime = Time + 1.5;
            Bot.SearchSpot = Bot.HeardLocation;
            Bot.SearchUntil = Time + 8.0;
            Controller->SetControlRotation(MakeRotator(0, LookAt(Location, Bot.HeardLocation).Yaw));
        }
        if (Time < Bot.SearchUntil)
        {
            if (Dist2D(Bot.SearchSpot, Location) < 250.0)
                Bot.SearchUntil = 0;
            else if (Time >= Bot.DetourUntil)
                SetGoalOnce(Bot, Bot.SearchSpot, Time);
            KeepOnLeash(Bot, Group.Home, Leash);
            Bot.bWantSprint = true;
        }
        else if (Time >= Bot.DetourUntil)
        {
            ABotPawn* Boss = nullptr;
            if (Bot.Role == RoleGuard)
                for (auto& Other : AllBots)
                    if (Other.Role == RoleBoss && Other.Group == Bot.Group && Other.State == EBotState::Playing)
                        Boss = GetWeak<ABotPawn>(Other.Pawn);
            if (Boss)
            {
                auto Side = Boss->K2_GetActorLocation() + Rotate2D(FVector(-150.0, Bot.PatrolIndex % 2 ? 280.0 : -280.0, 0), Boss->K2_GetActorRotation().Yaw);
                double Distance = Dist2D(Side, Location);
                if (Distance > 260.0)
                    SetGoalOnce(Bot, Side, Time);
                Bot.bWantSprint = Distance > 1200.0;
            }
            else if (!Bot.bHasMoveGoal && Time >= Bot.PatrolWaitUntil && !Group.Points.empty())
            {
                auto Point = Group.Points[Bot.PatrolIndex++ % Group.Points.size()];
                if (Group.Points.size() < 2 || Dist2D(Point, Location) < 200.0)
                    Point = Group.Home + Rotate2D(FVector(RandRange(300.f, 1000.f), 0, 0), RandRange(0.f, 360.f));
                SetGoal(Bot, Point, Time);
                Bot.PatrolWaitUntil = Time + RandRange(4.f, 9.f);
            }
            KeepOnLeash(Bot, Group.Home, Leash);
        }
    }

    if (Time < Bot.DodgeUntil && !bGoingHome)
    {
        SetCrouch(Bot, Pawn, false);
        SetGoal(Bot, Location + Bot.DodgeDirection * 600.0, Time);
        Bot.bWantSprint = true;
    }
    if (KeepDry(Bot, Pawn, Movement, Location, Time))
        return;
    SetTacticalSprint(Bot, Pawn, Bot.bWantSprint && !Bot.bCrouched && Movement && Movement->IsMovingOnGround());
    TickSteering(Bot, Controller, Pawn, Time, !bFighting);
}
