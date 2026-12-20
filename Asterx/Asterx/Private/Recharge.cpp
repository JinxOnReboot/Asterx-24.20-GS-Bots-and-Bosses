#include "pch.h"
#include "../Public/Recharge.h"
#include "../Public/Bots.h"
#include "../Public/Configuration.h"
#include "../Public/Overlay.h"
#include "../Plugins/CrashReporter/Public/CrashReporter.h"
#include "../../FortniteGame/Public/FortGameMode.h"
#include "../../FortniteGame/Public/FortInventory.h"
#include "../../FortniteGame/Public/FortPlayerControllerAthena.h"
#include "../../FortniteGame/Public/FortWeapon.h"
#include <algorithm>
#include <array>
#include <map>
#include <string>
#include <unordered_map>

void SetLoadedAmmo(UFortWorldItem* Item, int LoadedAmmo);

struct FRate
{
    float Seconds = 0.f;
    int32 Quantity = 1;
    int32 Clip = 0;
};

static const FRate& GetRate(const UFortItemDefinition* Definition)
{
    static std::unordered_map<const void*, FRate> Cache;
    auto Found = Cache.find(Definition);
    if (Found != Cache.end())
        return Found->second;

    FRate Rate;
    auto Weapon = Definition->Cast<UFortWeaponItemDefinition>();
    auto Stats = Weapon ? AFortInventory::GetStats(Weapon) : nullptr;
    bool bRecharges = Definition->Name.ToString().find("Melee_Katana") != std::string::npos;
    auto TagsOffset = Definition->GetOffset("GameplayTags");
    if (auto Tags = TagsOffset != (uint32)-1 ? (FGameplayTagContainer*)(__int64(Definition) + TagsOffset) : nullptr; Tags && !bRecharges)
        for (int i = 0; i < Tags->GameplayTags.Num(); i++)
            bRecharges |= Tags->GameplayTags.Get(i, FGameplayTag::Size()).TagName.ToString().find("RechargeAmmo") != std::string::npos;
    if (bRecharges && Stats && Stats->ClipSize > 0)
    {
        auto GetSeconds = Weapon->GetFunction("GetWeaponRechargeAmmoRate");
        auto GetQuantity = Weapon->GetFunction("GetWeaponRechargeAmmoQuantity");
        float Seconds = GetSeconds ? Weapon->Call<float>(GetSeconds, 0) : 0.f;
        float Quantity = GetQuantity ? Weapon->Call<float>(GetQuantity, 0) : 0.f;

        std::string Name = Definition->Name.ToString().c_str();
        bool bKatana = Name.find("Melee_Katana") != std::string::npos;
        if (bKatana && FConfiguration::KatanaDashRecharge > 0.f)
            Seconds = FConfiguration::KatanaDashRecharge;
        else if (bKatana && Seconds <= 0.f)
            Seconds = 10.f;

        if (Seconds > 0.f && Seconds < 600.f)
        {
            Rate.Seconds = Seconds;
            Rate.Quantity = (std::max)(1, (int32)Quantity);
            Rate.Clip = Stats->ClipSize;
            Bots::Log("[Recharge] %s: %d of %d charges every %.1fs\n", Name.c_str(), Rate.Quantity, Rate.Clip, Seconds);
        }
    }
    return Cache[Definition] = Rate;
}

struct FCharge
{
    int32 Ammo = -1;
    double Since = 0;
    double Seen = 0;
    bool bHeld = false;
};
static std::map<std::array<int32, 4>, FCharge> Charges;

static int32* GetAmmoCount(AFortWeapon* Weapon)
{
    auto Offset = Weapon ? Weapon->GetOffset("AmmoCount") : (uint32)-1;
    return Offset == (uint32)-1 ? nullptr : (int32*)(__int64(Weapon) + Offset);
}

static void SetWeaponAmmo(AFortWeapon* Weapon, int32 Ammo)
{
    auto Count = GetAmmoCount(Weapon);
    if (!Count || *Count == Ammo)
        return;
    int32 Old = *Count;
    if (auto ModAmmo = Weapon->GetFunction("ModAmmo"))
        Weapon->Call(ModAmmo, Ammo - Old);
    if (*Count != Ammo)
    {
        *Count = Ammo;
        if (auto OnRep = Weapon->GetFunction("OnRep_AmmoCount"))
            Weapon->Call(OnRep, Old);
    }
    Weapon->ForceNetUpdate();
}

static void ShowCountdown(AFortPlayerControllerAthena* Controller, const FGuid& Guid, double Start)
{
    static auto Class = FindClass("FortControllerComponent_RechargeWeapons");
    auto Component = Class ? (UObject*)Controller->GetComponentByClass(Class) : nullptr;
    auto Function = Component ? Component->GetFunction("ClientItemStartedRecharging") : nullptr;
    if (!Function)
        return;
    struct
    {
        FGuid Guid;
        float Start;
        uint8 Padding[0xC];
    } Params{ Guid, (float)Start };
    Component->ProcessEvent(Function, &Params);
}

