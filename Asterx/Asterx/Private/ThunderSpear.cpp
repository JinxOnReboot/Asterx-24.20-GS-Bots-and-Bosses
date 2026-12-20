#include "pch.h"
#include "../Public/ThunderSpear.h"
#include "../Public/Bots.h"
#include "../Public/Configuration.h"
#include "../Plugins/CrashReporter/Public/CrashReporter.h"
#include "../../FortniteGame/Public/BuildingSMActor.h"
#include "../../FortniteGame/Public/FortGameMode.h"
#include "../../FortniteGame/Public/FortInventory.h"
#include "../../FortniteGame/Public/FortPlayerControllerAthena.h"
#include "../../FortniteGame/Public/FortWeapon.h"
#include <algorithm>
#include <unordered_map>
#include <vector>

struct FLauncher
{
    FWeakObjectPtr Weapon;
    int32 LastAmmo = -1;
    double ShotAt = 0;
    double LastLaunch = -10;
    UObject* RocketAtShot = nullptr;
    UObject* LastRocket = nullptr;
    int32 Failures = 0;
    double LastSeen = 0;
};

struct FVictim
{
    FWeakObjectPtr Actor;
    bool bPawn = false;
    float Life = 0.f;
};

struct FRocket
{
    FWeakObjectPtr Rocket, ShooterPawn, Controller;
    double Start = 0, YankAt = 0, NextLook = 0, ExplodedAt = 0;
    FVector Location;
    bool bForced = false, bYanked = false, bTriggered = false;
    std::vector<FVictim> Around;
};

static std::vector<FLauncher> Launchers;
static std::vector<FRocket> Rockets;

static double Now()
{
    return UGameplayStatics::GetTimeSeconds(UWorld::GetWorld());
}

template <typename T = AActor>
static T* GetWeak(const FWeakObjectPtr& Ptr)
{
    auto Actor = (T*)Ptr.Get();
    return Actor && !Actor->bActorIsBeingDestroyed ? Actor : nullptr;
}

template <typename T>
static T* Field(const UObject* Object, const char* Name)
{
    auto Offset = Object ? Object->GetOffset(Name) : -1;
    return Offset != -1 ? (T*)(__int64(Object) + Offset) : nullptr;
}

static bool Flag(const UObject* Object, const char* Name)
{
    auto Value = Field<bool>(Object, Name);
    return Value && *Value;
}

static bool IsLauncher(const UObject* Weapon)
{
    if (!Weapon || !Weapon->Class)
        return false;

    static std::unordered_map<const void*, bool> Known;
    auto Found = Known.find(Weapon->Class);
    if (Found != Known.end())
        return Found->second;
    bool bIs = Weapon->Class->Name.ToString().find("FeyCrab_Launcher") != std::string::npos;
    Known[Weapon->Class] = bIs;
    return bIs;
}

static UObject* CurrentRocket(const UObject* Weapon)
{
    auto Value = Field<UObject*>(Weapon, "As B Prj Ranged Fey Crab");
    return Value ? *Value : nullptr;
}

static float MarkerTime(const UObject* Weapon, const FName& Marker, float Default)
{
    if (VersionInfo.EngineVersion < 5.1 || VersionInfo.EngineVersion >= 5.2)
        return Default;

    auto Montage = Field<UObject*>(Weapon, "Montage to Play");
    auto Notifies = Montage && *Montage ? Field<TArray<uint8>>(*Montage, "Notifies") : nullptr;
    if (!Notifies || !Notifies->Data || Notifies->Num() <= 0 || Notifies->Num() > 200)
        return Default;

    for (int32 i = 0; i < Notifies->Num(); i++)
    {
        auto Event = (uint8*)Notifies->Data + i * 0xB0;
        if (*(int32*)(Event + 0x40) != Marker.ComparisonIndex)
            continue;
        float Time = *(float*)(Event + 0x24) + *(float*)(Event + 0x34);
        return Time >= 0.f && Time < 4.f ? Time : Default;
    }
    return Default;
}

