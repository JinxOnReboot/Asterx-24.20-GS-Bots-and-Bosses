#include "pch.h"
#include "../Public/Bots.h"
#include "../Public/Augments.h"
#include "../Public/Bounties.h"
#include "../Public/Items.h"
#include "../Public/Overlay.h"
#include "../Public/Stations.h"
#include "../Public/Arena.h"
#include "../Public/Spectator.h"
#include "../../FortniteGame/Public/BattleRoyaleGamePhaseLogic.h"
#include "../../FortniteGame/Public/FortGameMode.h"
#include "../../FortniteGame/Public/FortInventory.h"
#include "../../FortniteGame/Public/FortKismetLibrary.h"
#include "../../FortniteGame/Public/FortPlayerControllerAthena.h"
#include "../../FortniteGame/Public/FortWeapon.h"
#include "../../FortniteGame/Public/FortLootPackage.h"
#include "../../FortniteGame/Public/BuildingContainer.h"
#include "../Public/Configuration.h"
#include "../Public/LateGame.h"
#include "../Plugins/CrashReporter/Public/CrashReporter.h"
#include <random>
#include <unordered_map>
#include <deque>
#include <algorithm>
#include <cstdarg>
#include <share.h>
#include <objbase.h>

extern uint64_t NotifyGameMemberAdded_;
extern uint64_t InitializePlayerGameplayAbilities_;

static void BotLog(const char* Format, ...)
{
    static FILE* File = nullptr;
    static bool bOpened = false;
    if (!bOpened)
    {
        bOpened = true;
        HMODULE Module = nullptr;
        wchar_t Path[MAX_PATH]{};
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)&BotLog, &Module) &&
            GetModuleFileNameW(Module, Path, MAX_PATH))
        {
            std::wstring LogPath = Path;
            auto Folder = LogPath.substr(0, LogPath.find_last_of(L"\\/") + 1);
            LogPath = Folder + L"Asterx-24.20-Bots.log";
            MoveFileExW(LogPath.c_str(), (Folder + L"Asterx-24.20-Bots-previous.log").c_str(), MOVEFILE_REPLACE_EXISTING);
            File = _wfsopen(LogPath.c_str(), L"w", _SH_DENYNO);
        }
    }

    char Buffer[1024];
    va_list Args;
    va_start(Args, Format);
    vsnprintf(Buffer, sizeof(Buffer), Format, Args);
    va_end(Args);

    if (File)
    {
        fputs(Buffer, File);
        fflush(File);
    }
    printf("%s", Buffer);
}

void Bots::Log(const char* Format, ...)
{
    char Buffer[1024];
    va_list Args;
    va_start(Args, Format);
    vsnprintf(Buffer, sizeof(Buffer), Format, Args);
    va_end(Args);
    BotLog("%s", Buffer);
}

class ABotController : public AActor
{
public:
    DEFINE_PROP(Pawn, AActor*);
    DEFINE_PROP(PlayerState, AFortPlayerStateAthena*);
    DEFINE_PROP(BrainComponent, UObject*);
    DEFINE_PROP(Blackboard, UObject*);
    DEFINE_PROP(BehaviorTree, UObject*);
    DEFINE_PROP(Inventory, AFortInventory*);

    DEFINE_FUNC(RunBehaviorTree, bool);
    DEFINE_FUNC(SetControlRotation, void);
    DEFINE_FUNC(LineOfSightTo, bool);
    DEFINE_FUNC(IsMoveInputIgnored, bool);
    DEFINE_FUNC(ResetIgnoreMoveInput, void);

    DEFINE_FUNC(PlayEmote, void);
    DEFINE_FUNC(StopEmote, void);
};

class UBotBrain : public UObject
{
public:
    DEFINE_FUNC(StopLogic, void);
    DEFINE_FUNC(RestartLogic, void);
    DEFINE_FUNC(IsRunning, bool);
};

class UBotBlackboard : public UObject
{
public:
    DEFINE_FUNC(SetValueAsBool, void);
    DEFINE_FUNC(SetValueAsEnum, void);
    DEFINE_FUNC(SetValueAsVector, void);
};

class UBotMovement : public UCharacterMovementComponent
{
public:
    DEFINE_FUNC(DisableMovement, void);
    DEFINE_FUNC(IsMovingOnGround, bool);
};

class ABotPawn : public AFortPlayerPawnAthena
{
public:
    DEFINE_BITFIELD_PROP(bIsDying);

    DEFINE_FUNC(AddMovementInput, void);
    DEFINE_FUNC(IsDead, bool);
    DEFINE_FUNC(ForceKill, void);
    DEFINE_FUNC(SetActorEnableCollision, void);
    DEFINE_FUNC(PawnStartFire, void);
    DEFINE_FUNC(PawnStopFire, void);
    DEFINE_FUNC(SetMaxShield, void);
    DEFINE_FUNC(Jump, void);
    DEFINE_FUNC(Crouch, void);
    DEFINE_FUNC(UnCrouch, void);

    DEFINE_BITFIELD_PROP(bIsTacticalSprinting);
    DEFINE_FUNC(OnRep_IsTacticalSprinting, void);
    DEFINE_FUNC(SetMovementSpeedMultiplier, void);
};

class UBotAISpawner : public UObject
{
public:
    DEFINE_FUNC(RequestSpawn, int32);
};

class UFortAthenaAISpawnerData : public UObject
{
public:
    UCLASS_COMMON_MEMBERS(UFortAthenaAISpawnerData);

    DEFINE_STATIC_FUNC(CreateComponentListFromClass, UObject*);
};

class AFortPlayerStateAthenaBot : public AFortPlayerStateAthena
{
public:
    DEFINE_FUNC(OnRep_TeamIndex, void);
};

enum class ELobbyActivity : uint8
{
    None,
    Pickaxe,
    Sprint,
    Run,
    Dance,
    Idle,
    Num
};

enum class EBotSkill : uint8
{
    Beginner,
    Good,
    Strong,
    Num
};

struct FSkillProfile
{
    const char* Name;
    float AimErrorScale;
    float HitChance;
    float ReactionMin, ReactionMax;
    float SwitchDelay;
    float HealHealthBelow, HealShieldBelow;
    float HealSafeDistance;
    int32 SprintChance;
    bool bCrouchShoots;
    bool bRetreatsToHeal;
    bool bShotgunCombo;
    int32 Guns, Heals;
};

// aim error, hit chance, reaction (min, max), weapon switch, heal below (health, shield), heal distance, sprint %, crouches, retreats, combo, guns, heals
static const FSkillProfile SkillProfiles[(int)EBotSkill::Num] = {
    { "beginner", 1.0f, 0.15f, 0.6f, 1.2f, 1.6f, 50.f, 0.f, 1200.f, 55, false, false, false, 1, 1 },
    { "good", 0.45f, 0.30f, 0.3f, 0.6f, 0.8f, 70.f, 40.f, 2500.f, 85, false, true, false, 2, 2 },
    { "strong", 0.17f, 0.45f, 0.12f, 0.3f, 0.35f, 90.f, 75.f, 3000.f, 100, true, true, true, 3, 3 },
};

// Play styles
enum class EBotStyle : uint8
{
    Aggressive,
    Builder,
    Defensive,
    Tactical,
    Competitive,
    Unpredictable,
    Num
};

static const char* StyleNames[(int)EBotStyle::Num] = { "aggressive", "builder", "defensive", "tactical", "competitive", "unpredictable" };

struct FBotTraits
{
    float Aggression;
    float Building;
    float Caution;
    float Tactics;
    float Mechanics;
    float Mistakes;
};

static const FBotTraits StyleTraits[(int)EBotStyle::Unpredictable] = {
    { 0.90f, 0.50f, 0.20f, 0.35f, 0.55f, 0.50f },
    { 0.60f, 0.95f, 0.40f, 0.50f, 0.75f, 0.40f },
    { 0.25f, 0.65f, 0.90f, 0.50f, 0.55f, 0.40f },
    { 0.50f, 0.50f, 0.60f, 0.90f, 0.60f, 0.35f },
    { 0.75f, 0.85f, 0.55f, 0.80f, 0.95f, 0.15f },
};

enum EBoxSlot : int32
{
    SlotWallPX,
    SlotWallPY,
    SlotWallNX,
    SlotWallNY,
    SlotFloor,
    SlotRoof,
    SlotCone,
    SlotNum
};

enum class EBotState : uint8
{
    Playing,
    OnBus,
    Skydiving,
    Dead
};

struct FBot
{
    FWeakObjectPtr Controller;
    FWeakObjectPtr Pawn;
    FWeakObjectPtr PlayerState;
    EBotState State = EBotState::Playing;
    EBotSkill Skill = EBotSkill::Good;

    EBotStyle Style = EBotStyle::Tactical;
    EBotStyle ActiveStyle = EBotStyle::Tactical;
    FBotTraits Traits{};
    float TraitOffsets[6]{};
    double NextStyleSwitchTime = 0;

    double NextHearTime = 0;
    double LastHeardTime = -100;
    FVector HeardLocation;
    FWeakObjectPtr HeardSource;
    double LastNoiseCheck = 0;

    float Stamina = 1.f;
    bool bExhausted = false;
    bool bWantTactical = false;
    double LastTacticalTime = -100;
    double LastStaminaTime = 0;
    float StaminaRegenDelay = 5.5f;
    FWeakObjectPtr MovementSet;
    float BaseSprintSpeed = -1.f, BaseRunSpeed = -1.f, SavedMaxWalkSpeed = -1.f;
    int32 SpeedMode = -1;

    double GroundZ = 0;
    bool bGroundKnown = false;
    double NextGroundCheckTime = 0;

    double NextWeaponCheckTime = 0;
    double NextWeaponSwitchTime = 0;
    double ComboUntil = 0;

    bool bHealing = false;
    bool bHealFired = false;
    double HealFireTime = 0;
    double HealEnd = 0;
    FGuid HealGuid;
    const UFortItemDefinition* HealItem = nullptr;
    float HealStartHealth = 0, HealStartShield = 0;
    double NextHealCheckTime = 0;
    double LastDamageTime = -100;
    float LastHealthSeen = -1.f;
    double RetreatUntil = 0;

    bool bWantSprint = false;
    bool bTacticalSprinting = false;
    bool bSprintThisRun = false;
    double NextSprintRollTime = 0;
    bool bCrouched = false;
    double NextCrouchToggleTime = 0;
    double NextAvoidCheckTime = 0;
    float AvoidYaw = 0;
    double AvoidUntil = 0;
    float AvoidSide = 0;
    double AvoidSideUntil = 0;
    bool bRetreating = false;

    double JumpTime = -1;
    FVector LandingTarget;
    double SkydiveStartTime = 0;
    double LastMoveTime = 0;
    double NextStormDamageTime = 0;
    double DeathTime = 0;

    double NextDirectorTime = 0;
    FVector LastDirectorLocation;
    int32 IdleChecks = 0;
    FWeakObjectPtr LootTarget;
    double LootTargetTime = 0;
    std::vector<std::pair<const void*, double>> SkippedLoot;
    double LandTime = 0;
    bool bRotating = false;

    FVector MoveGoal;
    bool bHasMoveGoal = false;
    double MoveGoalTime = 0;
    FVector LastStuckLocation;
    double NextStuckCheckTime = 0;
    int32 StuckCount = 0;
    FWeakObjectPtr Target;
    double NextTargetSearchTime = 0;
    bool bFiring = false;
    double NextFireToggleTime = 0;
    double StrafeUntil = 0;
    float StrafeDirection = 1.f;
    float AimErrorPitch = 0, AimErrorYaw = 0;
    double NextAimErrorTime = 0;
    double SlowTime = 0;
    double LastSkydiveZ = 0;
    double SkydiveStillTime = 0;
    bool bGlideLogged = false;
    FWeakObjectPtr LastAttacker;
    double NextShotTime = 0;
    double DetourUntil = 0;
    FWeakObjectPtr HuntTarget;
    double NextBuildTime = 0;
    double LastBoxTime = -100;
    float LastBuildHealth = -1.f;
    double AggroTime = 0;
    bool bAggroWallPending = false;

    float Mats = -1.f;
    double LastMatsTime = 0;

    bool bBoxed = false;
    FVector BoxTile;
    FWeakObjectPtr BoxPieces[SlotNum];
    uint8 BoxOwned = 0;
    uint8 BoxWorldCover = 0;
    double RepairAt[SlotNum]{};
    FWeakObjectPtr BoxTaken[SlotNum];
    int32 BoxLosses = 0, BoxLossLimit = 2;
    int32 RetakeSlot = -1;
    double RetakeUntil = 0;
    int32 WatchSlot = -1;
    double PrefireAt = 0;
    int32 BoxesThisFight = 0;
    int32 MaxBoxesPerFight = 3;
    double LastFightTime = -100;
    const UClass* BoxWallClass = nullptr;
    const char* BoxMaterial = "W";
    FWeakObjectPtr BoxThreat;
    double BoxThreatSeen = -100;
    double BoxStartTime = 0;
    float BoxCalmNeeded = 5.5f;
    int32 EditSide2 = -1;
    double HesitateUntil = 0;
    double NextNoiseReactTime = 0;
    double NextBoxFightRoll = 0;
    double NextRepairTime = 0;
    uint8 EditPhase = 0;
    int32 EditSide = -1;
    double EditPhaseEnd = 0;
    double NextEditTime = 0;

    uint8 Move = 0;
    FVector MoveTile;
    int32 MoveSide = 0, MoveTurn = 0;
    int32 MoveStep = 0, MoveLevels = 0;
    bool bMoveInside = false, bMoveHeal = false, bMoveCorner = false, bMoveNextPlaced = false, bMoveJumped = false;
    double MoveStart = 0, MoveStepStart = 0, NextMoveRoll = 0;
    uint8 SiegePhase = 0;
    double SiegePhaseEnd = 0, NextPieceAt = 0, SiegeWallAt = 0;
    int32 SiegePeeks = 0, SiegePlan = 0;
    bool bSiegeTaking = false;
    FVector BlockTile;
    double BlockAt = 0, NextBlockRoll = 0;
    FWeakObjectPtr LastEnemy;
    double LastEnemySeen = -100, LastEnemyHeard = -100, NextSightTime = 0;
    bool bSeesEnemy = false;
    FWeakObjectPtr ShotPiece;
    float ShotPieceHealth = 0;
    double NextPieceShotTime = 0, NextLedgeTime = 0;

    FVector EditOpening;
    bool bEditOpening = false;
    FVector ExitPoint;
    double ExitUntil = 0;

    double NextBoxedCheck = 0, BoxedSince = 0;
    float BoxedPatience = 2.5f;
    bool bRaid = false, bRaidStair = false;

    bool bRoofLost = false;
    double RoofStairAt = 0, RoofHoldUntil = 0;
    int32 RoofSide = -1;

    double DodgeUntil = 0, NextDodgeRoll = 0;
    FVector DodgeDirection;

    FWeakObjectPtr BreakTarget;
    FVector BreakPoint;
    double BreakUntil = 0;
    uint8 OverStep = 0;
    FVector OverTile;
    int32 OverSide = 0;
    double OverUntil = 0;

    double BridgeZ = 0, BridgeUntil = 0, NextBridgeAt = 0, SwimStart = 0;
    int32 BridgeSide = 0;
    FVector BridgeTile;

    double NextSituationTime = 0;
    int32 SeenEnemies = 0;
    bool bSurrounded = false;
    FVector DangerCenter;
    double DisengageUntil = 0, NextDisengageRoll = 0;
    FVector DisengageGoal;
    bool bDisengageWall = false;
    double PushUntil = 0, NextPushRoll = 0;
    double FightStart = 0, NextAngleTime = 0, AngleUntil = 0;

    uint8 OdmPhase = 0;
    double OdmPhaseStart = 0, OdmNextTry = 0, OdmLastCheck = 0;
    FVector OdmAnchor, OdmLastLocation, OdmHeading;
    int32 OdmChain = 0;
    bool bOdmCables = false;
    FVector OdmStart;
    double OdmTop = 0;
    double OdmTestUntil = 0;

    bool bSkinDone = false;
    int32 SkinTries = 0;

    ELobbyActivity LobbyActivity = ELobbyActivity::None;
    double LobbyActivityEnd = 0;
    FVector LobbyHome;
    bool bHasLobbyHome = false;
    double NextLobbyMoveTime = 0;
    double NextLobbyJumpTime = 0;
    double NextEmoteTime = 0;
    bool bEmoting = false;
    int32 NormalMovementStyle = -1;

    double TauntAt = 0;
    double TauntUntil = 0;
    double NextTauntLook = 0;

    FVector DryPlace;
    bool bHasDryPlace = false;
    double NextWaterLook = 0, LastRescue = -100.0;
    uint8 Role = 0;
    int32 Group = 0;
    int32 PatrolIndex = 0;
    double PatrolWaitUntil = 0, GoHomeUntil = 0, SearchUntil = 0;
    FVector SearchSpot, LastPlace;
};

static bool TraceWorld(AActor* Ignore, const FVector& Start, const FVector& End, FVector* OutHit = nullptr, AActor** OutActor = nullptr);

static std::vector<FBot> AllBots;
static int32 RequestedBots = 0;
static int32 SpawnedBots = 0;
static bool bDeclaredWinner = false;
static uint8 LastGamePhase = 0;
static uint8 LastGamePhaseStep = 0;
static double NextScanTime = 0;
static std::mt19937 Rng((uint32_t)time(nullptr));

// Helpers

static float RandRange(float Min, float Max)
{
    return std::uniform_real_distribution<float>(Min, Max)(Rng);
}

static int RandInt(int Min, int Max)
{
    return std::uniform_int_distribution<int>(Min, Max)(Rng);
}

static bool Chance(float Probability)
{
    return Probability > 0.f && RandRange(0.f, 1.f) < Probability;
}

// Traits

static float Clamp01(float Value)
{
    return std::clamp(Value, 0.02f, 1.f);
}

static void UpdateTraits(FBot& Bot)
{
    auto Style = Bot.ActiveStyle == EBotStyle::Unpredictable ? EBotStyle::Tactical : Bot.ActiveStyle;
    auto Base = StyleTraits[(int)Style];
    static const float MechanicsScale[(int)EBotSkill::Num] = { 0.45f, 0.75f, 1.f };
    static const float ExtraMistakes[(int)EBotSkill::Num] = { 0.4f, 0.15f, 0.f };

    float* Values[6] = { &Base.Aggression, &Base.Building, &Base.Caution, &Base.Tactics, &Base.Mechanics, &Base.Mistakes };
    for (int i = 0; i < 6; i++)
        *Values[i] = Clamp01(*Values[i] + Bot.TraitOffsets[i]);
    Base.Mechanics = Clamp01(Base.Mechanics * MechanicsScale[(int)Bot.Skill]);
    Base.Mistakes = Clamp01(Base.Mistakes + ExtraMistakes[(int)Bot.Skill]);
    Bot.Traits = Base;
}

static EBotStyle RollStyle()
{
    int32 Weights[(int)EBotStyle::Num] = { FConfiguration::BotStyleAggressive, FConfiguration::BotStyleBuilder, FConfiguration::BotStyleDefensive,
                                           FConfiguration::BotStyleTactical, FConfiguration::BotStyleCompetitive, FConfiguration::BotStyleUnpredictable };
    int32 Total = 0;
    for (auto& Weight : Weights)
        Total += Weight = (std::max)(0, Weight);
    if (Total <= 0)
        return EBotStyle::Tactical;

    int32 Roll = RandInt(0, Total - 1);
    for (int i = 0; i < (int)EBotStyle::Num; i++)
    {
        Roll -= Weights[i];
        if (Roll < 0)
            return (EBotStyle)i;
    }
    return EBotStyle::Tactical;
}

static void TickStyle(FBot& Bot, double Time)
{
    if (Bot.Style != EBotStyle::Unpredictable || Time < Bot.NextStyleSwitchTime)
        return;
    Bot.NextStyleSwitchTime = Time + RandRange(15.f, 40.f);
    auto Old = Bot.ActiveStyle;
    while (Bot.ActiveStyle == Old)
        Bot.ActiveStyle = (EBotStyle)RandInt(0, (int)EBotStyle::Unpredictable - 1);
    UpdateTraits(Bot);
}

static bool Mistake(const FBot& Bot, float BaseChance)
{
    return Chance(BaseChance * Bot.Traits.Mistakes * FConfiguration::BotMistakeScale);
}

static double Now()
{
    return UGameplayStatics::GetTimeSeconds(UWorld::GetWorld());
}

static FRotator MakeRotator(double Pitch, double Yaw, double Roll = 0)
{
    FRotator Rot{};
    Rot.Pitch = Pitch;
    Rot.Yaw = Yaw;
    Rot.Roll = Roll;
    return Rot;
}

static FRotator LookAt(const FVector& From, const FVector& To)
{
    auto Dir = To - From;
    double Flat = sqrt(Dir.X * Dir.X + Dir.Y * Dir.Y);
    return MakeRotator(atan2(Dir.Z, Flat) * 57.29577951308232, atan2(Dir.Y, Dir.X) * 57.29577951308232);
}

static double Dist2D(const FVector& A, const FVector& B)
{
    double X = A.X - B.X, Y = A.Y - B.Y;
    return sqrt(X * X + Y * Y);
}

template <typename T = AActor>
static T* GetWeak(const FWeakObjectPtr& Ptr)
{
    auto Actor = (T*)Ptr.Get();
    if (!Actor || Actor->bActorIsBeingDestroyed)
        return nullptr;
    return Actor;
}

static AFortGameMode* GetGameMode()
{
    auto World = UWorld::GetWorld();
    return World ? (AFortGameMode*)World->AuthorityGameMode : nullptr;
}

static UFortGameStateComponent_BattleRoyaleGamePhaseLogic* GetGamePhaseLogic()
{
    if (VersionInfo.FortniteVersion < 25.20)
        return nullptr;
    return UFortGameStateComponent_BattleRoyaleGamePhaseLogic::Get(UWorld::GetWorld());
}

static uint8 ReadByteProp(UObject* Object, const char* Name)
{
    if (!Object)
        return 0;
    auto Offset = Object->GetOffset(Name);
    return Offset != -1 ? *(uint8*)(__int64(Object) + Offset) : 0;
}

static uint8 GetGamePhase()
{
    if (auto GamePhaseLogic = GetGamePhaseLogic())
        return ReadByteProp(GamePhaseLogic, "GamePhase");

    auto GameMode = GetGameMode();
    return GameMode && GameMode->GameState ? GameMode->GameState->GamePhase : 0;
}

static uint8 GetGamePhaseStep()
{
    if (auto GamePhaseLogic = GetGamePhaseLogic())
        return ReadByteProp(GamePhaseLogic, "GamePhaseStep");

    auto GameMode = GetGameMode();
    return GameMode ? ReadByteProp(GameMode->GameState, "GamePhaseStep") : 0;
}

static AFortAthenaAircraft* GetAircraft()
{
    if (auto GamePhaseLogic = GetGamePhaseLogic())
        return GamePhaseLogic->Aircrafts_GameState.Num() > 0 ? GamePhaseLogic->Aircrafts_GameState[0].Get() : nullptr;

    auto GameState = GetGameMode()->GameState;
    if (GameState->HasAircrafts())
        return GameState->Aircrafts.Num() > 0 ? GameState->Aircrafts[0] : nullptr;
    return GameState->HasAircraft() ? GameState->Aircraft : nullptr;
}

static AFortSafeZoneIndicator* GetSafeZoneIndicator()
{
    if (auto GamePhaseLogic = GetGamePhaseLogic())
        return GamePhaseLogic->SafeZoneIndicator;
    return GetGameMode()->SafeZoneIndicator;
}

static bool IsInSafeZone(const FVector& Location)
{
    if (auto GamePhaseLogic = GetGamePhaseLogic())
    {
        bool bInZone = GamePhaseLogic->IsInCurrentSafeZone(Location, false);
        if (UFortGameStateComponent_BattleRoyaleGamePhaseLogic::IsInCurrentSafeZone__Ptr)
            return bInZone;
    }

    return GetGameMode()->IsInCurrentSafeZone(Location, false);
}

static bool IsInStorm(const FVector& Location)
{
    return GetSafeZoneIndicator() && !IsInSafeZone(Location);
}

static TArray<AActor*> GetActorsOfClass(const UClass* Class)
{
    TArray<AActor*> Actors;
    if (Class)
        Utils::GetAll(Class, Actors);
    return Actors;
}

static UObject* GetObjectProp(UObject* Object, const char* Name)
{
    if (!Object)
        return nullptr;
    auto Offset = Object->GetOffset(Name);
    return Offset != -1 ? *(UObject**)(__int64(Object) + Offset) : nullptr;
}

static void SetObjectProp(UObject* Object, const char* Name, UObject* Value)
{
    if (!Object)
        return;
    auto Offset = Object->GetOffset(Name);
    if (Offset != -1)
        *(UObject**)(__int64(Object) + Offset) = Value;
}

static bool IsController(const UObject* Object)
{
    static auto ControllerClass = FindClass("Controller");
    return Object && Object->IsA(ControllerClass);
}

static AFortPlayerStateAthena* GetControllerPlayerState(AActor* Controller)
{
    return IsController(Controller) ? ((ABotController*)Controller)->PlayerState : nullptr;
}

static bool IsPawnDead(ABotPawn* Pawn)
{
    if (!Pawn || Pawn->bActorIsBeingDestroyed)
        return true;
    if (Pawn->HasbIsDying() && Pawn->bIsDying)
        return true;
    if (Pawn->IsDead())
        return true;
    return Pawn->GetHealth() <= 0.f;
}

static FName MakeName(const wchar_t* Name)
{
    return UKismetStringLibrary::Conv_StringToName(FString(Name));
}

// Blackboard

static void SetBlackboardBool(ABotController* Controller, const wchar_t* Key, bool bValue)
{
    if (auto Blackboard = (UBotBlackboard*)Controller->Blackboard)
        Blackboard->SetValueAsBool(MakeName(Key), bValue);
}

static void SetBlackboardEnum(ABotController* Controller, const wchar_t* Key, uint8 Value)
{
    if (auto Blackboard = (UBotBlackboard*)Controller->Blackboard)
        Blackboard->SetValueAsEnum(MakeName(Key), Value);
}

static void SetBlackboardVector(ABotController* Controller, const wchar_t* Key, const FVector& Value)
{
    if (auto Blackboard = (UBotBlackboard*)Controller->Blackboard)
        Blackboard->SetValueAsVector(MakeName(Key), Value);
}

static void UpdatePhaseKeys(ABotController* Controller)
{
    SetBlackboardEnum(Controller, L"AIEvaluator_Global_GamePhase", GetGamePhase());
    SetBlackboardEnum(Controller, L"AIEvaluator_Global_GamePhaseStep", GetGamePhaseStep());

    static auto ExecutionStatus = FindEnum("EExecutionStatus");
    static auto ExecutionAllowed = ExecutionStatus ? ExecutionStatus->GetValue("ExecutionAllowed") : -1;
    if (ExecutionAllowed >= 0)
        SetBlackboardEnum(Controller, L"AIEvaluator_RangeAttack_ExecutionStatus", (uint8)ExecutionAllowed);
}

static void SetBrainActive(ABotController* Controller, bool bActive)
{
    auto Brain = (UBotBrain*)Controller->BrainComponent;
    if (!Brain)
        return;

    if (bActive)
        Brain->RestartLogic();
    else
        Brain->StopLogic(FString(L"AsterxBus"));
}

static void StartBehaviorTree(ABotController* Controller)
{
    auto Tree = Controller->BehaviorTree;
    if (!Tree)
    {
        static auto PhoebeTree = FindObject<UObject>(L"/Game/Athena/AI/Phoebe/BehaviorTrees/BT_Phoebe.BT_Phoebe", FindClass("BehaviorTree"));
        Tree = (UObject*)PhoebeTree;
    }

    if (Tree)
        Controller->RunBehaviorTree(Tree);
    else
        SetBrainActive(Controller, true);
}

// Bot system setup

static UObject* GetAISystem()
{
    auto World = UWorld::GetWorld();
    return World ? GetObjectProp(World, "AISystem") : nullptr;
}

static const UClass* GetPhoebeSpawnerData()
{
    static const UClass* SpawnerData = nullptr;
    if (SpawnerData)
        return SpawnerData;

    static auto ClassClass = FindClass("Class");
    if (FConfiguration::BotSpawnerData && *FConfiguration::BotSpawnerData)
        SpawnerData = FindObject<UClass>(FConfiguration::BotSpawnerData, ClassClass);

    if (!SpawnerData)
        SpawnerData = FindObject<UClass>(L"/Game/Athena/AI/Phoebe/BP_AISpawnerData_Phoebe.BP_AISpawnerData_Phoebe_C", ClassClass);

    if (!SpawnerData)
    {
        auto PlayerBotSpawnerDataClass = FindClass("FortAthenaPlayerBotSpawnerData");
        if (!PlayerBotSpawnerDataClass)
            PlayerBotSpawnerDataClass = FindClass("FortAthenaAIBotSpawnerData");

        for (int i = 0; PlayerBotSpawnerDataClass && i < TUObjectArray::Num(); i++)
        {
            auto Object = TUObjectArray::GetObjectByIndex(i);
            if (!Object || !Object->IsA(ClassClass) || Object->Name.ToString().find("Phoebe") == std::string::npos)
                continue;

            auto DefaultObject = ((const UClass*)Object)->GetDefaultObj();
            if (DefaultObject && DefaultObject->IsA(PlayerBotSpawnerDataClass))
            {
                SpawnerData = (const UClass*)Object;
                break;
            }
        }
    }

    if (SpawnerData)
        BotLog("[Bots] Using spawner data %s\n", SpawnerData->Name.ToString().c_str());
    else
        BotLog("[Bots] Couldn't find the Phoebe spawner data, bots can't spawn!\n");

    return SpawnerData;
}

static void SetupBotManager(AFortGameMode* GameMode)
{
    if (!GameMode->HasServerBotManager())
        return;

    static auto ClassClass = FindClass("Class");
    static auto PhoebeManagerClass = FindObject<UClass>(L"/Game/Athena/AI/Phoebe/BP_PhoebeManager.BP_PhoebeManager_C", ClassClass);

    auto BotManager = GameMode->ServerBotManager;
    if (PhoebeManagerClass && (!BotManager || !BotManager->IsA(PhoebeManagerClass)))
    {
        if (auto PhoebeManager = UGameplayStatics::SpawnObject(PhoebeManagerClass, GameMode))
        {
            BotManager = PhoebeManager;
            GameMode->ServerBotManager = BotManager;
        }
    }

    if (!BotManager)
    {
        BotLog("[Bots] No ServerBotManager!\n");
        return;
    }

    SetObjectProp(BotManager, "CachedGameMode", GameMode);
    SetObjectProp(BotManager, "CachedGameState", GameMode->GameState);

    if (auto AISystem = GetAISystem())
        if (auto Tracker = GetObjectProp(AISystem, "AIPopulationTracker"))
            SetObjectProp(BotManager, "CachedAIPopulationTracker", Tracker);

    if (!GetObjectProp(BotManager, "CachedBotMutator"))
    {
        auto Mutators = GetActorsOfClass(FindClass("FortAthenaMutator_Bots"));
        AActor* Mutator = Mutators.Num() > 0 ? Mutators[0] : nullptr;
        if (!Mutator)
            if (auto MutatorClass = FindClass("FortAthenaMutator_Bots"))
                Mutator = UWorld::SpawnActor(MutatorClass, FVector{}, FRotator{}, GameMode);

        if (Mutator)
        {
            SetObjectProp(Mutator, "CachedGameMode", GameMode);
            SetObjectProp(Mutator, "CachedGameState", GameMode->GameState);
            SetObjectProp(BotManager, "CachedBotMutator", Mutator);
        }
    }

    auto FoundationsOffset = BotManager->GetOffset("CachedBuildingFoundations");
    if (FoundationsOffset != -1)
    {
        auto& Foundations = *(TArray<AActor*>*)(__int64(BotManager) + FoundationsOffset);
        if (Foundations.Num() == 0)
            for (auto& Foundation : GetActorsOfClass(FindClass("BuildingFoundation")))
                Foundations.Add(Foundation);
    }

    BotLog("[Bots] Bot manager ready (%s).\n", BotManager->Class->Name.ToString().c_str());
}

// Native inventory

static bool ContainsWide(const wchar_t* Text, const wchar_t* Needle)
{
    auto NeedleLength = wcslen(Needle);
    for (int i = 0; i < 1024 && Text[i]; i++)
    {
        if (Text[i] == Needle[0] && wcsncmp(Text + i, Needle, NeedleLength) == 0)
            return true;
    }
    return false;
}

uintptr_t FindStringUse(const wchar_t* Needle)
{
    auto Text = Memcury::PE::Section::GetSection(".text");
    auto RData = Memcury::PE::Section::GetSection(".rdata");
    auto Bytes = (uint8_t*)Text.GetSectionStart().Get();
    auto Size = Text.GetSectionSize();

    for (uint32_t i = 1; i + 6 < Size; i++)
    {
        if (Bytes[i] != 0x8D || (Bytes[i - 1] & 0xFB) != 0x48 || (Bytes[i + 1] & 0xC7) != 0x05)
            continue;

        auto Target = (uintptr_t)&Bytes[i + 6] + *(int32_t*)&Bytes[i + 2];
        if (!RData.isInSection(Memcury::PE::Address(Target)))
            continue;

        auto String = (const wchar_t*)Target;
        if (String[0] >= 0x20 && String[0] < 0x7F && ContainsWide(String, Needle))
            return (uintptr_t)&Bytes[i - 1];

        auto Pointed = *(uintptr_t*)Target;
        if (RData.isInSection(Memcury::PE::Address(Pointed)))
        {
            auto PointedString = (const wchar_t*)Pointed;
            if (PointedString[0] >= 0x20 && PointedString[0] < 0x7F && ContainsWide(PointedString, Needle))
                return (uintptr_t)&Bytes[i - 1];
        }
    }
    return 0;
}

static uintptr_t FindFunctionStart(const UClass* ComponentClass, uintptr_t Address, bool& bConfirmed)
{
    bConfirmed = false;
    DWORD64 ModuleBase = 0;
    auto Entry = RtlLookupFunctionEntry(Address, &ModuleBase, nullptr);
    if (!Entry || !ModuleBase)
        return 0;
    uintptr_t Start = ModuleBase + Entry->BeginAddress;

    if (ComponentClass)
    {
        auto Text = Memcury::PE::Section::GetSection(".text");
        for (int Index = 0; Index < TUObjectArray::Num() && !bConfirmed; Index++)
        {
            auto Object = TUObjectArray::GetObjectByIndex(Index);
            if (!Object || !Object->IsDefaultObject() || !Object->IsA(ComponentClass))
                continue;

            auto Vft = (uintptr_t*)Object->Vft;
            for (int i = 0; i < 400; i++)
            {
                if (!Text.isInSection(Memcury::PE::Address(Vft[i])))
                    break;
                if (Vft[i] == Start)
                    bConfirmed = true;
            }
        }
    }

    return Start;
}

static void (*InventoryOnSpawnedOG)(UObject*, AActor*, void*, void*);

static void EnsureControllerInventory(AActor* Pawn)
{
    static auto PawnClass = FindClass("Pawn");
    if (!Pawn || !Pawn->IsA(PawnClass))
        return;

    auto Controller = (ABotController*)GetObjectProp(Pawn, "Controller");
    if (!Controller || Controller->GetOffset("Inventory") == -1 || Controller->Inventory)
        return;

    if (auto InventoryClass = FindClass("FortInventory"))
        Controller->Inventory = (AFortInventory*)UWorld::SpawnActor(InventoryClass, FVector{}, FRotator{}, Controller);
}

static void GuardedEnsureControllerInventory(AActor* Pawn)
{
    GCrashGuardDepth++;
    __try
    {
        EnsureControllerInventory(Pawn);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
    }
    GCrashGuardDepth--;
}

static void InventoryOnSpawned(UObject* Component, AActor* Pawn, void* Arg3, void* Arg4)
{
    GuardedEnsureControllerInventory(Pawn);
    return InventoryOnSpawnedOG(Component, Pawn, Arg3, Arg4);
}

static bool HookBotInventorySetup()
{
    static bool bHooked = false;
    if (bHooked)
        return true;

    auto Use = FindStringUse(L"Can't create/initialize inventory on AI");
    if (!Use)
    {
        BotLog("[Bots] Couldn't find the AI inventory setup function, bots may not start their AI.\n");
        return false;
    }

    auto ComponentClass = FindClass("FortAthenaAISpawnerDataComponent_InventoryBase");
    bool bConfirmed = false;
    auto Function = FindFunctionStart(ComponentClass, Use, bConfirmed);
    auto Base = (uintptr_t)GetModuleHandleW(nullptr);
    if (!Function)
    {
        BotLog("[Bots] Found the AI inventory message (+0x%llx) but not its function, not hooking.\n", (unsigned long long)(Use - Base));
        return false;
    }

    if (!bConfirmed)
    {
        BotLog("[Bots] AI inventory setup at +0x%llx isn't a known virtual, not hooking (message at +0x%llx).\n", (unsigned long long)(Function - Base),
               (unsigned long long)(Use - Base));
        return false;
    }

    bHooked = Hooking::InternalHook(Function, (void*)InventoryOnSpawned, (void**)&InventoryOnSpawnedOG);
    BotLog("[Bots] AI inventory hook at +0x%llx: %s.\n", (unsigned long long)(Function - Base), bHooked ? "installed" : "failed");
    return bHooked;
}

class UAthenaAIServicePlayerBots : public UObject
{
public:
    UCLASS_COMMON_MEMBERS(UAthenaAIServicePlayerBots);

    DEFINE_BITFIELD_PROP(bDoSpawnBotFlow);

    DEFINE_FUNC(OnPlaylistDataReady, void);
    DEFINE_FUNC(OnGamePhaseLogicReady, void);
};

static UObject* EnsurePlayerBotService(AFortGameMode* GameMode)
{
    static UObject* Service = nullptr;
    if (Service)
        return Service;

    auto ServiceClass = UAthenaAIServicePlayerBots::StaticClass();
    auto AISystem = GetAISystem();
    auto ServiceManager = GetObjectProp(AISystem, "AIServiceManager");
    if (!ServiceClass || !ServiceManager)
        return nullptr;

    auto ServicesOffset = ServiceManager->GetOffset("AIServices");
    if (ServicesOffset == -1)
        return nullptr;

    auto& Services = *(TArray<UObject*>*)(__int64(ServiceManager) + ServicesOffset);
    for (auto& Existing : Services)
        if (Existing && Existing->IsA(ServiceClass))
            Service = Existing;

    bool bCreated = false;
    if (!Service)
    {
        Service = UGameplayStatics::SpawnObject(ServiceClass, ServiceManager);
        if (!Service)
            return nullptr;

        SetObjectProp(Service, "CachedGameMode", GameMode);
        SetObjectProp(Service, "CachedGameState", GameMode->GameState);
        SetObjectProp(Service, "AIServiceManager", ServiceManager);
        Services.Add(Service);
        bCreated = true;
    }

    if (auto AISettings = GetObjectProp(GameMode, "AISettings"))
    {
        auto ClassesOffset = AISettings->GetOffset("AIServices");
        if (ClassesOffset != -1)
        {
            auto& Classes = *(TArray<const UClass*>*)(__int64(AISettings) + ClassesOffset);
            bool bListed = false;
            for (auto& Class : Classes)
                if (Class == ServiceClass)
                    bListed = true;
            if (!bListed)
                Classes.Add(ServiceClass);
        }
    }

    auto PlayerBots = (UAthenaAIServicePlayerBots*)Service;
    if (PlayerBots->HasbDoSpawnBotFlow())
        PlayerBots->bDoSpawnBotFlow = false;

    if (bCreated)
    {
        auto GameState = GameMode->GameState;
        auto Playlist = GameState->HasCurrentPlaylistInfo() ? GameState->CurrentPlaylistInfo.BasePlaylist : nullptr;
        FGameplayTagContainer PlaylistContextTags{};
        if (Playlist)
            PlayerBots->OnPlaylistDataReady(GameState, Playlist, PlaylistContextTags);
        if (auto GamePhaseLogic = GetGamePhaseLogic())
            PlayerBots->OnGamePhaseLogicReady(FWeakObjectPtr(GamePhaseLogic));
    }

    BotLog("[Bots] Player bot service %s.\n", bCreated ? "created" : "already running");
    return Service;
}

static bool EnsureBotSystems(AFortGameMode* GameMode)
{
    static bool bReady = false;
    static int Attempts = 0;
    static double NextAttemptTime = 0;
    if (bReady)
        return true;
    auto Time = Now();
    if (Time < NextAttemptTime)
        return false;
    NextAttemptTime = Time + 2.0;
    Attempts++;
    bool bLogAttempt = Attempts == 1 || Attempts % 10 == 0;

    auto AISystem = GetAISystem();
    if (!AISystem || !GetObjectProp(AISystem, "AISpawner"))
    {
        if (bLogAttempt)
            BotLog("[Bots] Waiting for the world's AI spawner (attempt %d).\n", Attempts);
        return false;
    }

    if (GameMode->HasServerBotManager())
        SetupBotManager(GameMode);
    else if (bLogAttempt)
        BotLog("[Bots] This build has no ServerBotManager on the game mode.\n");

    if (!GetPhoebeSpawnerData() || !HookBotInventorySetup())
        return false;

    if (!EnsurePlayerBotService(GameMode))
    {
        if (bLogAttempt)
            BotLog("[Bots] Waiting for the player bot service (attempt %d).\n", Attempts);
        return false;
    }

    bReady = true;
    BotLog("[Bots] 24.20 bot systems ready; target %d %s.\n", FConfiguration::BotCount,
           FConfiguration::bBotsFillLobby ? "total players" : "bots");
    return true;
}

// Spawning

static bool RequestSpawnOf(const UClass* SpawnerData, const FVector& Location)
{
    auto AISystem = GetAISystem();
    auto Spawner = (UBotAISpawner*)GetObjectProp(AISystem, "AISpawner");
    if (!Spawner || !SpawnerData)
        return false;

    auto DataClass = UFortAthenaAISpawnerData::StaticClass();
    auto DataObject = DataClass ? DataClass->GetDefaultObj() : nullptr;
    auto CreateList = DataObject ? DataObject->GetFunction("CreateComponentListFromClass") : nullptr;
    auto SpawnFunction = Spawner->GetFunction("RequestSpawn");
    if (!CreateList || !SpawnFunction)
    {
        static bool bLogged = false;
        if (!bLogged)
            BotLog("[Bots] Required reflected bot spawn functions are missing on this build.\n");
        bLogged = true;
        return false;
    }
    auto ComponentList = DataObject->Call<UObject*>(CreateList, SpawnerData, UWorld::GetWorld());
    if (!ComponentList)
        return false;

    FTransform Transform{};
    FQuat Rotation{};
    Rotation.W = 1.0;
    FVector Translation = Location;
    FVector Scale(1, 1, 1);
    Transform.Rotation = Rotation;
    Transform.Translation = Translation;
    Transform.Scale3D = Scale;

    auto RequestId = Spawner->Call<int32>(SpawnFunction, ComponentList, Transform);
    return RequestId >= 0;
}

static bool RequestBotSpawn(const FVector& Location)
{
    if (!RequestSpawnOf(GetPhoebeSpawnerData(), Location))
        return false;
    RequestedBots++;
    return true;
}

static FVector PickWarmupSpawn()
{
    static TArray<AActor*> Starts;
    if (Starts.Num() == 0)
    {
        Starts = GetActorsOfClass(FindClass("FortPlayerStartWarmup"));
        if (Starts.Num() == 0)
            Starts = GetActorsOfClass(FindClass("PlayerStart"));
    }

    if (Starts.Num() == 0)
        return FVector(0, 0, 10000);

    auto Location = Starts[RandInt(0, Starts.Num() - 1)]->K2_GetActorLocation();
    Location.X += RandRange(-300.f, 300.f);
    Location.Y += RandRange(-300.f, 300.f);
    Location.Z += 100.f;
    return Location;
}

AActor* Bots::SpawnBot(FVector Location)
{
    auto GameMode = GetGameMode();
    if (!GameMode || !EnsureBotSystems(GameMode))
        return nullptr;

    return RequestBotSpawn(Location) ? (AActor*)GetObjectProp(GetAISystem(), "AISpawner") : nullptr;
}

static int32 GetHumanCount(AFortGameMode* GameMode)
{
    int32 Count = 0;
    for (auto& Player : GameMode->AlivePlayers)
        if (Player && Player->IsA<AFortPlayerControllerAthena>())
            Count++;
    return Count;
}

static void SpawnPendingBots(AFortGameMode* GameMode, uint8 GamePhase)
{
    if ((EAthenaGamePhase)GamePhase != EAthenaGamePhase::Warmup)
        return;

    auto Humans = GetHumanCount(GameMode);
    if (FConfiguration::bBotsWaitForHuman && Humans == 0)
        return;

    if (!EnsureBotSystems(GameMode))
        return;

    int32 Capacity = 100;
    if (GameMode->GameSession && GameMode->GameSession->HasMaxPlayers() && GameMode->GameSession->MaxPlayers > 0)
        Capacity = (std::min)(Capacity, GameMode->GameSession->MaxPlayers);
    int32 Wanted = TargetBuild::DesiredBots(FConfiguration::BotCount, FConfiguration::bBotsFillLobby, Humans, Capacity);
    int32 ToSpawn = (std::max)(0, (std::min)(Wanted - RequestedBots, FConfiguration::BotsPerTick));

    for (int32 i = 0; i < ToSpawn; i++)
        if (!RequestBotSpawn(PickWarmupSpawn()))
            break;
}

// Spawned bots

static const wchar_t* CustomBotNames[] = {
#include "../Public/BotNames.inl"
    nullptr
};

static FString MakeBotName()
{
    static std::vector<std::wstring> Pool;
    static std::vector<std::wstring> Used;
    static bool bShuffled = false;
    if (!bShuffled)
    {
        bShuffled = true;
        for (auto Name : CustomBotNames)
            if (Name && *Name && std::find(Pool.begin(), Pool.end(), Name) == Pool.end())
                Pool.push_back(Name);
        std::shuffle(Pool.begin(), Pool.end(), Rng);
        BotLog("[Bots] %d custom bot names in the dll.\n", (int)Pool.size());
    }

    std::wstring Name;
    if (!Pool.empty())
    {
        Name = Pool.back();
        Pool.pop_back();
    }
    else
    {
        static const wchar_t* Prefixes[] = { L"Shadow", L"Blaze", L"Frost", L"Viper", L"Nova", L"Rogue", L"Echo", L"Pixel", L"Turbo", L"Ghost", L"Storm", L"Lunar", L"Hyper", L"Crimson", L"Atomic", L"Silent" };
        static const wchar_t* Suffixes[] = { L"Wolf", L"Sniper", L"Fox", L"Ninja", L"Rider", L"Hawk", L"Byte", L"King", L"Llama", L"Raven", L"Bolt", L"Drift", L"Fury", L"Spark", L"Ace", L"Tiger" };
        for (int Try = 0; Try < 50; Try++)
        {
            Name = std::wstring(Prefixes[RandInt(0, 15)]) + Suffixes[RandInt(0, 15)];
            if (RandInt(0, 2) != 0 || Try > 5)
                Name += std::to_wstring(RandInt(1, 9999));
            if (std::find(Used.begin(), Used.end(), Name) == Used.end())
                break;
        }
    }
    Used.push_back(Name);
    return FString(Name.c_str());
}

static void AddGameMemberInfo(AFortGameStateAthena* GameState, AFortPlayerStateAthena* PlayerState)
{
    if (!GameState->HasGameMemberInfoArray())
        return;

    auto Member = (FGameMemberInfo*)malloc(FGameMemberInfo::Size());
    memset((PBYTE)Member, 0, FGameMemberInfo::Size());

    Member->MostRecentArrayReplicationKey = -1;
    Member->ReplicationID = -1;
    Member->ReplicationKey = -1;
    Member->TeamIndex = PlayerState->TeamIndex;
    Member->SquadId = PlayerState->SquadId;
    Member->MemberUniqueId = PlayerState->HasUniqueID() ? PlayerState->UniqueID : PlayerState->UniqueId;

    auto& NewMember = GameState->GameMemberInfoArray.Members.Add(*Member, FGameMemberInfo::Size());
    GameState->GameMemberInfoArray.MarkItemDirty(NewMember);

    auto NotifyGameMemberAdded = (void (*)(AFortGameStateAthena*, uint8_t, uint8_t, FUniqueNetIdRepl*))NotifyGameMemberAdded_;
    if (NotifyGameMemberAdded)
        NotifyGameMemberAdded(GameState, Member->SquadId, Member->TeamIndex, &Member->MemberUniqueId);

    free(Member);
}

static void FixTeam(AFortGameMode* GameMode, AFortPlayerStateAthena* PlayerState, AActor* Controller)
{
    bool bShared = PlayerState->TeamIndex < 3;
    for (auto& Player : GameMode->AlivePlayers)
    {
        auto PlayerController = (AFortPlayerControllerAthena*)Player;
        if (PlayerController && PlayerController->PlayerState && PlayerController->PlayerState->TeamIndex == PlayerState->TeamIndex)
            bShared = true;
    }
    for (auto& Bot : AllBots)
    {
        auto Other = GetWeak<AFortPlayerStateAthena>(Bot.PlayerState);
        if (Other && Other != PlayerState && Other->TeamIndex == PlayerState->TeamIndex)
            bShared = true;
    }

    if (!bShared)
        return;

    auto OldTeam = PlayerState->TeamIndex;
    PlayerState->TeamIndex = AFortGameMode::PickTeam(GameMode, 0, (AFortPlayerControllerAthena*)Controller);
    ((AFortPlayerStateAthenaBot*)PlayerState)->OnRep_TeamIndex(OldTeam);

    if (PlayerState->HasSquadId())
    {
        PlayerState->SquadId = PlayerState->TeamIndex - 3;
        PlayerState->OnRep_SquadId();
    }

    AddGameMemberInfo(GameMode->GameState, PlayerState);
}

// Inventory

static bool IsTracked(const AActor* Controller);

static bool IsRangedWeapon(const UFortItemDefinition* Definition)
{
    static auto RangedClass = FindClass("FortWeaponRangedItemDefinition");
    return Definition && Definition->IsA(RangedClass);
}

enum class EItemKind : uint8
{
    None,
    Shotgun,
    SMG,
    Pistol,
    AR,
    Sniper,
    Explosive,
    OtherGun,
    Heal,
    Odm
};

static bool NameHas(const std::string& Name, std::initializer_list<const char*> Parts)
{
    for (auto Part : Parts)
        if (Name.find(Part) != std::string::npos)
            return true;
    return false;
}

static std::string LowerName(const UObject* Object)
{
    std::string Name = Object ? Object->Name.ToString().c_str() : "";
    std::transform(Name.begin(), Name.end(), Name.begin(), [](unsigned char c) { return (char)tolower(c); });
    return Name;
}

static EItemKind ClassifyItem(const UFortItemDefinition* Definition)
{
    if (!Definition)
        return EItemKind::None;

    static std::unordered_map<const void*, EItemKind> Cache;
    auto Found = Cache.find(Definition);
    if (Found != Cache.end())
        return Found->second;

    auto Name = LowerName(Definition);
    EItemKind Kind = EItemKind::None;
    if (NameHas(Name, { "nyxglass" }))
        Kind = EItemKind::Odm;
    else if (NameHas(Name, { "bubble", "generator", "dome", "wall" }))
        Kind = IsRangedWeapon(Definition) ? EItemKind::Explosive : EItemKind::None;
    else if (NameHas(Name, { "shield", "medkit", "bandage", "purplestuff", "slurp", "chillbronco", "healspray", "flopper", "consumable" }))
        Kind = EItemKind::Heal;
    else if (!IsRangedWeapon(Definition))
        Kind = EItemKind::None;
    else if (NameHas(Name, { "shotgun" }))
        Kind = EItemKind::Shotgun;
    else if (NameHas(Name, { "sniper", "dmr", "boltaction", "huntingrifle" }))
        Kind = EItemKind::Sniper;
    else if (NameHas(Name, { "assault", "_ar_" }))
        Kind = EItemKind::AR;
    else if (NameHas(Name, { "smg", "scavenger", "machinepistol" }))
        Kind = EItemKind::SMG;
    else if (NameHas(Name, { "pistol", "revolver", "handcannon" }))
        Kind = EItemKind::Pistol;
    else if (NameHas(Name, { "launcher", "rpg", "rocket", "grenade" }))
        Kind = EItemKind::Explosive;
    else
        Kind = EItemKind::OtherGun;

    Cache[Definition] = Kind;
    return Kind;
}

static bool IsGun(const UFortItemDefinition* Definition)
{
    auto Kind = ClassifyItem(Definition);
    return Kind != EItemKind::None && Kind != EItemKind::Heal && Kind != EItemKind::Odm;
}

static bool IsHealItem(const UFortItemDefinition* Definition)
{
    return ClassifyItem(Definition) == EItemKind::Heal;
}

static bool IsVaultOnly(const UFortItemDefinition* Definition)
{
    if (!FConfiguration::bBotsNoVaultLoot || !Definition)
        return false;
    if (Definition->Rarity >= 5 || (Definition->Rarity >= 4 && IsHealItem(Definition)))
        return true;
    static std::unordered_map<const void*, bool> Cache;
    auto Found = Cache.find(Definition);
    if (Found != Cache.end())
        return Found->second;
    return Cache[Definition] = NameHas(LowerName(Definition), { "_boss", "boss_", "mythic", "exotic", "vault" });
}

static FFortItemEntry* AddBotItem(ABotController* Controller, const UFortItemDefinition* Definition, int32 Count, int32 LoadedAmmo)
{
    auto Inventory = Controller ? Controller->Inventory : nullptr;
    if (!Inventory || !Definition || Count <= 0)
        return nullptr;

    auto& Entries = Inventory->Inventory.ReplicatedEntries;
    for (int i = 0; i < Entries.Num(); i++)
    {
        auto& Entry = Entries.Get(i, FFortItemEntry::Size());
        if (Entry.ItemDefinition != Definition || IsGun(Definition))
            continue;

        Entry.Count += Count;
        Inventory->Inventory.MarkItemDirty(Entry);
        for (auto& Instance : Inventory->Inventory.ItemInstances)
            if (Instance && Instance->ItemEntry.ItemGuid == Entry.ItemGuid)
                Instance->ItemEntry.Count = Entry.Count;
        Inventory->HandleInventoryLocalUpdate();
        return &Entry;
    }

    auto Item = (UFortWorldItem*)Definition->CreateTemporaryItemInstanceBP(Count, 0);
    if (!Item)
        return nullptr;

    Item->SetOwningControllerForTemporaryItem(Controller);
    if (Item->HasOwnerInventory())
        Item->OwnerInventory = Inventory;
    else if (Item->HasOwnerInventoryWeak())
        Item->OwnerInventoryWeak = Inventory;
    Item->ItemEntry.ParentInventory = Inventory;
    Item->ItemEntry.LoadedAmmo = LoadedAmmo;

    CoCreateGuid((GUID*)&Item->ItemEntry.ItemGuid);
    if (FFortItemEntry::HasTrackerGuid())
        CoCreateGuid((GUID*)&Item->ItemEntry.TrackerGuid);

    auto& NewEntry = Entries.Add(Item->ItemEntry, FFortItemEntry::Size());
    NewEntry.bIsReplicatedCopy = true;
    Inventory->Inventory.ItemInstances.Add(Item);
    Inventory->Inventory.MarkItemDirty(NewEntry);
    Inventory->HandleInventoryLocalUpdate();
    return &NewEntry;
}

static bool HasRangedWeapon(ABotController* Controller)
{
    auto Inventory = Controller ? Controller->Inventory : nullptr;
    if (!Inventory)
        return false;

    auto& Entries = Inventory->Inventory.ReplicatedEntries;
    for (int i = 0; i < Entries.Num(); i++)
        if (IsGun(Entries.Get(i, FFortItemEntry::Size()).ItemDefinition))
            return true;
    return false;
}

static void EquipEntry(ABotPawn* Pawn, FFortItemEntry* Entry)
{
    auto Definition = Entry->ItemDefinition;
    if (auto Gadget = Definition->Cast<UFortGadgetItemDefinition>())
        Definition = Gadget->GetWeaponItemDefinition();
    Pawn->EquipWeaponDefinition(Definition, Entry->ItemGuid, Entry->TrackerGuid, false);
}

static int32 CountGuns(ABotController* Controller)
{
    auto Inventory = Controller ? Controller->Inventory : nullptr;
    int32 Count = 0;
    if (Inventory)
        for (int i = 0; i < Inventory->Inventory.ReplicatedEntries.Num(); i++)
            Count += IsGun(Inventory->Inventory.ReplicatedEntries.Get(i, FFortItemEntry::Size()).ItemDefinition);
    return Count;
}

static int32 CountHeals(ABotController* Controller)
{
    auto Inventory = Controller ? Controller->Inventory : nullptr;
    int32 Count = 0;
    if (Inventory)
        for (int i = 0; i < Inventory->Inventory.ReplicatedEntries.Num(); i++)
        {
            auto& Entry = Inventory->Inventory.ReplicatedEntries.Get(i, FFortItemEntry::Size());
            if (IsHealItem(Entry.ItemDefinition) && Entry.Count > 0)
                Count++;
        }
    return Count;
}

static FFortItemEntry* FindOdm(ABotController* Controller)
{
    auto Inventory = Controller ? Controller->Inventory : nullptr;
    if (Inventory)
        for (int i = 0; i < Inventory->Inventory.ReplicatedEntries.Num(); i++)
        {
            auto& Entry = Inventory->Inventory.ReplicatedEntries.Get(i, FFortItemEntry::Size());
            if (ClassifyItem(Entry.ItemDefinition) == EItemKind::Odm && Entry.Count > 0)
                return &Entry;
        }
    return nullptr;
}

static int32 WeaponScore(EItemKind Kind, double Distance)
{
    if (Distance < 800.0)
    {
        switch (Kind)
        {
        case EItemKind::Shotgun: return 100;
        case EItemKind::SMG: return 80;
        case EItemKind::Pistol: return 60;
        case EItemKind::OtherGun: return 50;
        case EItemKind::AR: return 45;
        case EItemKind::Explosive: return 10;
        case EItemKind::Sniper: return 5;
        default: return 0;
        }
    }
    if (Distance < 3000.0)
    {
        switch (Kind)
        {
        case EItemKind::AR: return 100;
        case EItemKind::SMG: return 75;
        case EItemKind::OtherGun: return 60;
        case EItemKind::Pistol: return 55;
        case EItemKind::Explosive: return 40;
        case EItemKind::Sniper: return 35;
        case EItemKind::Shotgun: return 30;
        default: return 0;
        }
    }
    switch (Kind)
    {
    case EItemKind::Sniper: return 100;
    case EItemKind::AR: return 85;
    case EItemKind::OtherGun: return 50;
    case EItemKind::Explosive: return 40;
    case EItemKind::Pistol: return 30;
    case EItemKind::SMG: return 25;
    case EItemKind::Shotgun: return 5;
    default: return 0;
    }
}

static FFortItemEntry* PickWeapon(ABotController* Controller, double Distance, bool bNoShotgun = false, int32* OutScore = nullptr)
{
    auto Inventory = Controller ? Controller->Inventory : nullptr;
    if (!Inventory)
        return nullptr;

    FFortItemEntry* Best = nullptr;
    int32 BestScore = 0;
    for (int i = 0; i < Inventory->Inventory.ReplicatedEntries.Num(); i++)
    {
        auto& Entry = Inventory->Inventory.ReplicatedEntries.Get(i, FFortItemEntry::Size());
        if (!IsGun(Entry.ItemDefinition))
            continue;
        auto Kind = ClassifyItem(Entry.ItemDefinition);
        int32 Score = bNoShotgun && Kind == EItemKind::Shotgun ? 1 : WeaponScore(Kind, Distance);
        if (Score > BestScore)
        {
            BestScore = Score;
            Best = &Entry;
        }
    }
    if (OutScore)
        *OutScore = BestScore;
    return Best;
}

static bool SameGuid(const FGuid& A, const FGuid& B)
{
    return memcmp(&A, &B, sizeof(FGuid)) == 0;
}

static void RemoveBotItem(ABotController* Controller, const FGuid& Guid, int32 Count)
{
    auto Inventory = Controller ? Controller->Inventory : nullptr;
    if (!Inventory)
        return;

    auto& Entries = Inventory->Inventory.ReplicatedEntries;
    for (int i = 0; i < Entries.Num(); i++)
    {
        auto& Entry = Entries.Get(i, FFortItemEntry::Size());
        if (!SameGuid(Entry.ItemGuid, Guid))
            continue;

        Entry.Count -= Count;
        if (Entry.Count > 0)
        {
            Inventory->Inventory.MarkItemDirty(Entry);
            for (auto& Instance : Inventory->Inventory.ItemInstances)
                if (Instance && SameGuid(Instance->ItemEntry.ItemGuid, Guid))
                    Instance->ItemEntry.Count = Entry.Count;
        }
        else
        {
            Entries.Remove(i, FFortItemEntry::Size());
            for (int j = 0; j < Inventory->Inventory.ItemInstances.Num(); j++)
            {
                auto Instance = Inventory->Inventory.ItemInstances[j];
                if (Instance && SameGuid(Instance->ItemEntry.ItemGuid, Guid))
                {
                    Inventory->Inventory.ItemInstances.Remove(j);
                    break;
                }
            }
            Inventory->Inventory.MarkArrayDirty();
        }
        Inventory->HandleInventoryLocalUpdate();
        return;
    }
}

static void CountBotLoot(bool bGun, bool bHeal);
void Bots::OnPickup(AActor* ControllerActor, AActor* PawnActor, FFortItemEntry* PickupEntry)
{
    if (!PickupEntry || !PickupEntry->ItemDefinition || !IsTracked(ControllerActor))
        return;

    auto Controller = (ABotController*)ControllerActor;
    auto Pawn = (ABotPawn*)PawnActor;
    auto Definition = PickupEntry->ItemDefinition;
    bool bHadRanged = HasRangedWeapon(Controller);

    auto Entry = AddBotItem(Controller, Definition, PickupEntry->Count, PickupEntry->LoadedAmmo);
    CountBotLoot(Entry && IsGun(Definition), Entry && IsHealItem(Definition));
    if (!Entry || !IsGun(Definition))
        return;

    if (!bHadRanged && Pawn)
        EquipEntry(Pawn, Entry);

    if (auto Ammo = ((UFortWorldItemDefinition*)Definition)->GetAmmoWorldItemDefinition_BP())
        if (Ammo != Definition)
            AddBotItem(Controller, Ammo, 500, 0);
}

static void InitBotAbilities(AFortPlayerStateAthena* PlayerState)
{
    auto Interface = PlayerState->GetInterface(IFortAbilitySystemInterface::StaticClass());
    if (InitializePlayerGameplayAbilities_ && Interface)
        ((void (*&)(const IInterface*))InitializePlayerGameplayAbilities_)(Interface);
    else if (PlayerState->AbilitySystemComponent)
        for (auto& AbilitySet : AFortGameMode::AbilitySets)
            PlayerState->AbilitySystemComponent->GiveAbilitySet(AbilitySet);
}

static void GiveStartingItems(AFortGameMode* GameMode, ABotController* Controller, ABotPawn* Pawn)
{
    static auto Pickaxe = FindObject<UFortItemDefinition>(L"/Game/Athena/Items/Weapons/WID_Harvest_Pickaxe_Athena_C_T01.WID_Harvest_Pickaxe_Athena_C_T01");
    static auto SmartItemDefClass = FindClass("FortSmartBuildingItemDefinition");

    for (int i = 0; i < GameMode->StartingItems.Num(); i++)
    {
        auto& StartingItem = GameMode->StartingItems.Get(i, FItemAndCount::Size());
        if (StartingItem.Count && StartingItem.Item && (!SmartItemDefClass || !StartingItem.Item->IsA(SmartItemDefClass)) && !StartingItem.Item->IsA<UFortWeaponMeleeItemDefinition>())
            AddBotItem(Controller, StartingItem.Item, StartingItem.Count, 0);
    }

    if (auto Entry = AddBotItem(Controller, Pickaxe, 1, 0))
        EquipEntry(Pawn, Entry);
}

struct FBotSetupContext
{
    AFortGameMode* GameMode;
    ABotController* Controller;
    ABotPawn* Pawn;
    AFortPlayerStateAthena* PlayerState;
    uint8 Role = 0;
    int32 Group = 0;
};

static bool GuardedStep(const char* Name, void (*Step)(FBotSetupContext&), FBotSetupContext& Context, bool bLog)
{
    if (bLog)
        BotLog("[Bots]   setup: %s\n", Name);

    bool bOk = true;
    GCrashGuardDepth++;
    __try
    {
        Step(Context);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        bOk = false;
    }
    GCrashGuardDepth--;

    if (!bOk)
        BotLog("[Bots] Setup step '%s' crashed for a bot, skipped it.\n", Name);
    return bOk;
}

static EBotSkill RollSkill()
{
    int32 Weights[(int)EBotSkill::Num] = { (std::max)(0, FConfiguration::BotSkillBeginner), (std::max)(0, FConfiguration::BotSkillGood), (std::max)(0, FConfiguration::BotSkillStrong) };
    int32 Total = Weights[0] + Weights[1] + Weights[2];
    if (Total <= 0)
        return EBotSkill::Good;

    int32 Roll = RandInt(0, Total - 1);
    for (int i = 0; i < (int)EBotSkill::Num; i++)
    {
        Roll -= Weights[i];
        if (Roll < 0)
            return (EBotSkill)i;
    }
    return EBotSkill::Good;
}

static void SetupNewBot(AFortGameMode* GameMode, ABotController* Controller, ABotPawn* Pawn, AFortPlayerStateAthena* PlayerState)
{
    FBot Bot;
    Bot.Controller = FWeakObjectPtr(Controller);
    Bot.Pawn = FWeakObjectPtr(Pawn);
    Bot.PlayerState = FWeakObjectPtr(PlayerState);
    Bot.NextDirectorTime = Now() + RandRange(2.f, 6.f);
    Bot.Skill = RollSkill();
    Bot.Style = RollStyle();
    if (Bot.Style == EBotStyle::Competitive && Bot.Skill == EBotSkill::Beginner)
        Bot.Skill = EBotSkill::Good;
    Bot.ActiveStyle = Bot.Style;
    if (Bot.Style == EBotStyle::Unpredictable)
        Bot.ActiveStyle = (EBotStyle)RandInt(0, (int)EBotStyle::Unpredictable - 1);
    Bot.NextStyleSwitchTime = Now() + RandRange(15.f, 40.f);
    for (auto& Offset : Bot.TraitOffsets)
        Offset = RandRange(-FConfiguration::BotTraitJitter, FConfiguration::BotTraitJitter);
    UpdateTraits(Bot);
    Bot.StaminaRegenDelay = RandRange(FConfiguration::BotStaminaRegenDelay - 0.5f, FConfiguration::BotStaminaRegenDelay + 0.5f);
    Bot.MaxBoxesPerFight = 1 + (int32)(Bot.Traits.Building * 4.f + RandRange(0.f, 1.5f));
    AllBots.push_back(Bot);
    SpawnedBots++;

    bool bLog = SpawnedBots <= 3;
    if (bLog)
        BotLog("[Bots] Setting up bot %d (%s)\n", SpawnedBots, Controller->Class->Name.ToString().c_str());

    FBotSetupContext Context{ GameMode, Controller, Pawn, PlayerState };

    GuardedStep("bot flag", [](FBotSetupContext& C) {
        if (C.PlayerState->HasbIsABot())
            C.PlayerState->bIsABot = true;
    }, Context, bLog);

    GuardedStep("team", [](FBotSetupContext& C) { FixTeam(C.GameMode, C.PlayerState, C.Controller); }, Context, bLog);
    GuardedStep("abilities", [](FBotSetupContext& C) {
        InitBotAbilities(C.PlayerState);
        if (C.Pawn->GetHealth() <= 0.f)
        {
            C.Pawn->SetMaxHealth(100.f);
            C.Pawn->SetHealth(100.f);
        }
    }, Context, bLog);

    GuardedStep("inventory", [](FBotSetupContext& C) {
        if (!C.Controller->Inventory)
            if (auto InventoryClass = FindClass("FortInventory"))
                C.Controller->Inventory = (AFortInventory*)UWorld::SpawnActor(InventoryClass, FVector{}, FRotator{}, C.Controller);
        GiveStartingItems(C.GameMode, C.Controller, C.Pawn);
    }, Context, bLog);

    GuardedStep("name", [](FBotSetupContext& C) {
        if (FConfiguration::bShowRealNames && C.PlayerState->HasbUsingAnonymousMode())
            C.PlayerState->bUsingAnonymousMode = false;
        if (FConfiguration::bShowRealNames && C.PlayerState->HasbUsingAnonymousCharacterMode())
            C.PlayerState->bUsingAnonymousCharacterMode = false;
        C.GameMode->ChangeName(C.Controller, MakeBotName(), true);
        C.PlayerState->OnRep_PlayerName();
    }, Context, bLog);

    GuardedStep("behavior tree", [](FBotSetupContext& C) {
        UpdatePhaseKeys(C.Controller);
        SetBlackboardBool(C.Controller, L"AIEvaluator_Global_IsMovementBlocked", false);
        SetBlackboardBool(C.Controller, L"AIEvaluator_Global_HasEverJumpedFromBusKey", false);
        SetBlackboardBool(C.Controller, L"AIEvaluator_Global_HasEverJumpedFromBusAndLandedKey", false);
        StartBehaviorTree(C.Controller);
    }, Context, bLog);

    if (SpawnedBots == 1)
    {
        auto Brain = (UBotBrain*)Controller->BrainComponent;
        BotLog("[Bots] First bot spawned: controller %s, pawn %s, brain %s (running %d), blackboard %d, tree %s, inventory %d, ability init %d\n",
               Controller->Class->Name.ToString().c_str(), Pawn->Class->Name.ToString().c_str(), Brain ? Brain->Class->Name.ToString().c_str() : "none",
               Brain ? (int)Brain->IsRunning() : 0, Controller->Blackboard != nullptr, Controller->BehaviorTree ? Controller->BehaviorTree->Name.ToString().c_str() : "none",
               Controller->Inventory != nullptr, InitializePlayerGameplayAbilities_ != 0);
    }
}

static bool IsTracked(const AActor* Controller)
{
    for (auto& Bot : AllBots)
        if (Bot.Controller.Get() == Controller)
            return true;
    return false;
}

static bool AdoptGuard(AFortGameMode* GameMode, ABotController* Controller, ABotPawn* Pawn, AFortPlayerStateAthena* PlayerState);
static void PromoteStandIn(AFortGameMode* GameMode, ABotController* Controller, ABotPawn* Pawn, AFortPlayerStateAthena* PlayerState);
static bool HasPendingGuards();

static void PickUpNewBots(AFortGameMode* GameMode, double Time)
{
    if ((RequestedBots == 0 && !HasPendingGuards()) || Time < NextScanTime)
        return;
    NextScanTime = Time + 0.25;

    static auto BotControllerClass = FindClass("FortAthenaAIBotController");
    auto Controllers = GetActorsOfClass(BotControllerClass);
    for (auto& Actor : Controllers)
    {
        if (!Actor || Actor->bActorIsBeingDestroyed || IsTracked(Actor))
            continue;

        auto Controller = (ABotController*)Actor;
        auto Pawn = (ABotPawn*)Controller->Pawn;
        auto PlayerState = Controller->PlayerState;
        if (!Pawn)
            continue;

        if (AdoptGuard(GameMode, Controller, Pawn, PlayerState))
            continue;
        if (!PlayerState || Actor->Class->Name.ToString().find("Phoebe") == std::string::npos)
            continue;

        SetupNewBot(GameMode, Controller, Pawn, PlayerState);
        PromoteStandIn(GameMode, Controller, Pawn, PlayerState);
    }
    Controllers.Free();
}

bool Bots::IsBotController(const UObject* Controller)
{
    return Controller && IsTracked((const AActor*)Controller);
}

int32 Bots::GetAliveBotCount()
{
    int32 Count = 0;
    for (auto& Bot : AllBots)
        if (Bot.State != EBotState::Dead && !Bot.Role)
            Count++;
    return Count;
}

int32 Bots::GetSpawnedBotCount()
{
    return SpawnedBots;
}

// Players left

static void SetIntPropAndRep(UObject* Object, const char* Name, const char* OnRep, int32 Value)
{
    auto Offset = Object->GetOffset(Name);
    if (Offset == -1)
        return;

    auto& Current = *(int32*)(__int64(Object) + Offset);
    if (Current == Value)
        return;

    Current = Value;
    if (auto Function = Object->GetFunction(OnRep))
        Object->ProcessEvent(Function, nullptr);
}

static void SyncPlayerCounts(AFortGameMode* GameMode, uint8 GamePhase)
{
    auto& AlivePlayers = GameMode->AlivePlayers;
    for (int i = AlivePlayers.Num() - 1; i >= 0; i--)
        if (!AlivePlayers[i] || !AlivePlayers[i]->IsA<AFortPlayerControllerAthena>())
            AlivePlayers.Remove(i);

    auto AliveBotsOffset = GameMode->GetOffset("AliveBots");
    if (AliveBotsOffset != -1)
    {
        auto& AliveBots = *(TArray<AActor*>*)(__int64(GameMode) + AliveBotsOffset);
        for (int i = AliveBots.Num() - 1; i >= 0; i--)
        {
            bool bAlive = false;
            for (auto& Bot : AllBots)
                if (Bot.State != EBotState::Dead && !Bot.Role && Bot.Controller.Get() == AliveBots[i])
                    bAlive = true;
            if (!bAlive)
                AliveBots.Remove(i);
        }
        for (auto& Bot : AllBots)
        {
            auto Controller = GetWeak(Bot.Controller);
            if (Bot.State == EBotState::Dead || Bot.Role || !Controller)
                continue;
            bool bListed = false;
            for (auto& Listed : AliveBots)
                if (Listed == Controller)
                    bListed = true;
            if (!bListed)
                AliveBots.Add(Controller);
        }
    }

    if (!FConfiguration::bBotsSyncPlayersLeft || (EAthenaGamePhase)GamePhase < EAthenaGamePhase::Warmup)
        return;

    auto GameState = GameMode->GameState;
    auto BotCount = Bots::GetAliveBotCount();
    SetIntPropAndRep(GameState, "PlayerBotsLeft", "OnRep_PlayerBotsLeft", BotCount);
    SetIntPropAndRep(GameState, "PlayersLeft", "OnRep_PlayersLeft", AlivePlayers.Num());

    static double NextLogTime = 0;
    if (Now() >= NextLogTime)
    {
        NextLogTime = Now() + 15.0;
        BotLog("[Bots] Players left on server = %d (%d humans + %d bots, %d spawn requests)\n", Bots::GetTotalPlayersLeft(), AlivePlayers.Num(), BotCount, RequestedBots);
    }
}

void Bots::AddTeamKill(AActor* KillerActor)
{
    auto Killer = (AFortPlayerStateAthena*)KillerActor;
    if (!Killer || !Killer->HasTeamKillScore())
        return;

    auto Bump = [](AFortPlayerStateAthena* Member) {
        Member->TeamKillScore++;
        Member->OnRep_TeamKillScore();
        if (Member->Owner && Member->Owner->IsA<AFortPlayerControllerAthena>())
            Member->ClientReportTeamKill(Member->TeamKillScore);
    };

    auto GameMode = GetGameMode();
    auto GameState = GameMode ? GameMode->GameState : nullptr;
    auto Offset = GameState ? GameState->GetOffset("PlayerArray") : (uint32)-1;
    bool bKillerCounted = false;

    if (Offset != (uint32)-1)
    {
        auto& PlayerArray = *(TArray<AFortPlayerStateAthena*>*)(__int64(GameState) + Offset);
        for (auto& Member : PlayerArray)
        {
            if (!Member || !Member->IsA<AFortPlayerStateAthena>() || Member->TeamIndex != Killer->TeamIndex)
                continue;
            Bump(Member);
            bKillerCounted |= Member == Killer;
        }
    }

    if (!bKillerCounted)
        Bump(Killer);
}

int32 Bots::GetTotalPlayersLeft()
{
    auto GameMode = GetGameMode();
    auto GameState = GameMode ? GameMode->GameState : nullptr;
    if (!GameState)
        return 0;

    int32 Total = GameState->PlayersLeft;
    if (FConfiguration::bBotsSyncPlayersLeft)
    {
        auto Offset = GameState->GetOffset("PlayerBotsLeft");
        if (Offset != (uint32)-1)
            Total += *(int32*)(__int64(GameState) + Offset);
    }
    return Total;
}

// Bus

static void GuardedEndLobby(FBot* Bot, ABotController* Controller, ABotPawn* Pawn);

static FVector BusStartLocation;
static double BusStartTime = -1;
static FVector BusVelocity;
static bool bBusVelocityKnown = false;
static std::vector<FVector> DropSpots;
static std::vector<int32> DropSpotUsage;
static std::vector<FVector> ScatterTargets;
static size_t NextScatterTarget = 0;

static void BuildScatterTargets(int32 Count)
{
    ScatterTargets.clear();
    NextScatterTarget = 0;

    auto GameMode = GetGameMode();
    auto GameState = GameMode ? GameMode->GameState : nullptr;
    auto MapInfo = GameState && GameState->HasMapInfo() ? GameState->MapInfo : nullptr;
    if (!MapInfo || Count <= 0)
        return;

    auto Center = MapInfo->GetMapCenter();
    double Radius = FConfiguration::BotScatterRadius;
    if (Radius <= 0.0)
    {
        double FirstCircle = MapInfo->HasSafeZoneDefinition() ? MapInfo->SafeZoneDefinition.Radius.Evaluate(0.f) : 0.0;
        Radius = FirstCircle > 10000.0 ? FirstCircle * 0.75 : FConfiguration::BotMaxGlideDistance;
    }

    for (int32 i = 0; i < Count; i++)
    {
        double Distance = Radius * sqrt((i + 0.5) / Count);
        double Angle = i * 2.399963229728653;
        ScatterTargets.push_back(Center + FVector(cos(Angle) * Distance, sin(Angle) * Distance, 0));
    }
    std::shuffle(ScatterTargets.begin(), ScatterTargets.end(), Rng);

    BotLog("[Bots] %d landing spots spread over a %.0fm radius around (%.0f, %.0f).\n", Count, Radius / 100.0, Center.X, Center.Y);
}

static void PutBotsOnBus()
{
    for (auto& Bot : AllBots)
    {
        auto Controller = GetWeak<ABotController>(Bot.Controller);
        auto Pawn = GetWeak<ABotPawn>(Bot.Pawn);
        if (Bot.State == EBotState::Dead || !Controller || !Pawn)
            continue;

        GuardedEndLobby(&Bot, Controller, Pawn);
        SetBrainActive(Controller, false);
        SetBlackboardBool(Controller, L"AIEvaluator_Global_IsInBus", true);
        Pawn->SetActorHiddenInGame(true);
        Pawn->SetActorEnableCollision(false);
        if (auto Movement = (UBotMovement*)Pawn->CharacterMovement)
            Movement->DisableMovement();

        Pawn->SetHealth(100.f);
        Bot.State = EBotState::OnBus;
        Bot.JumpTime = -1;
    }

    BusStartTime = -1;
    bBusVelocityKnown = false;

    DropSpots.clear();
    for (auto& Foundation : GetActorsOfClass(FindClass("BuildingFoundation")))
    {
        if (!Foundation)
            continue;
        auto Location = Foundation->K2_GetActorLocation();
        if (fabs(Location.X) < 1000.0 && fabs(Location.Y) < 1000.0)
            continue;

        bool bDuplicate = false;
        for (auto& Spot : DropSpots)
            if (Dist2D(Spot, Location) < 6000.0)
                bDuplicate = true;
        if (!bDuplicate)
            DropSpots.push_back(Location);
    }
    DropSpotUsage.assign(DropSpots.size(), 0);
    BuildScatterTargets(Bots::GetAliveBotCount());

    BotLog("[Bots] %d bots boarded the bus (%d drop spots).\n", Bots::GetAliveBotCount(), (int)DropSpots.size());
}

static FVector NearestLoot(const FVector& Spot)
{
    static std::vector<FVector> Places;
    static std::vector<bool> Taken;
    static bool bRead = false;
    if (!bRead)
    {
        bRead = true;
        auto Containers = GetActorsOfClass(FindClass("BuildingContainer"));
        for (auto& Container : Containers)
            if (Container && !Container->bActorIsBeingDestroyed && !((ABuildingContainer*)Container)->bAlreadySearched && NameHas(LowerName(Container->Class), { "chest" }) && !NameHas(LowerName(Container->Class), { "vault", "boss" }))
                Places.push_back(Container->K2_GetActorLocation());
        Containers.Free();
        Taken.assign(Places.size(), false);
        BotLog("[Bots] %d chests to land at\n", (int)Places.size());
    }
    int Best = -1;
    double BestDistance = 15000.0;
    for (size_t i = 0; i < Places.size(); i++)
        if (double Distance = Dist2D(Places[i], Spot); !Taken[i] && Distance < BestDistance)
        {
            BestDistance = Distance;
            Best = (int)i;
        }
    if (Best < 0)
        return Spot;
    Taken[Best] = true;
    return Places[Best] + FVector(RandRange(-400.f, 400.f), RandRange(-400.f, 400.f), 0);
}

static void PlanJump(FBot& Bot, AFortAthenaAircraft* Aircraft, double Time)
{
    double DropStart = Aircraft->DropStartTime, DropEnd = Aircraft->DropEndTime;
    if (DropEnd <= DropStart)
        DropEnd = DropStart + 30.0;

    double Speed = BusVelocity.Magnitude();
    auto Direction = BusVelocity / Speed;

    if (NextScatterTarget < ScatterTargets.size())
    {
        auto Location = ScatterTargets[NextScatterTarget++];
        Location.X += RandRange(-1500.f, 1500.f);
        Location.Y += RandRange(-1500.f, 1500.f);
        Bot.LandingTarget = FConfiguration::bBotsLandArmed ? Location : NearestLoot(Location);

        auto Offset = Location - BusStartLocation;
        double Along = Offset.X * Direction.X + Offset.Y * Direction.Y;
        Bot.JumpTime = std::clamp(BusStartTime + Along / Speed + RandRange(-1.f, 1.f), DropStart + 0.5, DropEnd - 1.0);
        if (Bot.JumpTime < Time)
            Bot.JumpTime = Time + RandRange(0.f, 2.f);
        return;
    }

    std::vector<size_t> Candidates;
    for (size_t i = 0; i < DropSpots.size(); i++)
    {
        auto& Location = DropSpots[i];
        auto Offset = Location - BusStartLocation;
        double Along = Offset.X * Direction.X + Offset.Y * Direction.Y;
        double PassTime = BusStartTime + Along / Speed;
        auto Closest = BusStartLocation + Direction * Along;

        if (PassTime > DropStart + 1.0 && PassTime < DropEnd - 2.0 && Dist2D(Closest, Location) < FConfiguration::BotMaxGlideDistance)
            Candidates.push_back(i);
    }

    if (Candidates.size() >= 3 && RandRange(0.f, 1.f) < 0.85f)
    {
        size_t Pick = Candidates[RandInt(0, (int)Candidates.size() - 1)];
        for (int Try = 0; Try < 2; Try++)
        {
            size_t Other = Candidates[RandInt(0, (int)Candidates.size() - 1)];
            if (DropSpotUsage[Other] < DropSpotUsage[Pick])
                Pick = Other;
        }
        DropSpotUsage[Pick]++;

        auto Location = DropSpots[Pick];
        Location.X += RandRange(-4000.f, 4000.f);
        Location.Y += RandRange(-4000.f, 4000.f);

        auto Offset = Location - BusStartLocation;
        double Along = Offset.X * Direction.X + Offset.Y * Direction.Y;
        Bot.JumpTime = std::clamp(BusStartTime + Along / Speed - RandRange(0.f, 3.f), DropStart + 0.5, DropEnd - 1.0);
        Bot.LandingTarget = Location;
    }
    else
    {
        auto Center = BusStartLocation + BusVelocity * ((DropStart + DropEnd) * 0.5 - BusStartTime);
        double Angle = RandRange(0.f, 6.2831853f);
        double Radius = sqrt(RandRange(0.f, 1.f)) * FConfiguration::BotMaxGlideDistance;
        Bot.LandingTarget = Center + FVector(cos(Angle) * Radius, sin(Angle) * Radius, 0);

        auto Offset = Bot.LandingTarget - BusStartLocation;
        double Along = Offset.X * Direction.X + Offset.Y * Direction.Y;
        Bot.JumpTime = std::clamp(BusStartTime + Along / Speed + RandRange(-1.f, 1.f), DropStart + 0.5, DropEnd - 1.0);
    }

    if (Bot.JumpTime < Time)
        Bot.JumpTime = Time + RandRange(0.f, 2.f);
}

static void JumpFromBus(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, FVector Location)
{
    const double MaxSkydiveDistance = FConfiguration::bBotsFastDrop ? 3000.0 : 15000.0;
    auto FromTarget = Location - Bot.LandingTarget;
    FromTarget.Z = 0;
    double TargetDistance = FromTarget.Magnitude();
    if (!FConfiguration::bBotsJumpFromBus && TargetDistance > MaxSkydiveDistance && (Bot.LandingTarget.X != 0.0 || Bot.LandingTarget.Y != 0.0))
    {
        auto Z = Location.Z;
        Location = Bot.LandingTarget + FromTarget * (MaxSkydiveDistance / TargetDistance);
        Location.Z = Z;
    }

    double Spread = FConfiguration::bBotsJumpFromBus ? 200.0 : 500.0;
    Location.X += RandRange((float)-Spread, (float)Spread);
    Location.Y += RandRange((float)-Spread, (float)Spread);
    Location.Z -= 600.f;

    Pawn->K2_SetActorLocation(Location, false, nullptr, true);
    Pawn->SetActorHiddenInGame(false);
    Pawn->SetActorEnableCollision(true);
    if (auto Movement = Pawn->CharacterMovement)
        Movement->SetMovementMode((uint8)3 /* MOVE_Falling */, (uint8)0);
    Pawn->BeginSkydiving(true);

    SetBlackboardBool(Controller, L"AIEvaluator_Global_IsInBus", false);
    SetBlackboardBool(Controller, L"AIEvaluator_Global_HasEverJumpedFromBusKey", true);
    SetBlackboardVector(Controller, L"AIEvaluator_JumpOffBus_Destination", Bot.LandingTarget);

    Bot.State = EBotState::Skydiving;
    Bot.SkydiveStartTime = Now();
    Bot.LastMoveTime = 0;
}

static void TickBus(double Time)
{
    auto Aircraft = GetAircraft();
    if (!Aircraft)
    {
        if ((EAthenaGamePhase)GetGamePhase() < EAthenaGamePhase::SafeZones)
            return;

        for (auto& Bot : AllBots)
        {
            auto Controller = GetWeak<ABotController>(Bot.Controller);
            auto Pawn = GetWeak<ABotPawn>(Bot.Pawn);
            if (Bot.State != EBotState::OnBus || !Controller || !Pawn)
                continue;

            FVector Location = bBusVelocityKnown ? BusStartLocation + BusVelocity * (Time - BusStartTime) : Pawn->K2_GetActorLocation() + FVector(0, 0, 15000);
            if (BusStartTime >= 0)
                Location.Z = BusStartLocation.Z;
            Bot.LandingTarget = Location;
            JumpFromBus(Bot, Controller, Pawn, Location);
        }
        return;
    }

    auto BusLocation = Aircraft->K2_GetActorLocation();
    if (BusStartTime < 0)
    {
        BusStartTime = Time;
        BusStartLocation = BusLocation;
        return;
    }

    if (!bBusVelocityKnown)
    {
        if (Time - BusStartTime < 1.0)
            return;

        BusVelocity = (BusLocation - BusStartLocation) / (Time - BusStartTime);
        BusVelocity.Z = 0;
        if (BusVelocity.Magnitude() < 1.0)
            return;
        bBusVelocityKnown = true;
    }

    for (auto& Bot : AllBots)
    {
        auto Controller = GetWeak<ABotController>(Bot.Controller);
        auto Pawn = GetWeak<ABotPawn>(Bot.Pawn);
        if (Bot.State != EBotState::OnBus || !Controller || !Pawn)
            continue;

        if (Bot.JumpTime < 0)
        {
            PlanJump(Bot, Aircraft, Time);

            if (FConfiguration::bBotsFastDrop)
            {
                double Delay = FConfiguration::BotMaxJumpDelay * (FConfiguration::bBotsJumpFromBus ? 2.0 : 1.0);
                double Early = (std::max)(Time, (double)Aircraft->DropStartTime + RandRange(0.5f, (float)(std::max)(1.0, Delay)));
                Bot.JumpTime = (std::min)(Bot.JumpTime, Early);
            }
        }

        if (Time >= Bot.JumpTime || (Aircraft->DropEndTime > 0 && Time >= Aircraft->DropEndTime - 0.5))
            JumpFromBus(Bot, Controller, Pawn, BusLocation);
    }
}

static void GiveLandingLoadout(FBot& Bot, ABotController* Controller, ABotPawn* Pawn);

static void DiveDown(FBot& Bot, ABotPawn* Pawn, UBotMovement* Movement, const FVector& Location, double Time, double Delta)
{
    if (Time >= Bot.NextGroundCheckTime)
    {
        Bot.NextGroundCheckTime = Time + 0.5;
        FVector Hit;
        if (TraceWorld(Pawn, Location, Location - FVector(0, 0, 100000), &Hit))
        {
            Bot.GroundZ = Hit.Z;
            Bot.bGroundKnown = true;
        }
    }
    if (!Bot.bGroundKnown)
        return;

    double Height = Location.Z - Bot.GroundZ;
    if (Height < 3500.0)
        return;

    double Top = (std::max)(1200.0, FConfiguration::BotDiveSpeed);
    double Wanted = 1200.0 + (Top - 1200.0) * (std::min)(1.0, (Height - 3500.0) / 6000.0);
    if (FConfiguration::bBotsJumpFromBus)
    {
        auto Left = Bot.LandingTarget - Location;
        Left.Z = 0;
        double Distance = Left.Magnitude(), InAir = Time - Bot.SkydiveStartTime;
        if (InAir < 1.5)
            Wanted = (std::min)(Wanted, 1800.0);
        if (Distance > 1500.0)
        {
            double Speed = (std::min)(Distance / (std::max)(0.6, (Height - 3500.0) / Wanted), InAir < 1.5 ? 2500.0 : (std::min)(14000.0, 2500.0 + (InAir - 1.5) * 4000.0));
            if (Distance / Speed > (Height - 3500.0) / Wanted)
                Wanted = (std::max)(900.0, (Height - 3500.0) / (Distance / Speed));
            if (Speed > 1500.0)
                Pawn->K2_SetActorLocation(Location + Left * ((std::min)(Speed * Delta, Distance) / Distance), true, nullptr, false);
        }
    }
    double Falling = -Movement->Velocity.Z;
    if (Falling >= Wanted)
        return;

    double Step = (std::min)((Wanted - (std::max)(Falling, 0.0)) * Delta, Height - 3500.0);
    if (Step > 1.0)
        Pawn->K2_SetActorLocation(Pawn->K2_GetActorLocation() - FVector(0, 0, Step), true, nullptr, false);
}

static bool IsGliding(ABotPawn* Pawn)
{
    if (!Pawn->bIsSkydiving && !(Pawn->HasbIsParachuteOpen() && Pawn->bIsParachuteOpen))
        return false;
    auto Movement = (UBotMovement*)Pawn->CharacterMovement;
    if (!Movement || Movement->IsMovingOnGround() || Movement->Velocity.Z > -100.0)
        return false;
    auto Location = Pawn->K2_GetActorLocation();
    return !TraceWorld(Pawn, Location, Location - FVector(0, 0, 300));
}

static void TickSkydive(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, double Time)
{
    auto Location = Pawn->K2_GetActorLocation();
    auto Movement = (UBotMovement*)Pawn->CharacterMovement;

    double Delta = Bot.LastMoveTime > 0 ? std::clamp(Time - Bot.LastMoveTime, 0.0, 0.1) : 0.0;
    Bot.LastMoveTime = Time;
    if (Delta > 0.0)
    {
        if (fabs(Location.Z - Bot.LastSkydiveZ) < 60.0 * Delta)
            Bot.SkydiveStillTime += Delta;
        else
            Bot.SkydiveStillTime = 0;
        Bot.LastSkydiveZ = Location.Z;
    }

    bool bLanded = (!Pawn->bIsSkydiving && Movement && Movement->IsMovingOnGround()) ||
                   (Time - Bot.SkydiveStartTime > 5.0 && Bot.SkydiveStillTime > 1.0 && (Bot.SkydiveStillTime > 3.0 || TraceWorld(Pawn, Location, Location - FVector(0, 0, 300))));
    if (bLanded || Time - Bot.SkydiveStartTime > 150.0)
    {
        Bot.State = EBotState::Playing;
        Bot.LandTime = Time;
        Bot.NextDirectorTime = 0;
        SetBlackboardBool(Controller, L"AIEvaluator_Global_HasEverJumpedFromBusAndLandedKey", true);
        UpdatePhaseKeys(Controller);
        StartBehaviorTree(Controller);
        GiveLandingLoadout(Bot, Controller, Pawn);
        return;
    }

    if (FConfiguration::bBotsFastDrop && Movement && Delta > 0.0)
    {
        DiveDown(Bot, Pawn, Movement, Location, Time, Delta);
        Location = Pawn->K2_GetActorLocation();
    }

    auto Direction = Bot.LandingTarget - Location;
    Direction.Z = 0;
    double Distance = Direction.Magnitude();
    if (Distance < 800.0)
        return;

    Direction = Direction / Distance;
    Pawn->AddMovementInput(Direction, 1.f, true);
    Controller->SetControlRotation(MakeRotator(0, atan2(Direction.Y, Direction.X) * 57.29577951308232));

    Bot.LastMoveTime = Time;
    if (Delta <= 0.0 || !Movement)
        return;

    auto Velocity = Movement->Velocity;
    Velocity.Z = 0;
    if (Velocity.Magnitude() < 150.0)
        Pawn->K2_SetActorLocation(Location + Direction * (1200.0 * Delta), true, nullptr, false);
}

// Storm

static void TickStorm(FBot& Bot, ABotPawn* Pawn, double Time)
{
    if (!FConfiguration::bBotStormDamage || Time < Bot.NextStormDamageTime)
        return;

    Bot.NextStormDamageTime = Time + 1.0;

    auto SafeZoneIndicator = GetSafeZoneIndicator();
    if (!SafeZoneIndicator)
        return;

    bool bInZone = IsInSafeZone(Pawn->K2_GetActorLocation());
    if (Pawn->bIsInsideSafeZone != bInZone || Pawn->bIsInAnyStorm != !bInZone)
    {
        Pawn->bIsInAnyStorm = !bInZone;
        Pawn->OnRep_IsInAnyStorm();
        Pawn->bIsInsideSafeZone = bInZone;
        Pawn->OnRep_IsInsideSafeZone();
    }

    if (bInZone)
        return;

    float Damage = 1.f;
    if (SafeZoneIndicator->HasCurrentDamageInfo())
    {
        auto& DamageInfo = SafeZoneIndicator->CurrentDamageInfo;
        Damage = DamageInfo.Damage;
        if (DamageInfo.bPercentageBasedDamage)
            Damage *= 100.f;
    }
    if (Damage <= 0.f)
        Damage = 1.f;

    auto Health = Pawn->GetHealth() - Damage;
    if (Health <= 0.f)
        Pawn->ForceKill(FGameplayTag(), (AActor*)nullptr, (AActor*)nullptr);
    else
        Pawn->SetHealth(Health);
}

// Eliminations

static AActor* FindKiller(FBot& Bot, ABotPawn* Pawn)
{
    if (Pawn && Pawn->HasDamagers())
    {
        auto& Damagers = Pawn->Damagers;
        for (int i = Damagers.Num() - 1; i >= 0; i--)
        {
            auto Causer = Damagers[i].DamageCauser;
            if (Causer && Causer != Bot.Controller.Get() && GetControllerPlayerState(Causer))
                return Causer;
        }
    }

    return GetWeak(Bot.LastAttacker);
}

static void DropInventory(ABotController* Controller, ABotPawn* Pawn, const FVector& Location)
{
    auto Inventory = Controller ? Controller->Inventory : nullptr;
    if (!Inventory)
        return;

    auto& Entries = Inventory->Inventory.ReplicatedEntries;
    for (int i = 0; i < Entries.Num(); i++)
    {
        auto& Entry = Entries.Get(i, FFortItemEntry::Size());
        auto Definition = Entry.ItemDefinition;
        if (!Definition || Entry.Count <= 0 || Definition->IsA<UFortWeaponMeleeItemDefinition>() || !Definition->CanBeDropped())
            continue;

        AFortInventory::SpawnPickup(Location, Definition, Entry.Count, Entry.LoadedAmmo, EFortPickupSourceTypeFlag::GetPlayer(), EFortPickupSpawnSource::GetPlayerElimination(), Pawn);
    }
}

static void DropMaterials(ABotPawn* Pawn, const FVector& Location)
{
    if (!Pawn || FConfiguration::BotKillMaterials <= 0)
        return;
    for (auto Type : { EFortResourceType::Wood, EFortResourceType::Stone, EFortResourceType::Metal })
        if (auto Definition = UFortKismetLibrary::K2_GetResourceItemDefinition(Type))
            AFortInventory::SpawnPickup(Location, Definition, FConfiguration::BotKillMaterials, 0, EFortPickupSourceTypeFlag::GetPlayer(), EFortPickupSpawnSource::GetPlayerElimination(), Pawn);
}

extern uint64 RemoveFromAlivePlayers_;
uint8 ToDeathCause(AFortPlayerPawnAthena* Pawn, FGameplayTagContainer& DeathTags, bool bDBNO);

static void AnnounceElimination(AFortGameMode* GameMode, ABotController* Controller, AFortPlayerStateAthena* KillerPlayerState, AFortPlayerPawnAthena* KillerPawn,
                                const UFortItemDefinition* KillerWeapon, uint8 DeathCause)
{
    static bool bLoggedFault = false;
    if (!RemoveFromAlivePlayers_ || !Controller || VersionInfo.FortniteVersion < 25)
        return;

    auto RemoveFromAlivePlayers = (void (*)(AFortGameMode*, AActor*, AFortPlayerStateAthena*, AFortPlayerPawnAthena*, const UFortItemDefinition*, uint8, char))RemoveFromAlivePlayers_;

    bool bOk = true;
    GCrashGuardDepth++;
    __try
    {
        RemoveFromAlivePlayers(GameMode, Controller, KillerPlayerState, KillerPawn, KillerWeapon, DeathCause, 0);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        bOk = false;
    }
    GCrashGuardDepth--;

    if (!bOk && !bLoggedFault)
    {
        bLoggedFault = true;
        BotLog("[Bots] The game's elimination call faulted for a bot, its kill won't show in the feed.\n");
    }
}

static int32 TauntsSinceStatus = 0;
static void QueueTaunt(const AActor* KillerController, bool bPlayerDied)
{
    if (!FConfiguration::bBotTaunts || !KillerController)
        return;
    for (auto& Bot : AllBots)
    {
        if (Bot.State != EBotState::Playing || Bot.Controller.Get() != KillerController)
            continue;
        if (RandInt(0, 99) < (bPlayerDied ? FConfiguration::BotTauntChancePlayer : FConfiguration::BotTauntChanceBot))
            Bot.TauntAt = Now() + RandRange(0.7f, 1.8f);
        return;
    }
}

// Player skill
struct FPlayerForm
{
    int32 Shots = 0, Hits = 0, Eliminations = 0;
};
static std::unordered_map<const void*, FPlayerForm> PlayerForms;

static float PlayerLevel(const AActor* Controller)
{
    if (!FConfiguration::bBotAdaptToPlayer)
        return 0.4f;
    auto Found = PlayerForms.find(Controller);
    if (Found == PlayerForms.end())
        return 0.3f;
    auto& Form = Found->second;
    float Level = 0.3f + 0.07f * Form.Eliminations;
    if (Form.Shots >= 30 && Form.Hits > 0)
        Level += std::clamp(((float)Form.Hits / Form.Shots - 0.2f) * 0.8f, -0.15f, 0.25f);
    return std::clamp(Level, 0.f, 1.f);
}

static void HandleGuardElimination(FBot& Bot, ABotPawn* Pawn);

static void HandleElimination(FBot& Bot, ABotPawn* Pawn)
{
    if (Bot.Role)
        return HandleGuardElimination(Bot, Pawn);

    auto GameMode = GetGameMode();
    auto GameState = GameMode->GameState;
    auto Controller = GetWeak<ABotController>(Bot.Controller);
    auto PlayerState = GetWeak<AFortPlayerStateAthena>(Bot.PlayerState);
    auto KillerController = FindKiller(Bot, Pawn);
    auto KillerPlayerState = KillerController ? GetControllerPlayerState(KillerController) : nullptr;
    auto DeathLocation = Pawn ? Pawn->K2_GetActorLocation() : FVector();

    DropInventory(Controller, Pawn, DeathLocation);
    DropMaterials(Pawn, DeathLocation);

    if (!PlayerState)
        return;

    if (PlayerState->HasPlace())
    {
        PlayerState->Place = Bots::GetTotalPlayersLeft();
        PlayerState->OnRep_Place();
    }

    auto KillerPawn = KillerController ? (AFortPlayerPawnAthena*)((ABotController*)KillerController)->Pawn : nullptr;

    Spectator::OnElimination(Pawn, KillerPawn);
    Bounties::OnElimination(PlayerState, KillerPlayerState);
    if (KillerPlayerState != PlayerState)
        QueueTaunt(KillerController, false);

    uint8 DeathCause = 0;
    if (PlayerState->HasDeathInfo())
    {
        memset(&PlayerState->DeathInfo, 0, FDeathInfo::Size());
        if (PlayerState->DeathInfo.HasKiller())
            PlayerState->DeathInfo.Killer = KillerPlayerState;
        if (FDeathInfo::HasDeathLocation())
            PlayerState->DeathInfo.DeathLocation = DeathLocation;
        if (FDeathInfo::HasDeathTags() && Pawn)
            PlayerState->DeathInfo.DeathTags = Pawn->HasDeathTags() ? Pawn->DeathTags.Copy() :
                ((FGameplayTagContainer*)(__int64(&Pawn->MoveSoundStimulusBroadcastInterval) + (VersionInfo.FortniteVersion >= 11 && VersionInfo.FortniteVersion < 18 ? 0x18 : 0x10)))->Copy();
        if (FDeathInfo::HasDeathClassSlot())
            PlayerState->DeathInfo.DeathClassSlot = -1;
        if (Pawn)
            PlayerState->DeathInfo.DeathCause = DeathCause = ToDeathCause(Pawn, PlayerState->DeathInfo.DeathTags, false);
        if (PlayerState->DeathInfo.HasFinisherOrDowner())
            PlayerState->DeathInfo.FinisherOrDowner = KillerPlayerState ? KillerPlayerState : PlayerState;
        if (FDeathInfo::HasFinisherOrDownerTags() && (KillerPawn || Pawn))
            PlayerState->DeathInfo.FinisherOrDownerTags = (KillerPawn ? KillerPawn->GameplayTags : Pawn->GameplayTags).Copy();
        if (FDeathInfo::HasVictimTags() && Pawn)
            PlayerState->DeathInfo.VictimTags = Pawn->GameplayTags.Copy();
        if (FDeathInfo::HasDistance() && KillerPawn)
            PlayerState->DeathInfo.Distance = (float)(KillerPawn->K2_GetActorLocation() - DeathLocation).Magnitude();
        if (FDeathInfo::HasbInitialized())
            PlayerState->DeathInfo.bInitialized = true;
        PlayerState->OnRep_DeathInfo();
        PlayerState->ForceNetUpdate();

        static int LoggedKills = 0;
        if (LoggedKills++ < 10)
            BotLog("[Bots] Elimination: %s by %s (cause %d, killer sent to clients: %s)\n", PlayerState->Name.ToString().c_str(), KillerPlayerState ? KillerPlayerState->Name.ToString().c_str() : "nobody",
                   DeathCause, PlayerState->DeathInfo.HasFinisherOrDowner() && PlayerState->DeathInfo.FinisherOrDowner ? "yes" : "no");
    }

    auto KillerWeapon = KillerPawn && KillerPawn->CurrentWeapon ? ((AFortWeapon*)KillerPawn->CurrentWeapon)->WeaponData : nullptr;
    AnnounceElimination(GameMode, Controller, KillerPlayerState == PlayerState ? nullptr : KillerPlayerState, KillerPawn, KillerWeapon, DeathCause);

    if (!KillerPlayerState || KillerPlayerState == PlayerState)
        return;

    if (KillerPlayerState->HasKillScore())
        KillerPlayerState->KillScore++;
    else
        KillerPlayerState->Kills++;
    KillerPlayerState->OnRep_Kills();

    struct
    {
        AFortPlayerStateAthena* PlayerState;
        uint8_t Padding[0x8];
    } KillReport{ PlayerState };
    KillerPlayerState->ClientReportKill(KillReport);
    Bots::AddTeamKill(KillerPlayerState);

    if (!IsTracked(KillerController))
        PlayerForms[KillerController].Eliminations++;

    if (FConfiguration::SiphonAmount > 0 && KillerPawn && KillerController->IsA<AFortPlayerControllerAthena>())
    {
        auto Health = KillerPawn->GetHealth() + FConfiguration::SiphonAmount;
        auto Shield = KillerPawn->GetShield();
        if (Health > 100.f)
        {
            Shield = (std::min)(Shield + (Health - 100.f), 100.f);
            Health = 100.f;
        }
        KillerPawn->SetHealth(Health);
        KillerPawn->SetShield(Shield);
    }

    Arena::OnElimination(KillerController);
    Augments::OnElimination(KillerController);
}

static uint8 GetTeam(const FBot& Bot)
{
    auto PlayerState = GetWeak<AFortPlayerStateAthena>(Bot.PlayerState);
    return PlayerState ? PlayerState->TeamIndex : 0;
}

static void DeclareWinner(AFortGameMode* GameMode, uint8 Team)
{
    auto GameState = GameMode->GameState;
    bDeclaredWinner = true;

    for (auto& Player__Uncasted : GameMode->AlivePlayers)
    {
        auto Player = (AFortPlayerControllerAthena*)Player__Uncasted;
        auto PlayerState = Player ? Player->PlayerState : nullptr;
        if (!PlayerState || PlayerState->TeamIndex != Team)
            continue;

        auto Pawn = Player->MyFortPawn;

        if (PlayerState->HasPlace())
        {
            PlayerState->Place = 1;
            PlayerState->OnRep_Place();
        }

        if (VersionInfo.FortniteVersion >= 16)
            Player->PlayWinEffects(Pawn, (UFortWeaponItemDefinition*)nullptr, (uint8)0, false);
        Player->ClientNotifyWon(Pawn, (UFortWeaponItemDefinition*)nullptr, (uint8)0);
        Player->ClientNotifyTeamWon(Pawn, (UFortWeaponItemDefinition*)nullptr, (uint8)0);

        if (VersionInfo.FortniteVersion >= 19 && Player->WorldInventory)
        {
            if (auto Crown = FindObject<UFortItemDefinition>(L"/VictoryCrownsGameplay/Items/AGID_VictoryCrown.AGID_VictoryCrown"))
            {
                TArray<FFortItemEntryStateValue> StateValues{};
                auto Value = (FFortItemEntryStateValue*)malloc(FFortItemEntryStateValue::Size());
                memset((PBYTE)Value, 0, FFortItemEntryStateValue::Size());
                Value->IntValue = 1;
                Value->StateType = 2;
                StateValues.Add(*Value, FFortItemEntryStateValue::Size());
                free(Value);
                Player->WorldInventory->GiveItem(Crown, 1, 0, 0, true, true, 0, StateValues);
                StateValues.Free();
            }
        }

        if (GameState->HasWinningPlayerState())
        {
            GameState->WinningPlayerState = PlayerState;
            GameState->OnRep_WinningPlayerState();
        }
    }

    AActor* WinnerPawn = nullptr;
    for (auto& Bot : AllBots)
    {
        auto PlayerState = GetWeak<AFortPlayerStateAthena>(Bot.PlayerState);
        if (Bot.State == EBotState::Dead || !PlayerState || PlayerState->TeamIndex != Team)
            continue;
        WinnerPawn = GetWeak(Bot.Pawn);
        if (PlayerState->HasPlace())
        {
            PlayerState->Place = 1;
            PlayerState->OnRep_Place();
        }
        if (GameState->HasWinningPlayerState())
        {
            GameState->WinningPlayerState = PlayerState;
            GameState->OnRep_WinningPlayerState();
        }
        BotLog("[Bots] %s is the last one standing.\n", PlayerState->Name.ToString().c_str());
    }

    GameState->WinningTeam = Team;
    GameState->OnRep_WinningTeam();
    BotLog("[Bots] Team %d won the match.\n", Team);
    Spectator::OnMatchEnded(WinnerPawn, Team);
    Bounties::EndAll();
}

static void CheckForWinner(AFortGameMode* GameMode, uint8 GamePhase)
{
    if (bDeclaredWinner || SpawnedBots == 0 || (EAthenaGamePhase)GamePhase < EAthenaGamePhase::SafeZones)
        return;

    auto GameState = GameMode->GameState;
    if (GameState->HasWinningPlayerState() && GameState->WinningPlayerState)
    {
        bDeclaredWinner = true;
        return;
    }

    std::vector<uint8> AliveTeams;
    for (auto& Bot : AllBots)
    {
        if (Bot.State == EBotState::Dead || Bot.Role)
            continue;
        auto Team = GetTeam(Bot);
        if (std::find(AliveTeams.begin(), AliveTeams.end(), Team) == AliveTeams.end())
            AliveTeams.push_back(Team);
    }

    bool bAnyBotTeam = !AliveTeams.empty();
    for (auto& Player : GameMode->AlivePlayers)
    {
        auto PlayerController = (AFortPlayerControllerAthena*)Player;
        if (!PlayerController || !PlayerController->PlayerState)
            continue;
        auto Team = PlayerController->PlayerState->TeamIndex;
        if (std::find(AliveTeams.begin(), AliveTeams.end(), Team) == AliveTeams.end())
            AliveTeams.push_back(Team);
    }

    if (AliveTeams.size() == 1 && (!bAnyBotTeam || GameMode->AlivePlayers.Num() == 0))
        DeclareWinner(GameMode, AliveTeams[0]);
}

// Server-side gun damage

static FFortRangedWeaponStats* GetGunStats(const UFortItemDefinition* Definition)
{
    if (!IsGun(Definition))
        return nullptr;
    return AFortInventory::GetStats((const UFortWeaponItemDefinition*)Definition);
}

static bool NeedsServerDamage(FFortRangedWeaponStats* Stats)
{
    if (!Stats || !Stats->HasDmgPB() || Stats->DmgPB <= 0.f)
        return false;
    return !(Stats->HasBulletsPerCartridge() && Stats->BulletsPerCartridge > 1);
}

static FBot* FindBotByPawn(const AActor* Pawn)
{
    for (auto& Bot : AllBots)
        if (Bot.State != EBotState::Dead && Bot.Pawn.Get() == Pawn)
            return &Bot;
    return nullptr;
}

static void ApplyGunDamage(ABotPawn* Victim, float Damage, AActor* KillerController, AActor* KillerPawn)
{
    if (!Victim || IsPawnDead(Victim) || Damage <= 0.f)
        return;

    if (auto VictimBot = FindBotByPawn(Victim))
        VictimBot->LastAttacker = FWeakObjectPtr(KillerController);

    float Shield = Victim->GetShield();
    float Health = Victim->GetHealth();
    float Absorbed = (std::min)(Shield, Damage);
    Shield -= Absorbed;
    Health -= Damage - Absorbed;

    Victim->SetShield(Shield);
    if (Health <= 0.f)
        Victim->ForceKill(FGameplayTag(), KillerController, KillerPawn);
    else
        Victim->SetHealth(Health);
}

static FVector RotatorToDirection(const FRotator& Rotation)
{
    double Pitch = Rotation.Pitch * 0.017453292519943295, Yaw = Rotation.Yaw * 0.017453292519943295;
    return FVector(cos(Pitch) * cos(Yaw), cos(Pitch) * sin(Yaw), sin(Pitch));
}

static bool GetPlayerView(AFortPlayerControllerAthena* PlayerController, FVector& OutLocation, FVector& OutDirection)
{
    if (auto CameraManager = GetObjectProp(PlayerController, "PlayerCameraManager"))
    {
        static auto GetCameraLocation = CameraManager->GetFunction("GetCameraLocation");
        static auto GetCameraRotation = CameraManager->GetFunction("GetCameraRotation");
        if (GetCameraLocation && GetCameraRotation)
        {
            OutLocation = CameraManager->Call<FVector>(GetCameraLocation);
            OutDirection = RotatorToDirection(CameraManager->Call<FRotator>(GetCameraRotation));
            if (OutLocation.Magnitude() > 1.0)
                return true;
        }
    }

    auto Pawn = (AActor*)PlayerController->MyFortPawn;
    if (!Pawn)
        return false;
    OutLocation = Pawn->K2_GetActorLocation() + FVector(0, 0, 65);
    OutDirection = RotatorToDirection(PlayerController->GetControlRotation());
    return true;
}

static ABotPawn* TraceBots(const FVector& Origin, const FVector& Direction, double Range, bool& bHeadshot)
{
    ABotPawn* Best = nullptr;
    double BestAlong = Range;

    for (auto& Bot : AllBots)
    {
        auto Pawn = GetWeak<ABotPawn>(Bot.Pawn);
        if (Bot.State != EBotState::Playing && Bot.State != EBotState::Skydiving)
            continue;
        if (!Pawn || IsPawnDead(Pawn))
            continue;

        auto Center = Pawn->K2_GetActorLocation();
        for (double Height = -70.0; Height <= 75.0; Height += 15.0)
        {
            auto Point = Center + FVector(0, 0, Height);
            auto ToPoint = Point - Origin;
            double Along = ToPoint.X * Direction.X + ToPoint.Y * Direction.Y + ToPoint.Z * Direction.Z;
            if (Along <= 0.0 || Along >= BestAlong)
                continue;

            auto Closest = Origin + Direction * Along;
            if ((Point - Closest).Magnitude() <= (Height >= 55.0 ? 22.0 : 42.0))
            {
                BestAlong = Along;
                Best = Pawn;
                bHeadshot = Height >= 55.0;
                break;
            }
        }
    }

    return Best;
}

// Hearing

enum class ENoise : uint8
{
    Shot,
    Build,
    Edit,
    Break
};

struct FNoise
{
    FVector Location;
    double Time;
    ENoise Kind;
    FWeakObjectPtr Source;
};

static std::deque<FNoise> Noises;

static void MakeNoise(const FVector& Location, ENoise Kind, AActor* Source)
{
    auto Time = Now();
    for (auto It = Noises.rbegin(); It != Noises.rend() && Time - It->Time < 0.3; ++It)
        if (It->Kind == Kind && It->Source.Get() == Source && Dist2D(It->Location, Location) < 300.0)
            return;

    Noises.push_back({ Location, Time, Kind, FWeakObjectPtr(Source) });
    while (!Noises.empty() && (Time - Noises.front().Time > 3.0 || Noises.size() > 400))
        Noises.pop_front();
}

static double HearingRange(ENoise Kind)
{
    return Kind == ENoise::Shot ? FConfiguration::BotHearShots : FConfiguration::BotHearBuilds;
}

static bool Listen(FBot& Bot, ABotPawn* Pawn, double Time)
{
    if (Time < Bot.NextHearTime)
        return false;
    Bot.NextHearTime = Time + 0.2;

    auto Location = Pawn->K2_GetActorLocation();
    bool bHeard = false;
    double Best = 1e12;
    for (auto& Noise : Noises)
    {
        if (Noise.Time <= Bot.LastNoiseCheck)
            continue;
        auto Source = Noise.Source.Get();
        if (Source == Pawn)
            continue;
        double Distance = (Noise.Location - Location).Magnitude();
        if (Distance > HearingRange(Noise.Kind) || Distance > Best)
            continue;
        Best = Distance;
        bHeard = true;
        Bot.HeardLocation = Noise.Location;
        Bot.HeardSource = Noise.Source;
        if (Distance < (Noise.Kind == ENoise::Shot ? 4000.0 : 1500.0))
            Bot.LastHeardTime = Time;
    }
    Bot.LastNoiseCheck = Time;
    return bHeard;
}

static float AggressionAgainst(const FBot& Bot, ABotPawn* Enemy)
{
    auto Controller = Enemy ? Enemy->Controller : nullptr;
    if (!Controller || IsTracked(Controller))
        return Bot.Traits.Aggression;
    return Clamp01(Bot.Traits.Aggression + (PlayerLevel(Controller) - 0.4f) * 0.4f);
}

void Bots::OnPlayerShot(AActor* PlayerControllerActor, const UFortItemDefinition* Weapon, int32 Shots)
{
    if (Shots > 0 && Shots < 50 && PlayerControllerActor)
        PlayerForms[PlayerControllerActor].Shots += Shots;

    if (!AllBots.empty() && Shots > 0 && PlayerControllerActor)
        if (auto ShooterPawn = ((AFortPlayerControllerAthena*)PlayerControllerActor)->MyFortPawn)
            MakeNoise(ShooterPawn->K2_GetActorLocation(), ENoise::Shot, ShooterPawn);

    if (!FConfiguration::bServerSideGunDamage || AllBots.empty() || Shots <= 0 || Shots > 5)
        return;

    auto Stats = GetGunStats(Weapon);
    if (!NeedsServerDamage(Stats))
        return;

    static bool bLogged = false;
    if (!bLogged)
    {
        bLogged = true;
        BotLog("[Bots] Server-side gun damage active (first shot: %s, %.1f damage)\n", Weapon->Name.ToString().c_str(), Stats->DmgPB);
    }

    auto PlayerController = (AFortPlayerControllerAthena*)PlayerControllerActor;
    FVector Origin, Direction;
    if (!GetPlayerView(PlayerController, Origin, Direction))
        return;

    bool bHeadshot = false;
    auto Victim = TraceBots(Origin, Direction, 30000.0, bHeadshot);
    if (!Victim || !((ABotController*)PlayerController)->LineOfSightTo(Victim, FVector(), false))
        return;

    float Damage = Stats->DmgPB;
    if (bHeadshot && Stats->HasDamageZone_Critical() && Stats->DamageZone_Critical > 1.f)
        Damage *= Stats->DamageZone_Critical;

    for (int32 i = 0; i < Shots; i++)
        ApplyGunDamage(Victim, Damage, PlayerController, PlayerController->MyFortPawn);
}

static void TickBotShots(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, ABotPawn* Target, double Distance, double Time)
{
    if (!FConfiguration::bServerSideGunDamage || !Bot.bFiring || Time < Bot.NextShotTime)
        return;

    auto Weapon = (AFortWeapon*)Pawn->CurrentWeapon;
    auto Stats = Weapon ? GetGunStats(Weapon->WeaponData) : nullptr;
    if (!NeedsServerDamage(Stats))
        return;

    float FireRate = Stats->HasFiringRate() && Stats->FiringRate > 0.1f ? Stats->FiringRate : 4.f;
    Bot.NextShotTime = Time + 1.0 / FireRate;

    float HitChance = std::clamp(SkillProfiles[(int)Bot.Skill].HitChance + FConfiguration::BotAccuracy * 0.4f - (float)(Distance / 12000.0), 0.05f, 0.85f);
    if (RandRange(0.f, 1.f) > HitChance)
        return;

    float Damage = Stats->DmgPB;
    if (RandRange(0.f, 1.f) < 0.1f && Stats->HasDamageZone_Critical() && Stats->DamageZone_Critical > 1.f)
        Damage *= Stats->DamageZone_Critical;

    ApplyGunDamage(Target, Damage, Controller, Pawn);
}

// Brain

static int32 ChestsSinceStatus = 0, GunsSinceStatus = 0, HealLootSinceStatus = 0, LootGivenUpSinceStatus = 0;
static TArray<AActor*> CachedPickups;
static TArray<AActor*> CachedContainers;
static double NextLootRefreshTime = 0;

static void CountBotLoot(bool bGun, bool bHeal)
{
    GunsSinceStatus += bGun;
    HealLootSinceStatus += bHeal;
}

static void RefreshLootCache(double Time)
{
    if (Time < NextLootRefreshTime)
        return;
    NextLootRefreshTime = Time + 5.0;

    CachedPickups.Free();
    CachedContainers.Free();
    CachedPickups = GetActorsOfClass(AFortPickupAthena::StaticClass());
    CachedContainers = GetActorsOfClass(FindClass("BuildingContainer"));
}

static const UFortItemDefinition* PickRandom(const std::vector<const UFortItemDefinition*>& Items, std::initializer_list<EItemKind> Kinds, const std::vector<EItemKind>& Exclude)
{
    std::vector<const UFortItemDefinition*> Candidates;
    for (auto Item : Items)
    {
        auto Kind = ClassifyItem(Item);
        bool bWanted = Kinds.size() == 0;
        for (auto Wanted : Kinds)
            bWanted |= Kind == Wanted;
        if (bWanted && std::find(Exclude.begin(), Exclude.end(), Kind) == Exclude.end())
            Candidates.push_back(Item);
    }
    return Candidates.empty() ? nullptr : Candidates[RandInt(0, (int)Candidates.size() - 1)];
}

static int32 CountOdm()
{
    int32 Count = 0;
    for (auto& Other : AllBots)
        if (auto Controller = GetWeak<ABotController>(Other.Controller); Controller && Other.State == EBotState::Playing)
            Count += FindOdm(Controller) != nullptr;
    return Count;
}

static void GiveLandingLoadout(FBot& Bot, ABotController* Controller, ABotPawn* Pawn)
{
    auto& Profile = SkillProfiles[(int)Bot.Skill];
    RefreshLootCache(Now());

    std::vector<const UFortItemDefinition*> Guns, Heals;
    for (auto& Actor : CachedPickups)
    {
        auto Pickup = (AFortPickupAthena*)Actor;
        if (!Pickup || Pickup->bActorIsBeingDestroyed)
            continue;
        auto Definition = Pickup->PrimaryPickupItemEntry.ItemDefinition;
        if (IsVaultOnly(Definition))
            continue;
        if (IsGun(Definition))
            Guns.push_back(Definition);
        else if (IsHealItem(Definition))
            Heals.push_back(Definition);
    }

    auto FromPool = [](FLateGameItem (*Pool)()) -> const UFortItemDefinition*
    {
        for (int Try = 0; Try < 10; Try++)
            if (auto Item = Pool().Item; Item && !IsVaultOnly(Item))
                return Item;
        return nullptr;
    };

    if (FConfiguration::bBotsLandArmed && !HasRangedWeapon(Controller))
    {
        static const EItemKind Plan[] = { EItemKind::AR, EItemKind::Shotgun, EItemKind::SMG };
        std::vector<EItemKind> Have;
        int32 Given = 0;
        for (int i = 0; i < Profile.Guns; i++)
        {
            const UFortItemDefinition* Gun = nullptr;
            if (Bot.Skill != EBotSkill::Beginner && i < 3)
                Gun = PickRandom(Guns, { Plan[i] }, Have);
            if (!Gun)
                Gun = PickRandom(Guns, {}, Have);
            if (!Gun && i == 0)
                Gun = FromPool(LateGame::GetAssaultRifle);
            if (!Gun && i == 1)
                Gun = FromPool(LateGame::GetShotgun);
            if (!IsGun(Gun))
                continue;

            Have.push_back(ClassifyItem(Gun));
            auto Stats = AFortInventory::GetStats((const UFortWeaponItemDefinition*)Gun);
            auto Entry = AddBotItem(Controller, Gun, 1, Stats ? Stats->ClipSize : 0);
            if (!Entry)
                continue;

            if (Given++ == 0)
                EquipEntry(Pawn, Entry);

            if (auto Ammo = ((UFortWorldItemDefinition*)Gun)->GetAmmoWorldItemDefinition_BP())
                if (Ammo != Gun)
                    AddBotItem(Controller, Ammo, 500, 0);
        }
    }

    if (FConfiguration::bBotsHeal && FConfiguration::bBotsLandArmed)
    {
        std::vector<const UFortItemDefinition*> Given;
        for (int i = 0; i < Profile.Heals; i++)
        {
            const UFortItemDefinition* Heal = nullptr;
            for (int Try = 0; Try < 4 && !Heal; Try++)
            {
                auto Candidate = Heals.empty() ? FromPool(LateGame::GetHeal) : Heals[RandInt(0, (int)Heals.size() - 1)];
                if (IsHealItem(Candidate) && std::find(Given.begin(), Given.end(), Candidate) == Given.end())
                    Heal = Candidate;
            }
            if (!Heal)
                continue;
            Given.push_back(Heal);

            auto Name = LowerName(Heal);
            int32 Count = NameHas(Name, { "shieldsmall", "bandage", "chillbronco", "flopper" }) ? RandInt(2, 4) : RandInt(1, 2);
            AddBotItem(Controller, Heal, Count, 0);
        }
    }

    if (FConfiguration::bBotsUseOdm && Bot.Skill != EBotSkill::Beginner && RandInt(0, 99) < FConfiguration::BotOdmChance && !FindOdm(Controller) && CountOdm() < FConfiguration::BotOdmMax)
    {
        static auto Gear = FindObject<UFortItemDefinition>(L"/DryBox/Items/NyxGlass/AGID_NyxGlass.AGID_NyxGlass");
        static bool bLogged = false;
        if (!bLogged)
        {
            bLogged = true;
            BotLog("[Bots] ODM gear for bots: %s\n", Gear ? "found, some bots land with it" : "NOT FOUND on this build");
        }
        if (Gear)
            AddBotItem(Controller, Gear, 1, 0);
    }
}
static void SetGoal(FBot& Bot, FVector Goal, double Time)
{
    Bot.MoveGoal = Goal;
    Bot.bHasMoveGoal = true;
    Bot.MoveGoalTime = Time;
    Bot.StuckCount = 0;
}

static void SetGoalOnce(FBot& Bot, FVector Goal, double Time)
{
    if (!Bot.bHasMoveGoal || Dist2D(Bot.MoveGoal, Goal) > 600.0)
        SetGoal(Bot, Goal, Time);
    Bot.MoveGoal = Goal;
}

static bool IsVaultContainer(ABuildingContainer* Container)
{
    if (!FConfiguration::bBotsNoVaultLoot)
        return false;
    static std::unordered_map<int32, bool> Groups;
    static std::unordered_map<const void*, bool> Classes;
    auto Group = Container->SearchLootTierGroup;
    if (auto Found = Groups.find(Group.ComparisonIndex); Found == Groups.end())
    {
        std::string Name = Group.ToString().c_str();
        std::transform(Name.begin(), Name.end(), Name.begin(), [](unsigned char c) { return (char)tolower(c); });
        Groups[Group.ComparisonIndex] = NameHas(Name, { "vault", "boss" });
    }
    if (Classes.find(Container->Class) == Classes.end())
        Classes[Container->Class] = NameHas(LowerName(Container->Class), { "vault", "boss" });
    return Groups[Group.ComparisonIndex] || Classes[Container->Class];
}

static void SkipLoot(FBot& Bot, const void* Loot, double Time)
{
    if (!Loot)
        return;
    LootGivenUpSinceStatus++;
    if (Bot.SkippedLoot.size() >= 12)
        Bot.SkippedLoot.erase(Bot.SkippedLoot.begin());
    Bot.SkippedLoot.push_back({ Loot, Time + 60.0 });
}

static AActor* FindLoot(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, double Range, double Time)
{
    auto IsSkipped = [&](const void* Loot)
    {
        for (auto& Skipped : Bot.SkippedLoot)
            if (Skipped.first == Loot && Time < Skipped.second)
                return true;
        return false;
    };
    auto Location = Pawn->K2_GetActorLocation();
    AActor* Best = nullptr;
    double BestDistance = Range;

    bool bWantGuns = CountGuns(Controller) < 3;
    bool bWantHeals = FConfiguration::bBotsHeal && CountHeals(Controller) < 2;
    bool bWantOdm = FConfiguration::bBotsUseOdm && FConfiguration::bBotsPickUpOdm && !FindOdm(Controller) && CountOdm() < FConfiguration::BotOdmMax;

    for (auto& Actor : CachedPickups)
    {
        auto Pickup = (AFortPickupAthena*)Actor;
        if (!Pickup || Pickup->bActorIsBeingDestroyed || Pickup->bPickedUp)
            continue;
        auto Definition = Pickup->PrimaryPickupItemEntry.ItemDefinition;
        bool bOdm = bWantOdm && ClassifyItem(Definition) == EItemKind::Odm;
        if (!bOdm && ((!(bWantGuns && IsGun(Definition)) && !(bWantHeals && IsHealItem(Definition))) || IsVaultOnly(Definition)))
            continue;
        if (IsSkipped(Pickup))
            continue;
        auto Distance = (Pickup->K2_GetActorLocation() - Location).Magnitude();
        if (Distance < BestDistance)
        {
            BestDistance = Distance;
            Best = Pickup;
        }
    }

    for (auto& Actor : CachedContainers)
    {
        auto Container = (ABuildingContainer*)Actor;
        if (!Container || Container->bActorIsBeingDestroyed || Container->bAlreadySearched || IsVaultContainer(Container) || IsSkipped(Container))
            continue;
        auto Distance = (Container->K2_GetActorLocation() - Location).Magnitude();
        if (Distance < BestDistance * 0.8)
        {
            BestDistance = Distance;
            Best = Container;
        }
    }

    return Best;
}

static AActor* FindNearestHuman(AFortGameMode* GameMode, const FVector& Location, double& OutDistance)
{
    AActor* Best = nullptr;
    OutDistance = 1e12;
    for (auto& Player : GameMode->AlivePlayers)
    {
        auto PlayerController = (AFortPlayerControllerAthena*)Player;
        auto Pawn = PlayerController ? (AActor*)PlayerController->MyFortPawn : nullptr;
        if (!Pawn)
            continue;
        auto Distance = (Pawn->K2_GetActorLocation() - Location).Magnitude();
        if (Distance < OutDistance)
        {
            OutDistance = Distance;
            Best = Pawn;
        }
    }
    return Best;
}

static int32 CountHunters(AActor* HumanPawn)
{
    int32 Count = 0;
    for (auto& Other : AllBots)
        if (Other.State == EBotState::Playing && GetWeak(Other.HuntTarget) == HumanPawn)
            Count++;
    return Count;
}

static bool IsHoldingGun(ABotPawn* Pawn)
{
    auto Weapon = (AFortWeapon*)Pawn->CurrentWeapon;
    return Weapon && Weapon->WeaponData && IsGun(Weapon->WeaponData);
}

static void EquipGunIfHoldingPickaxe(ABotController* Controller, ABotPawn* Pawn)
{
    if (IsHoldingGun(Pawn) || !Controller->Inventory)
        return;

    if (auto Entry = PickWeapon(Controller, 2000.0))
        EquipEntry(Pawn, Entry);
}

static void TryGrabLoot(FBot& Bot, ABotPawn* Pawn)
{
    auto Target = GetWeak(Bot.LootTarget);
    auto Offset = Target ? Target->K2_GetActorLocation() - Pawn->K2_GetActorLocation() : FVector();
    if (!Target || sqrt(Offset.X * Offset.X + Offset.Y * Offset.Y) > 300.0 || fabs(Offset.Z) > 420.0)
        return;

    if (Target->IsA<AFortPickupAthena>())
    {
        if (!((AFortPickupAthena*)Target)->bPickedUp)
            Pawn->ServerHandlePickup((AFortPickupAthena*)Target, 0.4f, FVector(), true);
    }
    else if (!((ABuildingContainer*)Target)->bAlreadySearched)
    {
        UFortLootPackage::SpawnLootHook((ABuildingContainer*)Target);
        ChestsSinceStatus++;
    }

    Bot.LootTarget = FWeakObjectPtr();
    Bot.bHasMoveGoal = false;
    NextLootRefreshTime = 0;
    Bot.NextDirectorTime = (std::min)(Bot.NextDirectorTime, Now() + RandRange(0.5f, 0.9f));
}

static void TickDirector(AFortGameMode* GameMode, FBot& Bot, ABotController* Controller, ABotPawn* Pawn, uint8 GamePhase, double Time)
{
    if (Time < Bot.NextDirectorTime)
        return;
    Bot.NextDirectorTime = Time + 2.0 + RandRange(0.f, 1.f);

    auto Location = Pawn->K2_GetActorLocation();
    bool bIdle = Dist2D(Location, Bot.LastDirectorLocation) < 250.0;
    Bot.IdleChecks = bIdle ? Bot.IdleChecks + 1 : 0;
    Bot.LastDirectorLocation = Location;

    EquipGunIfHoldingPickaxe(Controller, Pawn);

    Bot.bRotating = false;
    if ((EAthenaGamePhase)GamePhase >= EAthenaGamePhase::SafeZones)
    {
        auto SafeZone = GetSafeZoneIndicator();
        if (SafeZone && SafeZone->NextRadius > 0.f)
        {
            auto Center = SafeZone->NextCenter;
            double Radius = SafeZone->NextRadius;
            double Inner = Radius < 15000.0 ? 0.35 : 0.6;
            double Distance = Dist2D(Location, Center);
            bool bInStorm = !IsInSafeZone(Location);

            if (bInStorm || Distance > Radius * (Inner + 0.15))
            {
                Bot.bRotating = true;
                if (Time >= Bot.DetourUntil && (!Bot.bHasMoveGoal || Dist2D(Bot.MoveGoal, Center) > Radius * Inner))
                {
                    float Spread = (float)Inner * 0.7f;
                    auto Goal = Center + FVector(RandRange(-Spread, Spread) * Radius, RandRange(-Spread, Spread) * Radius, 0);
                    Goal.Z = Location.Z;
                    SetGoal(Bot, Goal, Time);
                }
                return;
            }
        }
    }

    bool bArmed = HasRangedWeapon(Controller);
    bool bGearing = bArmed && Time - Bot.LandTime < 75.0 && (CountGuns(Controller) < 2 || (FConfiguration::bBotsHeal && CountHeals(Controller) < 1));
    double HumanDistance = 0;
    auto Human = (EAthenaGamePhase)GamePhase >= EAthenaGamePhase::SafeZones ? FindNearestHuman(GameMode, Location, HumanDistance) : nullptr;
    if (Human && bArmed && (!bGearing || HumanDistance < 3000.0) && HumanDistance < FConfiguration::BotHuntRange * (0.5 + Bot.Traits.Aggression))
    {
        bool bAlreadyHunting = GetWeak(Bot.HuntTarget) == Human;
        if (bAlreadyHunting || HumanDistance < 6000.0 || CountHunters(Human) < FConfiguration::BotMaxHuntersPerPlayer * (0.6f + PlayerLevel(((ABotPawn*)Human)->Controller)))
        {
            Bot.HuntTarget = FWeakObjectPtr(Human);
            SetGoal(Bot, Human->K2_GetActorLocation() + FVector(RandRange(-600.f, 600.f), RandRange(-600.f, 600.f), 0), Time);
            return;
        }
    }
    Bot.HuntTarget = FWeakObjectPtr();

    {
        RefreshLootCache(Time);
        auto Target = GetWeak(Bot.LootTarget);
        if (!Target || Time - Bot.LootTargetTime > 25.0 || Bot.IdleChecks >= 4)
        {
            SkipLoot(Bot, Target, Time);
            Target = FindLoot(Bot, Controller, Pawn, !bArmed ? 8000.0 : bGearing ? 6000.0 : 2500.0, Time);
            if (!Target && !bArmed)
                Target = FindLoot(Bot, Controller, Pawn, 25000.0, Time);
            Bot.LootTarget = FWeakObjectPtr(Target);
            Bot.LootTargetTime = Time;
            Bot.IdleChecks = 0;
        }
        if (Target)
        {
            SetGoal(Bot, Target->K2_GetActorLocation(), Time);
            return;
        }
    }

    double Pull = FConfiguration::BotPlayerAttraction;
    if (Human && HumanDistance > 1500.0 &&
        ((!Bot.bHasMoveGoal && RandRange(0.f, 1.f) < Pull) || (HumanDistance > 25000.0 && RandRange(0.f, 1.f) < Pull * 0.25f)))
    {
        SetGoal(Bot, Human->K2_GetActorLocation() + FVector(RandRange(-2500.f, 2500.f), RandRange(-2500.f, 2500.f), 0), Time);
        return;
    }

    if (!Bot.bHasMoveGoal || Time - Bot.MoveGoalTime > 20.0)
    {
        float Angle = RandRange(0.f, 6.2831853f);
        float Distance = RandRange(1500.f, 4000.f);
        SetGoal(Bot, Location + FVector(cos(Angle) * Distance, sin(Angle) * Distance, 0), Time);
    }
}

// Building

extern uint64_t CantBuild_;
static int32 BuildsSinceStatus = 0;

static constexpr double BuildTileSize = 512.0;
static constexpr double BuildFloorHeight = 384.0;

static FVector Rotate2D(const FVector& Vector, double Degrees)
{
    double Radians = Degrees * 0.017453292519943295;
    return FVector(Vector.X * cos(Radians) - Vector.Y * sin(Radians), Vector.X * sin(Radians) + Vector.Y * cos(Radians), 0);
}

static const UClass* FindBuildClass(const char* Material, const char* Piece)
{
    auto Wanted = std::string("PBWA_") + Material + "1_" + Piece + "_C";
    for (auto& [Handle, Class] : AFortGameStateAthena::BuildingClassMap)
        if (Class.Get() && Class.Get()->Name.ToString() == Wanted.c_str())
            return Class.Get();
    return FindClass(Wanted.c_str());
}

struct FBuildProfile
{
    float MatsCap, MatsPerSecond;
    int32 AggroWallChance;
    int32 WallWhenShotChance;
    int32 RampChance;
    int32 BoxToHealChance;
    int32 BoxFightChance;
    int32 EditChance;
    float EditOpenTime;
    float RepairDelay;
};

static const FBuildProfile BuildProfiles[(int)EBotSkill::Num] = {
    { 200.f, 5.f, 0, 30, 15, 20, 10, 0, 0.6f, 2.0f },
    { 600.f, 12.f, 60, 70, 50, 90, 50, 15, 0.4f, 0.8f },
    { 1000.f, 20.f, 100, 95, 75, 100, 85, 45, 0.2f, 0.3f },
};

enum class EEditPhase : uint8
{
    None,
    Open,
    Shoot,
    Close
};

static int32 BoxesSinceStatus = 0, EditsSinceStatus = 0, EditShotsSinceStatus = 0, RepairsSinceStatus = 0;
static std::deque<FWeakObjectPtr> BotBuilds;

static void TickMats(FBot& Bot, double Time)
{
    auto& Profile = BuildProfiles[(int)Bot.Skill];
    if (Bot.Mats < 0.f)
        Bot.Mats = Profile.MatsCap * 0.6f;
    else if (Time > Bot.LastMatsTime)
        Bot.Mats = (std::min)(Profile.MatsCap, Bot.Mats + (float)((Time - Bot.LastMatsTime) * Profile.MatsPerSecond * (0.6f + 0.6f * Bot.Traits.Building)));
    Bot.LastMatsTime = Time;
}

static void TrackBotBuild(ABuildingSMActor* Building)
{
    BotBuilds.push_back(FWeakObjectPtr(Building));
    while ((int32)BotBuilds.size() > (std::max)(100, FConfiguration::BotMaxBuilds))
    {
        auto Old = GetWeak<ABuildingSMActor>(BotBuilds.front());
        BotBuilds.pop_front();
        if (Old && !Old->bActorIsBeingDestroyed && !Old->bDestroyed)
            Old->SilentDie(true);
    }
}

// Build grid

enum EGridKind : int32
{
    GridWall,
    GridFloor,
    GridCone,
    GridStair
};

static std::unordered_map<uint64, FWeakObjectPtr> PieceGrid;

static int32 GridKindOf(const UClass* Class)
{
    static std::unordered_map<const UClass*, int32> Cache;
    auto Found = Cache.find(Class);
    if (Found != Cache.end())
        return Found->second;
    std::string Name = Class->Name.ToString().c_str();
    int32 Kind = Name.find("Stair") != std::string::npos                                                  ? GridStair
                 : Name.find("Roof") != std::string::npos                                                 ? GridCone
                 : Name.find("Floor") != std::string::npos || Name.find("Balcony") != std::string::npos ? GridFloor
                                                                                                          : GridWall;
    return Cache[Class] = Kind;
}

static uint64 GridKey(FVector Location, double Yaw, int32 Kind)
{
    if (Kind != GridWall)
    {
        auto Pivot = Rotate2D(FVector(0, -BuildTileSize * 0.5, 0), Yaw);
        Location.X -= Pivot.X;
        Location.Y -= Pivot.Y;
    }
    auto X = (uint64)((int64)round(Location.X / 256.0) + 0x80000) & 0xFFFFF;
    auto Y = (uint64)((int64)round(Location.Y / 256.0) + 0x80000) & 0xFFFFF;
    auto Z = (uint64)((int64)round(Location.Z / BuildFloorHeight) + 0x8000) & 0xFFFF;
    return X << 40 | Y << 20 | Z << 4 | (uint64)Kind;
}

static void RegisterPiece(ABuildingSMActor* Building)
{
    if (PieceGrid.size() > 6000)
        for (auto It = PieceGrid.begin(); It != PieceGrid.end();)
            It = It->second.Get() ? std::next(It) : PieceGrid.erase(It);
    PieceGrid[GridKey(Building->K2_GetActorLocation(), Building->K2_GetActorRotation().Yaw, GridKindOf(Building->Class))] = FWeakObjectPtr(Building);
}

static ABuildingSMActor* PieceAt(const FVector& Location, double Yaw, int32 Kind)
{
    auto Found = PieceGrid.find(GridKey(Location, Yaw, Kind));
    auto Piece = Found == PieceGrid.end() ? nullptr : GetWeak<ABuildingSMActor>(Found->second);
    return Piece && !Piece->bDestroyed ? Piece : nullptr;
}

static ABuildingSMActor* RawSpawnBuild(const UClass* Class, const FVector& Location, const FRotator& Rotation, ABotController* Owner, bool bAnimate, ABuildingSMActor* Replaces)
{
    auto Building = UWorld::SpawnActorUnfinished<ABuildingSMActor>(Class, Location, Rotation, Owner);
    if (!Building)
        return nullptr;
    Building->InitializeKismetSpawnedBuildingActor(Building, (AFortPlayerControllerAthena*)nullptr, bAnimate, Replaces, false);
    UWorld::FinishSpawnActor(Building, Location, Rotation);
    return Building;
}

struct FRisingPiece
{
    FWeakObjectPtr Piece;
    float Cap;
    bool bByHand;
    double Start, Last;
};
static std::vector<FRisingPiece> RisingPieces;

static void TickRisingPieces(double Time)
{
    static double Next = 0;
    if (Time < Next)
        return;
    Next = Time + 0.1;
    for (size_t i = 0; i < RisingPieces.size();)
    {
        auto& Rising = RisingPieces[i];
        auto Piece = GetWeak<ABuildingSMActor>(Rising.Piece);
        float Health = Piece && !Piece->bDestroyed ? Piece->GetHealth() : 0.f;
        bool bDone = Health <= 0.f || Time - Rising.Start > 12.0;
        if (!bDone && Time - Rising.Start > 0.15)
        {
            static int32 Logged = 0;
            if (Logged < 4 && Rising.Last == Rising.Start)
            {
                Logged++;
                BotLog("[Build] edited piece: %.0f health just after the edit, %.0f at most\n", Health, Rising.Cap);
            }
            if (Rising.Last == Rising.Start && Health >= Rising.Cap * 0.9f)
            {
                Rising.bByHand = true;
                Health = Rising.Cap * 0.35f;
                Piece->SetHealth(Health);
            }
            else if (Rising.bByHand)
            {
                Health = (std::min)(Rising.Cap, Health + Rising.Cap * 0.2f * (float)(std::min)(Time - Rising.Last, 0.5));
                Piece->SetHealth(Health);
            }
            if (Health >= Rising.Cap)
            {
                if (Health > Rising.Cap + 1.f)
                    Piece->SetHealth(Rising.Cap);
                bDone = true;
            }
            Piece->ForceNetUpdate();
            Rising.Last = Time;
        }
        if (bDone)
        {
            RisingPieces[i] = RisingPieces.back();
            RisingPieces.pop_back();
        }
        else
            i++;
    }
}

static ABuildingSMActor* SpawnBotBuild(FBot& Bot, ABotController* Controller, const UClass* Class, FVector Location, FRotator Rotation, ABuildingSMActor* Replaces = nullptr)
{
    if (!Class || !CantBuild_ || Bot.Mats < 10.f)
        return nullptr;

    struct _Pad_0x18
    {
        uint8_t Padding[0x18];
    };

    if (!Replaces)
    {
        TArray<ABuildingSMActor*> RemoveBuildings;
        char _Unk_OutVar1;
        __int64 bCantBuild;
        if (VersionInfo.FortniteVersion >= 27)
        {
            TSubclassOf<AActor> BuildingClass(Class);
            bCantBuild = ((__int64 (*)(UWorld*, TSubclassOf<AActor>&, _Pad_0x18, _Pad_0x18, bool, TArray<ABuildingSMActor*>*, char*))CantBuild_)(
                UWorld::GetWorld(), BuildingClass, *(_Pad_0x18*)&Location, *(_Pad_0x18*)&Rotation, false, &RemoveBuildings, &_Unk_OutVar1);
        }
        else
            bCantBuild = ((__int64 (*)(UWorld*, const UClass*, _Pad_0x18, _Pad_0x18, bool, TArray<ABuildingSMActor*>*, char*))CantBuild_)(
                UWorld::GetWorld(), Class, *(_Pad_0x18*)&Location, *(_Pad_0x18*)&Rotation, false, &RemoveBuildings, &_Unk_OutVar1);
        RemoveBuildings.Free();
        if (bCantBuild)
            return nullptr;
    }

    float Left = 1.f;
    if (Replaces)
    {
        float Max = Replaces->GetMaxHealth(), Health = Replaces->GetHealth();
        for (auto& Rising : RisingPieces)
            if (Rising.Piece.Get() == Replaces)
                Health = (std::max)(Health, Rising.Cap);
        Left = Max > 1.f ? std::clamp(Health / Max, 0.05f, 1.f) : 1.f;
    }
    auto Building = RawSpawnBuild(Class, Location, Rotation, Controller, !Replaces || FConfiguration::bBotEditsRebuild, Replaces);
    if (!Building)
        return nullptr;
    if (Replaces && FConfiguration::bBotEditsRebuild)
    {
        auto Time = Now();
        RisingPieces.push_back({ FWeakObjectPtr(Building), Building->GetMaxHealth() * Left, false, Time, Time });
    }

    static int32 LoggedBotBuilds = 0;
    if (LoggedBotBuilds < 12)
    {
        LoggedBotBuilds++;
        BotLog("[Build] bot placed %s at (%.0f, %.0f, %.0f) yaw %.0f\n", Class->Name.ToString().c_str(), (double)Location.X, (double)Location.Y, (double)Location.Z, (double)Rotation.Yaw);
    }

    Building->bPlayerPlaced = true;
    auto PlayerState = GetWeak<AFortPlayerStateAthena>(Bot.PlayerState);
    if (PlayerState && PlayerState->HasTeamIndex())
    {
        Building->Team = PlayerState->TeamIndex;
        if (Building->HasTeamIndex())
            Building->TeamIndex = Building->Team;
    }

    if (Replaces)
    {
        if (Replaces->HasCurrentBuildingLevel() && Building->HasCurrentBuildingLevel())
            Building->CurrentBuildingLevel = Replaces->CurrentBuildingLevel;
        Replaces->SilentDie(false);
    }
    else
        Bot.Mats -= 10.f;

    TrackBotBuild(Building);
    RegisterPiece(Building);
    BuildsSinceStatus++;
    MakeNoise(Location, Replaces ? ENoise::Edit : ENoise::Build, GetWeak(Bot.Pawn));
    return Building;
}

static FVector SideDirection(int32 Side)
{
    static const FVector Directions[4] = { FVector(1, 0, 0), FVector(0, 1, 0), FVector(-1, 0, 0), FVector(0, -1, 0) };
    return Directions[Side & 3];
}

static int32 SideToward(const FVector& From, const FVector& To)
{
    auto Delta = To - From;
    if (fabs(Delta.X) > fabs(Delta.Y))
        return Delta.X > 0 ? 0 : 2;
    return Delta.Y > 0 ? 1 : 3;
}

// Piece placement

static FVector TileAt(ABotController* Controller, const FVector& Location)
{
    return FVector(round(Location.X / BuildTileSize) * BuildTileSize, round(Location.Y / BuildTileSize) * BuildTileSize, round((Location.Z - 90.0) / BuildFloorHeight) * BuildFloorHeight);
}

enum class EPiece : uint8
{
    Wall,
    Floor,
    Ramp
};

static ABuildingSMActor* BuildPiece(FBot& Bot, ABotController* Controller, const UClass* Class, const FVector& Tile, int32 Side, EPiece Kind)
{
    if (!Class || Bot.Mats < 10.f)
        return nullptr;

    auto Edge = Tile + SideDirection(Side) * (BuildTileSize * 0.5);
    switch (Kind)
    {
    case EPiece::Wall:
    case EPiece::Ramp: return SpawnBotBuild(Bot, Controller, Class, FVector(Edge.X, Edge.Y, Tile.Z), MakeRotator(0, Side * 90.0 + 90.0));
    default: return SpawnBotBuild(Bot, Controller, Class, FVector(Tile.X, Tile.Y - BuildTileSize * 0.5, Tile.Z + BuildFloorHeight), MakeRotator(0, 0));
    }
}
static const char* RandomMaterial()
{
    static const char* Materials[] = { "W", "S", "M" };
    return Materials[RandInt(0, 2)];
}

static const UClass* FindEditClass(const char* Material, const char* Piece)
{
    if (Material[0] == 'S' && !strcmp(Piece, "WindowC"))
        Piece = "WindowsC";
    else if (Material[0] == 'S' && !strcmp(Piece, "WindowSide"))
        Piece = "WindowsSide";
    else if (Material[0] == 'M' && !strcmp(Piece, "HalfWallS"))
        Piece = "HalfWall";

    static std::unordered_map<std::string, const UClass*> Cache;
    auto Key = std::string(Material) + Piece;
    auto Found = Cache.find(Key);
    if (Found != Cache.end())
        return Found->second;

    auto Class = FindBuildClass(Material, Piece);
    if (!Class)
    {
        const char* Folder = Material[0] == 'S' ? "Stone" : Material[0] == 'M' ? "Metal" : "Wood";
        auto Name = std::string("PBWA_") + Material + "1_" + Piece;
        auto Path = std::string("/Game/Building/ActorBlueprints/Player/") + Folder + "/L1/" + Name + "." + Name + "_C";
        std::wstring WidePath(Path.begin(), Path.end());
        static auto ClassClass = FindClass("Class");
        Class = (const UClass*)FindObject(WidePath.c_str(), ClassClass);
    }
    BotLog("[Bots] Build piece %s%s: %s\n", Material, Piece, Class ? "found" : "missing (bots skip it, or break the wall instead of editing it)");
    Cache[Key] = Class;
    return Class;
}

static bool PlaceWallToward(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, AActor* Target)
{
    auto Wall = FindBuildClass(RandomMaterial(), "Solid");
    if (!Wall)
        return false;

    auto Location = Pawn->K2_GetActorLocation();
    auto Tile = TileAt(Controller, Location);
    return BuildPiece(Bot, Controller, Wall, Tile, SideToward(Tile, Target->K2_GetActorLocation()), EPiece::Wall) != nullptr;
}

static void TickBuilding(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, AActor* Target, double Distance, double Time)
{
    if (!FConfiguration::bBotsBuild)
        return;
    TickMats(Bot, Time);
    auto& Profile = BuildProfiles[(int)Bot.Skill];

    auto Movement = (UBotMovement*)Pawn->CharacterMovement;
    bool bOnGround = Movement && Movement->IsMovingOnGround();

    if (Bot.bAggroWallPending && Time >= Bot.AggroTime + FConfiguration::BotAggroWallDelay)
    {
        if (bOnGround)
        {
            Bot.bAggroWallPending = false;
            if (Chance(Profile.AggroWallChance / 100.f * (0.4f + Bot.Traits.Building * 0.8f)) && PlaceWallToward(Bot, Controller, Pawn, Target))
                Bot.NextBuildTime = (std::max)(Bot.NextBuildTime, Time + 1.5);
        }
        else if (Time > Bot.AggroTime + FConfiguration::BotAggroWallDelay + 2.0)
            Bot.bAggroWallPending = false;
    }

    float Health = Pawn->GetHealth() + Pawn->GetShield();
    bool bTookDamage = Bot.LastBuildHealth > 0.f && Health < Bot.LastBuildHealth - 1.f;
    Bot.LastBuildHealth = Health;

    if (Time < Bot.NextBuildTime || Distance > 5000.0 || !bOnGround || Bot.Mats < 20.f)
        return;

    auto Material = RandomMaterial();
    auto Wall = FindBuildClass(Material, "Solid");
    auto Ramp = FindBuildClass(Material, "StairW");
    if (!Wall)
        return;

    auto Location = Pawn->K2_GetActorLocation();
    auto Tile = TileAt(Controller, Location);
    int32 Side = SideToward(Tile, Target->K2_GetActorLocation());
    auto Facing = SideDirection(Side);

    if (bTookDamage && Chance(Profile.WallWhenShotChance / 100.f * (0.5f + Bot.Traits.Building * 0.6f)))
    {
        BuildPiece(Bot, Controller, Wall, Tile, Side, EPiece::Wall);
        Bot.NextBuildTime = Time + 1.5;
    }
    else if (!FConfiguration::bBotsBuildFights && Ramp && Distance > 1200.0 && Distance < 3500.0 && Bot.Skill != EBotSkill::Beginner && RandRange(0.f, 1.f) < 0.03f && Chance(Profile.RampChance / 100.f * (0.3f + Bot.Traits.Building * 0.5f + Bot.Traits.Aggression * 0.4f)))
    {
        auto NextTile = Tile + Facing * BuildTileSize;
        BuildPiece(Bot, Controller, Ramp, NextTile, Side, EPiece::Ramp);
        BuildPiece(Bot, Controller, Wall, NextTile, Side, EPiece::Wall);
        Bot.NextBuildTime = Time + 3.0;
    }
    else
        return;

    Bot.NextBuildTime += RandRange(0.f, 1.f);
}

// Boxes

static int32 LostSinceStatus = 0, RetakesSinceStatus = 0, PrefiresSinceStatus = 0, MissedEditsSinceStatus = 0, CalmExitsSinceStatus = 0, PlanChangesSinceStatus = 0;

static const char* SlotPiece(int32 Slot)
{
    return Slot < SlotFloor ? "Solid" : Slot == SlotCone ? "RoofC" : "Floor";
}

static void FloorTransform(const FVector& Tile, double Z, int32 Rotation, FVector& OutLocation, FRotator& OutRotation)
{
    auto Offset = Rotate2D(FVector(0, -BuildTileSize * 0.5, 0), Rotation * 90.0);
    OutLocation = FVector(Tile.X + Offset.X, Tile.Y + Offset.Y, Z);
    OutRotation = MakeRotator(0, Rotation * 90.0);
}

static void SlotTransform(const FVector& Tile, int32 Slot, FVector& OutLocation, FRotator& OutRotation)
{
    if (Slot < SlotFloor)
    {
        auto Edge = Tile + SideDirection(Slot) * (BuildTileSize * 0.5);
        OutLocation = FVector(Edge.X, Edge.Y, Tile.Z);
        OutRotation = MakeRotator(0, Slot * 90.0 + 90.0);
        return;
    }
    FloorTransform(Tile, Slot == SlotFloor ? Tile.Z : Tile.Z + BuildFloorHeight, 0, OutLocation, OutRotation);
}

static ABuildingSMActor* SlotPieceAt(const FVector& Tile, int32 Slot)
{
    FVector Location;
    FRotator Rotation;
    SlotTransform(Tile, Slot, Location, Rotation);
    return PieceAt(Location, Rotation.Yaw, Slot < SlotFloor ? GridWall : Slot == SlotCone ? GridCone : GridFloor);
}

static ABuildingSMActor* StairAt(const FVector& Tile)
{
    return PieceAt(Tile - FVector(0, BuildTileSize * 0.5, 0), 0, GridStair);
}

static FVector SlotCenter(const FVector& Tile, int32 Slot)
{
    if (Slot < SlotFloor)
        return Tile + SideDirection(Slot) * (BuildTileSize * 0.5) + FVector(0, 0, BuildFloorHeight * 0.5);
    return FVector(Tile.X, Tile.Y, Slot == SlotFloor ? Tile.Z : Tile.Z + BuildFloorHeight + (Slot == SlotCone ? 120.0 : 0.0));
}

static bool PieceStands(const FWeakObjectPtr& Ptr)
{
    auto Piece = GetWeak<ABuildingSMActor>(Ptr);
    return Piece && !Piece->bDestroyed;
}

static ABuildingSMActor* BuildSlot(FBot& Bot, ABotController* Controller, int32 Slot)
{
    FVector Location;
    FRotator Rotation;
    SlotTransform(Bot.BoxTile, Slot, Location, Rotation);
    auto Class = FindEditClass(Bot.BoxMaterial, SlotPiece(Slot));

    auto Standing = SlotPieceAt(Bot.BoxTile, Slot);
    auto PlayerState = GetWeak<AFortPlayerStateAthena>(Bot.PlayerState);
    bool bOwn = Standing && PlayerState && Standing->Team == PlayerState->TeamIndex;
    if (Standing && !bOwn)
    {
        if (!(Bot.BoxOwned & (1 << Slot)))
            Bot.BoxTaken[Slot] = FWeakObjectPtr(Standing);
        return nullptr;
    }
    bool bSolid = false;
    if (bOwn)
    {
        std::string Name = Standing->Class->Name.ToString().c_str();
        bSolid = Name.find(std::string("1_") + SlotPiece(Slot) + "_C") != std::string::npos;
    }
    auto Built = bSolid ? Standing : SpawnBotBuild(Bot, Controller, Class, Location, Rotation, Standing);
    Bot.BoxPieces[Slot] = FWeakObjectPtr(Built);
    if (Built)
        Bot.BoxOwned |= 1 << Slot;
    return Built;
}

static double RepairReaction(const FBot& Bot)
{
    static const float SkillFactor[(int)EBotSkill::Num] = { 0.55f, 0.8f, 1.f };
    float DefendChance = FConfiguration::BotWallDefendChance / 100.f * SkillFactor[(int)Bot.Skill] * (0.8f + 0.2f * Bot.Traits.Mechanics);
    if (Chance(DefendChance))
        return RandRange(FConfiguration::BotFastRepairMin, FConfiguration::BotFastRepairMax);
    return RandRange(FConfiguration::BotSlowRepairMin, FConfiguration::BotSlowRepairMax) * (Bot.Skill == EBotSkill::Beginner ? 1.5f : 1.f);
}

static double PrefireReaction(const FBot& Bot)
{
    static const float Min[(int)EBotSkill::Num] = { 0.3f, 0.14f, 0.05f };
    static const float Max[(int)EBotSkill::Num] = { 0.7f, 0.35f, 0.18f };
    double Reaction = RandRange(Min[(int)Bot.Skill], Max[(int)Bot.Skill]);
    if (Mistake(Bot, 0.4f))
        Reaction += RandRange(0.2f, 0.5f);
    return Reaction;
}

static bool BuildBox(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, AActor* Threat, double Time)
{
    if (Bot.Mats < 60.f)
        return false;

    if (Time - Bot.LastFightTime > 20.0 || (Chance(0.3f) && !SlotPieceAt(TileAt(Controller, Pawn->K2_GetActorLocation()), SlotFloor)))
        Bot.BoxMaterial = RandomMaterial();
    auto Wall = FindEditClass(Bot.BoxMaterial, "Solid");
    if (!Wall)
        return false;

    auto Location = Pawn->K2_GetActorLocation();
    Bot.BoxTile = TileAt(Controller, Location);
    Bot.BoxWallClass = Wall;
    Bot.BoxOwned = 0;
    Bot.BoxWorldCover = 0;
    for (int32 Slot = 0; Slot < SlotNum; Slot++)
    {
        Bot.BoxPieces[Slot] = FWeakObjectPtr();
        Bot.BoxTaken[Slot] = FWeakObjectPtr();
        Bot.RepairAt[Slot] = 0;
    }

    int32 Covered = 0;
    for (int32 Side = 0; Side < 4; Side++)
    {
        if (BuildSlot(Bot, Controller, Side))
            Covered++;
        else if (TraceWorld(Pawn, Location, Location + SideDirection(Side) * 400.0))
        {
            Covered++;
            Bot.BoxWorldCover |= 1 << Side;
        }
    }
    if (Covered < 3)
        return false;

    if (!Mistake(Bot, 0.35f))
        BuildSlot(Bot, Controller, SlotFloor);
    BuildSlot(Bot, Controller, SlotRoof);
    if (Chance(0.5f + 0.5f * Bot.Traits.Mechanics) && !Mistake(Bot, 0.3f))
        BuildSlot(Bot, Controller, SlotCone);

    if (Time - Bot.LastFightTime > 20.0)
        Bot.BoxesThisFight = 0;
    Bot.BoxesThisFight++;
    Bot.LastFightTime = Time;

    Bot.bBoxed = true;
    Bot.BoxThreat = FWeakObjectPtr(Threat);
    Bot.BoxThreatSeen = Threat ? Time : -100;
    Bot.BoxStartTime = Time;
    Bot.LastBoxTime = Time;
    Bot.BoxLosses = 0;
    Bot.bRoofLost = false;
    Bot.RoofStairAt = 0;
    Bot.RoofSide = -1;
    Bot.ExitUntil = 0;
    Bot.BoxLossLimit = RandInt((std::max)(1, FConfiguration::BotBoxLossesMin), (std::max)(FConfiguration::BotBoxLossesMin, FConfiguration::BotBoxLossesMax));
    Bot.BoxCalmNeeded = RandRange(FConfiguration::BotBoxCalmMin, FConfiguration::BotBoxCalmMax);
    Bot.RetakeSlot = -1;
    Bot.WatchSlot = -1;
    Bot.PrefireAt = 0;
    Bot.EditPhase = (uint8)EEditPhase::None;
    Bot.EditSide2 = -1;
    Bot.NextEditTime = Time + RandRange(0.4f, 0.9f);
    BoxesSinceStatus++;
    return true;
}

// Edits
enum EEditShape : int32
{
    EditFour,
    EditLow,
    EditHigh
};
static const char* EditShapes[] = { "ArchwayLarge", "Brace", "RoofWall" };
static int32 EditVotes = 0;
static int32 EditsByShape[3]{};

static const char* MaterialOf(ABuildingSMActor* Piece, const char* Otherwise)
{
    std::string Name = Piece->Class->Name.ToString().c_str();
    if (Name.rfind("PBWA_", 0) != 0 || Name.size() < 7 || Name[6] != '1')
        return Otherwise;
    return Name[5] == 'W' ? "W" : Name[5] == 'S' ? "S" : Name[5] == 'M' ? "M" : Otherwise;
}

static ABuildingSMActor* EditOpen(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, ABuildingSMActor* Wall, const FVector& Target, bool bWalkOut)
{
    Bot.bEditOpening = false;
    if (!Wall || Wall->bDestroyed || Wall->bActorIsBeingDestroyed)
        return nullptr;
    auto Base = Wall->K2_GetActorLocation();
    auto Yaw = Wall->K2_GetActorRotation().Yaw;
    auto Along = Rotate2D(FVector(1, 0, 0), Yaw), Across = Rotate2D(FVector(0, 1, 0), Yaw);
    auto Location = Pawn->K2_GetActorLocation();

    auto ToTarget = Target - Base;
    double Lateral = ToTarget.X * Along.X + ToTarget.Y * Along.Y;
    double Wanted = fabs(Lateral) < 60.0 ? (RandInt(0, 1) ? 1.0 : -1.0) : Lateral > 0 ? 1.0 : -1.0;

    auto Buried = [&](double Side) {
        for (double Out : { -75.0, 75.0 })
        {
            auto Spot = Base + Along * (Side * 150.0) + Across * Out;
            FVector Ground;
            if (TraceWorld(Pawn, FVector(Spot.X, Spot.Y, Base.Z + 330.0), FVector(Spot.X, Spot.Y, Base.Z - 20.0), &Ground) && Ground.Z - Base.Z > 75.0)
                return true;
        }
        return false;
    };
    bool bBuried = Buried(Wanted);
    if (bBuried && !Buried(-Wanted))
    {
        bBuried = false;
        Wanted = -Wanted;
    }
    if (bWalkOut && bBuried)
        return nullptr;
    bool bAbove = Target.Z - Location.Z > 150.0 || Location.Z - 90.0 - Base.Z > 110.0;
    bool bBelow = Target.Z - Location.Z < -150.0;
    int32 Shape = bWalkOut ? EditFour : bBuried || bAbove || (!bBelow && Chance(0.3f * Bot.Traits.Mechanics)) ? EditHigh : Chance(0.4f) ? EditFour : EditLow;

    auto Material = MaterialOf(Wall, Bot.BoxMaterial);
    auto Class = FindEditClass(Material, EditShapes[Shape]);
    if (!Class && Shape == EditLow)
        Class = FindEditClass(Material, EditShapes[Shape = EditFour]);
    if (!Class)
        return nullptr;
    double Natural = EditVotes >= 0 ? 1.0 : -1.0;
    if (Shape == EditHigh)
        Natural = -Natural;
    bool bMirrored = EditVotes == 0 ? RandInt(0, 1) == 1 : Natural != Wanted;

    auto Edited = SpawnBotBuild(Bot, Controller, Class, Base, Wall->K2_GetActorRotation(), Wall);
    if (!Edited)
        return nullptr;
    if (bMirrored)
        Edited->SetMirrored(true);
    EditsByShape[Shape]++;

    double Height = Shape == EditHigh ? 192.0 : 64.0;
    auto Blocked = [&](double Side) {
        auto Cell = Base + Along * (Side * 170.0) + FVector(0, 0, Height);
        return TraceWorld(Pawn, Cell - Across * 45.0, Cell + Across * 45.0);
    };
    bool bRight = Blocked(1.0), bLeft = Blocked(-1.0);
    double Open = bRight != bLeft ? (bRight ? -1.0 : 1.0) : EditVotes != 0 ? (bMirrored ? -Natural : Natural) : 0.0;
    if (bRight != bLeft && abs(EditVotes) < 5)
    {
        EditVotes += (int32)(Open * (bMirrored ? -1.0 : 1.0) * (Shape == EditHigh ? -1.0 : 1.0));
        BotLog("[Build] edit %s%s: hole on the %s side\n", EditShapes[Shape], bMirrored ? " mirrored" : "", Open > 0 ? "+X" : "-X");
    }
    if (Open != 0.0)
    {
        Bot.EditOpening = Base + Along * (Open * (Shape == EditFour ? 85.0 : 170.0));
        Bot.bEditOpening = true;
    }
    return Edited;
}

static FVector PeekSpot(const FBot& Bot, const FVector& Tile, const FVector& Target)
{
    auto From = Bot.EditOpening - Target;
    From.Z = 0;
    double Length = From.Magnitude();
    auto Spot = Length > 1.0 ? Bot.EditOpening + From * (170.0 / Length) : Tile;
    return FVector(std::clamp((double)Spot.X, Tile.X - 170.0, Tile.X + 170.0), std::clamp((double)Spot.Y, Tile.Y - 170.0, Tile.Y + 170.0), Tile.Z);
}

static ABuildingSMActor* EditBoxWall(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, int32 Side, const FVector& Target, bool bWalkOut)
{
    auto Edited = EditOpen(Bot, Controller, Pawn, GetWeak<ABuildingSMActor>(Bot.BoxPieces[Side]), Target, bWalkOut);
    if (Edited)
        Bot.BoxPieces[Side] = FWeakObjectPtr(Edited);
    return Edited;
}

static ABuildingSMActor* EditOverhead(FBot& Bot, ABotController* Controller, int32 Slot, bool bHalf)
{
    auto Piece = GetWeak<ABuildingSMActor>(Bot.BoxPieces[Slot]);
    if (!Piece || Piece->bDestroyed)
        return nullptr;
    bool bCone = Slot == SlotCone;
    auto Class = FindEditClass(MaterialOf(Piece, Bot.BoxMaterial), bCone ? (bHalf ? "RoofS" : "RoofO") : (bHalf ? "BalconyS" : "BalconyO"));
    if (!Class)
        return nullptr;
    FVector Location;
    FRotator Rotation;
    FloorTransform(Bot.BoxTile, Bot.BoxTile.Z + BuildFloorHeight, bCone ? 2 : 0, Location, Rotation);
    auto Edited = SpawnBotBuild(Bot, Controller, Class, Location, Rotation, Piece);
    if (Edited)
        Bot.BoxPieces[Slot] = FWeakObjectPtr(Edited);
    return Edited;
}

static void LeaveBox(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, const FVector& Toward)
{
    int32 Side = SideToward(Pawn->K2_GetActorLocation(), Toward);
    if (Bot.RoofSide >= 0 && StairAt(Bot.BoxTile))
        Side = Bot.RoofSide;
    for (int32 Try = 0; Try < 4; Try++, Side = (Side + 1) & 3)
    {
        auto Wall = GetWeak<ABuildingSMActor>(Bot.BoxPieces[Side]);
        if (!(Bot.BoxOwned & (1 << Side)) || !Wall || Wall->bActorIsBeingDestroyed)
            continue;
        if (!EditBoxWall(Bot, Controller, Pawn, Side, Toward, true))
            Wall->SilentDie(false);
        else if (Bot.bEditOpening)
        {
            Bot.ExitPoint = Bot.EditOpening + SideDirection(Side) * 190.0;
            Bot.ExitUntil = Now() + 1.4;
        }
        break;
    }
    Bot.bBoxed = false;
    Bot.RoofSide = -1;
    Bot.RoofStairAt = 0;
    Bot.EditPhase = (uint8)EEditPhase::None;
    Bot.BoxThreat = FWeakObjectPtr();
    Bot.RetakeSlot = Bot.WatchSlot = -1;
    Bot.PrefireAt = 0;
}

static void CloseBoxEdits(FBot& Bot, ABotController* Controller)
{
    for (int32 Slot = 0; Slot < SlotNum; Slot++)
        if ((Bot.BoxOwned & (1 << Slot)) && PieceStands(Bot.BoxPieces[Slot]))
            BuildSlot(Bot, Controller, Slot);
    Bot.EditPhase = (uint8)EEditPhase::None;
    Bot.EditSide2 = -1;
}

static bool TickHeal(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, AActor* Threat, double ThreatDistance, double Time);
static void EndHeal(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, bool bCompleted, double Time);
static void StopFiring(FBot& Bot, ABotPawn* Pawn);
static void TickBotShots(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, ABotPawn* Target, double Distance, double Time);
static FFortItemEntry* PickWeapon(ABotController* Controller, double Distance, bool bNoShotgun, int32* OutScore);

static void LosePiece(FBot& Bot, int32 Slot, ABuildingSMActor* EnemyPiece, double Time)
{
    bool bWasOwned = (Bot.BoxOwned & (1 << Slot)) != 0;
    Bot.BoxOwned &= ~(1 << Slot);
    Bot.RepairAt[Slot] = 0;
    if (EnemyPiece)
        Bot.BoxTaken[Slot] = FWeakObjectPtr(EnemyPiece);
    if (bWasOwned)
        Bot.BoxLosses++;
    LostSinceStatus++;

    Bot.HesitateUntil = Time + RandRange(0.05f, 0.25f) + (Mistake(Bot, 0.6f) ? RandRange(0.3f, 0.8f) : 0.f);

    if (EnemyPiece && (Slot == SlotRoof || Slot == SlotCone) && FConfiguration::bBotsBuildFights)
    {
        if (!Bot.bRoofLost)
            Bot.BoxLosses = (std::max)(0, Bot.BoxLosses - 1);
        if (Bot.RoofSide < 0 && Bot.RoofStairAt <= 0)
            Bot.RoofStairAt = Time + RandRange(0.08f, 0.3f) * (1.7f - Bot.Traits.Mechanics);
        Bot.bRoofLost = true;
        Bot.WatchSlot = Slot;
        Bot.RetakeSlot = -1;
        return;
    }

    if (Bot.BoxLosses >= Bot.BoxLossLimit)
        return;

    float Retake = Bot.Traits.Aggression * 0.6f + Bot.Traits.Mechanics * 0.6f;
    float Hold = Bot.Traits.Caution * 0.5f + Bot.Traits.Tactics * 0.5f + 0.2f;
    if (Bot.BoxTaken[Slot].Get() && RandRange(0.f, Retake + Hold) < Retake)
    {
        Bot.RetakeSlot = Slot;
        Bot.RetakeUntil = Time + RandRange(1.5f, 3.f);
        Bot.WatchSlot = -1;
    }
    else
        Bot.WatchSlot = Slot;
}

static int32 FindSlotAt(const FBot& Bot, const FVector& Location, const std::string& ClassName)
{
    bool bCone = ClassName.find("Roof") != std::string::npos;
    bool bFloor = !bCone && (ClassName.find("Floor") != std::string::npos || ClassName.find("Balcony") != std::string::npos);
    bool bStair = ClassName.find("Stair") != std::string::npos;
    if (bStair)
        return -1;

    for (int32 Slot = 0; Slot < SlotNum; Slot++)
    {
        bool bSlotFlat = Slot >= SlotFloor;
        if (bSlotFlat != (bCone || bFloor) || (bCone && Slot != SlotCone) || (bFloor && Slot == SlotCone))
            continue;
        FVector SlotLocation;
        FRotator Rotation;
        SlotTransform(Bot.BoxTile, Slot, SlotLocation, Rotation);
        double Tolerance = bSlotFlat ? 300.0 : 40.0;
        if (bSlotFlat)
        {
            auto Middle = FVector(Bot.BoxTile.X, Bot.BoxTile.Y, SlotLocation.Z);
            if (Dist2D(Location, Middle) < Tolerance && fabs(Location.Z - SlotLocation.Z) < 60.0)
                return Slot;
        }
        else if (Dist2D(Location, SlotLocation) < Tolerance && fabs(Location.Z - SlotLocation.Z) < 60.0)
            return Slot;
    }
    return -1;
}

static void FireAt(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, const FVector& Where, double HoldFor, double Time)
{
    auto Location = Pawn->K2_GetActorLocation() + FVector(0, 0, 60);
    auto Aim = LookAt(Location, Where);
    Aim.Pitch += Bot.AimErrorPitch;
    Aim.Yaw += Bot.AimErrorYaw;
    Controller->SetControlRotation(Aim);
    if (!Bot.bFiring)
    {
        Pawn->PawnStartFire((uint8)0);
        Bot.bFiring = true;
        Bot.NextShotTime = 0;
        MakeNoise(Location, ENoise::Shot, Pawn);
    }
    Bot.NextFireToggleTime = Time + HoldFor;
}

// Build moves

enum class EBuildMove : uint8
{
    None,
    Climb,
    Rush,
    Siege
};

static int32 ClimbsSinceStatus = 0, ClimbLevelsSinceStatus = 0, HealTowersSinceStatus = 0, RushesSinceStatus = 0, SiegesSinceStatus = 0, WallTakesSinceStatus = 0,
             SiegePeeksSinceStatus = 0, BlocksSinceStatus = 0, RoofPeeksSinceStatus = 0, FailedMovesSinceStatus = 0, RaidsSinceStatus = 0, RaidStairsSinceStatus = 0, RoofStairsSinceStatus = 0, DodgesSinceStatus = 0, BreaksSinceStatus = 0, BridgesSinceStatus = 0;

enum class ESiegeEnd : int32
{
    Done,
    Lost,
    TooLong,
    Losing,
    Blocked,
    Num
};
static int32 SiegeEnds[(int32)ESiegeEnd::Num]{};

static void SetTacticalSprint(FBot& Bot, ABotPawn* Pawn, bool bSprint);
static void SetCrouch(FBot& Bot, ABotPawn* Pawn, bool bCrouch);

static constexpr double ClimbLane = 190.0;

static bool SameTile(const FVector& A, const FVector& B)
{
    return fabs(A.X - B.X) < 100.0 && fabs(A.Y - B.Y) < 100.0 && fabs(A.Z - B.Z) < 100.0;
}

static void HurtPiece(FBot& Bot, ABotPawn* Pawn, ABuildingSMActor* Piece, float Damage)
{
    float Health = Piece->GetHealth();
    bool bSamePiece = Bot.ShotPiece.Get() == Piece;
    Bot.ShotPiece = FWeakObjectPtr(Piece);
    bool bGameDidIt = bSamePiece && Health < Bot.ShotPieceHealth - 1.f;
    if (!bGameDidIt)
    {
        Health -= Damage;
        if (Health <= 0.f)
        {
            MakeNoise(Piece->K2_GetActorLocation(), ENoise::Break, Pawn);
            if (Piece->bPlayerPlaced)
                Piece->K2_DestroyActor();
            else
                Piece->SilentDie(false);
            Bot.ShotPiece = FWeakObjectPtr();
            return;
        }
        Piece->SetHealth(Health);
        Piece->ForceNetUpdate();
    }
    Bot.ShotPieceHealth = Health;
}

static void SwingAt(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, ABuildingSMActor* Piece, const FVector& Where, double Time)
{
    auto IsPickaxe = [](const UFortItemDefinition* Definition) { return Definition && NameHas(LowerName(Definition), { "harvest", "pickaxe" }); };
    auto Weapon = (AFortWeapon*)Pawn->CurrentWeapon;
    if (!Weapon || !IsPickaxe(Weapon->WeaponData))
    {
        StopFiring(Bot, Pawn);
        auto Inventory = Controller->Inventory;
        if (Inventory && Time >= Bot.NextPieceShotTime)
            for (int i = 0; i < Inventory->Inventory.ReplicatedEntries.Num(); i++)
                if (auto& Entry = Inventory->Inventory.ReplicatedEntries.Get(i, FFortItemEntry::Size()); IsPickaxe(Entry.ItemDefinition))
                {
                    EquipEntry(Pawn, &Entry);
                    break;
                }
        Bot.NextPieceShotTime = Time + 0.4;
        return;
    }
    Controller->SetControlRotation(LookAt(Pawn->K2_GetActorLocation() + FVector(0, 0, 60), Where));
    if (!Bot.bFiring)
    {
        Pawn->PawnStartFire((uint8)0);
        Bot.bFiring = true;
        Bot.NextPieceShotTime = Time + 0.3;
    }
    Bot.NextFireToggleTime = Time + 0.4;
    if (Time < Bot.NextPieceShotTime)
        return;
    Bot.NextPieceShotTime = Time + 0.55;
    HurtPiece(Bot, Pawn, Piece, Chance(0.25f + 0.55f * Bot.Traits.Mechanics) ? 100.f : 50.f);
}

static void DamagePiece(FBot& Bot, ABotPawn* Pawn, ABuildingSMActor* Piece, double Time)
{
    if (!Piece || !Bot.bFiring || Time < Bot.NextPieceShotTime)
        return;
    auto Weapon = (AFortWeapon*)Pawn->CurrentWeapon;
    auto Stats = Weapon ? GetGunStats(Weapon->WeaponData) : nullptr;
    if (!Stats || !Stats->HasEnvDmgPB())
        return;

    float FireRate = Stats->HasFiringRate() && Stats->FiringRate > 0.1f ? Stats->FiringRate : 4.f;
    Bot.NextPieceShotTime = Time + 1.0 / FireRate;

    int32 Pellets = Stats->HasBulletsPerCartridge() && Stats->BulletsPerCartridge > 1 ? (std::min)(Stats->BulletsPerCartridge, 12) : 1;
    HurtPiece(Bot, Pawn, Piece, (std::max)(5.f, Stats->EnvDmgPB * Pellets));
}

static ABuildingSMActor* PlaceSlot(FBot& Bot, ABotController* Controller, const FVector& Tile, int32 Slot)
{
    FVector Location;
    FRotator Rotation;
    SlotTransform(Tile, Slot, Location, Rotation);
    return SpawnBotBuild(Bot, Controller, FindEditClass(Bot.BoxMaterial, SlotPiece(Slot)), Location, Rotation);
}

static bool IsOwnPiece(FBot& Bot, ABuildingSMActor* Piece)
{
    auto PlayerState = GetWeak<AFortPlayerStateAthena>(Bot.PlayerState);
    return Piece && PlayerState && Piece->Team == PlayerState->TeamIndex;
}

// Ramps
static int32 RampMode = 0;
static bool bRampKnown = false;
static int32 RampChecks = 0, RampVotes[3]{};
static FVector RampCheckTile;
static int32 RampCheckSide = -1;
static double RampCheckAt = 0;

static ABuildingSMActor* PlaceRamp(FBot& Bot, ABotController* Controller, const FVector& Tile, int32 Side)
{
    int32 Turned = RampMode == 1 ? (Side + 2) & 3 : Side;
    auto Edge = Tile + SideDirection(Turned) * (BuildTileSize * (RampMode == 2 ? -0.5 : 0.5));
    auto Ramp = SpawnBotBuild(Bot, Controller, FindEditClass(Bot.BoxMaterial, "StairW"), FVector(Edge.X, Edge.Y, Tile.Z), MakeRotator(0, Turned * 90.0 + 90.0));
    if (Ramp && !bRampKnown && RampChecks < 40 && RampCheckSide < 0)
    {
        RampCheckTile = FVector(Tile.X, Tile.Y, Tile.Z);
        RampCheckSide = Side;
        RampCheckAt = Now() + 0.4;
    }
    return Ramp;
}

static void TickRampCheck(double Time)
{
    if (RampCheckSide < 0 || Time < RampCheckAt)
        return;
    auto Tile = RampCheckTile;
    auto Forward = SideDirection(RampCheckSide);
    RampCheckSide = -1;
    RampChecks++;

    auto Height = [&](double Along, double& Out) {
        auto Spot = Tile + Forward * Along;
        FVector Hit;
        if (!TraceWorld(nullptr, FVector(Spot.X, Spot.Y, Tile.Z + 520.0), FVector(Spot.X, Spot.Y, Tile.Z - 60.0), &Hit))
            return false;
        Out = Hit.Z - Tile.Z;
        return true;
    };
    auto Near = [](double Value, double Wanted) { return fabs(Value - Wanted) < 45.0; };

    double Low = 0, High = 0, FarLow = 0, FarHigh = 0;
    bool bHere = Height(-150.0, Low) && Height(150.0, High);
    bool bFar = Height(362.0, FarLow) && Height(662.0, FarHigh);
    int32 Found = -1;
    if (bHere && Near(Low, 80.0) && Near(High, 305.0))
        Found = 0;
    else if (bHere && Near(Low, 305.0) && Near(High, 80.0))
        Found = 1;
    else if (bFar && Near(FarLow, 80.0) && Near(FarHigh, 305.0))
        Found = 2;

    if (Found == 0)
    {
        bRampKnown = true;
        BotLog("[Build] Ramp check: climbs the right way (mode %d, %.0f -> %.0f).\n", RampMode, Low, High);
        return;
    }
    if (RampChecks <= 5 || Found > 0)
        BotLog("[Build] Ramp check %d: %s (here %.0f -> %.0f, next tile %.0f -> %.0f)\n", RampChecks, Found == 1 ? "climbs the other way" : Found == 2 ? "one tile too far" : "unclear", Low, High,
               FarLow, FarHigh);
    if (Found > 0 && ++RampVotes[Found] >= 2 && RampMode == 0)
    {
        RampMode = Found;
        BotLog("[Build] Ramps are placed differently from now on (mode %d).\n", RampMode);
    }
}

// Movement during build moves

static double WalkTo(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, const FVector& Point)
{
    auto Delta = Point - Pawn->K2_GetActorLocation();
    Delta.Z = 0;
    double Distance = Delta.Magnitude();
    if (Distance < 25.0)
        return Distance;

    auto Movement = (UBotMovement*)Pawn->CharacterMovement;
    if (Controller->IsMoveInputIgnored())
        Controller->ResetIgnoreMoveInput();
    if (Movement && ReadByteProp(Movement, "MovementMode") == 0 /* MOVE_None */)
        Movement->SetMovementMode((uint8)1 /* MOVE_Walking */, (uint8)0);
    Pawn->AddMovementInput(Delta / Distance, 1.f, true);
    return Distance;
}

static bool MoveFight(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, ABotPawn* Enemy, double Time)
{
    if (Enemy && Time >= Bot.NextSightTime)
    {
        Bot.NextSightTime = Time + 0.15;
        Bot.bSeesEnemy = Controller->LineOfSightTo(Enemy, FVector(), false);
        if (Bot.bSeesEnemy)
            Bot.LastEnemySeen = Time;
    }
    if (!Enemy || !Bot.bSeesEnemy)
    {
        StopFiring(Bot, Pawn);
        return false;
    }

    auto Location = Pawn->K2_GetActorLocation();
    auto EnemyLocation = Enemy->K2_GetActorLocation();
    double Distance = (EnemyLocation - Location).Magnitude();
    if (Time >= Bot.NextAimErrorTime)
    {
        float Error = (1.f - FConfiguration::BotAccuracy) * FConfiguration::BotMaxAimError * SkillProfiles[(int)Bot.Skill].AimErrorScale;
        Bot.AimErrorPitch = RandRange(-Error, Error) * 0.5f;
        Bot.AimErrorYaw = RandRange(-Error, Error);
        Bot.NextAimErrorTime = Time + 0.3;
    }
    auto Weapon = (AFortWeapon*)Pawn->CurrentWeapon;
    if (!Weapon || !IsGun(Weapon->WeaponData))
        if (auto Gun = PickWeapon(Controller, Distance, false, nullptr))
            EquipEntry(Pawn, Gun);

    auto Aim = LookAt(Location + FVector(0, 0, 60), EnemyLocation + FVector(0, 0, 40));
    Aim.Pitch += Bot.AimErrorPitch;
    Aim.Yaw += Bot.AimErrorYaw;
    Controller->SetControlRotation(Aim);

    if (Time >= Bot.NextFireToggleTime)
    {
        if (Bot.bFiring)
        {
            StopFiring(Bot, Pawn);
            Bot.NextFireToggleTime = Time + RandRange(0.2f, 0.5f);
        }
        else
            FireAt(Bot, Controller, Pawn, EnemyLocation + FVector(0, 0, 40), RandRange(0.25f, 0.7f), Time);
    }
    TickBotShots(Bot, Controller, Pawn, Enemy, Distance, Time);
    return true;
}

static void EndMove(FBot& Bot, ABotPawn* Pawn, double Time, bool bFailed = false)
{
    if (Bot.Move != (uint8)EBuildMove::None && bFailed)
        FailedMovesSinceStatus++;
    Bot.Move = (uint8)EBuildMove::None;
    Bot.SiegePhase = (uint8)EEditPhase::None;
    Bot.bHasMoveGoal = false;
    Bot.NextMoveRoll = (std::max)(Bot.NextMoveRoll, Time + RandRange(1.f, 3.f));
    Bot.LastFightTime = Time;
    StopFiring(Bot, Pawn);
}

// 90s, retakes, heal towers and ramp rushes

static bool StartClimb(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, ABotPawn* Enemy, int32 Levels, int32 Turn, bool bHeal, bool bInside, double Time)
{
    auto Movement = (UBotMovement*)Pawn->CharacterMovement;
    if (!FConfiguration::bBotsBuildFights || !Movement || !Movement->IsMovingOnGround())
        return false;
    Levels = (std::min)((std::min)(Levels, (std::max)(1, FConfiguration::BotMaxClimb)), (int32)((Bot.Mats - 30.f) / 35.f));
    if (Levels < 1)
        return false;

    auto Location = Pawn->K2_GetActorLocation();
    FVector First;
    int32 Side;
    if (bInside)
    {
        First = Bot.BoxTile;
        for (int32 Slot : { SlotRoof, SlotCone })
            if (PieceStands(Bot.BoxTaken[Slot]))
                return false;
        if (StairAt(First))
            return false;
        Side = Enemy ? (SideToward(Location, Enemy->K2_GetActorLocation()) + 2) & 3 : RandInt(0, 3);
        if (Chance(0.4f))
            Side = (Side + (RandInt(0, 1) ? 1 : 3)) & 3;
    }
    else
    {
        Side = Enemy ? SideToward(Location, Enemy->K2_GetActorLocation()) : RandInt(0, 3);
        if (bHeal)
            Side = (Side + 2) & 3;

        double Feet = Location.Z - 90.0;
        auto Tile = TileAt(Controller, Location);
        Tile.Z = floor((Feet + 45.0) / BuildFloorHeight) * BuildFloorHeight;
        First = Tile + SideDirection(Side) * BuildTileSize;
        auto Eyes = Location + FVector(0, 0, 60);
        if (TraceWorld(Pawn, Eyes, FVector(First.X, First.Y, Eyes.Z + 150.0)) || TraceWorld(Pawn, Eyes, Eyes + FVector(0, 0, 450.0 + 200.0 * Levels)))
            return false;
    }

    if (Time - Bot.LastFightTime > 20.0)
        Bot.BoxMaterial = RandomMaterial();
    Bot.MoveTile = First;
    Bot.MoveSide = Side;
    Bot.MoveTurn = Turn;
    Bot.MoveStep = 0;
    Bot.MoveLevels = Levels;
    Bot.bMoveInside = bInside;
    Bot.bMoveHeal = bHeal;
    Bot.bMoveCorner = Bot.bMoveNextPlaced = Bot.bMoveJumped = false;
    Bot.MoveStart = Bot.MoveStepStart = Time;

    if (!bInside)
    {
        if (!PlaceRamp(Bot, Controller, First, Side))
            return false;
        PlaceSlot(Bot, Controller, First, Side);
        if (Turn != 0 && !Mistake(Bot, 0.3f))
            PlaceSlot(Bot, Controller, First, (Side - Turn) & 3);
    }

    Bot.Move = (uint8)(Turn == 0 ? EBuildMove::Rush : EBuildMove::Climb);
    Bot.bBoxed = false;
    Bot.EditPhase = (uint8)EEditPhase::None;
    Bot.RetakeSlot = Bot.WatchSlot = -1;
    Bot.PrefireAt = 0;
    Bot.bHasMoveGoal = false;
    Bot.LastFightTime = Time;
    StopFiring(Bot, Pawn);
    if (Turn == 0)
        RushesSinceStatus++;
    else if (bHeal)
        HealTowersSinceStatus++;
    else
        ClimbsSinceStatus++;
    return true;
}

static void FinishClimb(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, ABotPawn* Enemy, double Time)
{
    bool bHeal = Bot.bMoveHeal;
    EndMove(Bot, Pawn, Time);
    if ((bHeal || Chance(0.25f + 0.4f * Bot.Traits.Building + 0.3f * Bot.Traits.Caution)) && BuildBox(Bot, Controller, Pawn, bHeal ? nullptr : Enemy, Time))
        return;
    if (Enemy)
        SetGoal(Bot, Enemy->K2_GetActorLocation(), Time);
    Bot.NextBoxFightRoll = Time + RandRange(1.f, 2.f);
}

static void TickClimb(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, ABotPawn* Enemy, double Time)
{
    auto Location = Pawn->K2_GetActorLocation();
    double Feet = Location.Z - 90.0;
    if (Time - Bot.MoveStepStart > 4.0 || Dist2D(Location, Bot.MoveTile) > 1000.0 || (Bot.MoveStep > 0 && Feet < Bot.MoveTile.Z - 200.0))
    {
        EndMove(Bot, Pawn, Time, true);
        return;
    }

    Bot.bWantTactical = true;
    SetTacticalSprint(Bot, Pawn, true);

    if (Bot.MoveStep >= Bot.MoveLevels)
    {
        if (!MoveFight(Bot, Controller, Pawn, Enemy, Time))
            Controller->SetControlRotation(MakeRotator(0, Enemy ? LookAt(Location, Enemy->K2_GetActorLocation()).Yaw : Bot.MoveSide * 90.0));
        if (WalkTo(Bot, Controller, Pawn, Bot.MoveTile) < 100.0)
            FinishClimb(Bot, Controller, Pawn, Enemy, Time);
        return;
    }

    auto Forward = SideDirection(Bot.MoveSide);
    auto Outside = Bot.MoveTurn == 0 ? FVector(0, 0, 0) : SideDirection(Bot.MoveSide - Bot.MoveTurn);
    auto Corner = Bot.MoveTile - Forward * ClimbLane + Outside * ClimbLane;
    auto FromMiddle = Location - Bot.MoveTile;
    double Along = FromMiddle.X * Forward.X + FromMiddle.Y * Forward.Y;

    if (!MoveFight(Bot, Controller, Pawn, Enemy, Time))
        Controller->SetControlRotation(MakeRotator(Bot.MoveStep > 0 ? 25.0 : 10.0, Bot.MoveSide * 90.0));

    if (!Bot.bMoveCorner)
    {
        double Left = WalkTo(Bot, Controller, Pawn, Corner);
        if (Left > 75.0)
            return;

        if (Bot.bMoveInside && Bot.MoveStep == 0)
        {
            for (int32 Slot : { SlotCone, SlotRoof })
                if (auto Piece = SlotPieceAt(Bot.MoveTile, Slot); Piece && IsOwnPiece(Bot, Piece))
                    Piece->SilentDie(false);
            if (!PlaceRamp(Bot, Controller, Bot.MoveTile, Bot.MoveSide))
            {
                EndMove(Bot, Pawn, Time, true);
                return;
            }
            Pawn->K2_SetActorLocation(FVector(Location.X, Location.Y, Bot.MoveTile.Z + 90.0 + (Along + 256.0) * 0.75 + 35.0), false, nullptr, true);
        }
        Bot.bMoveCorner = true;
    }

    auto NextTile = Bot.MoveTile + Forward * BuildTileSize + FVector(0, 0, BuildFloorHeight);
    int32 NextSide = (Bot.MoveSide + Bot.MoveTurn) & 3;
    if (!Bot.bMoveNextPlaced && Along > -60.0)
    {
        Bot.bMoveNextPlaced = true;
        bool bLast = Bot.MoveStep + 1 >= Bot.MoveLevels;

        if (Bot.MoveStep > 0 && Mistake(Bot, 0.1f))
        {
            MissedEditsSinceStatus++;
            EndMove(Bot, Pawn, Time, true);
            return;
        }

        if (Bot.MoveTurn == 0 && Enemy)
        {
            auto EnemyLocation = Enemy->K2_GetActorLocation();
            if (Dist2D(Location, EnemyLocation) < 900.0 || Location.Z - EnemyLocation.Z > 500.0 || SideToward(Location, EnemyLocation) != Bot.MoveSide)
            {
                Pawn->Jump();
                EndMove(Bot, Pawn, Time);
                SetGoal(Bot, EnemyLocation, Time);
                return;
            }
        }

        if (!bLast && PlaceRamp(Bot, Controller, NextTile, NextSide))
        {
            PlaceSlot(Bot, Controller, NextTile, NextSide);
            if (Bot.MoveTurn != 0)
            {
                if (!Mistake(Bot, 0.3f))
                    PlaceSlot(Bot, Controller, NextTile, (NextSide - Bot.MoveTurn) & 3);
                if (Chance(Bot.Traits.Mechanics * 0.7f))
                    PlaceSlot(Bot, Controller, NextTile, SlotFloor);
            }
            else if (Chance(Bot.Traits.Mechanics * 0.4f))
                PlaceSlot(Bot, Controller, NextTile, (NextSide + (RandInt(0, 1) ? 1 : 3)) & 3);
        }
        else
        {
            Bot.MoveLevels = Bot.MoveStep + 1;
            if (!PlaceSlot(Bot, Controller, NextTile, SlotFloor) && !SlotPieceAt(NextTile, SlotFloor))
            {
                EndMove(Bot, Pawn, Time, true);
                return;
            }
            for (int32 Turned : { 0, 1, 3 })
                if (Bot.bMoveHeal || Chance(0.4f + 0.5f * Bot.Traits.Building))
                    PlaceSlot(Bot, Controller, NextTile, (Bot.MoveSide + Turned) & 3);
        }
    }

    WalkTo(Bot, Controller, Pawn, Bot.MoveTile + Outside * ClimbLane + Forward * (Along + 400.0));
    if (!Bot.bMoveJumped && Along > 190.0)
    {
        Bot.bMoveJumped = true;
        Pawn->Jump();
    }
    if (Along > 256.0)
    {
        Bot.MoveTile = NextTile;
        Bot.MoveSide = NextSide;
        Bot.MoveStep++;
        ClimbLevelsSinceStatus++;
        Bot.MoveStepStart = Time;
        Bot.bMoveCorner = Bot.bMoveNextPlaced = Bot.bMoveJumped = false;
    }
}

// Piece control

static bool StartSiege(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, ABotPawn* Enemy, double Time)
{
    auto Shotgun = PickWeapon(Controller, 300.0, false, nullptr);
    if (!Enemy || !Shotgun || Bot.Mats < 50.f)
        return false;
    auto Location = Pawn->K2_GetActorLocation();
    auto Mine = TileAt(Controller, Location);
    auto Theirs = TileAt(Controller, Enemy->K2_GetActorLocation());
    if (SameTile(Mine, Theirs) || fabs(Mine.Z - Theirs.Z) > 100.0)
        return false;

    if (Time - Bot.LastFightTime > 20.0)
        Bot.BoxMaterial = RandomMaterial();
    Bot.Move = (uint8)EBuildMove::Siege;
    Bot.bRaid = Bot.bRaidStair = false;
    Bot.MoveTile = Theirs;
    Bot.MoveSide = SideToward(Theirs, Location);
    Bot.MoveStart = Bot.MoveStepStart = Time;
    Bot.MoveStep = 0;
    Bot.SiegePhase = (uint8)EEditPhase::None;
    Bot.SiegePhaseEnd = 0;
    Bot.SiegePeeks = RandInt(1, Bot.Traits.Mechanics > 0.6f ? 4 : 2);
    Bot.NextPieceAt = Time + RandRange(0.1f, 0.35f);
    Bot.SiegeWallAt = 0;
    Bot.bSiegeTaking = false;
    Bot.SiegePlan = 0;
    if (Chance(0.3f + 0.6f * Bot.Traits.Mechanics))
        Bot.SiegePlan |= 1 << (Chance(0.5f) ? SlotRoof : SlotCone);
    for (int32 Turned : { 1, 3, 2 })
        if (Chance(0.1f + 0.6f * Bot.Traits.Mechanics * Bot.Traits.Building))
            Bot.SiegePlan |= 1 << ((Bot.MoveSide + Turned) & 3);
    for (int32 Slot : { (Bot.MoveSide + 1) & 3, (Bot.MoveSide + 3) & 3, (int32)SlotRoof })
        if (Chance(0.2f + 0.5f * Bot.Traits.Caution))
            Bot.SiegePlan |= 1 << (8 + Slot);
    Bot.bHasMoveGoal = false;
    Bot.LastFightTime = Time;
    SiegesSinceStatus++;
    return true;
}

static bool SiegeStair(FBot& Bot, ABotController* Controller, bool bPlace)
{
    auto Stair = StairAt(Bot.MoveTile);
    if (bPlace)
        return !Stair && PlaceRamp(Bot, Controller, Bot.MoveTile, (Bot.MoveSide + 2) & 3);
    if (!Stair || !IsOwnPiece(Bot, Stair))
        return false;
    Stair->SilentDie(false);
    return true;
}

static void CloseSiegeEdit(FBot& Bot, ABotController* Controller)
{
    if (auto Wall = SlotPieceAt(Bot.MoveTile, Bot.MoveSide); Wall && IsOwnPiece(Bot, Wall))
        SpawnBotBuild(Bot, Controller, FindEditClass(MaterialOf(Wall, Bot.BoxMaterial), "Solid"), Wall->K2_GetActorLocation(), Wall->K2_GetActorRotation(), Wall);
    Bot.SiegePhase = (uint8)EEditPhase::None;
}

static void TickSiege(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, ABotPawn* Enemy, double Time)
{
    auto Location = Pawn->K2_GetActorLocation();
    auto Mine = TileAt(Controller, Location);
    auto Phase = (EEditPhase)Bot.SiegePhase;
    float Health = Pawn->GetHealth() + Pawn->GetShield();
    bool bLosing = Health < 30.f + 50.f * Bot.Traits.Caution && Time - Bot.LastDamageTime < 1.5;

    if (!Enemy || Time - Bot.MoveStart > (Bot.bRaid ? 32.0 : 18.0) || Time - Bot.MoveStepStart > (Bot.bRaid ? 11.0 : 7.0) || bLosing)
    {
        SiegeStair(Bot, Controller, false);
        if (Phase != EEditPhase::None)
            CloseSiegeEdit(Bot, Controller);
        SiegeEnds[(int32)(bLosing ? ESiegeEnd::Losing : !Enemy ? ESiegeEnd::Lost : ESiegeEnd::TooLong)]++;
        EndMove(Bot, Pawn, Time);
        if (bLosing)
            Bot.NextBoxFightRoll = 0;
        return;
    }

    auto Theirs = TileAt(Controller, Enemy->K2_GetActorLocation());
    if (!SameTile(Theirs, Bot.MoveTile))
    {
        if (Phase != EEditPhase::None)
            CloseSiegeEdit(Bot, Controller);
        SiegeStair(Bot, Controller, false);
        if (SameTile(Mine, Theirs) || fabs(Theirs.Z - Bot.MoveTile.Z) > 100.0 || Dist2D(Theirs, Mine) > 1600.0 || Bot.MoveStep >= 8)
        {
            SiegeEnds[(int32)ESiegeEnd::Lost]++;
            EndMove(Bot, Pawn, Time);
            if (Theirs.Z > Bot.MoveTile.Z + 100.0)
                Bot.NextMoveRoll = Time + RandRange(0.15f, 0.6f);
            return;
        }
        Bot.MoveTile = Theirs;
        Bot.MoveSide = SideToward(Theirs, Location);
        Bot.MoveStep++;
        Bot.MoveStepStart = Time;
        Bot.SiegeWallAt = 0;
        Bot.NextPieceAt = Time + RandRange(0.15f, 0.5f);
        return;
    }

    auto Facing = SideDirection(Bot.MoveSide);
    auto Nearby = Bot.MoveTile + Facing * BuildTileSize;
    auto Stand = Phase != EEditPhase::None && Bot.bEditOpening ? PeekSpot(Bot, Nearby, Enemy->K2_GetActorLocation()) : Bot.MoveTile + Facing * (Bot.bRaid ? 385.0 : 450.0);
    double Left = WalkTo(Bot, Controller, Pawn, Stand);
    bool bThere = Left < 130.0;
    Bot.bWantTactical = Left > 600.0;
    SetTacticalSprint(Bot, Pawn, Left > 300.0);

    auto Wall = SlotPieceAt(Bot.MoveTile, Bot.MoveSide);
    bool bOwn = IsOwnPiece(Bot, Wall);

    if (Phase != EEditPhase::None)
    {
        if (!bOwn)
        {
            StopFiring(Bot, Pawn);
            Bot.SiegePhase = (uint8)EEditPhase::None;
            return;
        }
        bool bSees = Controller->LineOfSightTo(Enemy, FVector(), false);
        Controller->SetControlRotation(LookAt(Location + FVector(0, 0, 60), Enemy->K2_GetActorLocation() + FVector(0, 0, 40)));
        if (Phase == EEditPhase::Open && Time >= Bot.SiegePhaseEnd)
        {
            if (bSees)
            {
                FireAt(Bot, Controller, Pawn, Enemy->K2_GetActorLocation() + FVector(0, 0, 40), 0.3, Time);
                SiegePeeksSinceStatus++;
                Phase = EEditPhase::Shoot;
                Bot.SiegePhaseEnd = Time + 0.3;
            }
            else if (Time > Bot.SiegePhaseEnd + 0.8)
                Phase = EEditPhase::Close;
        }
        else if (Phase == EEditPhase::Shoot)
        {
            if (bSees)
                TickBotShots(Bot, Controller, Pawn, Enemy, (Enemy->K2_GetActorLocation() - Location).Magnitude(), Time);
            if (Time >= Bot.SiegePhaseEnd)
            {
                StopFiring(Bot, Pawn);
                Phase = EEditPhase::Close;
                Bot.SiegePhaseEnd = Time + 0.08 + (Mistake(Bot, 0.35f) ? RandRange(0.3f, 0.8f) : 0.f);
            }
        }
        else if (Phase == EEditPhase::Close && Time >= Bot.SiegePhaseEnd)
        {
            Bot.SiegePeeks--;
            Bot.SiegePhaseEnd = Time + RandRange(0.4f, 1.3f) * (1.5f - 0.7f * Bot.Traits.Mechanics);
            if (Bot.SiegePeeks <= 0)
                SiegeEnds[(int32)ESiegeEnd::Done]++;
            if (Bot.SiegePeeks <= 0 && Chance(Bot.Traits.Aggression))
            {
                EndMove(Bot, Pawn, Time);
                SetGoal(Bot, Enemy->K2_GetActorLocation(), Time);
                return;
            }
            CloseSiegeEdit(Bot, Controller);
            if (Bot.SiegePeeks <= 0)
                EndMove(Bot, Pawn, Time);
            else if (Bot.bRaid && Chance(0.6f * Bot.Traits.Mechanics))
                Bot.bRaidStair = true;
            return;
        }
        Bot.SiegePhase = (uint8)Phase;
        return;
    }

    bool bSees = MoveFight(Bot, Controller, Pawn, Enemy, Time);

    if (Bot.bRaidStair && bOwn && bThere && Time >= Bot.NextPieceAt && Bot.Mats >= 10.f)
    {
        Bot.bRaidStair = false;
        if (SiegeStair(Bot, Controller, true))
        {
            RaidStairsSinceStatus++;
            Bot.NextPieceAt = Time + 0.15;
            Bot.SiegePhaseEnd = Time + RandRange(0.2f, 0.45f) * (1.5f - 0.7f * Bot.Traits.Mechanics);
        }
        return;
    }

    if (Left < 450.0 && Time >= Bot.NextPieceAt && Bot.Mats >= 10.f)
    {
        Bot.NextPieceAt = Time + RandRange(0.12f, 0.3f) * (1.8f - Bot.Traits.Mechanics);
        if (!Wall)
        {
            if (Time >= Bot.SiegeWallAt)
            {
                if (PlaceSlot(Bot, Controller, Bot.MoveTile, Bot.MoveSide))
                {
                    if (Bot.bSiegeTaking)
                        WallTakesSinceStatus++;
                    Bot.bSiegeTaking = false;
                    Bot.MoveStepStart = Time;
                    Bot.SiegePhaseEnd = Time + RandRange(0.15f, 0.5f) * (1.5f - 0.7f * Bot.Traits.Mechanics);
                }
                else if (bThere)
                {
                    SiegeEnds[(int32)ESiegeEnd::Blocked]++;
                    EndMove(Bot, Pawn, Time, true);
                }
            }
        }
        else
            for (int32 Bit = 0; Bit < 16; Bit++)
                if (Bot.SiegePlan & (1 << Bit))
                {
                    Bot.SiegePlan &= ~(1 << Bit);
                    if (PlaceSlot(Bot, Controller, Bit < 8 ? Bot.MoveTile : Nearby, Bit & 7))
                        break;
                }
        return;
    }

    if (!Wall || (bSees && !bOwn))
        return;

    if (!bOwn)
    {
        auto Center = SlotCenter(Bot.MoveTile, Bot.MoveSide);
        if (!bThere)
        {
            Controller->SetControlRotation(LookAt(Location + FVector(0, 0, 60), Center));
            return;
        }
        if (Bot.bRaid)
            SwingAt(Bot, Controller, Pawn, Wall, Center, Time);
        else
        {
            if (!Bot.bSiegeTaking)
                if (auto Gun = PickWeapon(Controller, 300.0, true, nullptr))
                    EquipEntry(Pawn, Gun);
            FireAt(Bot, Controller, Pawn, Center, 0.3, Time);
            DamagePiece(Bot, Pawn, Wall, Time);
        }
        Bot.bSiegeTaking = true;
        Bot.SiegeWallAt = Time + (Chance(Bot.Traits.Mechanics) ? RandRange(0.05f, 0.2f) : RandRange(0.3f, 0.9f));
        Bot.NextPieceAt = Time;
        return;
    }

    if (bThere && Time >= Bot.SiegePhaseEnd && FConfiguration::bBotsEdit)
    {
        SiegeStair(Bot, Controller, false);
        if (!EditOpen(Bot, Controller, Pawn, Wall, Enemy->K2_GetActorLocation(), false))
        {
            EndMove(Bot, Pawn, Time, true);
            return;
        }
        StopFiring(Bot, Pawn);
        if (auto Shotgun = PickWeapon(Controller, 300.0, false, nullptr))
            EquipEntry(Pawn, Shotgun);
        Bot.SiegePhase = (uint8)EEditPhase::Open;
        Bot.SiegePhaseEnd = Time + (std::max)(0.15f, BuildProfiles[(int)Bot.Skill].EditOpenTime) * RandRange(0.8f, 1.3f) * (1.4f - 0.6f * Bot.Traits.Mechanics);
        if (Mistake(Bot, 0.35f))
        {
            Bot.SiegePhaseEnd += RandRange(0.3f, 0.7f);
            MissedEditsSinceStatus++;
        }
        Bot.MoveStepStart = Time;
        EditsSinceStatus++;
    }
}

// Move selection

static bool PickBuildMove(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, ABotPawn* Enemy, double Time)
{
    auto Location = Pawn->K2_GetActorLocation();
    auto EnemyLocation = Enemy->K2_GetActorLocation();
    double Distance = Dist2D(Location, EnemyLocation), Above = EnemyLocation.Z - Location.Z;
    auto& Traits = Bot.Traits;
    bool bSeen = Time - Bot.LastEnemySeen < 0.5;
    float EnemyHealth = Enemy->GetHealth() + Enemy->GetShield();

    float Siege = 0.f, Climb = 0.f, Rush = 0.f, Nothing = 1.f;
    if (Distance < 1300.0 && fabs(Above) < 300.0)
        Siege = Traits.Mechanics * (0.4f + Traits.Aggression) * (EnemyHealth < 60.f ? 1.6f : 1.f) * (bSeen ? 1.f : 1.8f);
    if (Distance < 2500.0)
        Climb = Above > 250.0 ? Traits.Building * 1.3f : Traits.Building * Traits.Mechanics * 0.5f;
    if (Distance > 1200.0 && Distance < 4000.0 && bSeen && Above < 900.0)
        Rush = BuildProfiles[(int)Bot.Skill].RampChance / 100.f * (0.15f + 0.4f * Traits.Building + 0.3f * Traits.Aggression);
    Siege *= FConfiguration::BotBuildFightRate;
    Climb *= FConfiguration::BotBuildFightRate;
    Rush *= FConfiguration::BotBuildFightRate;

    float Roll = RandRange(0.f, Siege + Climb + Rush + Nothing);
    if ((Roll -= Siege) < 0.f)
        return StartSiege(Bot, Controller, Pawn, Enemy, Time);
    if ((Roll -= Climb) < 0.f)
    {
        int32 Levels = Above > 250.0 ? (int32)ceil(Above / BuildFloorHeight) + 1 : RandInt(1, 3);
        return StartClimb(Bot, Controller, Pawn, Enemy, Levels, RandInt(0, 1) ? 1 : -1, false, false, Time);
    }
    if ((Roll -= Rush) < 0.f)
        return StartClimb(Bot, Controller, Pawn, Enemy, 3, 0, false, false, Time);
    return false;
}

static bool IsBoxedIn(const FVector& Where)
{
    auto Tile = TileAt(nullptr, Where);
    int32 Walls = 0;
    for (int32 Side = 0; Side < 4; Side++)
        Walls += SlotPieceAt(Tile, Side) != nullptr;
    return Walls >= 3;
}

static void LeaveBox(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, const FVector& Toward);

static bool StartRaid(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, ABotPawn* Enemy, double Time)
{
    if (!FConfiguration::bBotsRaidBoxes || Bot.BoxedSince <= 0 || Time - Bot.BoxedSince < Bot.BoxedPatience || Bot.bHealing || Time < Bot.NextMoveRoll)
        return false;
    auto Location = Pawn->K2_GetActorLocation(), There = Enemy->K2_GetActorLocation();
    double Distance = Dist2D(Location, There);
    if (Distance > FConfiguration::BotRaidRange || fabs(There.Z - Location.Z) > 250.0 || Pawn->GetHealth() + Pawn->GetShield() < FConfiguration::BotRaidHealth || !HasRangedWeapon(Controller))
        return false;
    int32 Others = 0;
    for (auto& Other : AllBots)
        Others += &Other != &Bot && Other.State == EBotState::Playing && Other.bRaid && Other.Move == (uint8)EBuildMove::Siege && Other.LastEnemy.Get() == Enemy;
    Bot.NextMoveRoll = Time + 0.4;
    if (Others >= FConfiguration::BotMaxRaiders || (Bot.Skill == EBotSkill::Beginner && !Chance(0.15f)))
        return false;

    if (Bot.bBoxed)
    {
        if (Time - Bot.BoxStartTime < 3.0 || !Chance(0.3f + 0.5f * Bot.Traits.Aggression))
            return false;
        LeaveBox(Bot, Controller, Pawn, There);
        Bot.LastBoxTime = Time;
        return false;
    }
    if (Distance > 1300.0)
    {
        SetGoal(Bot, There, Time);
        Bot.NextDirectorTime = Time + 1.5;
        Bot.bSprintThisRun = true;
        Bot.NextSprintRollTime = Time + 1.5;
        return false;
    }
    if (!StartSiege(Bot, Controller, Pawn, Enemy, Time))
        return false;
    Bot.bRaid = true;
    Bot.bRaidStair = Chance(0.35f + 0.6f * Bot.Traits.Mechanics);
    Bot.SiegePeeks = RandInt(2, 4);
    RaidsSinceStatus++;
    return true;
}

static bool TickBuildMove(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, AActor* Threat, double Time)
{
    if (!FConfiguration::bBotsBuild || !FConfiguration::bBotsBuildFights)
        return false;
    TickMats(Bot, Time);
    TickRampCheck(Time);
    TickRisingPieces(Time);

    if (Threat)
    {
        Bot.LastEnemy = FWeakObjectPtr(Threat);
        Bot.LastEnemySeen = Time;
    }
    auto Enemy = GetWeak<ABotPawn>(Bot.LastEnemy);
    if (Enemy && IsPawnDead(Enemy))
        Enemy = nullptr;
    if (Enemy && Bot.HeardSource.Get() == Enemy && Time - Bot.LastHeardTime < 0.25 && Dist2D(Bot.HeardLocation, Pawn->K2_GetActorLocation()) < 1500.0)
        Bot.LastEnemyHeard = Time;
    bool bBoxedIn = Bot.BoxedSince > 0;
    if (Enemy && Time >= Bot.NextBoxedCheck)
    {
        Bot.NextBoxedCheck = Time + 0.25;
        bBoxedIn = IsBoxedIn(Enemy->K2_GetActorLocation());
        if (!bBoxedIn)
            Bot.BoxedSince = 0;
        else if (Bot.BoxedSince <= 0)
        {
            Bot.BoxedSince = Time;
            Bot.BoxedPatience = RandRange(FConfiguration::BotRaidPatienceMin, FConfiguration::BotRaidPatienceMax);
        }
    }
    double Memory = bBoxedIn && FConfiguration::bBotsRaidBoxes ? 25.0 : 5.0;
    if (Enemy && Time - Bot.LastEnemySeen > Memory && Time - Bot.LastEnemyHeard > Memory - 1.0)
        Enemy = nullptr;

    if (Bot.BlockAt > 0 && Time >= Bot.BlockAt)
    {
        Bot.BlockAt = 0;
        if (Dist2D(Bot.BlockTile, Pawn->K2_GetActorLocation()) < 1200.0 && PlaceSlot(Bot, Controller, Bot.BlockTile, Chance(0.5f) ? SlotRoof : SlotCone))
            BlocksSinceStatus++;
    }

    if (Bot.Move == (uint8)EBuildMove::None && !(Enemy && StartRaid(Bot, Controller, Pawn, Enemy, Time)))
    {
        if (Bot.bBoxed || Bot.bHealing || !Enemy || Time < Bot.NextMoveRoll || Bot.Skill == EBotSkill::Beginner || !HasRangedWeapon(Controller))
            return false;
        Bot.NextMoveRoll = Time + RandRange(0.8f, 2.2f) * (1.6f - 0.8f * Bot.Traits.Mechanics);
        auto Movement = (UBotMovement*)Pawn->CharacterMovement;
        float Health = Pawn->GetHealth() + Pawn->GetShield();
        if (!Movement || !Movement->IsMovingOnGround() || Health < 25.f + 45.f * Bot.Traits.Caution || IsInStorm(Pawn->K2_GetActorLocation()))
            return false;
        if (!PickBuildMove(Bot, Controller, Pawn, Enemy, Time))
            return false;
    }

    if (IsInStorm(Pawn->K2_GetActorLocation()))
    {
        EndMove(Bot, Pawn, Time);
        return false;
    }

    SetCrouch(Bot, Pawn, false);
    if (Bot.Move == (uint8)EBuildMove::Siege)
        TickSiege(Bot, Controller, Pawn, Enemy, Time);
    else
        TickClimb(Bot, Controller, Pawn, Enemy, Time);
    return true;
}

static double WalkTo(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, const FVector& Point);
static bool TickBoxFight(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, AActor* Threat, double ThreatDistance, double Time)
{
    if (!FConfiguration::bBotsBuild)
        return false;
    TickMats(Bot, Time);
    auto& Profile = BuildProfiles[(int)Bot.Skill];
    auto& Skill = SkillProfiles[(int)Bot.Skill];
    auto& Traits = Bot.Traits;
    auto Location = Pawn->K2_GetActorLocation();

    if (!Bot.bBoxed)
    {
        auto Movement = (UBotMovement*)Pawn->CharacterMovement;
        double Cooldown = 1.5 + (1.0 - Traits.Building) * 5.0;
        bool bSameFight = Time - Bot.LastFightTime < 20.0;
        if (!Threat || !Movement || !Movement->IsMovingOnGround() || Time - Bot.LastBoxTime < Cooldown || Bot.Mats < 60.f ||
            (bSameFight && Bot.BoxesThisFight >= Bot.MaxBoxesPerFight))
            return false;

        bool bWantBox = false;
        float Health = Pawn->GetHealth(), Shield = Pawn->GetShield();
        float HealBelow = Skill.HealHealthBelow * (0.8f + 0.4f * Traits.Caution);
        bool bHurt = FConfiguration::bBotsHeal && (Health < HealBelow || Shield < Skill.HealShieldBelow) && Health + Shield < 150.f;
        if (bHurt && CountHeals(Controller) > 0 && (ThreatDistance < Skill.HealSafeDistance || Time - Bot.LastDamageTime < 2.0) && Time >= Bot.NextBoxFightRoll)
        {
            Bot.NextBoxFightRoll = Time + 3.0;
            bWantBox = Chance(Profile.BoxToHealChance / 100.f * (0.5f + Traits.Caution));
        }
        else if (ThreatDistance < 1100.0 && Time >= Bot.NextBoxFightRoll)
        {
            Bot.NextBoxFightRoll = Time + (bSameFight ? 2.0 : 6.0);
            bWantBox = Chance(Profile.BoxFightChance / 100.f * (0.4f + Traits.Building * 0.8f));
        }
        if (!bWantBox || !BuildBox(Bot, Controller, Pawn, Threat, Time))
            return false;

        StopFiring(Bot, Pawn);
        Bot.bHasMoveGoal = false;
    }

    if (Dist2D(Location, Bot.BoxTile) > 380.0 || fabs(Location.Z - 90.0 - Bot.BoxTile.Z) > 300.0 || Time - Bot.BoxStartTime > 45.0)
    {
        Bot.bBoxed = false;
        Bot.EditPhase = (uint8)EEditPhase::None;
        Bot.RetakeSlot = Bot.WatchSlot = -1;
        return false;
    }

    if (Threat)
    {
        Bot.BoxThreat = FWeakObjectPtr(Threat);
        Bot.BoxThreatSeen = Time;
    }
    else if (auto Heard = GetWeak<ABotPawn>(Bot.HeardSource); Heard && Time - Bot.LastHeardTime < 0.25 && (Heard->K2_GetActorLocation() - Location).Magnitude() < 1500.0)
    {
        Bot.BoxThreat = FWeakObjectPtr(Heard);
        Bot.BoxThreatSeen = Time;
    }
    auto Enemy = GetWeak<ABotPawn>(Bot.BoxThreat);
    if (Enemy && (IsPawnDead(Enemy) || Time - Bot.BoxThreatSeen > 6.0))
        Enemy = nullptr;
    double EnemyDistance = Enemy ? (Enemy->K2_GetActorLocation() - Location).Magnitude() : 1e12;
    if (EnemyDistance > 4000.0)
        Enemy = nullptr;

    bool bPeeking = (Bot.EditPhase == (uint8)EEditPhase::Open || Bot.EditPhase == (uint8)EEditPhase::Shoot) && Bot.bEditOpening && Enemy && Bot.EditSide < SlotFloor;
    if (bPeeking)
    {
        Bot.bHasMoveGoal = false;
        WalkTo(Bot, Controller, Pawn, PeekSpot(Bot, Bot.BoxTile, Enemy->K2_GetActorLocation()));
    }
    else if (Bot.RoofSide >= 0)
    {
        Bot.bHasMoveGoal = false;
        WalkTo(Bot, Controller, Pawn, Bot.BoxTile + SideDirection(Bot.RoofSide) * 140.0);
    }
    else if (Dist2D(Location, Bot.BoxTile) > 110.0)
        SetGoal(Bot, FVector(Bot.BoxTile.X, Bot.BoxTile.Y, Location.Z), Time);
    else
        Bot.bHasMoveGoal = false;

    if (Enemy && Bot.RetakeSlot < 0 && Bot.WatchSlot < 0)
        Controller->SetControlRotation(LookAt(Location + FVector(0, 0, 60), Enemy->K2_GetActorLocation() + FVector(0, 0, 40)));

    bool bSealed = true;
    for (int32 Slot = 0; Slot < SlotNum; Slot++)
    {
        if (!(Bot.BoxOwned & (1 << Slot)))
        {
            if (Slot < SlotFloor && !(Bot.BoxWorldCover & (1 << Slot)))
                bSealed &= PieceStands(Bot.BoxTaken[Slot]);
            continue;
        }
        if (PieceStands(Bot.BoxPieces[Slot]))
        {
            Bot.RepairAt[Slot] = 0;
            continue;
        }
        bSealed = false;
        if (Bot.EditPhase != (uint8)EEditPhase::None && (Slot == Bot.EditSide || Slot == Bot.EditSide2))
            continue;
        if (Bot.RepairAt[Slot] <= 0)
        {
            Bot.RepairAt[Slot] = Time + RepairReaction(Bot);
            continue;
        }
        if (Time < Bot.RepairAt[Slot])
            continue;
        if (BuildSlot(Bot, Controller, Slot))
        {
            Bot.RepairAt[Slot] = 0;
            RepairsSinceStatus++;
        }
        else if (Bot.Mats < 10.f)
            Bot.RepairAt[Slot] = Time + 0.5;
        else
            LosePiece(Bot, Slot, SlotPieceAt(Bot.BoxTile, Slot), Time);
    }

    if (Bot.BoxLosses >= Bot.BoxLossLimit && Time >= Bot.HesitateUntil)
    {
        PlanChangesSinceStatus++;
        StopFiring(Bot, Pawn);

        bool bNeedsHeal = FConfiguration::bBotsHeal && Pawn->GetHealth() + Pawn->GetShield() < 60.f + 60.f * Traits.Caution && CountHeals(Controller) > 0;
        if (Chance(0.15f + 0.6f * Traits.Building + (bNeedsHeal ? 0.2f : 0.f)))
        {
            CloseBoxEdits(Bot, Controller);
            if (Bot.bHealing)
                EndHeal(Bot, Controller, Pawn, false, Time);
            if (StartClimb(Bot, Controller, Pawn, Enemy, RandInt(1, bNeedsHeal ? 3 : 2), RandInt(0, 1) ? 1 : -1, bNeedsHeal, true, Time))
                return true;
        }
        auto Away = Enemy ? Location - (Enemy->K2_GetActorLocation() - Location) : Location + SideDirection(RandInt(0, 3)) * 1000.0;
        FVector Toward;
        if (Enemy && Chance(Traits.Aggression * 0.8f))
            Toward = Enemy->K2_GetActorLocation();
        else if (Enemy && Chance(Traits.Tactics))
        {
            auto ToEnemy = Enemy->K2_GetActorLocation() - Location;
            Toward = Location + Rotate2D(ToEnemy, RandInt(0, 1) ? 90.0 : -90.0);
        }
        else
            Toward = Away;
        LeaveBox(Bot, Controller, Pawn, Toward);
        SetGoal(Bot, Location + (Toward - Location) * (1000.0 / (std::max)(1.0, (Toward - Location).Magnitude())), Time);
        Bot.NextBoxFightRoll = Time + RandRange(0.6f, 1.5f);
        Bot.LastBoxTime = Time - 10.0;
        return false;
    }

    if (Time < Bot.HesitateUntil)
        return true;

    if (Bot.RoofStairAt > 0 && Time >= Bot.RoofStairAt)
    {
        if (Bot.RoofSide < 0)
        {
            if (StairAt(Bot.BoxTile) || Bot.Mats < 10.f || Mistake(Bot, 0.2f))
                Bot.RoofStairAt = 0;
            else
            {
                Bot.RoofSide = Enemy ? (SideToward(Location, Enemy->K2_GetActorLocation()) + 2) & 3 : RandInt(0, 3);
                for (int32 Try = 0; Try < 4 && !(Bot.BoxOwned & (1 << Bot.RoofSide)); Try++)
                    Bot.RoofSide = (Bot.RoofSide + 1) & 3;
                Bot.RoofStairAt = Time + 0.45;
            }
        }
        else
        {
            Bot.RoofStairAt = 0;
            if (PlaceRamp(Bot, Controller, Bot.BoxTile, Bot.RoofSide))
            {
                RoofStairsSinceStatus++;
                Bot.RoofHoldUntil = Time + RandRange(2.5f, 5.f);
            }
            else
                Bot.RoofSide = -1;
        }
    }
    if (Bot.RoofSide >= 0 && Bot.RoofStairAt <= 0 && Time > Bot.RoofHoldUntil && !Bot.bHealing && Bot.EditPhase == (uint8)EEditPhase::None)
    {
        Bot.RoofHoldUntil = Time + RandRange(1.5f, 3.f);
        if (Chance(0.35f + 0.5f * Traits.Aggression))
        {
            LeaveBox(Bot, Controller, Pawn, Location + SideDirection(Bot.RoofSide) * 1000.0);
            SetGoal(Bot, Bot.BoxTile + SideDirection(SideToward(Bot.BoxTile, Location)) * 1000.0, Time);
            Bot.NextBoxFightRoll = Time + RandRange(1.f, 2.f);
            return false;
        }
    }

    if (Enemy && !Bot.bHealing && Bot.EditPhase == (uint8)EEditPhase::None && Bot.RetakeSlot < 0 && EnemyDistance < 4000.0 && MoveFight(Bot, Controller, Pawn, Enemy, Time))
    {
        Bot.PrefireAt = 0;
        return true;
    }

    if (Bot.PrefireAt > 0 && Time >= Bot.PrefireAt)
    {
        Bot.PrefireAt = 0;
        if (Enemy && Controller->LineOfSightTo(Enemy, FVector(), false))
        {
            if (auto Weapon = (AFortWeapon*)Pawn->CurrentWeapon; !Weapon || ClassifyItem(Weapon->WeaponData) != EItemKind::Shotgun)
                if (auto Shotgun = PickWeapon(Controller, 300.0, false, nullptr))
                    EquipEntry(Pawn, Shotgun);
            FireAt(Bot, Controller, Pawn, Enemy->K2_GetActorLocation() + FVector(0, 0, 40), 0.25, Time);
            PrefiresSinceStatus++;
            if (Bot.bHealing)
                EndHeal(Bot, Controller, Pawn, false, Time);
        }
    }
    if (Bot.bFiring && Time >= Bot.NextFireToggleTime && Bot.EditPhase == (uint8)EEditPhase::None && Bot.RetakeSlot < 0)
        StopFiring(Bot, Pawn);

    if (FConfiguration::bBotsHeal && !Bot.bHealing && Time >= Bot.NextMoveRoll && Time - Bot.BoxStartTime > 1.5 && (Bot.BoxLosses > 0 || (!bSealed && Time - Bot.LastDamageTime < 3.0)) &&
        (Pawn->GetHealth() < Skill.HealHealthBelow || Pawn->GetShield() < Skill.HealShieldBelow) && Pawn->GetHealth() + Pawn->GetShield() < 130.f && CountHeals(Controller) > 0)
    {
        Bot.NextMoveRoll = Time + RandRange(1.5f, 3.f);
        if (Chance(0.2f + 0.4f * Traits.Building + 0.2f * Traits.Caution))
        {
            CloseBoxEdits(Bot, Controller);
            if (StartClimb(Bot, Controller, Pawn, Enemy, RandInt(1, 3), RandInt(0, 1) ? 1 : -1, true, true, Time))
                return true;
        }
    }

    if (Bot.RetakeSlot >= 0)
    {
        int32 Slot = Bot.RetakeSlot;
        if (!PieceStands(Bot.BoxTaken[Slot]))
        {
            StopFiring(Bot, Pawn);
            Bot.BoxTaken[Slot] = FWeakObjectPtr();
            Bot.BoxOwned |= 1 << Slot;
            Bot.BoxPieces[Slot] = FWeakObjectPtr();
            Bot.RepairAt[Slot] = Time + RepairReaction(Bot);
            Bot.RetakeSlot = -1;
            RetakesSinceStatus++;
        }
        else if (Time > Bot.RetakeUntil)
        {
            StopFiring(Bot, Pawn);
            Bot.RetakeSlot = -1;
            Bot.WatchSlot = Slot;
        }
        else
        {
            if (auto Weapon = (AFortWeapon*)Pawn->CurrentWeapon; !Weapon || !IsGun(Weapon->WeaponData) || ClassifyItem(Weapon->WeaponData) == EItemKind::Shotgun)
                if (auto Gun = PickWeapon(Controller, 300.0, true, nullptr); Gun && (!Weapon || !SameGuid(Gun->ItemGuid, Weapon->ItemEntryGuid)))
                    EquipEntry(Pawn, Gun);
            FireAt(Bot, Controller, Pawn, SlotCenter(Bot.BoxTile, Slot), 0.3, Time);
            DamagePiece(Bot, Pawn, GetWeak<ABuildingSMActor>(Bot.BoxTaken[Slot]), Time);
        }
        return true;
    }

    if (Bot.WatchSlot >= 0)
    {
        if (!PieceStands(Bot.BoxTaken[Bot.WatchSlot]))
        {
            Bot.BoxOwned |= 1 << Bot.WatchSlot;
            Bot.BoxPieces[Bot.WatchSlot] = FWeakObjectPtr();
            Bot.RepairAt[Bot.WatchSlot] = Time + RepairReaction(Bot);
            Bot.WatchSlot = -1;
        }
        else
        {
            if (auto Weapon = (AFortWeapon*)Pawn->CurrentWeapon; !Weapon || ClassifyItem(Weapon->WeaponData) != EItemKind::Shotgun)
                if (auto Shotgun = PickWeapon(Controller, 300.0, false, nullptr))
                    EquipEntry(Pawn, Shotgun);
            Controller->SetControlRotation(LookAt(Location + FVector(0, 0, 60), SlotCenter(Bot.BoxTile, Bot.WatchSlot)));
        }
    }

    auto Phase = (EEditPhase)Bot.EditPhase;
    if (Phase != EEditPhase::None)
    {
        if (!Enemy && Phase != EEditPhase::Close)
        {
            Phase = EEditPhase::Close;
            Bot.EditPhaseEnd = Time;
        }

        bool bInSight = Enemy && Phase == EEditPhase::Open && Time >= Bot.EditPhaseEnd && Controller->LineOfSightTo(Enemy, FVector(), false);
        if (Phase == EEditPhase::Open && !bInSight && Time >= Bot.EditPhaseEnd + 0.9)
            Phase = EEditPhase::Close;
        else if (Phase == EEditPhase::Open && bInSight)
        {
            Pawn->PawnStartFire((uint8)0);
            Bot.bFiring = true;
            Bot.NextShotTime = 0;
            MakeNoise(Location, ENoise::Shot, Pawn);
            Phase = EEditPhase::Shoot;
            Bot.EditPhaseEnd = Time + 0.3;
            EditShotsSinceStatus++;
        }
        if (Phase == EEditPhase::Shoot)
        {
            if (Enemy && Controller->LineOfSightTo(Enemy, FVector(), false))
                TickBotShots(Bot, Controller, Pawn, Enemy, EnemyDistance, Time);
            if (Time >= Bot.EditPhaseEnd)
            {
                StopFiring(Bot, Pawn);
                Phase = EEditPhase::Close;
                Bot.EditPhaseEnd = Time + 0.1 + (Mistake(Bot, 0.3f) ? RandRange(0.3f, 0.7f) : 0.f);
            }
        }
        if (Phase == EEditPhase::Close && Time >= Bot.EditPhaseEnd)
        {
            for (int32 Side : { Bot.EditSide, Bot.EditSide2 })
            {
                if (Side < 0)
                    continue;
                auto Wall = GetWeak<ABuildingSMActor>(Bot.BoxPieces[Side]);
                if (Wall && !Wall->bActorIsBeingDestroyed)
                    Bot.BoxPieces[Side] = FWeakObjectPtr(SpawnBotBuild(Bot, Controller, FindEditClass(MaterialOf(Wall, Bot.BoxMaterial), SlotPiece(Side)), Wall->K2_GetActorLocation(), Wall->K2_GetActorRotation(), Wall));
                else if (Bot.BoxOwned & (1 << Side))
                    BuildSlot(Bot, Controller, Side);
            }
            Phase = EEditPhase::None;
            Bot.EditSide2 = -1;
            Bot.NextEditTime = Time + RandRange(0.5f, 1.8f) * (1.4f - 0.6f * Traits.Mechanics);
        }
        Bot.EditPhase = (uint8)Phase;
        return true;
    }

    bool bPushed = Enemy && EnemyDistance < (Bot.Skill == EBotSkill::Strong ? 1100.0 : 750.0);
    if (bPushed && FConfiguration::bBotsEdit && Bot.WatchSlot < 0 && Time >= Bot.NextEditTime && (!Bot.bHealing || EnemyDistance < 500.0))
    {
        Bot.NextEditTime = Time + 1.0;
        auto EnemyLocation = Enemy->K2_GetActorLocation();
        int32 Side = SideToward(Location, EnemyLocation);
        if (Mistake(Bot, 0.12f))
            Side = (Side + (RandInt(0, 1) ? 1 : 3)) & 3;
        bool bOverhead = EnemyLocation.Z - Location.Z > 250.0 && Dist2D(Location, EnemyLocation) < 450.0;
        if (bOverhead)
            Side = SlotRoof;
        auto Shotgun = PickWeapon(Controller, 300.0, false, nullptr);
        float EditChance = Profile.EditChance / 100.f * (0.4f + Traits.Mechanics * 0.9f);
        bool bStairInTheWay = Bot.RoofSide >= 0 && Side != Bot.RoofSide;
        if ((Bot.BoxOwned & (1 << Side)) && PieceStands(Bot.BoxPieces[Side]) && Shotgun && !bStairInTheWay && Chance(EditChance))
        {
            if (Bot.bHealing)
                EndHeal(Bot, Controller, Pawn, false, Time);

            Bot.bEditOpening = false;
            if (bOverhead)
            {
                bool bHalf = Chance(0.5f);
                EditOverhead(Bot, Controller, SlotRoof, bHalf);
                EditOverhead(Bot, Controller, SlotCone, bHalf);
                RoofPeeksSinceStatus++;
            }
            else if (!EditBoxWall(Bot, Controller, Pawn, Side, EnemyLocation, false))
            {
                if (auto Wall = GetWeak<ABuildingSMActor>(Bot.BoxPieces[Side]))
                    Wall->SilentDie(false);
                Bot.BoxPieces[Side] = FWeakObjectPtr();
            }

            Bot.EditSide2 = bOverhead && PieceStands(Bot.BoxPieces[SlotCone]) ? (int32)SlotCone : -1;
            auto Delta = EnemyLocation - Location;
            if (!bOverhead && Traits.Mechanics > 0.6f && Chance(0.35f * Traits.Mechanics) && fabs(Delta.X) > 250.0 && fabs(Delta.Y) > 250.0)
            {
                int32 Other = Side == 0 || Side == 2 ? (Delta.Y > 0 ? 1 : 3) : (Delta.X > 0 ? 0 : 2);
                if ((Bot.BoxOwned & (1 << Other)) && PieceStands(Bot.BoxPieces[Other]))
                {
                    auto Opening = Bot.EditOpening;
                    bool bOpening = Bot.bEditOpening;
                    if (EditBoxWall(Bot, Controller, Pawn, Other, EnemyLocation, false))
                        Bot.EditSide2 = Other;
                    Bot.EditOpening = Opening;
                    Bot.bEditOpening = bOpening;
                }
            }

            StopFiring(Bot, Pawn);
            EquipEntry(Pawn, Shotgun);
            Bot.EditSide = Side;
            Bot.EditPhase = (uint8)EEditPhase::Open;
            Bot.EditPhaseEnd = Time + Profile.EditOpenTime * RandRange(0.8f, 1.3f) * (1.4f - 0.6f * Traits.Mechanics);
            if (Mistake(Bot, 0.35f))
            {
                Bot.EditPhaseEnd += RandRange(0.3f, 0.7f);
                MissedEditsSinceStatus++;
            }
            EditsSinceStatus++;
            return true;
        }
    }

    if (bSealed && TickHeal(Bot, Controller, Pawn, Enemy, EnemyDistance, Time))
        return true;

    float Health = Pawn->GetHealth();
    bool bStillHurt = FConfiguration::bBotsHeal && Health < Skill.HealHealthBelow && CountHeals(Controller) > 0;
    double LastDanger = (std::max)({ Bot.LastDamageTime, Bot.LastHeardTime, Bot.BoxThreatSeen, Bot.BoxStartTime });
    if (!Bot.bHealing && !bStillHurt && Time - LastDanger > Bot.BoxCalmNeeded)
    {
        auto LastEnemy = GetWeak<ABotPawn>(Bot.BoxThreat);
        FVector Toward = LastEnemy && Chance(Traits.Aggression) ? LastEnemy->K2_GetActorLocation()
                                                                : Bot.bHasMoveGoal ? Bot.MoveGoal : Location + SideDirection(RandInt(0, 3)) * 1000.0;
        LeaveBox(Bot, Controller, Pawn, Toward);
        CalmExitsSinceStatus++;
        return false;
    }

    if (Enemy && !Bot.bHealing)
    {
        if (Bot.WatchSlot < 0)
        {
            auto Weapon = (AFortWeapon*)Pawn->CurrentWeapon;
            if (!Weapon || !IsGun(Weapon->WeaponData))
                if (auto Gun = PickWeapon(Controller, EnemyDistance, false, nullptr))
                    EquipEntry(Pawn, Gun);
        }

        if (!bPushed && !bStillHurt && Time - Bot.BoxStartTime > 6.0 + (1.0 - Traits.Aggression) * 12.0 && Time >= Bot.NextBoxFightRoll)
        {
            Bot.NextBoxFightRoll = Time + 2.0;
            if (Chance(0.3f + Traits.Aggression * 0.5f))
            {
                LeaveBox(Bot, Controller, Pawn, Enemy->K2_GetActorLocation());
                return false;
            }
        }
    }
    return true;
}

// Player builds near bots

static void HandlePlayerBuild(AActor* PlayerController, AActor* BuildingActor)
{
    if (AllBots.empty() || !BuildingActor)
        return;
    auto Building = (ABuildingSMActor*)BuildingActor;
    auto PlayerPawn = PlayerController ? (AActor*)((AFortPlayerControllerAthena*)PlayerController)->MyFortPawn : nullptr;
    auto Location = Building->K2_GetActorLocation();
    MakeNoise(Location, ENoise::Build, PlayerPawn);
    RegisterPiece(Building);

    auto Time = Now();

    if (PlayerPawn && FConfiguration::bBotsBuildFights && GridKindOf(Building->Class) == GridStair)
    {
        auto Pivot = Rotate2D(FVector(0, -BuildTileSize * 0.5, 0), Building->K2_GetActorRotation().Yaw);
        auto Tile = FVector(Location.X - Pivot.X, Location.Y - Pivot.Y, Location.Z);
        for (auto& Bot : AllBots)
        {
            auto Pawn = GetWeak<ABotPawn>(Bot.Pawn);
            if (Bot.State != EBotState::Playing || Bot.bBoxed || Bot.bHealing || Bot.Skill == EBotSkill::Beginner || !Pawn || Bot.BlockAt > 0 || Time < Bot.NextBlockRoll ||
                Bot.LastEnemy.Get() != PlayerPawn || Time - Bot.LastEnemySeen > 3.0 || (Pawn->K2_GetActorLocation() - Location).Magnitude() > 1100.0)
                continue;
            Bot.NextBlockRoll = Time + 1.0;
            if (!Chance(Bot.Traits.Mechanics * 0.45f))
                continue;
            Bot.BlockTile = Tile;
            Bot.BlockAt = Time + RandRange(0.15f, 0.45f) * (1.7f - Bot.Traits.Mechanics);
        }
    }

    std::string ClassName;
    for (auto& Bot : AllBots)
    {
        if (Bot.State != EBotState::Playing || !Bot.bBoxed || Dist2D(Location, Bot.BoxTile) > 700.0)
            continue;
        if (ClassName.empty())
            ClassName = Building->Class->Name.ToString();

        int32 Slot = FindSlotAt(Bot, Location, ClassName);
        if (Slot < 0 || (PieceStands(Bot.BoxPieces[Slot]) && (Bot.BoxOwned & (1 << Slot))))
            continue;
        LosePiece(Bot, Slot, Building, Time);
        if (PlayerPawn)
        {
            Bot.BoxThreat = FWeakObjectPtr(PlayerPawn);
            Bot.BoxThreatSeen = Time;
        }
    }
}

static void HandlePlayerEdit(AActor* PlayerController, AActor* BuildingActor)
{
    if (AllBots.empty() || !BuildingActor)
        return;
    auto PlayerPawn = PlayerController ? (AActor*)((AFortPlayerControllerAthena*)PlayerController)->MyFortPawn : nullptr;
    auto Location = BuildingActor->K2_GetActorLocation();
    MakeNoise(Location, ENoise::Edit, PlayerPawn);
    RegisterPiece((ABuildingSMActor*)BuildingActor);

    auto Time = Now();
    std::string ClassName;
    for (auto& Bot : AllBots)
    {
        if (Bot.State != EBotState::Playing || !Bot.bBoxed || Dist2D(Location, Bot.BoxTile) > 800.0 || fabs(Location.Z - Bot.BoxTile.Z) > 600.0)
            continue;
        if (ClassName.empty())
            ClassName = BuildingActor->Class->Name.ToString();

        int32 Slot = FindSlotAt(Bot, Location, ClassName);
        if (Slot >= 0 && !(Bot.BoxOwned & (1 << Slot)))
            Bot.BoxTaken[Slot] = FWeakObjectPtr(BuildingActor);

        if (PlayerPawn)
        {
            Bot.BoxThreat = FWeakObjectPtr(PlayerPawn);
            Bot.BoxThreatSeen = Time;
        }
        if (Bot.PrefireAt <= 0)
            Bot.PrefireAt = Time + PrefireReaction(Bot) + (Bot.WatchSlot == Slot && Slot >= 0 ? 0.0 : 0.15);
    }
}

// Vision, weapons and healing

static int32 HealsSinceStatus = 0, SwitchesSinceStatus = 0, HopsSinceStatus = 0, DetoursSinceStatus = 0;

static void SetMovementStyle(FBot& Bot, ABotPawn* Pawn, bool bSprint);
static void StopFiring(FBot& Bot, ABotPawn* Pawn);

static bool CallLineTrace(UObject* Library, UFunction* Function, uint8* Params)
{
    bool bOk = true;
    GCrashGuardDepth++;
    __try
    {
        Library->ProcessEvent(Function, Params);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        bOk = false;
    }
    GCrashGuardDepth--;
    return bOk;
}

static bool TraceWorld(AActor* Ignore, const FVector& Start, const FVector& End, FVector* OutHit, AActor** OutActor)
{
    static UObject* Library = nullptr;
    static UFunction* Function = nullptr;
    static int32 WorldOffset = -1, StartOffset = -1, EndOffset = -1, ChannelOffset = -1, IgnoreOffset = -1, HitOffset = -1, IgnoreSelfOffset = -1, ReturnOffset = -1, Size = 0;
    static uint32 ImpactOffset = (uint32)-1, ActorOffset = (uint32)-1;
    static bool bInitialized = false, bUsable = false;
    if (!bInitialized)
    {
        bInitialized = true;
        Library = (UObject*)UKismetSystemLibrary::GetDefaultObj();
        Function = Library ? Library->GetFunction("LineTraceSingle") : nullptr;
        if (Function)
        {
            auto Params = Function->GetParamsNamed();
            Size = (int32)Params.Size;
            for (auto& Param : Params.NameOffsetMap)
            {
                if (Param.Name == "WorldContextObject")
                    WorldOffset = Param.Offset;
                else if (Param.Name == "Start")
                    StartOffset = Param.Offset;
                else if (Param.Name == "End")
                    EndOffset = Param.Offset;
                else if (Param.Name == "TraceChannel")
                    ChannelOffset = Param.Offset;
                else if (Param.Name == "ActorsToIgnore")
                    IgnoreOffset = Param.Offset;
                else if (Param.Name == "OutHit")
                    HitOffset = Param.Offset;
                else if (Param.Name == "bIgnoreSelf")
                    IgnoreSelfOffset = Param.Offset;
                else if (Param.Name == "ReturnValue")
                    ReturnOffset = Param.Offset;
            }
            auto HitStruct = FindStruct("HitResult");
            ImpactOffset = HitStruct ? HitStruct->GetOffset("ImpactPoint") : (uint32)-1;
            ActorOffset = HitStruct ? HitStruct->GetOffset("HitObjectHandle") : (uint32)-1;
        }
        bUsable = Function && Size > 0 && Size <= 0x400 && WorldOffset >= 0 && StartOffset >= 0 && EndOffset >= 0 && ChannelOffset >= 0 && IgnoreOffset >= 0 && HitOffset >= 0 &&
                  IgnoreSelfOffset >= 0 && ReturnOffset >= 0 && ImpactOffset != (uint32)-1;
        BotLog("[Bots] Line traces %s.\n", bUsable ? "work: bots can see obstacles and the ground" : "are missing on this build: bots steer and drop without them");
    }
    if (!bUsable)
        return false;

    alignas(16) uint8 Params[0x400];
    memset(Params, 0, Size);
    *(UObject**)(Params + WorldOffset) = Ignore ? (UObject*)Ignore : (UObject*)UWorld::GetWorld();
    memcpy(Params + StartOffset, &Start, sizeof(FVector));
    memcpy(Params + EndOffset, &End, sizeof(FVector));
    Params[ChannelOffset] = 0;
    TArray<AActor*> IgnoreList;
    if (Ignore)
        IgnoreList.Add(Ignore);
    memcpy(Params + IgnoreOffset, &IgnoreList, sizeof(IgnoreList));
    Params[IgnoreSelfOffset] = 1;

    bool bCalled = CallLineTrace(Library, Function, Params);
    IgnoreList.Free();
    if (!bCalled)
        return false;

    bool bHit = Params[ReturnOffset] != 0;
    if (bHit && OutHit)
        memcpy((void*)OutHit, Params + HitOffset + ImpactOffset, sizeof(FVector));
    if (OutActor)
        *OutActor = bHit && ActorOffset != (uint32)-1 ? (AActor*)((FWeakObjectPtr*)(Params + HitOffset + ActorOffset))->Get() : nullptr;
    return bHit;
}


static FVector AvoidObstacles(FBot& Bot, ABotPawn* Pawn, const FVector& Location, const FVector& Direction, double Time)
{
    if (Time >= Bot.NextAvoidCheckTime)
    {
        Bot.NextAvoidCheckTime = Time + 0.15;
        constexpr double Look = 220.0;
        auto Ahead = Time < Bot.AvoidUntil ? Rotate2D(Direction, Bot.AvoidYaw) : Direction;
        auto Chest = Location + FVector(0, 0, 45);

        bool bBlocked = TraceWorld(Pawn, Chest, Chest + Ahead * Look);
        if (!bBlocked && Bot.SlowTime > 0.25 && Time >= Bot.AvoidUntil)
        {
            auto Shoulder = FVector(-Ahead.Y, Ahead.X, 0) * 38.0;
            bool bRight = TraceWorld(Pawn, Chest + Shoulder, Chest + Shoulder + Ahead * 90.0);
            bool bLeft = TraceWorld(Pawn, Chest - Shoulder, Chest - Shoulder + Ahead * 90.0);
            if (bRight != bLeft)
            {
                Bot.AvoidYaw = bRight ? -50.f : 50.f;
                Bot.AvoidUntil = Time + 0.5;
                DetoursSinceStatus++;
                return Rotate2D(Direction, Bot.AvoidYaw);
            }
            bBlocked = bRight;
        }
        if (bBlocked)
        {
            FVector Near, Far;
            auto Feet = Location - FVector(0, 0, 90);
            if (TraceWorld(Pawn, Feet + Ahead * 100.0 + FVector(0, 0, 280), Feet + Ahead * 100.0 - FVector(0, 0, 60), &Near) &&
                TraceWorld(Pawn, Feet + Ahead * 200.0 + FVector(0, 0, 280), Feet + Ahead * 200.0 - FVector(0, 0, 60), &Far))
            {
                double Rise = Near.Z - Feet.Z, Rise2 = Far.Z - Near.Z;
                if (Rise > 5.0 && Rise < 110.0 && Rise2 > 25.0 && Rise2 < 110.0)
                    bBlocked = false;
            }
        }
        else if (FConfiguration::bBotsBuildFights && FConfiguration::bBotsBuild && Bot.State == EBotState::Playing && Bot.Mats >= 10.f && Time >= Bot.NextLedgeTime)
        {
            auto Edge = Location + Ahead * 160.0;
            if (!TraceWorld(Pawn, Edge, Edge - FVector(0, 0, 1000)))
            {
                Bot.NextLedgeTime = Time + 0.4;
                int32 Side = SideToward(FVector(0, 0, 0), Ahead);
                auto Below = TileAt(nullptr, Location) + SideDirection(Side) * BuildTileSize - FVector(0, 0, BuildFloorHeight);
                PlaceRamp(Bot, GetWeak<ABotController>(Bot.Controller), Below, (Side + 2) & 3);
            }
        }

        if (bBlocked)
        {
            if (Bot.AvoidSide == 0.f || Time > Bot.AvoidSideUntil)
                Bot.AvoidSide = RandInt(0, 1) ? 1.f : -1.f;
            Bot.AvoidSideUntil = Time + 5.0;
            float Side = Bot.AvoidSide;
            const float Angles[] = { 40.f * Side, 75.f * Side, 105.f * Side, -40.f * Side, -75.f * Side, -105.f * Side };
            bool bFound = false;
            for (auto Angle : Angles)
            {
                if (!TraceWorld(Pawn, Chest, Chest + Rotate2D(Direction, Angle) * (Look * 1.4)))
                {
                    Bot.AvoidYaw = Angle;
                    Bot.AvoidUntil = Time + 1.0;
                    bFound = true;
                    break;
                }
            }
            if (bFound)
                DetoursSinceStatus++;
            else
            {
                Pawn->Jump();
                HopsSinceStatus++;
            }
        }
        else
        {
            auto Probe = Location + Ahead * 90.0;
            FVector Ground;
            if (TraceWorld(Pawn, Probe + FVector(0, 0, 100), Probe - FVector(0, 0, 250), &Ground))
            {
                double Rise = Ground.Z - (Location.Z - 90.0);
                if (Rise > 55.0 && Rise < 170.0)
                {
                    Pawn->Jump();
                    HopsSinceStatus++;
                }
            }
            if (Time >= Bot.AvoidUntil)
                Bot.AvoidYaw = 0.f;
        }
    }
    return Time < Bot.AvoidUntil ? Rotate2D(Direction, Bot.AvoidYaw) : Direction;
}

// Sprint and stamina

static UObject* GetMovementSet(FBot& Bot)
{
    if (auto Set = (UObject*)Bot.MovementSet.Get())
        return Set;

    auto PlayerState = GetWeak<AFortPlayerStateAthena>(Bot.PlayerState);
    auto AbilitySystem = PlayerState ? (UObject*)PlayerState->AbilitySystemComponent : nullptr;
    auto SpawnedOffset = AbilitySystem ? AbilitySystem->GetOffset("SpawnedAttributes") : -1;
    if (SpawnedOffset == -1)
        return nullptr;

    static auto MovementSetClass = FindClass("FortMovementSet");
    for (auto& Set : *(TArray<UObject*>*)(__int64(AbilitySystem) + SpawnedOffset))
        if (Set && MovementSetClass && Set->IsA(MovementSetClass))
        {
            Bot.MovementSet = FWeakObjectPtr(Set);
            return Set;
        }
    return nullptr;
}

static float* AttributeValue(UObject* Set, const char* Name, bool bBase)
{
    auto Offset = Set ? Set->GetOffset(Name) : -1;
    return Offset == -1 ? nullptr : (float*)(__int64(Set) + Offset + (bBase ? 8 : 12));
}

enum class ESpeedMethod : int32
{
    RunSpeed,
    SpeedMultiplier,
    PawnMultiplier,
    Num
};
static ESpeedMethod SpeedMethod = ESpeedMethod::RunSpeed;

static void ApplyBotSpeed(FBot& Bot, ABotPawn* Pawn, int32 Mode)
{
    float Wanted = 0.f;
    if (auto Set = GetMovementSet(Bot))
    {
        auto Sprint = AttributeValue(Set, "SprintSpeed", false);
        if (Bot.BaseSprintSpeed < 0.f)
        {
            auto Base = AttributeValue(Set, "SprintSpeed", true);
            auto Run = AttributeValue(Set, "RunSpeed", true);
            Bot.BaseSprintSpeed = Base && *Base > 100.f && *Base < 3000.f ? *Base : 0.f;
            Bot.BaseRunSpeed = Run && *Run > 100.f && *Run < 3000.f ? *Run : 0.f;
            static bool bLogged = false;
            if (!bLogged)
            {
                bLogged = true;
                auto Walk = AttributeValue(Set, "WalkSpeed", true);
                BotLog("[Bots] Movement speeds: walk %.0f, run %.0f, sprint %.0f (tactical sprint = sprint x %.2f)\n", Walk ? *Walk : -1.f, Bot.BaseRunSpeed, Bot.BaseSprintSpeed,
                       FConfiguration::BotTacticalSprintSpeed);
            }
        }
        if (Sprint && Bot.BaseSprintSpeed > 0.f)
        {
            Wanted = Bot.BaseSprintSpeed * (Mode == 2 ? FConfiguration::BotTacticalSprintSpeed : 1.f);
            *Sprint = Wanted;

            if (Bot.BaseRunSpeed > 0.f)
            {
                float Goal = Mode == 0 ? Bot.BaseRunSpeed : Wanted;
                if (auto Run = AttributeValue(Set, "RunSpeed", false))
                    *Run = SpeedMethod == ESpeedMethod::RunSpeed ? Goal : Bot.BaseRunSpeed;
                if (SpeedMethod == ESpeedMethod::SpeedMultiplier)
                {
                    if (auto Multiplier = AttributeValue(Set, "SpeedMultiplier", false))
                        *Multiplier = Goal / Bot.BaseRunSpeed;
                }
                else if (SpeedMethod == ESpeedMethod::PawnMultiplier && Bot.SpeedMode != Mode)
                    Pawn->SetMovementSpeedMultiplier(Goal / Bot.BaseRunSpeed);
            }
        }
    }

    static auto MaxWalkSpeedOffset = Pawn->CharacterMovement ? Pawn->CharacterMovement->GetOffset("MaxWalkSpeed") : -1;
    if (MaxWalkSpeedOffset != -1)
    {
        auto& MaxWalkSpeed = *(float*)(__int64(Pawn->CharacterMovement) + MaxWalkSpeedOffset);
        if (Mode == 2 && Wanted > 0.f && MaxWalkSpeed > 100.f && MaxWalkSpeed < Wanted)
        {
            if (Bot.SavedMaxWalkSpeed < 0.f)
                Bot.SavedMaxWalkSpeed = MaxWalkSpeed;
            MaxWalkSpeed = Wanted;
        }
        else if (Mode != 2 && Bot.SavedMaxWalkSpeed > 0.f)
        {
            MaxWalkSpeed = Bot.SavedMaxWalkSpeed;
            Bot.SavedMaxWalkSpeed = -1.f;
        }
    }
    Bot.SpeedMode = Mode;
}

static void TickSpeedCheck(double Time)
{
    static double NextSample = 0, WindowEnd = 0, Fastest = 0;
    static int32 Samples = 0, Fast = 0;
    static bool bDone = false;
    if (bDone || Time < NextSample)
        return;
    NextSample = Time + 0.5;
    if (WindowEnd == 0)
        WindowEnd = Time + 12.0;

    float Run = 0.f;
    for (auto& Bot : AllBots)
    {
        auto Pawn = GetWeak<ABotPawn>(Bot.Pawn);
        if (Bot.State != EBotState::Playing || Bot.SpeedMode < 1 || !Pawn || !Pawn->CharacterMovement || Bot.BaseRunSpeed <= 0.f)
            continue;
        Run = Bot.BaseRunSpeed;
        auto Velocity = Pawn->CharacterMovement->Velocity;
        Velocity.Z = 0;
        double Speed = Velocity.Magnitude();
        if (Speed < 200.0)
            continue;
        Samples++;
        Fast += Speed > Run * 1.1;
        Fastest = (std::max)(Fastest, Speed);
    }
    if (Time < WindowEnd || Samples < 30 || Run <= 0.f)
        return;

    static const char* Names[] = { "run speed", "speed multiplier", "pawn multiplier" };
    bool bWorks = Fast * 5 > Samples;
    BotLog("[Bots] Sprint check (%s): %d of %d sprinting bots are faster than %.0f, top speed %.0f -> %s\n", Names[(int32)SpeedMethod], Fast, Samples, Run, Fastest,
           bWorks ? "works" : (int32)SpeedMethod + 1 < (int32)ESpeedMethod::Num ? "doesn't, trying the next way" : "doesn't, no other way left");
    bDone = bWorks || (int32)SpeedMethod + 1 >= (int32)ESpeedMethod::Num;
    if (!bDone)
    {
        for (auto& Bot : AllBots)
            if (auto Set = GetMovementSet(Bot))
                if (auto Multiplier = AttributeValue(Set, "SpeedMultiplier", false); Multiplier && SpeedMethod == ESpeedMethod::SpeedMultiplier)
                    *Multiplier = 1.f;
        SpeedMethod = (ESpeedMethod)((int32)SpeedMethod + 1);
        for (auto& Bot : AllBots)
            Bot.SpeedMode = -1;
    }
    Samples = Fast = 0;
    Fastest = 0;
    WindowEnd = Time + 12.0;
}

static void SetTacticalSprint(FBot& Bot, ABotPawn* Pawn, bool bSprint)
{
    auto Time = Now();
    double Delta = Bot.LastStaminaTime > 0 ? std::clamp(Time - Bot.LastStaminaTime, 0.0, 0.25) : 0.0;
    Bot.LastStaminaTime = Time;

    bool bTactical = bSprint && Bot.bWantTactical && FConfiguration::bBotTacticalSprint && !Bot.bExhausted;
    if (bTactical)
    {
        Bot.Stamina -= (float)(Delta / (std::max)(0.5f, FConfiguration::BotTacticalSprintTime));
        Bot.LastTacticalTime = Time;
        if (Bot.Stamina <= 0.f)
        {
            Bot.Stamina = 0.f;
            Bot.bExhausted = true;
            bTactical = false;
        }
    }
    else if (Time - Bot.LastTacticalTime > Bot.StaminaRegenDelay)
    {
        Bot.Stamina = (std::min)(1.f, Bot.Stamina + (float)(Delta / (std::max)(0.5f, FConfiguration::BotStaminaRegenTime)));
        if (Bot.Stamina >= 0.35f)
            Bot.bExhausted = false;
    }

    SetMovementStyle(Bot, Pawn, bSprint);
    int32 Mode = bTactical ? 2 : bSprint ? 1 : 0;
    if (Mode != Bot.SpeedMode || Mode > 0)
        ApplyBotSpeed(Bot, Pawn, Mode);

    if (Bot.bTacticalSprinting == bTactical)
        return;
    Bot.bTacticalSprinting = bTactical;
    if (Pawn->HasbIsTacticalSprinting())
    {
        Pawn->bIsTacticalSprinting = bTactical;
        Pawn->OnRep_IsTacticalSprinting();
    }
}

static void SetCrouch(FBot& Bot, ABotPawn* Pawn, bool bCrouch)
{
    if (Bot.bCrouched == bCrouch)
        return;
    Bot.bCrouched = bCrouch;
    if (bCrouch)
        Pawn->Crouch(false);
    else
        Pawn->UnCrouch(false);
}

static void TickWeaponSwitch(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, double Distance, double Time)
{
    if (!FConfiguration::bBotWeaponSwitch || Time < Bot.NextWeaponCheckTime || Time < Bot.NextWeaponSwitchTime)
        return;
    Bot.NextWeaponCheckTime = Time + 0.25;

    auto Weapon = (AFortWeapon*)Pawn->CurrentWeapon;
    bool bCombo = Time < Bot.ComboUntil;
    int32 BestScore = 0;
    auto Best = PickWeapon(Controller, Distance, bCombo, &BestScore);
    if (!Best || (Weapon && SameGuid(Best->ItemGuid, Weapon->ItemEntryGuid)))
        return;

    auto CurrentKind = Weapon && IsGun(Weapon->WeaponData) ? ClassifyItem(Weapon->WeaponData) : EItemKind::None;
    int32 CurrentScore = bCombo && CurrentKind == EItemKind::Shotgun ? 1 : WeaponScore(CurrentKind, Distance);
    if (BestScore < CurrentScore + 15)
        return;

    StopFiring(Bot, Pawn);
    EquipEntry(Pawn, Best);
    SwitchesSinceStatus++;
    Bot.NextWeaponSwitchTime = Time + SkillProfiles[(int)Bot.Skill].SwitchDelay * RandRange(0.8f, 1.3f);
    Bot.NextFireToggleTime = (std::max)(Bot.NextFireToggleTime, Time + 0.3);
}

struct FHealInfo
{
    float Duration;
    float Health, HealthCap;
    float Shield, ShieldCap;
};

static FHealInfo GetHealInfo(const UFortItemDefinition* Item)
{
    auto Name = LowerName(Item);
    if (NameHas(Name, { "shieldsmall" }))
        return { 2.f, 0.f, 0.f, 25.f, 50.f };
    if (NameHas(Name, { "shields" }))
        return { 5.f, 0.f, 0.f, 50.f, 100.f };
    if (NameHas(Name, { "medkit" }))
        return { 10.f, 100.f, 100.f, 0.f, 0.f };
    if (NameHas(Name, { "bandage" }))
        return { 3.5f, 15.f, 75.f, 0.f, 0.f };
    if (NameHas(Name, { "purplestuff", "slurp" }))
        return { 2.f, 50.f, 100.f, 25.f, 100.f };
    if (NameHas(Name, { "chillbronco" }))
        return { 1.f, 20.f, 100.f, 20.f, 100.f };
    if (NameHas(Name, { "healspray" }))
        return { 5.f, 45.f, 100.f, 0.f, 0.f };
    if (NameHas(Name, { "flopper" }))
        return { 1.5f, 40.f, 100.f, 0.f, 0.f };
    if (NameHas(Name, { "shield" }))
        return { 3.f, 0.f, 0.f, 35.f, 100.f };
    return { 3.f, 25.f, 100.f, 0.f, 0.f };
}

static float HealGain(const FHealInfo& Info, float Health, float Shield)
{
    float Gain = 0.f;
    if (Info.Health > 0.f && Health < Info.HealthCap)
        Gain += (std::min)(Info.Health, Info.HealthCap - Health);
    if (Info.Shield > 0.f && Shield < Info.ShieldCap)
        Gain += (std::min)(Info.Shield, Info.ShieldCap - Shield);
    return Gain;
}

static void EndHeal(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, bool bCompleted, double Time)
{
    if (Bot.bHealFired)
        Pawn->PawnStopFire((uint8)0);

    if (bCompleted && Bot.HealItem)
    {
        auto Info = GetHealInfo(Bot.HealItem);
        float Health = Pawn->GetHealth(), Shield = Pawn->GetShield();
        float NewHealth = (std::min)(Info.HealthCap, Bot.HealStartHealth + Info.Health);
        float NewShield = (std::min)(Info.ShieldCap, Bot.HealStartShield + Info.Shield);
        if (Info.Health > 0.f && NewHealth > Health)
            Pawn->SetHealth(NewHealth);
        if (Info.Shield > 0.f && NewShield > Shield)
            Pawn->SetShield(NewShield);
        RemoveBotItem(Controller, Bot.HealGuid, 1);
        HealsSinceStatus++;
    }

    Bot.bHealing = false;
    Bot.bHealFired = false;
    Bot.HealItem = nullptr;
    if (auto Weapon = PickWeapon(Controller, 2000.0))
        EquipEntry(Pawn, Weapon);
    Bot.NextHealCheckTime = Time + (bCompleted ? 0.4 : 3.0);
}

static bool TickHeal(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, AActor* Threat, double ThreatDistance, double Time)
{
    if (!FConfiguration::bBotsHeal)
        return false;
    auto& Profile = SkillProfiles[(int)Bot.Skill];

    if (Bot.bHealing)
    {
        bool bShot = Threat && ThreatDistance < 1200.0 && Time - Bot.LastDamageTime < 1.0;
        bool bRushed = FConfiguration::bBotTactics && Threat && ThreatDistance < 600.0 && !Bot.bBoxed;
        if (Bot.Skill != EBotSkill::Beginner && (bShot || bRushed) && Bot.HealEnd - Time > 0.5)
        {
            EndHeal(Bot, Controller, Pawn, false, Time);
            return false;
        }
        if (!Bot.bHealFired && Time >= Bot.HealFireTime)
        {
            Pawn->PawnStartFire((uint8)0);
            Bot.bHealFired = true;
        }
        if (Time >= Bot.HealEnd)
        {
            EndHeal(Bot, Controller, Pawn, true, Time);
            return false;
        }
        Bot.bHasMoveGoal = false;
        return true;
    }

    if (Time < Bot.NextHealCheckTime)
        return false;
    Bot.NextHealCheckTime = Time + 0.5;

    float Health = Pawn->GetHealth(), Shield = Pawn->GetShield();
    if (Health >= Profile.HealHealthBelow && Shield >= Profile.HealShieldBelow)
        return false;

    bool bSafe = (!Threat || ThreatDistance > Profile.HealSafeDistance) && Time - Bot.LastDamageTime > (Bot.Skill == EBotSkill::Strong ? 1.5 : 2.5);
    bSafe |= Bot.bBoxed && Time - Bot.LastDamageTime > 0.6;
    if (!bSafe && !(Bot.Skill == EBotSkill::Beginner && RandInt(0, 5) == 0))
        return false;

    auto Inventory = Controller->Inventory;
    if (!Inventory)
        return false;

    FFortItemEntry* Best = nullptr;
    float BestGain = 9.f;
    for (int i = 0; i < Inventory->Inventory.ReplicatedEntries.Num(); i++)
    {
        auto& Entry = Inventory->Inventory.ReplicatedEntries.Get(i, FFortItemEntry::Size());
        if (Entry.Count <= 0 || !IsHealItem(Entry.ItemDefinition))
            continue;
        auto Info = GetHealInfo(Entry.ItemDefinition);
        float Gain = HealGain(Info, Health, Shield) - Info.Duration * 0.5f;
        if (Gain > BestGain)
        {
            BestGain = Gain;
            Best = &Entry;
        }
    }
    if (!Best)
        return false;

    StopFiring(Bot, Pawn);
    Bot.bHealing = true;
    Bot.bHealFired = false;
    Bot.HealItem = Best->ItemDefinition;
    Bot.HealGuid = Best->ItemGuid;
    Bot.HealStartHealth = Health;
    Bot.HealStartShield = Shield;
    Bot.HealFireTime = Time + 0.35;
    Bot.HealEnd = Bot.HealFireTime + GetHealInfo(Bot.HealItem).Duration;
    Bot.bHasMoveGoal = false;
    EquipEntry(Pawn, Best);
    return true;
}

// Combat
static int32 AnglesSinceStatus = 0, PushesSinceStatus = 0, DisengagesSinceStatus = 0;
static bool IsPushing(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, ABotPawn* Target, double Distance, float Aggression, double Time);

static AActor* FindEnemy(AFortGameMode* GameMode, FBot& Bot, ABotController* Controller, ABotPawn* Pawn, double Range)
{
    auto MyState = GetWeak<AFortPlayerStateAthena>(Bot.PlayerState);
    auto MyTeam = MyState ? MyState->TeamIndex : 255;
    auto Location = Pawn->K2_GetActorLocation();

    AActor* Best = nullptr;
    double BestScore = Range;
    auto Current = GetWeak(Bot.Target);
    auto Attacker = Now() - Bot.LastDamageTime < 3.0 ? GetWeak<ABotController>(Bot.LastAttacker) : nullptr;
    auto AttackerPawn = Attacker ? (AActor*)Attacker->Pawn : nullptr;
    bool bAlert = Bot.Role && (Now() < Bot.SearchUntil || Now() - Bot.LastDamageTime < 5.0);
    auto Facing = Bot.Role ? RotatorToDirection(Pawn->K2_GetActorRotation()) : FVector();

    auto Consider = [&](ABotPawn* Other, AFortPlayerStateAthena* OtherState) {
        if (!Other || Other == Pawn || IsPawnDead(Other) || (OtherState && OtherState->TeamIndex == MyTeam))
            return;
        if (Other->HasbIsSkydiving() && Other->bIsSkydiving)
            return;
        auto Distance = (Other->K2_GetActorLocation() - Location).Magnitude();
        if (Distance >= Range)
            return;
        if (Bot.Role && Distance > 900.0 && !bAlert)
        {
            auto Toward = (Other->K2_GetActorLocation() - Location) / Distance;
            if (Toward.X * Facing.X + Toward.Y * Facing.Y < 0.25)
                return;
        }
        double Score = Distance;
        if (FConfiguration::bBotTactics)
        {
            if (Other == AttackerPawn)
                Score *= 0.6;
            if (Other == Current)
                Score *= 0.75;
            if (Other->GetShield() <= 0.f)
                Score *= 0.85;
        }
        if (Score < BestScore && Controller->LineOfSightTo(Other, FVector(), false))
        {
            BestScore = Score;
            Best = Other;
        }
    };

    for (auto& Player : GameMode->AlivePlayers)
    {
        auto PlayerController = (AFortPlayerControllerAthena*)Player;
        if (PlayerController)
            Consider((ABotPawn*)PlayerController->MyFortPawn, PlayerController->PlayerState);
    }

    for (auto& Other : AllBots)
        if (Other.State == EBotState::Playing && !(Bot.Role && Other.Role))
            Consider(GetWeak<ABotPawn>(Other.Pawn), GetWeak<AFortPlayerStateAthena>(Other.PlayerState));

    return Best;
}

static void StopFiring(FBot& Bot, ABotPawn* Pawn)
{
    if (Bot.bFiring)
        Pawn->PawnStopFire((uint8)0);
    Bot.bFiring = false;
}

static bool TickCombat(AFortGameMode* GameMode, FBot& Bot, ABotController* Controller, ABotPawn* Pawn, double Time)
{
    auto& Profile = SkillProfiles[(int)Bot.Skill];

    if (Time >= Bot.NextTargetSearchTime)
    {
        Bot.NextTargetSearchTime = Time + 0.5;
        auto OldTarget = GetWeak(Bot.Target);
        auto NewTarget = FindEnemy(GameMode, Bot, Controller, Pawn, Bot.Role ? (double)FConfiguration::BossSight : HasRangedWeapon(Controller) ? 7000.0 : 2500.0);
        Bot.Target = FWeakObjectPtr(NewTarget);

        if (NewTarget && NewTarget != OldTarget)
        {
            Bot.AggroTime = Time;
            Bot.bAggroWallPending = true;

            StopFiring(Bot, Pawn);
            Bot.FightStart = Time;
            Bot.NextAngleTime = Time + RandRange(4.f, 8.f);
            Bot.AngleUntil = 0;
            Bot.NextFireToggleTime = Time + RandRange(Profile.ReactionMin, Profile.ReactionMax) + (Mistake(Bot, 0.5f) ? RandRange(0.3f, 0.9f) : 0.f);
            Bot.StrafeDirection = RandInt(0, 1) ? 1.f : -1.f;
        }
    }

    auto Target = GetWeak<ABotPawn>(Bot.Target);
    if (!Target || IsPawnDead(Target))
    {
        Bot.Target = FWeakObjectPtr();
        StopFiring(Bot, Pawn);
        return false;
    }

    auto Location = Pawn->K2_GetActorLocation();
    auto TargetLocation = Target->K2_GetActorLocation();
    auto ToTarget = TargetLocation - Location;
    double Distance = ToTarget.Magnitude();
    auto Forward = FVector(ToTarget.X, ToTarget.Y, 0);
    if (Forward.Magnitude() > 1.0)
        Forward = Forward / Forward.Magnitude();

    if (Profile.bRetreatsToHeal && FConfiguration::bBotsHeal && Distance > 500.0 && Distance < Profile.HealSafeDistance &&
        Pawn->GetHealth() + Pawn->GetShield() < 25.f + 45.f * Bot.Traits.Caution && CountHeals(Controller) > 0)
    {
        Bot.bWantTactical = true;
        StopFiring(Bot, Pawn);
        SetCrouch(Bot, Pawn, false);
        if (Time >= Bot.RetreatUntil)
        {
            Bot.RetreatUntil = Time + 1.0;
            auto Side = FVector(-Forward.Y, Forward.X, 0) * (RandInt(0, 1) ? 1.0 : -1.0);
            SetGoal(Bot, Location - Forward * 1500.0 + Side * 600.0, Time);
        }
        Bot.bRetreating = true;
        Bot.bWantSprint = true;
        return true;
    }

    TickWeaponSwitch(Bot, Controller, Pawn, Distance, Time);

    auto Weapon = (AFortWeapon*)Pawn->CurrentWeapon;
    auto Kind = Weapon && IsGun(Weapon->WeaponData) ? ClassifyItem(Weapon->WeaponData) : EItemKind::None;
    bool bGun = Kind != EItemKind::None;

    if (Time >= Bot.NextAimErrorTime)
    {
        float Error = (1.f - FConfiguration::BotAccuracy) * FConfiguration::BotMaxAimError * Profile.AimErrorScale;
        if (Time - Bot.LastDamageTime < 1.0 && Mistake(Bot, 0.6f))
            Error *= 2.f;
        Bot.AimErrorPitch = RandRange(-Error, Error) * 0.5f;
        Bot.AimErrorYaw = RandRange(-Error, Error);
        Bot.NextAimErrorTime = Time + 0.3;
    }
    auto Aim = LookAt(Location + FVector(0, 0, 60), TargetLocation + FVector(0, 0, 40));
    Aim.Pitch = Aim.Pitch + Bot.AimErrorPitch;
    Aim.Yaw = Aim.Yaw + Bot.AimErrorYaw;
    Controller->SetControlRotation(Aim);

    double MaxRange = 250.0, Ideal = 120.0;
    switch (Kind)
    {
    case EItemKind::Shotgun: MaxRange = 1500.0; Ideal = 350.0; break;
    case EItemKind::SMG: MaxRange = 3500.0; Ideal = 800.0; break;
    case EItemKind::Pistol: MaxRange = 3500.0; Ideal = 1000.0; break;
    case EItemKind::AR: MaxRange = 6000.0; Ideal = 1500.0; break;
    case EItemKind::Sniper: MaxRange = 15000.0; Ideal = 3000.0; break;
    case EItemKind::Explosive: MaxRange = 5000.0; Ideal = 2000.0; break;
    case EItemKind::OtherGun: MaxRange = 6000.0; Ideal = 1200.0; break;
    default: break;
    }
    float Aggression = AggressionAgainst(Bot, Target);
    Ideal *= 1.3 - 0.6 * Aggression;
    bool bPush = IsPushing(Bot, Controller, Pawn, Target, Distance, Aggression, Time);
    if (bPush)
        Ideal = (std::min)(Ideal, 350.0);

    bool bInRange = Distance < MaxRange;
    if (bInRange && Time >= Bot.NextFireToggleTime)
    {
        if (Bot.bFiring)
        {
            StopFiring(Bot, Pawn);
            Bot.NextFireToggleTime = Time + RandRange(0.15f, 0.5f);

            if (Profile.bShotgunCombo && Kind == EItemKind::Shotgun && Distance < 800.0 && RandInt(0, 1) == 0)
            {
                Bot.ComboUntil = Time + 1.2;
                Bot.NextWeaponSwitchTime = 0;
                Bot.NextWeaponCheckTime = 0;
            }
        }
        else
        {
            Pawn->PawnStartFire((uint8)0);
            Bot.bFiring = true;
            MakeNoise(Location, ENoise::Shot, Pawn);
            bool bSingleShot = Kind == EItemKind::Shotgun || Kind == EItemKind::Sniper;
            Bot.NextFireToggleTime = Time + (bSingleShot ? RandRange(0.2f, 0.4f) : RandRange(0.4f, 1.2f));
        }
    }
    else if (!bInRange)
        StopFiring(Bot, Pawn);

    if (bGun && bInRange)
        TickBotShots(Bot, Controller, Pawn, Target, Distance, Time);

    if (!Bot.Role)
        TickBuilding(Bot, Controller, Pawn, Target, Distance, Time);

    if (Profile.bCrouchShoots && Time >= Bot.NextCrouchToggleTime)
    {
        Bot.NextCrouchToggleTime = Time + RandRange(0.8f, 2.f);
        SetCrouch(Bot, Pawn, bGun && bInRange && Distance > 900.0 && RandInt(0, 1) == 0);
    }

    if (Distance > Ideal + 300.0)
    {
        auto Goal = TargetLocation;
        if (Bot.Traits.Tactics > 0.6f && Distance > 900.0 && !bPush)
            Goal = Goal + FVector(-Forward.Y, Forward.X, 0) * (Bot.StrafeDirection * (std::min)(900.0, Distance * 0.4));
        SetGoal(Bot, Goal, Time);
        if (Distance > Ideal + 450.0 && (!Bot.bFiring || Kind == EItemKind::None))
        {
            SetCrouch(Bot, Pawn, false);
            Bot.bWantSprint = true;
            if (Time >= Bot.NextSprintRollTime)
            {
                Bot.NextSprintRollTime = Time + RandRange(3.f, 6.f);
                Bot.bSprintThisRun = Chance(0.55f + 0.45f * Aggression);
            }
            Bot.bWantTactical = bPush || (Distance > Ideal + 900.0 && Bot.bSprintThisRun);
        }
    }
    else if (Time < Bot.AngleUntil)
    {
        SetCrouch(Bot, Pawn, false);
        Bot.bWantSprint = !Bot.bFiring;
        if (Bot.bHasMoveGoal == false)
            Bot.AngleUntil = 0;
    }
    else if (FConfiguration::bBotTactics && Time >= Bot.NextAngleTime && Distance > 600.0 && Bot.Skill != EBotSkill::Beginner)
    {
        Bot.NextAngleTime = Time + RandRange(5.f, 9.f) * (1.4f - 0.7f * Bot.Traits.Tactics);
        if (Chance(0.25f + 0.6f * Bot.Traits.Tactics))
        {
            double Turn = RandRange(40.f, 75.f) * (Chance(0.5f) ? 1.0 : -1.0);
            SetGoal(Bot, TargetLocation - Rotate2D(Forward, Turn) * Distance, Time);
            Bot.AngleUntil = Time + RandRange(1.5f, 2.8f);
            AnglesSinceStatus++;
        }
    }
    else
    {
        if (Time >= Bot.StrafeUntil)
        {
            Bot.StrafeUntil = Time + RandRange(0.6f, 1.6f);
            Bot.StrafeDirection = RandRange(0.f, 1.f) < 0.5f ? -1.f : 1.f;
            if (RandInt(0, Time - Bot.LastDamageTime < 2.0 ? 2 : 5) == 0 && !Bot.bCrouched)
                Pawn->Jump();
        }
        Bot.bWantSprint = !Bot.bFiring && !Bot.bCrouched;
        auto Strafe = FVector(-Forward.Y, Forward.X, 0) * Bot.StrafeDirection;
        if (Distance < Ideal - 300.0)
            Strafe = Strafe - Forward;
        SetGoal(Bot, Location + Strafe * 400.0, Time);
    }

    return true;
}
// Steering

static int32 ClearedSinceStatus = 0, RampedOverSinceStatus = 0, DetourWalksSinceStatus = 0;
static bool ClearTheWay(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, const FVector& Direction, double Time)
{
    if (Bot.LobbyActivity != ELobbyActivity::None || Bot.State != EBotState::Playing || Bot.Role)
        return false;

    auto Tile = TileAt(Controller, Pawn->K2_GetActorLocation());
    int32 Side = SideToward(FVector(0, 0, 0), Direction);
    auto Piece = SlotPieceAt(Tile, Side);
    bool bPlayers = false;
    if (Piece)
        for (auto& Player : GetGameMode()->AlivePlayers)
            if (auto PlayerState = Player ? ((AFortPlayerControllerAthena*)Player)->PlayerState : nullptr)
                bPlayers |= PlayerState->TeamIndex == Piece->Team;
    bool bMine = Piece && IsOwnPiece(Bot, Piece);
    if (Piece && !bPlayers && bMine && Dist2D(Piece->K2_GetActorLocation(), Pawn->K2_GetActorLocation()) < 420.0)
    {
        MakeNoise(Piece->K2_GetActorLocation(), ENoise::Break, Pawn);
        Piece->K2_DestroyActor();
        ClearedSinceStatus++;
        return true;
    }

    auto Location = Pawn->K2_GetActorLocation();
    for (double Height : { 45.0, -50.0 })
    {
        AActor* Hit = nullptr;
        FVector Where;
        auto From = Location + FVector(0, 0, Height);
        if (!TraceWorld(Pawn, From, From + Direction * 190.0, &Where, &Hit) || !Hit || !Hit->IsA<ABuildingSMActor>())
            continue;
        static auto ContainerClass = FindClass("BuildingContainer");
        auto Thing = (ABuildingSMActor*)Hit;
        if ((ContainerClass && Hit->IsA(ContainerClass)) || Stations::IsUpgradeBench(Hit) || Stations::IsVendingMachine(Hit) || Thing->bDestroyed || Thing->GetHealth() <= 1.f || Thing->GetHealth() > 1200.f)
            continue;
        Bot.BreakTarget = FWeakObjectPtr(Hit);
        Bot.BreakPoint = Where;
        Bot.BreakUntil = Time + 6.0;
        return true;
    }

    if (!FConfiguration::bBotsBuild || StairAt(Tile))
        return false;
    Bot.OverTile = Tile;
    Bot.OverSide = Side;
    Bot.OverStep = 1;
    Bot.OverUntil = Time + 0.9;
    return true;
}

static bool TickObstacle(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, ABotPawn* Threat, double Time)
{
    if (auto Thing = GetWeak<ABuildingSMActor>(Bot.BreakTarget))
    {
        if (Threat || Time > Bot.BreakUntil || Thing->bDestroyed || Dist2D(Bot.BreakPoint, Pawn->K2_GetActorLocation()) > 300.0)
        {
            BreaksSinceStatus += Thing->bDestroyed;
            Bot.BreakTarget = FWeakObjectPtr();
            StopFiring(Bot, Pawn);
            if (auto Gun = PickWeapon(Controller, 1500.0, false, nullptr))
                EquipEntry(Pawn, Gun);
            return false;
        }
        if (Dist2D(Bot.BreakPoint, Pawn->K2_GetActorLocation()) > 110.0)
            WalkTo(Bot, Controller, Pawn, Bot.BreakPoint);
        SwingAt(Bot, Controller, Pawn, Thing, Bot.BreakPoint, Time);
        return true;
    }

    if (!Bot.OverStep)
        return false;
    auto Forward = SideDirection(Bot.OverSide);
    if (Bot.OverStep == 1)
    {
        TickMats(Bot, Time);
        if (WalkTo(Bot, Controller, Pawn, Bot.OverTile - Forward * 235.0) > 45.0 && Time < Bot.OverUntil)
            return true;
        bool bPlaced = PlaceRamp(Bot, Controller, Bot.OverTile, Bot.OverSide);
        Bot.OverStep = bPlaced ? 2 : 0;
        Bot.OverUntil = Time + 2.2;
        RampedOverSinceStatus += bPlaced;
        return bPlaced;
    }
    Controller->SetControlRotation(MakeRotator(15.0, Bot.OverSide * 90.0));
    auto FromMiddle = Pawn->K2_GetActorLocation() - Bot.OverTile;
    double Along = FromMiddle.X * Forward.X + FromMiddle.Y * Forward.Y;
    WalkTo(Bot, Controller, Pawn, Bot.OverTile + Forward * 450.0);
    if (Along > 200.0)
        Pawn->Jump();
    if (Along > 290.0 || Time > Bot.OverUntil)
        Bot.OverStep = 0;
    return true;
}

// Water

static bool IsSwimming(ABotPawn* Pawn, UBotMovement* Movement)
{
    if (!Movement)
        return false;
    auto Mode = ReadByteProp(Movement, "MovementMode");
    static auto InWater = Pawn->GetFunction("IsInWater");
    bool bInWater = InWater && Pawn->Call<bool>(InWater);
    static bool bLogged = false;
    if (bInWater && !bLogged)
    {
        bLogged = true;
        BotLog("[Bots] First bot in the water: movement mode %d, on the ground %d\n", Mode, Movement->IsMovingOnGround());
    }
    return Mode == 4 /* MOVE_Swimming */ || (bInWater && !Movement->IsMovingOnGround() && Mode != 3);
}

static bool TickWater(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, ABotPawn* Threat, double Time)
{
    if (!FConfiguration::bBotsBridgeWater || !FConfiguration::bBotsBuild)
        return false;
    auto Movement = (UBotMovement*)Pawn->CharacterMovement;
    auto Location = Pawn->K2_GetActorLocation();
    bool bSwimming = IsSwimming(Pawn, Movement);
    if (!bSwimming)
        Bot.SwimStart = 0;
    else if (Bot.SwimStart <= 0)
        Bot.SwimStart = Time;
    if (!bSwimming && Time > Bot.BridgeUntil)
        return false;

    TickMats(Bot, Time);
    auto Goal = Bot.bHasMoveGoal ? Bot.MoveGoal : Threat ? Threat->K2_GetActorLocation() : Bot.BridgeTile + SideDirection(Bot.BridgeSide) * 3000.0;
    if (bSwimming)
    {
        if (Time - Bot.SwimStart < 0.5)
            return false;
        bool bOnRamp = Time < Bot.BridgeUntil && Dist2D(Location, Bot.BridgeTile) < 300.0;
        if (Time >= Bot.NextBridgeAt && !bOnRamp && Bot.Mats >= 20.f)
        {
            Bot.NextBridgeAt = Time + 2.5;
            Bot.BridgeSide = SideToward(Location, Goal);
            auto Tile = TileAt(Controller, Location);
            Tile.Z = floor((Location.Z - 70.0) / BuildFloorHeight) * BuildFloorHeight;
            Tile = Tile + SideDirection(Bot.BridgeSide) * BuildTileSize;
            if (PlaceRamp(Bot, Controller, Tile, Bot.BridgeSide))
            {
                Bot.BridgeTile = Tile;
                Bot.BridgeZ = Tile.Z + BuildFloorHeight;
                Bot.BridgeUntil = Time + 8.0;
                PlaceSlot(Bot, Controller, Tile + SideDirection(Bot.BridgeSide) * BuildTileSize + FVector(0, 0, BuildFloorHeight), SlotFloor);
                BridgesSinceStatus++;
            }
        }
        if (Time >= Bot.BridgeUntil)
            return false;
        auto Forward = SideDirection(Bot.BridgeSide);
        auto FromMiddle = Location - Bot.BridgeTile;
        double Along = FromMiddle.X * Forward.X + FromMiddle.Y * Forward.Y, Across = fabs(FromMiddle.X * Forward.Y) + fabs(FromMiddle.Y * Forward.X);
        double Surface = Bot.BridgeTile.Z + (Along + 256.0) * 0.75;
        if (Along > -230.0 && Along < 256.0 && Across < 230.0 && Surface > Location.Z - 90.0 && Surface < Location.Z + 60.0)
        {
            Pawn->K2_SetActorLocation(FVector(Location.X, Location.Y, Surface + 110.0), false, nullptr, true);
            Movement->SetMovementMode((uint8)1 /* MOVE_Walking */, (uint8)0);
        }
        Controller->SetControlRotation(MakeRotator(0, Bot.BridgeSide * 90.0));
        WalkTo(Bot, Controller, Pawn, Bot.BridgeTile + Forward * 400.0);
        return true;
    }

    double Feet = Location.Z - 90.0;
    auto Tile = TileAt(Controller, Location);
    bool bAtTop = fabs(Feet - Bot.BridgeZ) < 70.0;
    if (bAtTop)
        Tile.Z = Bot.BridgeZ;
    bool bOnRamp = Dist2D(Location, Bot.BridgeTile) < 300.0 && !bAtTop;
    if (!bOnRamp && !bAtTop)
    {
        Bot.BridgeUntil = 0;
        return false;
    }
    if (!bOnRamp)
        Bot.BridgeSide = SideToward(Location, Goal);
    auto Forward = SideDirection(Bot.BridgeSide);
    auto Next = Tile + Forward * BuildTileSize;
    if (!bOnRamp)
    {
        auto Edge = Location + Forward * 330.0;
        FVector Ground;
        bool bFloor = SlotPieceAt(Next, SlotFloor) != nullptr;
        if (!bFloor && TraceWorld(Pawn, Edge + FVector(0, 0, 60.0), Edge - FVector(0, 0, 330.0), &Ground))
        {
            Bot.BridgeUntil = 0;
            return false;
        }
        if (!bFloor && Time >= Bot.NextBridgeAt)
        {
            Bot.NextBridgeAt = Time + 0.12;
            if (Bot.Mats < 10.f || !PlaceSlot(Bot, Controller, Next, SlotFloor))
            {
                if (Bot.Mats >= 10.f)
                    Bot.BridgeUntil = 0;
                return false;
            }
        }
        Bot.BridgeUntil = Time + 4.0;
    }
    if (!MoveFight(Bot, Controller, Pawn, Threat, Time))
        Controller->SetControlRotation(MakeRotator(0, Bot.BridgeSide * 90.0));
    WalkTo(Bot, Controller, Pawn, bOnRamp ? Bot.BridgeTile + Forward * 500.0 : FVector(Next.X, Next.Y, Location.Z));
    return true;
}

// Reactions to damage
static void ReactToHit(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, ABotPawn* Threat, double Time)
{
    if (!FConfiguration::bBotsDodge || Time < Bot.NextDodgeRoll || Bot.bBoxed || Bot.Move != (uint8)EBuildMove::None)
        return;
    Bot.NextDodgeRoll = Time + RandRange(0.8f, 1.5f) * (1.5f - 0.6f * Bot.Traits.Mechanics);
    auto Location = Pawn->K2_GetActorLocation();
    auto Shooter = Threat;
    if (auto Attacker = GetWeak<ABotController>(Bot.LastAttacker); !Shooter && Attacker)
        Shooter = (ABotPawn*)Attacker->Pawn;
    if (!Shooter && Time - Bot.LastHeardTime < 1.5)
        Shooter = GetWeak<ABotPawn>(Bot.HeardSource);

    auto Movement = (UBotMovement*)Pawn->CharacterMovement;
    bool bOnGround = Movement && Movement->IsMovingOnGround();
    if (Bot.bHealing)
        EndHeal(Bot, Controller, Pawn, false, Time);

    TickMats(Bot, Time);
    if (Shooter && bOnGround && !Bot.Role && FConfiguration::bBotsBuild && Time >= Bot.NextBuildTime && Chance((0.15f + 0.5f * Bot.Traits.Building) * (Bot.Skill == EBotSkill::Beginner ? 0.4f : 1.f)) &&
        PlaceWallToward(Bot, Controller, Pawn, Shooter))
        Bot.NextBuildTime = Time + 1.2;

    auto Toward = Shooter ? Shooter->K2_GetActorLocation() - Location : Rotate2D(FVector(1, 0, 0), RandRange(0.f, 360.f));
    Toward.Z = 0;
    if (Toward.Magnitude() > 1.0)
        Toward = Toward / Toward.Magnitude();
    double Side = Chance(0.65f) ? -Bot.StrafeDirection : Bot.StrafeDirection;
    Bot.StrafeDirection = (float)Side;
    Bot.StrafeUntil = Time + 0.8;
    Bot.DodgeDirection = FVector(-Toward.Y, Toward.X, 0) * Side + Toward * (Bot.Traits.Aggression > 0.6f ? 0.35 : -0.35);
    Bot.DodgeUntil = Time + RandRange(0.6f, 1.1f);
    if (bOnGround && Chance(0.3f + 0.35f * Bot.Traits.Mechanics))
        Pawn->Jump();
    DodgesSinceStatus++;
}

static void TickSteering(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, double Time, bool bFaceGoal)
{
    double Delta = Bot.LastMoveTime > 0 ? std::clamp(Time - Bot.LastMoveTime, 0.0, 0.1) : 0.0;
    Bot.LastMoveTime = Time;

    if (Time < Bot.ExitUntil)
    {
        if (WalkTo(Bot, Controller, Pawn, Bot.ExitPoint) > 60.0)
            return;
        Bot.ExitUntil = 0;
    }

    if (!Bot.bHasMoveGoal)
        return;

    auto Location = Pawn->K2_GetActorLocation();
    auto ToGoal = Bot.MoveGoal - Location;
    ToGoal.Z = 0;
    double Distance = ToGoal.Magnitude();
    if (Distance < 150.0)
    {
        Bot.bHasMoveGoal = false;
        return;
    }

    auto Direction = ToGoal / Distance;
    auto Movement = (UBotMovement*)Pawn->CharacterMovement;
    if (FConfiguration::bBotSmartMovement && Movement && Movement->IsMovingOnGround())
        Direction = AvoidObstacles(Bot, Pawn, Location, Direction, Time);

    if (Controller->IsMoveInputIgnored())
        Controller->ResetIgnoreMoveInput();
    if (Movement && ReadByteProp(Movement, "MovementMode") == 0 /* MOVE_None */)
        Movement->SetMovementMode((uint8)1 /* MOVE_Walking */, (uint8)0);

    Pawn->AddMovementInput(Direction, 1.f, true);
    if (bFaceGoal)
        Controller->SetControlRotation(MakeRotator(0, atan2(Direction.Y, Direction.X) * 57.29577951308232));

    if (Movement)
    {
        auto Velocity = Movement->Velocity;
        Velocity.Z = 0;
        if (Velocity.Magnitude() < 150.0)
            Bot.SlowTime += Delta;
        else
            Bot.SlowTime = 0;
    }

    if (Time >= Bot.NextStuckCheckTime)
    {
        if (Bot.NextStuckCheckTime > 0 && Dist2D(Location, Bot.LastStuckLocation) < 60.0)
        {
            Bot.StuckCount++;
            Pawn->Jump();
            if (Bot.StuckCount == 1)
            {
                Bot.AvoidSide = -Bot.AvoidSide;
                Bot.AvoidUntil = 0;
            }
            else if (Bot.StuckCount == 2)
                ClearTheWay(Bot, Controller, Pawn, Direction, Time);
            else
            {
                static int32 LoggedSpots = 0;
                if (LoggedSpots < 15 && Bot.LobbyActivity == ELobbyActivity::None)
                {
                    LoggedSpots++;
                    auto Chest = Location + FVector(0, 0, 45), Knee = Location - FVector(0, 0, 50);
                    BotLog("[Bots] Stuck at (%.0f, %.0f, %.0f) going (%.2f, %.2f): chest %s, knees %s, mode %d\n", (double)Location.X, (double)Location.Y, (double)Location.Z, (double)Direction.X,
                           (double)Direction.Y, TraceWorld(Pawn, Chest, Chest + Direction * 120.0) ? "blocked" : "clear", TraceWorld(Pawn, Knee, Knee + Direction * 120.0) ? "blocked" : "clear",
                           ReadByteProp(Movement, "MovementMode"));
                }
                DetourWalksSinceStatus++;
                float Side = RandRange(0.f, 1.f) < 0.5f ? -1.f : 1.f;
                auto Detour = Location + FVector(-Direction.Y, Direction.X, 0) * (Side * RandRange(1200.f, 2500.f)) + Direction * 400.0;
                SetGoal(Bot, Detour, Time);
                Bot.DetourUntil = Time + 3.0;
                SkipLoot(Bot, Bot.LootTarget.Get(), Time);
                Bot.LootTarget = FWeakObjectPtr();
                Bot.StuckCount = 0;
            }
        }
        else
            Bot.StuckCount = 0;

        Bot.LastStuckLocation = Location;
        Bot.NextStuckCheckTime = Time + 1.0;
    }
}

// Cosmetics

struct FAssetKey
{
    int32 Type = 0;
    int32 Name = 0;
};

static std::vector<FAssetKey> ListAssets(const wchar_t* Type, std::initializer_list<const char*> Prefixes)
{
    std::vector<FAssetKey> Result;
    auto Library = UKismetSystemLibrary::GetDefaultObj();
    auto Function = Library ? Library->GetFunction("GetPrimaryAssetIdList") : nullptr;
    if (!Function)
        return Result;

    struct
    {
        int32 Type;
        int32 Padding;
        TArray<FAssetKey> List;
    } Params{};
    Params.Type = MakeName(Type).ComparisonIndex;
    Library->ProcessEvent(Function, &Params);

    for (int i = 0; i < Params.List.Num(); i++)
    {
        auto& Key = Params.List[i];
        std::string Name = FName(Key.Name).ToString().c_str();
        std::transform(Name.begin(), Name.end(), Name.begin(), [](unsigned char c) { return (char)tolower(c); });

        bool bWanted = false;
        for (auto& Prefix : Prefixes)
            bWanted |= Name.rfind(Prefix, 0) == 0;
        for (auto& Skip : { "npc", "tbd", "invalid", "test", "placeholder", "random" })
            bWanted &= Name.find(Skip) == std::string::npos;
        if (bWanted)
            Result.push_back(Key);
    }
    Params.List.Free();

    std::shuffle(Result.begin(), Result.end(), Rng);
    return Result;
}

template <typename T>
static T* LoadAsset(const FAssetKey& Key)
{
    auto Library = UKismetSystemLibrary::GetDefaultObj();
    static auto Function = Library ? Library->GetFunction("GetSoftObjectReferenceFromPrimaryAssetId") : nullptr;
    if (!Function)
        return nullptr;

    struct
    {
        FAssetKey Key;
        alignas(8) uint8 Reference[0x28];
    } Params{};
    Params.Key = Key;
    Library->ProcessEvent(Function, &Params);
    return (T*)((TSoftObjectPtr<T>*)Params.Reference)->Get();
}

static std::vector<FAssetKey> Skins;
static size_t NextSkin = 0;
static int32 SkinnedBots = 0;

static bool ApplySkin(UAthenaCharacterItemDefinition* Character, ABotController* Controller, ABotPawn* Pawn, AFortPlayerStateAthena* PlayerState)
{
    constexpr int NumParts = 7;
    const UCustomCharacterPart* Parts[NumParts]{};
    auto AddPart = [&](const UCustomCharacterPart* Part) {
        if (Part && Part->CharacterPartType < NumParts && !Parts[Part->CharacterPartType])
            Parts[Part->CharacterPartType] = Part;
    };

    auto Hero = Character->HasHeroDefinition() ? Character->HeroDefinition : nullptr;
    if (Hero)
        for (auto& SoftSpecialization : Hero->Specializations)
            if (auto Specialization = SoftSpecialization.Get())
                for (auto& SoftPart : Specialization->CharacterParts)
                    AddPart(SoftPart.Get());
    if (Character->HasBaseCharacterParts())
        for (auto& SoftPart : Character->BaseCharacterParts)
            AddPart(SoftPart.Get());

    if (!Parts[0] || !Parts[1])
        return false;

    if (Hero)
        PlayerState->HeroType = Hero;

    static auto PawnLoadoutOffset = Pawn->GetOffset("BaseCosmeticLoadout");
    static auto ControllerLoadoutOffset = Controller->GetOffset("CosmeticLoadoutBC");
    if (FFortAthenaLoadout::HasCharacter())
    {
        if (PawnLoadoutOffset != (uint32)-1)
            ((FFortAthenaLoadout*)(__int64(Pawn) + PawnLoadoutOffset))->Character = Character;
        if (ControllerLoadoutOffset != (uint32)-1)
            ((FFortAthenaLoadout*)(__int64(Controller) + ControllerLoadoutOffset))->Character = Character;
    }

    for (int i = 0; i < NumParts; i++)
        if (Parts[i])
            Pawn->ServerChoosePart((uint8)i, Parts[i]);

    static auto DataOffset = PlayerState->GetOffset("CharacterData");
    static auto DataStruct = FindStruct("CustomCharacterData");
    static auto PartsOffset = DataStruct ? DataStruct->GetOffset("Parts") : (uint32)-1;
    static auto FlagsOffset = DataStruct ? DataStruct->GetOffset("WasPartReplicatedFlags") : (uint32)-1;
    if (DataOffset != (uint32)-1 && PartsOffset != (uint32)-1 && FlagsOffset != (uint32)-1)
    {
        auto Data = __int64(PlayerState) + DataOffset;
        auto DataParts = (const UObject**)(Data + PartsOffset);
        auto& Flags = *(uint8*)(Data + FlagsOffset);

        Flags = 0;
        for (int i = 0; i < NumParts; i++)
        {
            DataParts[i] = Parts[i];
            if (Parts[i])
                Flags |= 1 << i;
        }
        if (auto OnRep = PlayerState->GetFunction("OnRep_CharacterData"))
            PlayerState->ProcessEvent(OnRep, nullptr);
    }

    PlayerState->ForceNetUpdate();
    Pawn->ForceNetUpdate();
    return true;
}

static void GiveRandomSkin(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, AFortPlayerStateAthena* PlayerState)
{
    static bool bListed = false;
    if (!bListed)
    {
        bListed = true;
        Skins = ListAssets(L"AthenaCharacter", { "cid_", "character_" });
        BotLog("[Bots] %d outfits to pick from.\n", (int)Skins.size());
    }

    for (int Try = 0; Try < 4 && !Skins.empty(); Try++)
    {
        if (NextSkin >= Skins.size())
        {
            NextSkin = 0;
            std::shuffle(Skins.begin(), Skins.end(), Rng);
        }

        auto Key = Skins[NextSkin];
        auto Character = LoadAsset<UAthenaCharacterItemDefinition>(Key);
        bool bApplied = Character && ApplySkin(Character, Controller, Pawn, PlayerState);

        static int Logged = 0;
        if (Logged++ < 8)
            BotLog("[Bots] Outfit %s: %s\n", FName(Key.Name).ToString().c_str(), bApplied ? "applied" : Character ? "has no usable parts" : "couldn't be loaded");

        if (bApplied)
        {
            NextSkin++;
            Bot.bSkinDone = true;
            SkinnedBots++;
            return;
        }
        Skins.erase(Skins.begin() + NextSkin);
    }

    if (Skins.empty() || ++Bot.SkinTries >= 10)
        Bot.bSkinDone = true;
}

static void GuardedSkin(FBot* Bot, ABotController* Controller, ABotPawn* Pawn, AFortPlayerStateAthena* PlayerState)
{
    static int Faults = 0;
    bool bOk = true;
    GCrashGuardDepth++;
    __try
    {
        GiveRandomSkin(*Bot, Controller, Pawn, PlayerState);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        bOk = false;
    }
    GCrashGuardDepth--;

    if (!bOk)
    {
        Bot->bSkinDone = true;
        NextSkin++;
        if (Faults++ < 5)
            BotLog("[Bots] Giving a bot an outfit faulted (%d), it keeps the default look.\n", Faults);
    }
}

static void TickSkins(double Time)
{
    static double NextSkinTime = 0;
    if (!FConfiguration::bBotSkins || VersionInfo.FortniteVersion < 23 || Time < NextSkinTime)
        return;

    for (auto& Bot : AllBots)
    {
        if (Bot.bSkinDone || Bot.State == EBotState::Dead)
            continue;

        auto Controller = GetWeak<ABotController>(Bot.Controller);
        auto Pawn = GetWeak<ABotPawn>(Bot.Pawn);
        auto PlayerState = GetWeak<AFortPlayerStateAthena>(Bot.PlayerState);
        if (!Controller || !Pawn || !PlayerState)
            continue;

        GuardedSkin(&Bot, Controller, Pawn, PlayerState);
        NextSkinTime = Time + 0.15;
        return;
    }
}

// Warmup island

struct FLobbyEmote
{
    FAssetKey Key;
    UObject* Asset;
};
static std::vector<FLobbyEmote> LobbyEmotes;
static std::vector<FLobbyEmote> TauntEmotes;

static bool IsTauntEmote(const FAssetKey& Key)
{
    std::string Name = FName(Key.Name).ToString().c_str();
    std::transform(Name.begin(), Name.end(), Name.begin(), [](unsigned char c) { return (char)tolower(c); });
    for (auto& Word : { "takethel", "laugh", "_lol", "clown", "loser", "facepalm", "slowclap", "golfclap", "thumbsdown", "crybaby", "yawn" })
        if (Name.find(Word) != std::string::npos)
            return true;
    return false;
}

static void LoadLobbyEmotes(double Time)
{
    static std::vector<FAssetKey> Candidates;
    static bool bListed = false;
    static double NextLoadTime = 0;
    if (Time < NextLoadTime || LobbyEmotes.size() >= 40 || VersionInfo.FortniteVersion < 23)
        return;
    NextLoadTime = Time + 0.2;

    if (!bListed)
    {
        bListed = true;
        Candidates = ListAssets(L"AthenaDance", { "eid_" });
        auto FirstTaunt = std::stable_partition(Candidates.begin(), Candidates.end(), [](const FAssetKey& Key) { return !IsTauntEmote(Key); });
        BotLog("[Bots] %d emotes to pick from, %d of them taunts.\n", (int)Candidates.size(), (int)(Candidates.end() - FirstTaunt));
    }
    if (Candidates.empty())
        return;

    auto Key = Candidates.back();
    Candidates.pop_back();

    auto Dance = LoadAsset<UAthenaDanceItemDefinition>(Key);
    if (!Dance || (Dance->HasbMovingEmote() && Dance->bMovingEmote) || (Dance->HasbGroupEmote() && Dance->bGroupEmote))
        return;
    if (Dance->HasCustomDanceAbility() && *(int32*)(__int64(&Dance->CustomDanceAbility) + 0x10) > 0)
        return;

    Dance->AddToRoot();
    LobbyEmotes.push_back({ Key, Dance });
    if (IsTauntEmote(Key))
    {
        TauntEmotes.push_back({ Key, Dance });
        BotLog("[Bots] Taunt loaded: %s\n", FName(Key.Name).ToString().c_str());
    }
}

static void StopEmoting(FBot& Bot, ABotController* Controller)
{
    if (Bot.bEmoting)
        Controller->StopEmote();
    Bot.bEmoting = false;
}

static bool PlayRandomEmote(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, const std::vector<FLobbyEmote>& Emotes)
{
    if (Emotes.empty())
        return false;

    StopEmoting(Bot, Controller);
    auto& Emote = Emotes[RandInt(0, (int)Emotes.size() - 1)];
    auto Key = Emote.Key;
    Controller->PlayEmote(Key);
    Bot.bEmoting = true;

    static int Logged = 0;
    if (Logged++ < 5)
        BotLog("[Bots] Emote %s: %s\n", Emote.Asset->Name.ToString().c_str(), Pawn->HasLastReplicatedEmoteExecuted() && Pawn->LastReplicatedEmoteExecuted == Emote.Asset ? "playing" : "didn't start");
    return true;
}

static void SetMovementStyle(FBot& Bot, ABotPawn* Pawn, bool bSprint)
{
    static auto Offset = Pawn->GetOffset("CurrentMovementStyle");
    if (Offset == (uint32)-1)
        return;

    auto& Style = *(uint8*)(__int64(Pawn) + Offset);
    if (Bot.NormalMovementStyle == -1)
    {
        Bot.NormalMovementStyle = Style;
        static bool bLogged = false;
        if (!bLogged)
            BotLog("[Bots] Normal movement style: %d\n", Style);
        bLogged = true;
    }

    uint8 Wanted = bSprint ? 3 /* EFortMovementStyle::Sprinting */ : (uint8)Bot.NormalMovementStyle;
    if (Style != Wanted)
        Style = Wanted;
}

static void EndLobby(FBot& Bot, ABotController* Controller, ABotPawn* Pawn)
{
    if (Bot.LobbyActivity == ELobbyActivity::None)
        return;

    Bot.LobbyActivity = ELobbyActivity::None;
    Bot.bHasMoveGoal = false;
    Bot.Target = FWeakObjectPtr();
    Bot.NextTargetSearchTime = 0;
    Bot.DetourUntil = 0;
    Bot.StuckCount = 0;
    StopFiring(Bot, Pawn);
    StopEmoting(Bot, Controller);
    if (Bot.NormalMovementStyle != -1)
        SetTacticalSprint(Bot, Pawn, false);
}

static void GuardedEndLobby(FBot* Bot, ABotController* Controller, ABotPawn* Pawn)
{
    GCrashGuardDepth++;
    __try
    {
        EndLobby(*Bot, Controller, Pawn);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
    }
    GCrashGuardDepth--;
}

static void StartLobbyActivity(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, double Time)
{
    EndLobby(Bot, Controller, Pawn);

    int Weights[(int)ELobbyActivity::Num]{};
    Weights[(int)ELobbyActivity::Pickaxe] = FConfiguration::BotLobbyPickaxe;
    Weights[(int)ELobbyActivity::Sprint] = FConfiguration::BotLobbySprint;
    Weights[(int)ELobbyActivity::Run] = FConfiguration::BotLobbyRun;
    Weights[(int)ELobbyActivity::Dance] = LobbyEmotes.empty() ? 0 : FConfiguration::BotLobbyDance;
    Weights[(int)ELobbyActivity::Idle] = FConfiguration::BotLobbyIdle;

    int Total = 0;
    for (auto Weight : Weights)
        Total += (std::max)(Weight, 0);

    Bot.LobbyActivity = ELobbyActivity::Idle;
    int Roll = Total > 0 ? RandInt(0, Total - 1) : 0;
    for (int i = 0; Total > 0 && i < (int)ELobbyActivity::Num; i++)
    {
        Roll -= (std::max)(Weights[i], 0);
        if (Roll < 0)
        {
            Bot.LobbyActivity = (ELobbyActivity)i;
            break;
        }
    }

    float Duration = Bot.LobbyActivity == ELobbyActivity::Dance ? RandRange(12.f, 35.f) : Bot.LobbyActivity == ELobbyActivity::Idle ? RandRange(3.f, 7.f) : RandRange(10.f, 25.f);
    Bot.LobbyActivityEnd = Time + Duration;
    Bot.NextLobbyMoveTime = Time;
    Bot.NextLobbyJumpTime = Time + RandRange(1.f, 8.f);
    Bot.NextEmoteTime = Time + RandRange(0.2f, 1.5f);

    if (Bot.LobbyActivity == ELobbyActivity::Dance && RandInt(0, 99) < 60)
    {
        auto Location = Pawn->K2_GetActorLocation();
        for (auto& Other : AllBots)
        {
            auto OtherPawn = GetWeak<ABotPawn>(Other.Pawn);
            if (&Other == &Bot || !OtherPawn || !Other.bEmoting)
                continue;
            auto Spot = OtherPawn->K2_GetActorLocation();
            if (Dist2D(Spot, Location) > 3000.0 || fabs(Spot.Z - Location.Z) > 300.0 || RandInt(0, 2) != 0)
                continue;

            float Angle = RandRange(0.f, 6.2831853f);
            float Radius = RandRange(250.f, 450.f);
            SetGoal(Bot, Spot + FVector(cos(Angle) * Radius, sin(Angle) * Radius, 0), Time);
            break;
        }
    }
}

static AActor* PickLobbyTarget(AFortGameMode* GameMode, ABotPawn* Pawn)
{
    auto Location = Pawn->K2_GetActorLocation();

    double HumanDistance = 0;
    auto Human = FindNearestHuman(GameMode, Location, HumanDistance);
    if (Human && HumanDistance < 5000.0 && RandInt(0, 99) < 25)
        return Human;

    AActor* Pick = nullptr;
    int Seen = 0;
    for (auto& Other : AllBots)
    {
        auto OtherPawn = GetWeak<ABotPawn>(Other.Pawn);
        if (!OtherPawn || OtherPawn == Pawn || Other.State != EBotState::Playing)
            continue;
        auto Spot = OtherPawn->K2_GetActorLocation();
        if (Dist2D(Spot, Location) < 4000.0 && fabs(Spot.Z - Location.Z) < 400.0 && RandInt(0, Seen++) == 0)
            Pick = OtherPawn;
    }
    return Pick;
}

static void TickLobbyPickaxe(AFortGameMode* GameMode, FBot& Bot, ABotController* Controller, ABotPawn* Pawn, double Time)
{
    auto Location = Pawn->K2_GetActorLocation();
    auto Target = GetWeak<ABotPawn>(Bot.Target);
    if (!Target || Time >= Bot.NextTargetSearchTime)
    {
        Bot.NextTargetSearchTime = Time + RandRange(5.f, 12.f);
        Target = (ABotPawn*)PickLobbyTarget(GameMode, Pawn);
        Bot.Target = FWeakObjectPtr(Target);
    }

    if (!Target || IsPawnDead(Target))
    {
        Bot.Target = FWeakObjectPtr();
        StopFiring(Bot, Pawn);
        Bot.LobbyActivity = ELobbyActivity::Run;
        return;
    }

    auto TargetLocation = Target->K2_GetActorLocation();
    double Distance = Dist2D(Location, TargetLocation);

    if (Distance > 180.0)
    {
        if (Time >= Bot.DetourUntil)
        {
            Bot.MoveGoal = TargetLocation;
            Bot.bHasMoveGoal = true;
        }
    }
    else
        Bot.bHasMoveGoal = false;

    bool bInRange = Distance < 280.0 && fabs(TargetLocation.Z - Location.Z) < 250.0;
    if (bInRange)
        Controller->SetControlRotation(LookAt(Location + FVector(0, 0, 60), TargetLocation + FVector(0, 0, 40)));

    if (!bInRange)
        StopFiring(Bot, Pawn);
    else if (Time >= Bot.NextFireToggleTime)
    {
        if (Bot.bFiring)
        {
            StopFiring(Bot, Pawn);
            Bot.NextFireToggleTime = Time + RandRange(0.2f, 1.2f);
        }
        else
        {
            Pawn->PawnStartFire((uint8)0);
            Bot.bFiring = true;
            Bot.NextFireToggleTime = Time + RandRange(1.f, 3.5f);
        }
    }

    TickSteering(Bot, Controller, Pawn, Time, !bInRange);
}

static void TickLobbyRun(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, double Time)
{
    if (!Bot.bHasMoveGoal && Time >= Bot.NextLobbyMoveTime)
    {
        float Angle = RandRange(0.f, 6.2831853f);
        float Radius = RandRange(500.f, 3500.f);
        SetGoal(Bot, Bot.LobbyHome + FVector(cos(Angle) * Radius, sin(Angle) * Radius, 0), Time);
        Bot.NextLobbyMoveTime = Time + (RandInt(0, 99) < 35 ? RandRange(2.f, 5.f) : 0.f);
    }
    if (Bot.bHasMoveGoal && Time - Bot.MoveGoalTime > 12.0)
        Bot.bHasMoveGoal = false;

    TickSteering(Bot, Controller, Pawn, Time, true);
}

static void TickLobbyDance(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, double Time)
{
    if (Bot.bHasMoveGoal)
    {
        if (Time - Bot.MoveGoalTime > 8.0)
            Bot.bHasMoveGoal = false;
        TickSteering(Bot, Controller, Pawn, Time, true);
        return;
    }

    if (Time < Bot.NextEmoteTime)
        return;

    auto Movement = (UBotMovement*)Pawn->CharacterMovement;
    if (Movement)
    {
        auto Velocity = Movement->Velocity;
        if (Velocity.Magnitude() > 30.0 || !Movement->IsMovingOnGround())
        {
            Bot.NextEmoteTime = Time + 0.3;
            return;
        }
    }

    if (PlayRandomEmote(Bot, Controller, Pawn, LobbyEmotes))
        Bot.NextEmoteTime = Time + RandRange(6.f, 15.f);
    else
        Bot.LobbyActivityEnd = 0;
}

static void TickLobby(AFortGameMode* GameMode, FBot& Bot, ABotController* Controller, ABotPawn* Pawn, double Time)
{
    if (!Bot.bHasLobbyHome)
    {
        Bot.bHasLobbyHome = true;
        Bot.LobbyHome = Pawn->K2_GetActorLocation();
    }

    if (Bot.LobbyActivity == ELobbyActivity::None || Time >= Bot.LobbyActivityEnd)
        StartLobbyActivity(Bot, Controller, Pawn, Time);

    bool bMoves = Bot.LobbyActivity == ELobbyActivity::Pickaxe || Bot.LobbyActivity == ELobbyActivity::Sprint || Bot.LobbyActivity == ELobbyActivity::Run;
    Bot.bWantTactical = Bot.LobbyActivity == ELobbyActivity::Sprint;
    SetTacticalSprint(Bot, Pawn, Bot.LobbyActivity == ELobbyActivity::Pickaxe || Bot.LobbyActivity == ELobbyActivity::Sprint);

    if (bMoves && Time >= Bot.NextLobbyJumpTime)
    {
        Pawn->Jump();
        Bot.NextLobbyJumpTime = Time + RandRange(2.f, 10.f);
    }

    switch (Bot.LobbyActivity)
    {
    case ELobbyActivity::Pickaxe:
        TickLobbyPickaxe(GameMode, Bot, Controller, Pawn, Time);
        break;
    case ELobbyActivity::Sprint:
    case ELobbyActivity::Run:
        TickLobbyRun(Bot, Controller, Pawn, Time);
        break;
    case ELobbyActivity::Dance:
        TickLobbyDance(Bot, Controller, Pawn, Time);
        break;
    default:
        break;
    }
}

static void GuardedLoadLobbyEmotes(double Time)
{
    GCrashGuardDepth++;
    __try
    {
        LoadLobbyEmotes(Time);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
    }
    GCrashGuardDepth--;
}

// Taunts

static bool IsSafeToTaunt(const FBot& Bot, ABotPawn* Pawn, AActor* Threat, double ThreatDistance, double Time)
{
    if (Threat && ThreatDistance < 6000.0)
        return false;
    if (Time - Bot.LastDamageTime < 1.5)
        return false;
    auto Heard = GetWeak<ABotPawn>(Bot.HeardSource);
    if (Heard && !IsPawnDead(Heard) && Time - Bot.LastHeardTime < 1.0)
        return false;
    return !IsInStorm(Pawn->K2_GetActorLocation());
}

static bool IsEnemyClose(AFortGameMode* GameMode, const FBot& Bot, ABotController* Controller, ABotPawn* Pawn)
{
    constexpr double Close = 3500.0;
    auto Location = Pawn->K2_GetActorLocation();
    for (auto& Other : AllBots)
    {
        auto OtherPawn = GetWeak<ABotPawn>(Other.Pawn);
        if (&Other == &Bot || Other.State != EBotState::Playing || !OtherPawn || IsPawnDead(OtherPawn))
            continue;
        if ((OtherPawn->K2_GetActorLocation() - Location).Magnitude() < Close && Controller->LineOfSightTo(OtherPawn, FVector(), false))
            return true;
    }
    double Distance = 0;
    auto Human = FindNearestHuman(GameMode, Location, Distance);
    return Human && Distance < Close && Controller->LineOfSightTo(Human, FVector(), false);
}

static bool TickTaunt(AFortGameMode* GameMode, FBot& Bot, ABotController* Controller, ABotPawn* Pawn, AActor* Threat, double ThreatDistance, double Time)
{
    if (Bot.TauntUntil > 0)
    {
        if (Time < Bot.TauntUntil && IsSafeToTaunt(Bot, Pawn, Threat, ThreatDistance, Time))
            return true;
        StopEmoting(Bot, Controller);
        Bot.TauntUntil = 0;
        return false;
    }

    if (Bot.TauntAt <= 0 || Time < Bot.TauntAt)
        return false;
    auto Movement = (UBotMovement*)Pawn->CharacterMovement;
    if (Time > Bot.TauntAt + 4.0 || !Movement)
    {
        Bot.TauntAt = 0;
        return false;
    }
    if (Bot.bHealing || Bot.Move != (uint8)EBuildMove::None || !Movement->IsMovingOnGround() || !IsSafeToTaunt(Bot, Pawn, Threat, ThreatDistance, Time))
        return false;
    if (IsEnemyClose(GameMode, Bot, Controller, Pawn))
    {
        Bot.TauntAt = 0;
        return false;
    }

    StopFiring(Bot, Pawn);
    Bot.bHasMoveGoal = false;
    SetTacticalSprint(Bot, Pawn, false);
    SetCrouch(Bot, Pawn, false);
    auto Velocity = Movement->Velocity;
    Velocity.Z = 0;
    if (Velocity.Magnitude() > 20.0)
        return true;

    Bot.TauntAt = 0;
    bool bMock = !TauntEmotes.empty() && RandInt(0, 99) < 80;
    if (!PlayRandomEmote(Bot, Controller, Pawn, bMock ? TauntEmotes : LobbyEmotes))
        return false;
    Bot.TauntUntil = Time + RandRange(FConfiguration::BotTauntTimeMin, FConfiguration::BotTauntTimeMax);
    TauntsSinceStatus++;
    return true;
}

// Tactics

static void TickSituation(AFortGameMode* GameMode, FBot& Bot, ABotController* Controller, ABotPawn* Pawn, double Time)
{
    if (Time < Bot.NextSituationTime)
        return;
    Bot.NextSituationTime = Time + 0.6 + RandRange(0.f, 0.3f);
    Bot.SeenEnemies = 0;
    Bot.bSurrounded = false;

    auto MyState = GetWeak<AFortPlayerStateAthena>(Bot.PlayerState);
    auto MyTeam = MyState ? MyState->TeamIndex : 255;
    auto Location = Pawn->K2_GetActorLocation();
    std::vector<double> Angles;
    FVector Sum(0, 0, 0);

    auto Look = [&](ABotPawn* Other, AFortPlayerStateAthena* OtherState)
    {
        if (Angles.size() >= 5 || !Other || Other == Pawn || IsPawnDead(Other) || (OtherState && OtherState->TeamIndex == MyTeam))
            return;
        auto There = Other->K2_GetActorLocation();
        if ((There - Location).Magnitude() > 4500.0 || !Controller->LineOfSightTo(Other, FVector(), false))
            return;
        Angles.push_back(atan2(There.Y - Location.Y, There.X - Location.X) * 57.29577951308232);
        Sum = Sum + There;
    };
    for (auto& Player : GameMode->AlivePlayers)
        if (auto PlayerController = (AFortPlayerControllerAthena*)Player)
            Look((ABotPawn*)PlayerController->MyFortPawn, PlayerController->PlayerState);
    for (auto& Other : AllBots)
        if (Other.State == EBotState::Playing)
            Look(GetWeak<ABotPawn>(Other.Pawn), GetWeak<AFortPlayerStateAthena>(Other.PlayerState));

    Bot.SeenEnemies = (int32)Angles.size();
    if (Angles.empty())
        return;
    auto Center = Sum / (double)Angles.size();
    Bot.DangerCenter = Center;
    for (size_t i = 0; i < Angles.size(); i++)
        for (size_t j = i + 1; j < Angles.size(); j++)
        {
            double Between = fabs(Angles[i] - Angles[j]);
            Bot.bSurrounded |= (Between > 180.0 ? 360.0 - Between : Between) > 100.0;
        }
}

static bool IsBusy(ABotPawn* Enemy)
{
    auto Weapon = (AFortWeapon*)Enemy->CurrentWeapon;
    if (!Weapon)
        return false;
    if (Weapon->WeaponData && IsHealItem(Weapon->WeaponData))
        return true;
    static auto Offset = Weapon->GetOffset("bIsReloadingWeapon");
    return Offset != -1 && *(bool*)(__int64(Weapon) + Offset);
}

static bool IsPushing(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, ABotPawn* Target, double Distance, float Aggression, double Time)
{
    if (Time < Bot.PushUntil)
        return true;
    if (!FConfiguration::bBotTactics || Bot.Skill == EBotSkill::Beginner || Distance > 3000.0 || Time < Bot.NextPushRoll || !IsBusy(Target))
        return false;
    Bot.NextPushRoll = Time + RandRange(3.f, 5.f);
    float Health = Pawn->GetHealth() + Pawn->GetShield();
    if (Bot.SeenEnemies > 1 || Health < 40.f + 40.f * Bot.Traits.Caution || !Chance(0.25f + 0.65f * Aggression))
        return false;
    Bot.PushUntil = Time + RandRange(2.f, 3.5f);
    PushesSinceStatus++;
    return true;
}

// ODM gear
enum class EOdmPhase : uint8
{
    None,
    Aim,
    Pull,
    Fall
};
static int32 OdmUsesSinceStatus = 0, OdmChainsSinceStatus = 0, OdmNoAnchorSinceStatus = 0, OdmLandingsSinceStatus = 0;
static double OdmMetersSinceStatus = 0, OdmHeightSinceStatus = 0;

static void OdmVisuals(ABotPawn* Pawn, const FVector& Anchor, bool bOn)
{
    auto Weapon = (AFortWeapon*)Pawn->CurrentWeapon;
    if (!Weapon || ClassifyItem(Weapon->WeaponData) != EItemKind::Odm)
        return;

    static auto SwingClass = FindClass("NyxGlassWeaponComponent_Swinging");
    auto Swing = SwingClass ? (UObject*)Weapon->GetComponentByClass(SwingClass) : nullptr;
    auto Show = Swing ? Swing->GetFunction("Multicast_SetTargetingDataOnRemoteClients") : nullptr;
    if (Show)
    {
        struct
        {
            AActor *LeftActor, *RightActor;
            FVector Left, Right;
            bool bLeft, bRight, bRaycast;
            uint8 Padding[0x25];
        } Data{};
        static_assert(sizeof(Data) >= 0x48);
        auto Forward = Anchor - Pawn->K2_GetActorLocation();
        Forward.Z = 0;
        auto Side = Forward.Magnitude() > 1.0 ? FVector(-Forward.Y, Forward.X, 0) / Forward.Magnitude() : FVector(0, 1, 0);
        Data.Left = Anchor - Side * 120.0;
        Data.Right = Anchor + Side * 120.0;
        Data.bLeft = Data.bRight = bOn;
        Swing->ProcessEvent(Show, &Data);
    }

    if (auto SetState = Weapon->GetFunction("Set State"))
    {
        uint8 Params[16]{ (uint8)(bOn ? 1 : 0) };
        Weapon->ProcessEvent(SetState, Params);
    }

    static bool bLogged = false;
    if (!bLogged)
    {
        bLogged = true;
        BotLog("[Bots] ODM visuals: swing component %s, cables %s, state %s\n", Swing ? "found" : "missing", Show ? "sent" : "missing", Weapon->GetFunction("Set State") ? "sent" : "missing");
    }
}

static void ShowOdm(FBot& Bot, ABotPawn* Pawn, bool bOn)
{
    static int Faults = 0;
    if (Faults >= 3 || Bot.bOdmCables == bOn)
        return;
    Bot.bOdmCables = bOn;
    bool bOk = true;
    GCrashGuardDepth++;
    __try
    {
        OdmVisuals(Pawn, Bot.OdmAnchor, bOn);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        bOk = false;
    }
    GCrashGuardDepth--;
    if (!bOk)
        BotLog("[Bots] ODM visuals faulted (%d), %s\n", ++Faults, Faults >= 3 ? "turned off" : "carrying on without");
}

static bool FindAnchor(FBot& Bot, ABotPawn* Pawn, const FVector& Heading, FVector& OutAnchor)
{
    auto From = Pawn->K2_GetActorLocation() + FVector(0, 0, 60);
    double BestScore = 0;
    static const double Yaws[] = { 0, 18, -18, 36, -36 };
    static const double Pitches[] = { 13, 22, 34, 48 };
    for (double Yaw : Yaws)
        for (double Pitch : Pitches)
        {
            double Radians = Pitch / 57.29577951308232;
            auto Direction = Rotate2D(Heading, Yaw) * cos(Radians);
            Direction.Z = sin(Radians);
            FVector Hit;
            if (!TraceWorld(Pawn, From, From + Direction * (double)FConfiguration::BotOdmRange, &Hit))
                continue;
            auto Away = Hit - From;
            double Distance = Away.Magnitude();
            if (Distance < 1000.0 || Away.Z < 300.0)
                continue;
            double Score = Dist2D(Hit, From) * (1.0 - fabs(Yaw) / 90.0);
            if (Score > BestScore)
            {
                BestScore = Score;
                OutAnchor = Hit;
            }
        }
    return BestScore > 0;
}

static bool StartOdm(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, FVector Toward, double Time)
{
    if (!FConfiguration::bBotsUseOdm || Bot.OdmPhase != (uint8)EOdmPhase::None || Time < Bot.OdmNextTry || Bot.bHealing || Bot.bBoxed)
        return false;
    auto Movement = (UBotMovement*)Pawn->CharacterMovement;
    if (!Movement || !Movement->IsMovingOnGround())
        return false;
    Bot.OdmNextTry = Time + 2.5;
    auto Gear = FindOdm(Controller);
    if (!Gear)
    {
        Bot.OdmNextTry = Time + 8.0;
        return false;
    }

    Toward.Z = 0;
    if (Toward.Magnitude() < 1.0)
        return false;
    auto Heading = Toward / Toward.Magnitude();
    FVector Anchor;
    if (!FindAnchor(Bot, Pawn, Heading, Anchor))
    {
        OdmNoAnchorSinceStatus++;
        return false;
    }

    StopFiring(Bot, Pawn);
    SetCrouch(Bot, Pawn, false);
    SetTacticalSprint(Bot, Pawn, false);
    EquipEntry(Pawn, Gear);
    Bot.OdmPhase = (uint8)EOdmPhase::Aim;
    Bot.OdmPhaseStart = Time;
    Bot.OdmAnchor = Anchor;
    Bot.OdmHeading = Heading;
    Bot.OdmChain = 0;
    Bot.OdmStart = Pawn->K2_GetActorLocation();
    Bot.OdmTop = Bot.OdmStart.Z;
    OdmUsesSinceStatus++;
    return true;
}

static void EndOdm(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, double Time)
{
    ShowOdm(Bot, Pawn, false);
    double Meters = Dist2D(Pawn->K2_GetActorLocation(), Bot.OdmStart) / 100.0, Height = (Bot.OdmTop - Bot.OdmStart.Z) / 100.0;
    OdmLandingsSinceStatus++;
    OdmMetersSinceStatus += Meters;
    OdmHeightSinceStatus += Height;
    if (Time < Bot.OdmTestUntil)
    {
        Bot.OdmTestUntil = 0;
        BotLog("[Bots] ODM test flight: %.0fm away, %.0fm up\n", Meters, Height);
    }
    Bot.OdmPhase = (uint8)EOdmPhase::None;
    Bot.OdmNextTry = Time + RandRange((std::min)(FConfiguration::BotOdmDelayMin, FConfiguration::BotOdmDelayMax), FConfiguration::BotOdmDelayMax);
    if (auto Weapon = PickWeapon(Controller, 2000.0))
        EquipEntry(Pawn, Weapon);
    Bot.NextWeaponSwitchTime = Time + 0.3;
    Bot.NextFireToggleTime = (std::max)(Bot.NextFireToggleTime, Time + 0.4);
    Bot.StuckCount = 0;
    Bot.NextStuckCheckTime = 0;
    Bot.LastMoveTime = Time;
}

static bool TickOdm(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, double Time)
{
    if (Bot.OdmPhase == (uint8)EOdmPhase::None)
        return false;
    auto Movement = (UBotMovement*)Pawn->CharacterMovement;
    if (!Movement)
    {
        EndOdm(Bot, Controller, Pawn, Time);
        return false;
    }

    auto Location = Pawn->K2_GetActorLocation();
    Bot.OdmTop = (std::max)(Bot.OdmTop, (double)Location.Z);
    double InPhase = Time - Bot.OdmPhaseStart;
    auto ToAnchor = Bot.OdmAnchor - Location;
    double Distance = ToAnchor.Magnitude();
    Bot.LastMoveTime = Time;

    if (Bot.OdmPhase == (uint8)EOdmPhase::Aim)
    {
        Controller->SetControlRotation(LookAt(Location, Bot.OdmAnchor));
        if (InPhase < (Bot.OdmChain ? 0.12 : 0.35))
            return true;
        ShowOdm(Bot, Pawn, true);
        Bot.OdmPhase = (uint8)EOdmPhase::Pull;
        Bot.OdmPhaseStart = Time;
        Bot.OdmLastCheck = Time;
        Bot.OdmLastLocation = Location;
        return true;
    }

    if (Bot.OdmPhase == (uint8)EOdmPhase::Pull)
    {
        bool bBlocked = false;
        if (Time - Bot.OdmLastCheck > 0.25)
        {
            bBlocked = (Location - Bot.OdmLastLocation).Magnitude() < 60.0 && InPhase > 0.3;
            Bot.OdmLastCheck = Time;
            Bot.OdmLastLocation = Location;
        }
        auto Direction = Distance > 1.0 ? ToAnchor / Distance : FVector(0, 0, 1);
        double Speed = 900.0 + (FConfiguration::BotOdmSpeed - 900.0) * std::clamp(InPhase / 0.7, 0.0, 1.0);
        if (Distance < 550.0 || InPhase > 3.0 || bBlocked)
        {
            auto Flat = FVector(Direction.X, Direction.Y, 0);
            auto Out = Flat * (bBlocked ? 300.0 : (std::min)(Speed, 1500.0)) + FVector(0, 0, 950);
            Movement->SetMovementMode((uint8)3 /* MOVE_Falling */, (uint8)0);
            Movement->Velocity = Out;
            ShowOdm(Bot, Pawn, false);
            Bot.OdmPhase = (uint8)EOdmPhase::Fall;
            Bot.OdmPhaseStart = Time;
            return true;
        }
        if (ReadByteProp(Movement, "MovementMode") != 3)
            Movement->SetMovementMode((uint8)3, (uint8)0);
        auto Velocity = Direction * Speed;
        Velocity.Z = Velocity.Z + 60.0;
        Movement->Velocity = Velocity;
        Controller->SetControlRotation(LookAt(Location, Bot.OdmAnchor));
        return true;
    }

    if ((Movement->IsMovingOnGround() && InPhase > 0.2) || InPhase > 8.0)
    {
        EndOdm(Bot, Controller, Pawn, Time);
        return false;
    }
    auto Velocity = Movement->Velocity;
    if (Velocity.Z < -800.0)
    {
        Velocity.Z = -800.0;
        Movement->Velocity = Velocity;
    }
    if (InPhase > 0.5 && InPhase < 1.2 && Bot.OdmChain < 2 && Bot.bHasMoveGoal && Dist2D(Bot.MoveGoal, Location) > 5000.0 && Time - Bot.OdmLastCheck > 0.3)
    {
        Bot.OdmLastCheck = Time;
        auto Toward = Bot.MoveGoal - Location;
        Toward.Z = 0;
        FVector Anchor;
        if (Chance(0.4f) && FindAnchor(Bot, Pawn, Toward / Toward.Magnitude(), Anchor))
        {
            Bot.OdmAnchor = Anchor;
            Bot.OdmChain++;
            Bot.OdmPhase = (uint8)EOdmPhase::Aim;
            Bot.OdmPhaseStart = Time;
            OdmChainsSinceStatus++;
        }
    }
    return true;
}

static bool ConsiderOdm(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, ABotPawn* Threat, double ThreatDistance, double Time)
{
    if (!FConfiguration::bBotsUseOdm || Time < Bot.OdmNextTry || Bot.bHealing || Bot.bBoxed)
        return false;
    auto Location = Pawn->K2_GetActorLocation();
    if (Threat)
    {
        auto There = Threat->K2_GetActorLocation();
        double Above = There.Z - Location.Z;
        bool bReach = ThreatDistance > 2800.0 || (Above > 500.0 && ThreatDistance > 1500.0);
        if (bReach && Chance(0.25f + 0.5f * Bot.Traits.Aggression))
            return StartOdm(Bot, Controller, Pawn, There - Location, Time);
        Bot.OdmNextTry = Time + RandRange(2.f, 4.f);
        return false;
    }
    if (Bot.bHasMoveGoal && Dist2D(Bot.MoveGoal, Location) > 2500.0)
    {
        if (Chance(Bot.bRotating ? 0.75f : 0.5f))
            return StartOdm(Bot, Controller, Pawn, Bot.MoveGoal - Location, Time);
        Bot.OdmNextTry = Time + RandRange(3.f, 7.f);
    }
    return false;
}

static bool TickDisengage(FBot& Bot, ABotController* Controller, ABotPawn* Pawn, ABotPawn* Threat, double ThreatDistance, double Time)
{
    if (!FConfiguration::bBotTactics)
        return false;
    auto Location = Pawn->K2_GetActorLocation();

    if (Time >= Bot.DisengageUntil)
    {
        if (!Threat || Bot.bBoxed || Bot.bHealing || Bot.bRotating || Bot.Skill == EBotSkill::Beginner || Time < Bot.NextDisengageRoll || Time < Bot.PushUntil || Bot.Move != (uint8)EBuildMove::None)
            return false;

        float Mine = Pawn->GetHealth() + Pawn->GetShield();
        bool bOutnumbered = Bot.SeenEnemies >= 2 && Mine < 70.f + 70.f * Bot.Traits.Caution;
        bool bLosing = Mine < 30.f + 40.f * Bot.Traits.Caution && Threat->GetShield() > 0.f && Time - Bot.LastDamageTime < 2.0;
        if (!Bot.bSurrounded && !bOutnumbered && !bLosing)
            return false;
        Bot.NextDisengageRoll = Time + RandRange(6.f, 10.f);
        float Want = Bot.bSurrounded ? 0.45f + 0.45f * Bot.Traits.Tactics : 0.2f + 0.7f * Bot.Traits.Caution;
        if (!Chance(Want))
            return false;

        auto Away = Location - (Bot.SeenEnemies > 0 ? Bot.DangerCenter : Threat->K2_GetActorLocation());
        Away.Z = 0;
        if (Away.Magnitude() < 300.0)
        {
            auto ToThreat = Threat->K2_GetActorLocation() - Location;
            Away = FVector(-ToThreat.Y, ToThreat.X, 0) * (Chance(0.5f) ? 1.0 : -1.0);
        }
        if (Away.Magnitude() < 1.0)
            Away = FVector(1, 0, 0);
        auto Direction = Rotate2D(Away / Away.Magnitude(), RandRange(-30.f, 30.f));
        Bot.DisengageGoal = Location + Direction * RandRange(2500.f, 4000.f);
        Bot.DisengageUntil = Time + (Bot.bSurrounded ? RandRange(2.f, 3.5f) : RandRange(3.5f, 6.f));
        Bot.bDisengageWall = FConfiguration::bBotsBuild && Chance(0.3f + 0.6f * Bot.Traits.Building);
        DisengagesSinceStatus++;
        StopFiring(Bot, Pawn);
        if (StartOdm(Bot, Controller, Pawn, Direction, Time))
            return true;
    }

    if (IsInStorm(Location) || (Threat && ThreatDistance < 350.0 && Bot.SlowTime > 0.4))
    {
        Bot.DisengageUntil = 0;
        return false;
    }

    auto Movement = (UBotMovement*)Pawn->CharacterMovement;
    if (Bot.bDisengageWall && Threat && Movement && Movement->IsMovingOnGround())
    {
        Bot.bDisengageWall = false;
        TickMats(Bot, Time);
        PlaceWallToward(Bot, Controller, Pawn, Threat);
    }
    SetCrouch(Bot, Pawn, false);
    if (Dist2D(Bot.DisengageGoal, Location) < 300.0)
    {
        Bot.DisengageUntil = 0;
        return false;
    }
    if (!Bot.bHasMoveGoal || Time >= Bot.DetourUntil)
    {
        Bot.MoveGoal = Bot.DisengageGoal;
        Bot.bHasMoveGoal = true;
    }
    Bot.bRetreating = Bot.bWantSprint = Bot.bWantTactical = true;
    SetTacticalSprint(Bot, Pawn, Movement && Movement->IsMovingOnGround());
    TickSteering(Bot, Controller, Pawn, Time, true);
    return true;
}

const wchar_t* Bots::TestOdm(AActor* PlayerController)
{
    auto Player = PlayerController ? ((AFortPlayerControllerAthena*)PlayerController)->MyFortPawn : nullptr;
    auto Gear = FindObject<UFortItemDefinition>(L"/DryBox/Items/NyxGlass/AGID_NyxGlass.AGID_NyxGlass");
    if (!Player || !Gear)
        return L"You need to be alive on the map.";
    FBot* Nearest = nullptr;
    double Best = 1e12;
    for (auto& Bot : AllBots)
    {
        auto Pawn = GetWeak<ABotPawn>(Bot.Pawn);
        if (Bot.State != EBotState::Playing || !Pawn || IsPawnDead(Pawn) || !GetWeak<ABotController>(Bot.Controller))
            continue;
        double Distance = (Pawn->K2_GetActorLocation() - Player->K2_GetActorLocation()).Magnitude();
        if (Distance < Best)
        {
            Best = Distance;
            Nearest = &Bot;
        }
    }
    if (!Nearest)
        return L"No bot on the ground yet.";
    auto Controller = GetWeak<ABotController>(Nearest->Controller);
    if (!FindOdm(Controller))
        AddBotItem(Controller, Gear, 1, 0);
    Nearest->OdmTestUntil = Now() + 30.0;
    BotLog("[Bots] ODM test asked: nearest bot is %.0fm away\n", Best / 100.0);
    static wchar_t Text[128];
    swprintf_s(Text, L"The nearest bot (%.0fm away) will fly as soon as it finds something to hook onto.", Best / 100.0);
    return Text;
}

#include "Bosses.inl"

static bool HasPendingGuards()
{
    return !PendingGuards.empty();
}

static void TickBrain(AFortGameMode* GameMode, FBot& Bot, ABotController* Controller, ABotPawn* Pawn, uint8 GamePhase, double Time)
{
    if (Bot.Role)
        return TickGuard(GameMode, Bot, Controller, Pawn, Time);

    auto Brain = (UBotBrain*)Controller->BrainComponent;
    if (Brain && Brain->IsRunning())
        return;

    if (FConfiguration::bBotLobbyActivities && (EAthenaGamePhase)GamePhase <= EAthenaGamePhase::Warmup)
    {
        TickLobby(GameMode, Bot, Controller, Pawn, Time);
        return;
    }
    EndLobby(Bot, Controller, Pawn);

    float HealthNow = Pawn->GetHealth() + Pawn->GetShield();
    bool bHit = Bot.LastHealthSeen >= 0.f && HealthNow < Bot.LastHealthSeen - 0.5f;
    if (bHit)
        Bot.LastDamageTime = Time;
    Bot.LastHealthSeen = HealthNow;

    Bot.bWantSprint = false;
    Bot.bWantTactical = false;
    Bot.bRetreating = false;
    auto Movement = (UBotMovement*)Pawn->CharacterMovement;
    TickStyle(Bot, Time);
    bool bHeard = Listen(Bot, Pawn, Time);

    auto Threat = GetWeak<ABotPawn>(Bot.Target);
    if (Threat && IsPawnDead(Threat))
        Threat = nullptr;
    double ThreatDistance = Threat ? (Threat->K2_GetActorLocation() - Pawn->K2_GetActorLocation()).Magnitude() : 1e12;

    if (TickOdm(Bot, Controller, Pawn, Time))
        return;
    if (Time < Bot.OdmTestUntil)
    {
        for (int i = 0; i < 5; i++)
        {
            Bot.OdmNextTry = 0;
            if (StartOdm(Bot, Controller, Pawn, Rotate2D(FVector(1, 0, 0), i * 72.0), Time))
                return;
        }
    }

    if (TickTaunt(GameMode, Bot, Controller, Pawn, Threat, ThreatDistance, Time))
    {
        Bot.LastMoveTime = Time;
        if (!Threat && Time >= Bot.NextTauntLook)
        {
            Bot.NextTauntLook = Time + 0.5;
            if (IsEnemyClose(GameMode, Bot, Controller, Pawn))
                Bot.TauntUntil = Bot.TauntUntil > 0 ? Time : 0;
        }
        return;
    }

    if (Threat && FConfiguration::bBotTactics)
        TickSituation(GameMode, Bot, Controller, Pawn, Time);
    else if (!Threat)
    {
        Bot.SeenEnemies = 0;
        Bot.bSurrounded = false;
    }
    if (TickDisengage(Bot, Controller, Pawn, Threat, ThreatDistance, Time))
    {
        if (Time >= Bot.NextTargetSearchTime)
        {
            Bot.NextTargetSearchTime = Time + 0.5;
            Bot.Target = FWeakObjectPtr(FindEnemy(GameMode, Bot, Controller, Pawn, 7000.0));
        }
        return;
    }

    if (bHit)
        ReactToHit(Bot, Controller, Pawn, Threat, Time);
    if (!Bot.bBoxed && Bot.Move == (uint8)EBuildMove::None && TickWater(Bot, Controller, Pawn, Threat, Time))
    {
        SetTacticalSprint(Bot, Pawn, Movement && Movement->IsMovingOnGround());
        return;
    }

    if (TickBuildMove(Bot, Controller, Pawn, Threat, Time))
        return;

    if (TickBoxFight(Bot, Controller, Pawn, Threat, ThreatDistance, Time))
    {
        SetTacticalSprint(Bot, Pawn, false);
        SetCrouch(Bot, Pawn, false);
        TickSteering(Bot, Controller, Pawn, Time, false);
        return;
    }

    if (TickHeal(Bot, Controller, Pawn, Threat, ThreatDistance, Time))
    {
        SetTacticalSprint(Bot, Pawn, false);
        SetCrouch(Bot, Pawn, false);
        TickSteering(Bot, Controller, Pawn, Time, true);
        return;
    }

    if (TickObstacle(Bot, Controller, Pawn, Threat, Time))
    {
        SetTacticalSprint(Bot, Pawn, false);
        return;
    }

    TickDirector(GameMode, Bot, Controller, Pawn, GamePhase, Time);
    TryGrabLoot(Bot, Pawn);

    if (ConsiderOdm(Bot, Controller, Pawn, Threat, ThreatDistance, Time))
        return;

    bool bFighting = !Bot.bRotating && TickCombat(GameMode, Bot, Controller, Pawn, Time);
    if (!bFighting)
    {
        SetCrouch(Bot, Pawn, false);

        auto Heard = bHeard ? GetWeak<ABotPawn>(Bot.HeardSource) : nullptr;
        if (Heard && Heard != Pawn && !IsPawnDead(Heard) && !Bot.bRotating && Time >= Bot.NextNoiseReactTime)
        {
            auto Location = Pawn->K2_GetActorLocation();
            double Distance = (Bot.HeardLocation - Location).Magnitude();
            Bot.NextNoiseReactTime = Time + RandRange(1.5f, 3.f);
            if (HasRangedWeapon(Controller) && Chance(0.2f + 0.6f * (std::max)(Bot.Traits.Aggression, Bot.Traits.Tactics)))
            {
                SetGoal(Bot, Bot.HeardLocation + FVector(RandRange(-500.f, 500.f), RandRange(-500.f, 500.f), 0), Time);
                Bot.NextDirectorTime = Time + RandRange(3.f, 6.f);
            }
            else if (Distance < 2500.0 && FConfiguration::bBotsBuild && Chance(Bot.Traits.Caution * 0.5f))
            {
                TickMats(Bot, Time);
                PlaceWallToward(Bot, Controller, Pawn, Heard);
            }
            Controller->SetControlRotation(MakeRotator(0, LookAt(Location, Bot.HeardLocation).Yaw));
        }

        if (Bot.bHasMoveGoal && Dist2D(Bot.MoveGoal, Pawn->K2_GetActorLocation()) > 1500.0)
        {
            if (Time >= Bot.NextSprintRollTime)
            {
                Bot.NextSprintRollTime = Time + RandRange(4.f, 8.f);
                Bot.bSprintThisRun = RandInt(0, 99) < SkillProfiles[(int)Bot.Skill].SprintChance;
            }
            Bot.bWantSprint = true;
            Bot.bWantTactical = Bot.bSprintThisRun || (Bot.bRotating && !IsInSafeZone(Pawn->K2_GetActorLocation()));
        }
    }

    if (Time < Bot.DodgeUntil && !Bot.bRetreating)
    {
        SetCrouch(Bot, Pawn, false);
        SetGoal(Bot, Pawn->K2_GetActorLocation() + Bot.DodgeDirection * 600.0, Time);
        Bot.bWantSprint = true;
        Bot.bWantTactical = Bot.Stamina > 0.3f;
        if (!bFighting)
            Bot.NextDirectorTime = (std::min)(Bot.NextDirectorTime, Bot.DodgeUntil + 0.1);
    }
    SetTacticalSprint(Bot, Pawn, Bot.bWantSprint && !Bot.bCrouched && Movement && Movement->IsMovingOnGround());
    TickSteering(Bot, Controller, Pawn, Time, !bFighting || Bot.bRetreating);
}

static void GuardedBrain(AFortGameMode* GameMode, FBot* Bot, ABotController* Controller, ABotPawn* Pawn, uint8 GamePhase, double Time)
{
    static int Faults = 0;
    bool bOk = true;
    GCrashGuardDepth++;
    __try
    {
        TickBrain(GameMode, *Bot, Controller, Pawn, GamePhase, Time);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        bOk = false;
    }
    GCrashGuardDepth--;

    if (!bOk && Faults++ < 5)
        BotLog("[Bots] Bot brain faulted (%d), skipped that tick.\n", Faults);
}

static void LogBotStatus(uint8 GamePhase, double Time)
{
    static double NextStatusTime = 0;
    if (Time < NextStatusTime)
        return;
    NextStatusTime = Time + 15.0;

    int Playing = 0, OnBus = 0, Skydiving = 0, BrainsRunning = 0, Moving = 0, Armed = 0, Rotating = 0, Stuck = 0;
    int Skills[(int)EBotSkill::Num]{}, Boxed = 0, TacticalSprinting = 0, Healing = 0, Crouched = 0, WithHeals = 0, Guns = 0;
    double SprintSpeed = 0, RunSpeed = 0;
    int SprintSamples = 0, RunSamples = 0;
    for (auto& Bot : AllBots)
    {
        auto Controller = GetWeak<ABotController>(Bot.Controller);
        auto Pawn = GetWeak<ABotPawn>(Bot.Pawn);
        if (Bot.State == EBotState::Dead || Bot.Role || !Controller || !Pawn)
            continue;

        Playing += Bot.State == EBotState::Playing;
        OnBus += Bot.State == EBotState::OnBus;
        Skydiving += Bot.State == EBotState::Skydiving;
        Rotating += Bot.bRotating;
        Stuck += Bot.State == EBotState::Playing && Bot.bHasMoveGoal && Bot.SlowTime > 0.5;

        auto Brain = (UBotBrain*)Controller->BrainComponent;
        BrainsRunning += Brain && Brain->IsRunning();
        Armed += HasRangedWeapon(Controller);
        Skills[(int)Bot.Skill]++;
        TacticalSprinting += Bot.bTacticalSprinting;
        Boxed += Bot.bBoxed;
        Healing += Bot.bHealing;
        Crouched += Bot.bCrouched;
        WithHeals += CountHeals(Controller) > 0;
        Guns += CountGuns(Controller);

        if (auto Movement = Pawn->CharacterMovement)
        {
            auto Velocity = Movement->Velocity;
            Velocity.Z = 0;
            double Speed = Velocity.Magnitude();
            Moving += Speed > 50.0;
            if (Speed > 50.0 && Bot.State == EBotState::Playing)
            {
                (Bot.bTacticalSprinting ? SprintSpeed : RunSpeed) += Speed;
                (Bot.bTacticalSprinting ? SprintSamples : RunSamples)++;
            }
        }
    }


    BotLog("[Bots] Status (phase %d): %d playing, %d on bus, %d skydiving | brains running %d, moving %d, armed %d, rotating %d, stuck %d, builds %d\n", GamePhase, Playing, OnBus,
           Skydiving, BrainsRunning, Moving, Armed, Rotating, Stuck, BuildsSinceStatus);
    if (Playing > 0)
        BotLog("[Bots] Unstuck: %d builds broken, %d ramps over, %d detours | taunts: %d | wall fights ended: %d done, %d enemy gone, %d too long, %d losing, %d blocked\n", ClearedSinceStatus,
               RampedOverSinceStatus, DetourWalksSinceStatus, TauntsSinceStatus, SiegeEnds[0], SiegeEnds[1], SiegeEnds[2], SiegeEnds[3], SiegeEnds[4]);
    if (Playing > 0)
        BotLog("[Bots] New moves: %d box raids (%d stairs inside), %d stairs under a taken roof, %d dodges, %d things broken, %d bridges | edits: %d four squares, %d bottom corners, %d top corners\n",
               RaidsSinceStatus, RaidStairsSinceStatus, RoofStairsSinceStatus, DodgesSinceStatus, BreaksSinceStatus, BridgesSinceStatus, EditsByShape[0], EditsByShape[1], EditsByShape[2]);
    RaidsSinceStatus = RaidStairsSinceStatus = RoofStairsSinceStatus = DodgesSinceStatus = BreaksSinceStatus = BridgesSinceStatus = 0;
    memset(EditsByShape, 0, sizeof(EditsByShape));
    ClearedSinceStatus = RampedOverSinceStatus = DetourWalksSinceStatus = TauntsSinceStatus = 0;
    if (Playing > 0)
        BotLog("[Bots] Looting: %d chests opened, %d guns and %d heals picked up, %d things given up | %d of %d have a gun, %d have heals\n", ChestsSinceStatus, GunsSinceStatus, HealLootSinceStatus,
               LootGivenUpSinceStatus, Armed, Playing, WithHeals);
    ChestsSinceStatus = GunsSinceStatus = HealLootSinceStatus = LootGivenUpSinceStatus = 0;
    memset(SiegeEnds, 0, sizeof(SiegeEnds));
    if (Playing > 0)
        BotLog("[Bots] Skills: %d strong, %d good, %d beginners | %d tactical sprinting (avg speed %.0f vs %.0f running), %d crouched | %d guns carried, %d with heals, %d healing "
               "now, %d heals done, %d weapon swaps | movement: %d hops, %d detours | building: %d boxed now, %d boxes, %d edits, %d shots through edits, %d repairs, %d bot builds standing\n",
               Skills[(int)EBotSkill::Strong], Skills[(int)EBotSkill::Good], Skills[(int)EBotSkill::Beginner], TacticalSprinting, SprintSamples ? SprintSpeed / SprintSamples : 0.0,
               RunSamples ? RunSpeed / RunSamples : 0.0, Crouched, Guns, WithHeals, Healing, HealsSinceStatus, SwitchesSinceStatus, HopsSinceStatus, DetoursSinceStatus, Boxed,
               BoxesSinceStatus, EditsSinceStatus, EditShotsSinceStatus, RepairsSinceStatus, (int)BotBuilds.size());
    if (Playing > 0)
    {
        int Styles[(int)EBotStyle::Num]{}, Modes[3]{}, Exhausted = 0;
        double ModeSpeed[3]{};
        for (auto& Bot : AllBots)
        {
            auto Pawn = GetWeak<ABotPawn>(Bot.Pawn);
            if (Bot.State != EBotState::Playing || Bot.Role || !Pawn)
                continue;
            Styles[(int)Bot.Style]++;
            Exhausted += Bot.bExhausted;
            if (Bot.SpeedMode >= 0 && Pawn->CharacterMovement)
            {
                auto Velocity = Pawn->CharacterMovement->Velocity;
                Velocity.Z = 0;
                if (Velocity.Magnitude() > 50.0)
                {
                    Modes[Bot.SpeedMode]++;
                    ModeSpeed[Bot.SpeedMode] += Velocity.Magnitude();
                }
            }
        }
        BotLog("[Bots] Styles: %d aggressive, %d builders, %d defensive, %d tactical, %d competitive, %d unpredictable | speed jog %.0f (%d), sprint %.0f (%d), tactical %.0f (%d), %d out of "
               "stamina | box fights: %d pieces lost to players, %d taken back, %d shots through enemy edits, %d fumbled edits, %d plan changes, %d calm exits\n",
               Styles[0], Styles[1], Styles[2], Styles[3], Styles[4], Styles[5], Modes[0] ? ModeSpeed[0] / Modes[0] : 0.0, Modes[0], Modes[1] ? ModeSpeed[1] / Modes[1] : 0.0, Modes[1],
               Modes[2] ? ModeSpeed[2] / Modes[2] : 0.0, Modes[2], Exhausted, LostSinceStatus, RetakesSinceStatus, PrefiresSinceStatus, MissedEditsSinceStatus, PlanChangesSinceStatus,
               CalmExitsSinceStatus);
    }
    if (Playing > 0)
        BotLog("[Bots] Build fights: %d climbs, %d heal towers, %d ramp rushes (%d levels climbed), %d wall fights (%d walls taken, %d peeks), %d ramps blocked, %d roof peeks, %d failed moves\n",
               ClimbsSinceStatus, HealTowersSinceStatus, RushesSinceStatus, ClimbLevelsSinceStatus, SiegesSinceStatus, WallTakesSinceStatus, SiegePeeksSinceStatus, BlocksSinceStatus,
               RoofPeeksSinceStatus, FailedMovesSinceStatus);
    if (Playing > 0)
    {
        int WithOdm = 0, OnOdm = 0;
        for (auto& Bot : AllBots)
            if (auto Controller = GetWeak<ABotController>(Bot.Controller); Controller && Bot.State == EBotState::Playing)
            {
                WithOdm += FindOdm(Controller) != nullptr;
                OnOdm += Bot.OdmPhase != 0;
            }
        BotLog("[Bots] Tactics: %d new angles, %d pushes on someone busy, %d fights left | ODM: %d bots have it, %d flying now, %d uses (%d chained), %d without an anchor, %d landed (average %.0fm away, %.0fm up)", AnglesSinceStatus,
               PushesSinceStatus, DisengagesSinceStatus, WithOdm, OnOdm, OdmUsesSinceStatus, OdmChainsSinceStatus, OdmNoAnchorSinceStatus, OdmLandingsSinceStatus,
               OdmMetersSinceStatus / (std::max)(OdmLandingsSinceStatus, 1), OdmHeightSinceStatus / (std::max)(OdmLandingsSinceStatus, 1));
        for (auto& Player : GetGameMode()->AlivePlayers)
            if (Player)
                BotLog(" | player level %.2f", PlayerLevel(Player));
        BotLog("\n");
        AnglesSinceStatus = PushesSinceStatus = DisengagesSinceStatus = OdmUsesSinceStatus = OdmChainsSinceStatus = OdmNoAnchorSinceStatus = OdmLandingsSinceStatus = 0;
        OdmMetersSinceStatus = OdmHeightSinceStatus = 0;
    }
    ClimbsSinceStatus = HealTowersSinceStatus = RushesSinceStatus = ClimbLevelsSinceStatus = SiegesSinceStatus = WallTakesSinceStatus = SiegePeeksSinceStatus = BlocksSinceStatus =
        RoofPeeksSinceStatus = FailedMovesSinceStatus = 0;
    LostSinceStatus = RetakesSinceStatus = PrefiresSinceStatus = MissedEditsSinceStatus = PlanChangesSinceStatus = CalmExitsSinceStatus = 0;
    HealsSinceStatus = SwitchesSinceStatus = HopsSinceStatus = DetoursSinceStatus = 0;
    BoxesSinceStatus = EditsSinceStatus = EditShotsSinceStatus = RepairsSinceStatus = 0;
    while (!BotBuilds.empty() && !GetWeak<ABuildingSMActor>(BotBuilds.front()))
        BotBuilds.pop_front();
    if ((EAthenaGamePhase)GamePhase <= EAthenaGamePhase::Warmup && Playing > 0)
    {
        int Counts[(int)ELobbyActivity::Num]{};
        for (auto& Bot : AllBots)
            if (Bot.State == EBotState::Playing)
                Counts[(int)Bot.LobbyActivity]++;
        BotLog("[Bots] Lobby: %d pickaxing, %d sprinting, %d running, %d dancing, %d idle | %d outfits given, %d emotes loaded\n", Counts[(int)ELobbyActivity::Pickaxe],
               Counts[(int)ELobbyActivity::Sprint], Counts[(int)ELobbyActivity::Run], Counts[(int)ELobbyActivity::Dance], Counts[(int)ELobbyActivity::Idle], SkinnedBots, (int)LobbyEmotes.size());
    }

    BuildsSinceStatus = 0;
}

// Knockback

static const UClass* FindImpulseAttributeSet()
{
    static const UClass* SetClass = nullptr;
    static bool bSearched = false;
    if (bSearched)
        return SetClass;
    bSearched = true;

    auto AttributeSetClass = FindClass("AttributeSet");
    for (int i = 0; AttributeSetClass && i < TUObjectArray::Num(); i++)
    {
        auto Object = TUObjectArray::GetObjectByIndex(i);
        if (!Object || !Object->IsDefaultObject() || !Object->IsA(AttributeSetClass))
            continue;
        if (Object->GetOffset("ImpulseMagnitude") != -1)
        {
            SetClass = Object->Class;
            break;
        }
    }

    BotLog("[Bots] Knockback attribute set: %s\n", SetClass ? SetClass->Name.ToString().c_str() : "not found");
    return SetClass;
}

static void EnsureKnockbackAttributes(AFortPlayerStateAthena* PlayerState)
{
    auto SetClass = FindImpulseAttributeSet();
    auto AbilitySystem = PlayerState ? (UObject*)PlayerState->AbilitySystemComponent : nullptr;
    if (!SetClass || !AbilitySystem)
        return;

    auto SpawnedOffset = AbilitySystem->GetOffset("SpawnedAttributes");
    if (SpawnedOffset == -1)
        return;

    auto& Spawned = *(TArray<UObject*>*)(__int64(AbilitySystem) + SpawnedOffset);
    for (auto& Set : Spawned)
        if (Set && Set->IsA(SetClass))
            return;

    if (auto NewSet = UGameplayStatics::SpawnObject(SetClass, PlayerState))
    {
        Spawned.Add(NewSet);
        if (auto OnRep = AbilitySystem->GetFunction("OnRep_SpawnedAttributes"))
        {
            struct { TArray<UObject*> PreviousSpawnedAttributes; } Params{};
            AbilitySystem->ProcessEvent(OnRep, &Params);
        }
    }
}

static void TickKnockbackAttributes(AFortGameMode* GameMode, double Time)
{
    static double NextCheckTime = 0;
    if (Time < NextCheckTime)
        return;
    NextCheckTime = Time + 2.0;

    for (auto& Player : GameMode->AlivePlayers)
        if (auto PlayerController = (AFortPlayerControllerAthena*)Player)
            EnsureKnockbackAttributes(PlayerController->PlayerState);

    for (auto& Bot : AllBots)
        if (Bot.State != EBotState::Dead)
            EnsureKnockbackAttributes(GetWeak<AFortPlayerStateAthena>(Bot.PlayerState));
}

static void GuardedKnockbackAttributes(AFortGameMode* GameMode, double Time)
{
    static bool bLogged = false;
    bool bOk = true;
    GCrashGuardDepth++;
    __try
    {
        TickKnockbackAttributes(GameMode, Time);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        bOk = false;
    }
    GCrashGuardDepth--;

    if (!bOk && !bLogged)
    {
        bLogged = true;
        BotLog("[Bots] Adding knockback attributes faulted.\n");
    }
}

// Tick

void Bots::Tick()
{
    if (!FConfiguration::bBotLobby)
        return;

    auto World = UWorld::GetWorld();
    auto GameMode = World ? (AFortGameMode*)World->AuthorityGameMode : nullptr;
    if (!GameMode || !GameMode->GameState || !GameMode->HasWarmupRequiredPlayerCount())
        return;

    auto Time = Now();
    auto GamePhase = GetGamePhase();
    auto GamePhaseStep = GetGamePhaseStep();

    if (GamePhase != LastGamePhase && (EAthenaGamePhase)GamePhase == EAthenaGamePhase::Aircraft)
        PutBotsOnBus();

    if (GamePhase != LastGamePhase || GamePhaseStep != LastGamePhaseStep)
    {
        for (auto& Bot : AllBots)
            if (auto Controller = GetWeak<ABotController>(Bot.Controller))
                if (Bot.State != EBotState::Dead)
                    UpdatePhaseKeys(Controller);

        LastGamePhase = GamePhase;
        LastGamePhaseStep = GamePhaseStep;
    }

    SpawnPendingBots(GameMode, GamePhase);
    TickBosses(GameMode, GamePhase, Time);
    PickUpNewBots(GameMode, Time);
    TickSkins(Time);
    if ((FConfiguration::bBotLobbyActivities || FConfiguration::bBotTaunts) && RequestedBots > 0 && (EAthenaGamePhase)GamePhase <= EAthenaGamePhase::Warmup)
        GuardedLoadLobbyEmotes(Time);

    if ((EAthenaGamePhase)GamePhase == EAthenaGamePhase::Aircraft || (EAthenaGamePhase)GamePhase == EAthenaGamePhase::SafeZones)
        TickBus(Time);

    for (auto& Bot : AllBots)
    {
        if (Bot.State == EBotState::Dead)
            continue;

        auto Controller = GetWeak<ABotController>(Bot.Controller);
        auto Pawn = GetWeak<ABotPawn>(Bot.Pawn);

        if (!Controller || !Pawn || (Bot.State != EBotState::OnBus && IsPawnDead(Pawn)))
        {
            if (Pawn && !Pawn->bActorIsBeingDestroyed && Pawn->GetHealth() <= 0.f && !Pawn->IsDead())
                Pawn->ForceKill(FGameplayTag(), (AActor*)nullptr, (AActor*)nullptr);

            Bot.State = EBotState::Dead;
            Bot.DeathTime = Time;
            if ((EAthenaGamePhase)GamePhase > EAthenaGamePhase::Warmup)
                HandleElimination(Bot, Pawn);
            else
                RequestedBots--;
            continue;
        }

        if (Bot.State == EBotState::Skydiving)
            TickSkydive(Bot, Controller, Pawn, Time);

        if ((EAthenaGamePhase)GamePhase == EAthenaGamePhase::SafeZones && Bot.State == EBotState::Playing && !Bot.Role)
            TickStorm(Bot, Pawn, Time);

        if (Bot.State == EBotState::Playing)
        {
            if (!Bot.OdmPhase && IsGliding(Pawn))
            {
                StopFiring(Bot, Pawn);
                Bot.LastMoveTime = Time;
                Bot.NextFireToggleTime = (std::max)(Bot.NextFireToggleTime, Time + 0.5);
                static int Logged = 0;
                if (!Bot.bGlideLogged && Logged < 12)
                {
                    Logged++;
                    Bot.bGlideLogged = true;
                    BotLog("[Bots] %s is back under its glider: it can't fight until it lands\n", Pawn->Name.ToString().c_str());
                }
                continue;
            }
            GuardedBrain(GameMode, &Bot, Controller, Pawn, GamePhase, Time);
        }
    }

    for (size_t i = 0; i < AllBots.size();)
    {
        if (AllBots[i].State == EBotState::Dead && Time - AllBots[i].DeathTime > 10.0)
        {
            AllBots.erase(AllBots.begin() + i);
            continue;
        }
        i++;
    }

    TickSpeedCheck(Time);
    GuardedKnockbackAttributes(GameMode, Time);
    LogBotStatus(GamePhase, Time);
    SyncPlayerCounts(GameMode, GamePhase);
    CheckForWinner(GameMode, GamePhase);
}

bool Bots::IsAlivePawn(AActor* Pawn)
{
    return Pawn && !IsPawnDead((ABotPawn*)Pawn);
}

void Bots::GetAlivePawns(std::vector<AActor*>& Pawns, bool bLandedOnly, bool bBosses)
{
    for (auto& Bot : AllBots)
    {
        if (Bot.Role && !bBosses)
            continue;
        if (Bot.State != EBotState::Playing && (bLandedOnly || Bot.State != EBotState::Skydiving))
            continue;
        auto Pawn = GetWeak<ABotPawn>(Bot.Pawn);
        if (Pawn && !IsPawnDead(Pawn))
            Pawns.push_back(Pawn);
    }
}

void Bots::OnPlayerEliminated(AActor* KillerPawn)
{
    if (auto Killer = FindBotByPawn(KillerPawn))
        QueueTaunt(Killer->Controller.Get() ? (AActor*)Killer->Controller.Get() : nullptr, true);
}

void Bots::NoteAttacker(AActor* VictimPawn, AActor* AttackerController)
{
    if (auto Bot = FindBotByPawn(VictimPawn))
    {
        Bot->LastAttacker = FWeakObjectPtr(AttackerController);
        if (AttackerController && !IsTracked(AttackerController))
            PlayerForms[AttackerController].Hits++;
    }
}

static void GuardedPlayerBuild(AActor* PlayerController, AActor* Building, bool bEdit)
{
    static int Faults = 0;
    bool bOk = true;
    GCrashGuardDepth++;
    __try
    {
        if (bEdit)
            HandlePlayerEdit(PlayerController, Building);
        else
            HandlePlayerBuild(PlayerController, Building);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        bOk = false;
    }
    GCrashGuardDepth--;
    if (!bOk && Faults++ < 5)
        BotLog("[Bots] Reacting to a player %s faulted (%d).\n", bEdit ? "edit" : "build", Faults);
}

void Bots::OnPlayerBuild(AActor* PlayerController, AActor* Building)
{
    GuardedPlayerBuild(PlayerController, Building, false);
}

void Bots::OnPlayerEdit(AActor* PlayerController, AActor* NewBuilding)
{
    GuardedPlayerBuild(PlayerController, NewBuilding, true);
}