static AFortWeapon* FindWeapon(AFortPlayerPawnAthena* Pawn, FGuid Guid)
{
    if (!Pawn)
        return nullptr;
    auto Current = (AFortWeapon*)Pawn->CurrentWeapon;
    if (Current && Current->ItemEntryGuid == Guid)
        return Current;
    if (Pawn->HasCurrentWeaponList())
        for (auto& Weapon : Pawn->CurrentWeaponList)
            if (Weapon && !Weapon->bActorIsBeingDestroyed && ((AFortWeapon*)Weapon)->ItemEntryGuid == Guid)
                return (AFortWeapon*)Weapon;
    return nullptr;
}

static void TickItem(AFortPlayerControllerAthena* Controller, UFortWorldItem* Item, double Time)
{
    auto Definition = Item ? Item->ItemEntry.ItemDefinition : nullptr;
    if (!Definition)
        return;
    auto& Rate = GetRate(Definition);
    if (Rate.Seconds <= 0.f)
        return;

    auto Pawn = Controller->MyFortPawn;
    auto Guid = Item->ItemEntry.ItemGuid;
    auto Weapon = FindWeapon(Pawn, Guid);
    bool bHeld = Weapon && Pawn->CurrentWeapon == Weapon;
    auto Count = GetAmmoCount(Weapon);

    auto& Charge = Charges[{ Guid.A, Guid.B, Guid.C, Guid.D }];
    bool bSwitched = Charge.Ammo >= 0 && bHeld != Charge.bHeld;
    Charge.bHeld = bHeld;
    Charge.Seen = Time;

    int32 Ammo = bHeld && Count ? *Count : Item->ItemEntry.LoadedAmmo;
    if (bSwitched || (!bHeld && Charge.Ammo >= 0))
        Ammo = (std::max)(Charge.Ammo, bHeld ? Ammo : 0);
    auto Apply = [&](int32 New)
    {
        if (Weapon)
            SetWeaponAmmo(Weapon, New);
        if (Item->ItemEntry.LoadedAmmo != New)
            SetLoadedAmmo(Item, New);
        if (bHeld)
            Overlay::Send(Controller, EOverlay::Charges, std::to_wstring(New));
    };
    static int32 Logged = 0;
    if (bSwitched)
    {
        if (bHeld && Logged++ < 20)
            Bots::Log("[Recharge] %s taken out: it had %d charges, %d is right\n", Definition->Name.ToString().c_str(), Count ? *Count : -1, Ammo);
        Apply(Ammo);
    }

    if (Ammo >= Rate.Clip)
    {
        Charge.Ammo = Ammo;
        Charge.Since = 0;
        return;
    }
    if (Charge.Since <= 0 || Ammo > Charge.Ammo)
    {
        Charge.Since = Time;
        ShowCountdown(Controller, Guid, Time);
    }
    Charge.Ammo = Ammo;
    if (Time - Charge.Since < Rate.Seconds)
        return;

    int32 New = (std::min)(Rate.Clip, Ammo + Rate.Quantity);
    Apply(New);
    Charge.Ammo = New;
    Charge.Since = New < Rate.Clip ? Time : 0;
    if (New < Rate.Clip)
        ShowCountdown(Controller, Guid, Time);
    if (Logged++ < 20)
        Bots::Log("[Recharge] %s: charge back, %d of %d (%s)\n", Definition->Name.ToString().c_str(), New, Rate.Clip, bHeld ? "in hand" : Weapon ? "in the bag" : "in the bag, no actor");
}

static void TickAll(double Time)
{
    auto GameMode = (AFortGameMode*)UWorld::GetWorld()->AuthorityGameMode;
    if (!GameMode)
        return;
    for (auto& Player : GameMode->AlivePlayers)
    {
        auto Controller = (AFortPlayerControllerAthena*)Player;
        if (!Controller || !Controller->WorldInventory)
            continue;
        auto& Instances = Controller->WorldInventory->Inventory.ItemInstances;
        for (int i = 0; i < Instances.Num(); i++)
            TickItem(Controller, Instances[i], Time);
    }
    for (auto It = Charges.begin(); It != Charges.end();)
        It = Time - It->second.Seen > 120.0 ? Charges.erase(It) : std::next(It);
}

void Recharge::Tick()
{
    static double NextTime = 0;
    static int Faults = 0;
    if (!FConfiguration::bRechargeWeapons || Faults >= 5 || !UWorld::GetWorld())
        return;
    auto Time = UGameplayStatics::GetTimeSeconds(UWorld::GetWorld());
    if (Time < NextTime)
        return;
    NextTime = Time + 0.2;

    bool bOk = true;
    GCrashGuardDepth++;
    __try
    {
        TickAll(Time);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        bOk = false;
    }
    GCrashGuardDepth--;
    if (!bOk)
        Bots::Log("[Recharge] Tick faulted (%d)\n", ++Faults);
}