static void PlayMarker(UObject* Weapon, const FName& Marker)
{
    auto Fn = Weapon->GetFunction("OnNotifyBegin_D59D3B8D448807CDBE825F98F087B6C4");
    if (!Fn)
        return;
    struct
    {
        FName Name;
        uint8 Pad[16];
    } Params{ Marker, {} };
    Weapon->ProcessEvent(Fn, &Params);
}

static void CallNoParams(UObject* Object, const char* Name)
{
    uint8 Params[32]{};
    if (auto Fn = Object->GetFunction(Name))
        Object->ProcessEvent(Fn, Params);
}

static uint8 TeamOf(AActor* Pawn)
{
    auto State = Pawn ? (AFortPlayerStateAthena*)((AFortPlayerPawnAthena*)Pawn)->PlayerState : nullptr;
    return State && State->HasTeamIndex() ? State->TeamIndex : 0;
}

static std::vector<AActor*> GetEveryone()
{
    std::vector<AActor*> Pawns;
    auto GameMode = (AFortGameMode*)UWorld::GetWorld()->AuthorityGameMode;
    for (auto& Player : GameMode->AlivePlayers)
        if (Player && Player->IsA<AFortPlayerControllerAthena>())
            if (auto Pawn = (AActor*)((AFortPlayerControllerAthena*)Player)->MyFortPawn)
                Pawns.push_back(Pawn);
    Bots::GetAlivePawns(Pawns, false, true);
    return Pawns;
}

static float LifeOf(const FVictim& Victim, AActor* Actor)
{
    return Victim.bPawn ? ((AFortPlayerPawnAthena*)Actor)->GetHealth() + ((AFortPlayerPawnAthena*)Actor)->GetShield() : ((ABuildingSMActor*)Actor)->GetHealth();
}

static void FindBuildings(const FVector& Center, float Radius, std::vector<AActor*>& Out)
{
    static auto Library = (UObject*)DefaultObjImpl("KismetSystemLibrary");
    static auto Fn = Library ? Library->GetFunction("SphereOverlapActors") : nullptr;
    if (!Fn || VersionInfo.EngineVersion < 5.0)
        return;

    static uint8 ObjectTypes[] = { 0, 1, 2, 3, 4, 5 };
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
    Params.NumTypes = Params.MaxTypes = (int32)std::size(ObjectTypes);
    Params.Filter = ABuildingSMActor::StaticClass();
    Library->ProcessEvent(Fn, &Params);

    for (auto& Actor : Params.Found)
        if (Actor && !Actor->bActorIsBeingDestroyed)
            Out.push_back(Actor);
    Params.Found.Free();
}

static void LookAround(FRocket& Rocket)
{
    Rocket.Around.clear();
    auto Shooter = GetWeak(Rocket.ShooterPawn);
    auto Team = TeamOf(Shooter);

    for (auto Pawn : GetEveryone())
    {
        if (Pawn == Shooter || (Team && TeamOf(Pawn) == Team) || (Pawn->K2_GetActorLocation() - Rocket.Location).Magnitude() > FConfiguration::ThunderSpearRadius)
            continue;
        FVictim Victim{ FWeakObjectPtr(Pawn), true };
        Victim.Life = LifeOf(Victim, Pawn);
        if (Victim.Life > 0.f)
            Rocket.Around.push_back(Victim);
    }

    std::vector<AActor*> Buildings;
    FindBuildings(Rocket.Location, FConfiguration::ThunderSpearRadius, Buildings);
    for (auto Building : Buildings)
    {
        if (!((ABuildingSMActor*)Building)->bPlayerPlaced && !Building->bCanBeDamaged)
            continue;
        FVictim Victim{ FWeakObjectPtr(Building), false };
        Victim.Life = LifeOf(Victim, Building);
        if (Victim.Life > 1.f)
            Rocket.Around.push_back(Victim);
    }
}

