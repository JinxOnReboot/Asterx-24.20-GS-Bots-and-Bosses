#include "pch.h"
#include "../Public/SlowMotion.h"
#include "../Public/Bots.h"
#include "../Public/Configuration.h"
#include "../Plugins/CrashReporter/Public/CrashReporter.h"
#include <algorithm>
#include <chrono>

static double RealSeconds()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

struct FKey
{
    float Time, Speed;
};

static const FKey Curve[] = { { 0.f, 1.f }, { 0.3f, 0.f }, { 0.9f, 0.f }, { 1.2f, 0.05f }, { 1.5f, 0.125f }, { 2.1f, 0.4f }, { 3.f, 1.f } };
static constexpr int32 KeyCount = sizeof(Curve) / sizeof(Curve[0]);

static float SpeedAt(float Time)
{
    if (Time >= Curve[KeyCount - 1].Time)
        return 1.f;
    for (int32 i = 1; i < KeyCount; i++)
        if (Time < Curve[i].Time)
        {
            float Alpha = (Time - Curve[i - 1].Time) / (Curve[i].Time - Curve[i - 1].Time);
            return Curve[i - 1].Speed + (Curve[i].Speed - Curve[i - 1].Speed) * Alpha;
        }
    return 1.f;
}

static const UWorld* PlayedIn = nullptr;
static double StartedAt = 0;
static int32 Updates = 0;
static float Slowest = 1.f;

static float SetSpeed(UWorld* World, float Speed)
{
    static auto Library = (UObject*)UGameplayStatics::GetDefaultObj();
    static auto Fn = Library ? Library->GetFunction("SetGlobalTimeDilation") : nullptr;
    if (!Fn)
        return -1.f;
    struct
    {
        const UObject* WorldContextObject;
        float TimeDilation;
        uint8 Padding[0x14];
    } Params{ World, Speed };
    Library->ProcessEvent(Fn, &Params);

    static auto SettingsClass = FindClass("WorldSettings");
    float ReadBack = -1.f;
    TArray<AActor*> Settings;
    Utils::GetAll<AActor>(SettingsClass, Settings);
    for (auto& Actor : Settings)
    {
        auto Offset = Actor ? Actor->GetOffset("TimeDilation") : -1;
        if (Offset == -1)
            continue;
        float Value = *(float*)(__int64(Actor) + Offset);
        if (fabs(Value - Speed) < 0.001f)
        {
            ReadBack = Value;
            Actor->ForceNetUpdate();
        }
    }
    Settings.Free();
    return ReadBack;
}

void SlowMotion::OnVictory()
{
    auto World = UWorld::GetWorld();
    if (!FConfiguration::bVictorySlowMotion || !World || PlayedIn == World)
        return;
    PlayedIn = World;
    StartedAt = RealSeconds();
    Updates = 0;
    Slowest = 1.f;
    Bots::Log("[Victory] last elimination, slow motion for %.1fs\n", FConfiguration::VictorySlowMotionTime);
}

static void TickImpl()
{
    auto World = UWorld::GetWorld();
    if (!World || PlayedIn != World)
    {
        StartedAt = 0;
        return;
    }

    float Length = std::clamp(FConfiguration::VictorySlowMotionTime, 0.5f, 10.f);
    float Elapsed = (float)(RealSeconds() - StartedAt);
    bool bDone = Elapsed >= Length;
    float Speed = bDone ? 1.f : std::clamp(SpeedAt(Elapsed / Length * Curve[KeyCount - 1].Time), FConfiguration::VictorySlowMotionSpeed, 1.f);
    float ReadBack = SetSpeed(World, Speed);
    Updates++;
    if (ReadBack > 0.f)
        Slowest = (std::min)(Slowest, ReadBack);
    if (bDone)
    {
        StartedAt = 0;
        Bots::Log("[Victory] slow motion over: %d updates, slowest speed x%.2f, back to x%.2f\n", Updates, Slowest, ReadBack);
    }
}

void SlowMotion::Tick()
{
    if (StartedAt == 0)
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

    if (!bOk)
    {
        StartedAt = 0;
        Bots::Log("[Victory] slow motion faulted, stopped it.\n");
    }
}