static UObject* GetAbilitySystem(AActor* Actor)
{
    static auto Library = (UObject*)DefaultObjImpl("AbilitySystemBlueprintLibrary");
    static auto Fn = Library ? Library->GetFunction("GetAbilitySystemComponent") : nullptr;
    struct
    {
        AActor* Actor;
        UObject* ReturnValue;
    } Params{ Actor, nullptr };
    if (Fn)
        Library->ProcessEvent(Fn, &Params);
    return Params.ReturnValue;
}

static void HurtDirectly(FRocket& Rocket, const FVictim& Victim, AActor* Actor)
{
    if (!Victim.bPawn)
    {
        auto Building = (ABuildingSMActor*)Actor;
        float Left = Building->GetHealth() - FConfiguration::ThunderSpearBuildingDamage;
        if (Left <= 0.f)
            Building->K2_DestroyActor();
        else
        {
            Building->SetHealth(Left);
            Building->ForceNetUpdate();
        }
        return;
    }

    auto Pawn = (AFortPlayerPawnAthena*)Actor;
    float Shield = Pawn->GetShield(), Health = Pawn->GetHealth();
    float Absorbed = (std::min)(Shield, FConfiguration::ThunderSpearDamage);
    Health -= FConfiguration::ThunderSpearDamage - Absorbed;
    Pawn->SetShield(Shield - Absorbed);
    if (Health <= 0.f)
        Pawn->ForceKill(FGameplayTag(), GetWeak(Rocket.Controller), GetWeak(Rocket.ShooterPawn));
    else
        Pawn->SetHealth(Health);
    Pawn->ForceNetUpdate();
}

static void CheckExplosion(FRocket& Rocket)
{
    int32 Hurt = 0, PawnsAround = 0;
    for (auto& Victim : Rocket.Around)
    {
        PawnsAround += Victim.bPawn;
        auto Actor = GetWeak(Victim.Actor);
        if (!Actor || LifeOf(Victim, Actor) < Victim.Life - 0.5f)
            Hurt++;
    }

    static int32 Logged = 0;
    bool bLog = Logged++ < 40;
    if (bLog)
        Bots::Log("[Spear] exploded at (%.0f, %.0f, %.0f): %d pawns and %d buildings in range, the game hurt %d of them\n", (double)Rocket.Location.X, (double)Rocket.Location.Y, (double)Rocket.Location.Z,
                  PawnsAround, (int32)Rocket.Around.size() - PawnsAround, Hurt);

    if (Hurt > 0 || Rocket.Around.empty() || !FConfiguration::bThunderSpearDamageFallback)
        return;

    auto Projectile = GetWeak(Rocket.Rocket);
    auto Deal = Projectile ? Projectile->GetFunction("DealExplosiveDamage") : nullptr;
    int32 ByEffect = 0, Direct = 0;
    for (auto& Victim : Rocket.Around)
    {
        auto Actor = GetWeak(Victim.Actor);
        if (!Actor)
            continue;
        if (Victim.bPawn)
            Bots::NoteAttacker(Actor, GetWeak(Rocket.Controller));

        if (Deal)
            if (auto AbilitySystem = GetAbilitySystem(Actor))
            {
                struct
                {
                    UObject* Target;
                    uint8 Pad[24];
                } Params{ AbilitySystem, {} };
                Projectile->ProcessEvent(Deal, &Params);
            }

        auto Still = GetWeak(Victim.Actor);
        if (!Still || LifeOf(Victim, Still) < Victim.Life - 0.5f)
        {
            ByEffect++;
            continue;
        }
        HurtDirectly(Rocket, Victim, Still);
        Direct++;
    }
    if (bLog)
        Bots::Log("[Spear] applied the damage here: %d through the game's effect, %d directly\n", ByEffect, Direct);
}

static void TrackRocket(AActor* Pawn, AActor* Weapon, AActor* Projectile, bool bForced, double Time)
{
    static const FName Launch(L"LaunchMissle"), Yank(L"YankWire");
    FRocket Rocket;
    Rocket.Rocket = FWeakObjectPtr(Projectile);
    Rocket.ShooterPawn = FWeakObjectPtr(Pawn);
    Rocket.Controller = FWeakObjectPtr(((AFortPlayerPawnAthena*)Pawn)->Controller);
    Rocket.Start = Time;
    Rocket.bForced = bForced;

    float LaunchTime = MarkerTime(Weapon, Launch, 0.f);
    float YankTime = MarkerTime(Weapon, Yank, LaunchTime + FConfiguration::ThunderSpearYankDelay);
    Rocket.YankAt = Time + (std::max)(YankTime - LaunchTime, 0.1f) + (bForced ? 0.0 : 0.4);

    auto PawnLocation = Pawn->K2_GetActorLocation();
    auto Location = Projectile->K2_GetActorLocation();
    if ((Location - PawnLocation).Magnitude() > 1000.0)
    {
        auto Start = PawnLocation + Pawn->GetActorForwardVector() * 80.0 + FVector(0, 0, 60);
        Projectile->K2_SetActorLocation(Start, false, nullptr, true);
        Location = Projectile->K2_GetActorLocation();
        Projectile->ForceNetUpdate();
    }
    Rocket.Location = Location;
    Rockets.push_back(Rocket);

    static int32 Logged = 0;
    if (Logged++ < 40)
        Bots::Log("[Spear] %s rocket %s at (%.0f, %.0f, %.0f), wire in %.2fs\n", bForced ? "server launched the" : "the game launched its own", Bots::IsBotController(GetWeak(Rocket.Controller)) ? "(bot)" : "(player)",
                  (double)Location.X, (double)Location.Y, (double)Location.Z, Rocket.YankAt - Time);
}

static void WatchLauncher(AActor* Pawn, double Time)
{
    auto Weapon = (AActor*)((AFortPlayerPawnAthena*)Pawn)->CurrentWeapon;
    if (!IsLauncher(Weapon) || Weapon->bActorIsBeingDestroyed)
        return;

    FLauncher* Launcher = nullptr;
    for (auto& Known : Launchers)
        if (Known.Weapon.Get() == Weapon)
            Launcher = &Known;
    if (!Launcher)
    {
        FLauncher New;
        New.Weapon = FWeakObjectPtr(Weapon);
        New.LastRocket = CurrentRocket(Weapon);
        Launchers.push_back(New);
        Launcher = &Launchers.back();
    }
    Launcher->LastSeen = Time;

    static const FName Launch(L"LaunchMissle");
    auto Rocket = CurrentRocket(Weapon);
    auto AmmoField = Field<int32>(Weapon, "AmmoCount");
    int32 Ammo = AmmoField ? *AmmoField : -1;
    bool bFired = Flag(Weapon, "HasFired");
    bool bAmmoDropped = Launcher->LastAmmo > 0 && Ammo >= 0 && Ammo < Launcher->LastAmmo;
    Launcher->LastAmmo = Ammo;
    if (!Rocket)
        Launcher->LastRocket = nullptr;

    if (Rocket && Rocket != Launcher->LastRocket)
    {
        Launcher->LastRocket = Rocket;
        Launcher->LastLaunch = Time;
        Launcher->ShotAt = 0;
        if (!((AActor*)Rocket)->bActorIsBeingDestroyed)
            TrackRocket(Pawn, Weapon, (AActor*)Rocket, false, Time);
        return;
    }

    if (Launcher->ShotAt == 0 && Launcher->Failures < 5 && (bFired || (bAmmoDropped && Time - Launcher->LastLaunch > 0.4)))
    {
        Launcher->ShotAt = Time;
        Launcher->RocketAtShot = Rocket;
    }
    if (Launcher->ShotAt == 0 || Time < Launcher->ShotAt + MarkerTime(Weapon, Launch, FConfiguration::ThunderSpearLaunchDelay) + 0.1)
        return;

    Launcher->ShotAt = 0;
    Launcher->LastLaunch = Time;
    PlayMarker(Weapon, Launch);

    Rocket = CurrentRocket(Weapon);
    if (Rocket && Rocket != Launcher->RocketAtShot)
    {
        Launcher->LastRocket = Rocket;
        Launcher->Failures = 0;
        TrackRocket(Pawn, Weapon, (AActor*)Rocket, true, Time);
        return;
    }

    Launcher->Failures++;
    if (auto HasFired = Field<bool>(Weapon, "HasFired"))
        *HasFired = false;
    Bots::Log("[Spear] a shot without a rocket, the launcher's script didn't make one either (%d)\n", Launcher->Failures);
}

static void TickRocket(FRocket& Rocket, double Time)
{
    if (Rocket.ExplodedAt > 0)
        return;

    auto Projectile = GetWeak(Rocket.Rocket);
    if (!Projectile || Flag(Projectile, "bTriggeredExplosion"))
    {
        Rocket.ExplodedAt = Time;
        return;
    }
    Rocket.Location = Projectile->K2_GetActorLocation();

    if (!Rocket.bYanked && Time >= Rocket.YankAt)
    {
        Rocket.bYanked = true;
        if (!Flag(Projectile, "WirePulled"))
            if (auto Fn = Projectile->GetFunction("PulledWire"))
            {
                struct
                {
                    UObject* Target;
                    uint8 Pad[24];
                } Params{ Projectile, {} };
                Projectile->ProcessEvent(Fn, &Params);
            }
    }

    if (Time >= Rocket.NextLook)
    {
        Rocket.NextLook = Time + 0.1;
        LookAround(Rocket);
    }

    if (!Rocket.bTriggered && Time - Rocket.Start > FConfiguration::ThunderSpearMaxFuse)
    {
        Rocket.bTriggered = true;
        Bots::Log("[Spear] rocket didn't go off by itself after %.1fs (hit something %d, wire pulled %d), setting it off\n", Time - Rocket.Start, (int32)Flag(Projectile, "SurfaceImpacted"),
                  (int32)Flag(Projectile, "WirePulled"));
        CallNoParams(Projectile, "TriggerExplosion");
    }
    else if (Rocket.bTriggered && Time - Rocket.Start > FConfiguration::ThunderSpearMaxFuse + 1.0)
        Rocket.ExplodedAt = Time;
}

static void TickImpl()
{
    auto World = UWorld::GetWorld();
    auto GameMode = World ? (AFortGameMode*)World->AuthorityGameMode : nullptr;
    if (!GameMode || !GameMode->HasWarmupRequiredPlayerCount())
        return;

    auto Time = Now();
    static double NextWatch = 0;
    if (Time < NextWatch - 5.0)
    {
        NextWatch = 0;
        Launchers.clear();
        Rockets.clear();
    }
    if (Time >= NextWatch)
    {
        NextWatch = Time + 0.03;
        for (auto Pawn : GetEveryone())
            WatchLauncher(Pawn, Time);
        std::erase_if(Launchers, [Time](const FLauncher& Launcher) { return Time - Launcher.LastSeen > 5.0; });
    }

    for (auto& Rocket : Rockets)
        TickRocket(Rocket, Time);

    for (size_t i = 0; i < Rockets.size();)
    {
        if (Rockets[i].ExplodedAt == 0 || Time < Rockets[i].ExplodedAt + 0.2)
        {
            i++;
            continue;
        }
        auto Done = Rockets[i];
        Rockets.erase(Rockets.begin() + i);
        CheckExplosion(Done);
    }
}

void ThunderSpear::Tick()
{
    if (!FConfiguration::bFixThunderSpears)
        return;

    static int Faults = 0;
    if (Faults >= 20)
        return;

    bool bOk = true;
    GCrashGuardDepth++;
    __try
    {
        TickImpl();
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        bOk = false;
    }
    GCrashGuardDepth--;

    if (!bOk && Faults++ < 5)
        Bots::Log("[Spear] tick faulted (%d), skipped it.\n", Faults);
}
