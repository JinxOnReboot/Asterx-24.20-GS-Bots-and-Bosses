#pragma once
#include "../../pch.h"
#include <vector>

// Conversation screen of benches, vending machines and bounty boards
class Talk
{
public:
    enum class EKind
    {
        Sell,
        Upgrade,
        Bounty,
        Leave
    };

    struct FOption
    {
        EKind Kind = EKind::Sell;
        const class UFortItemDefinition* Item = nullptr;
        const class UFortItemDefinition* Next = nullptr;
        int32 Cost = 0;
        int32 Count = 1;
        int32 Stock = 1;
        bool bAfford = true;
    };

    using FOffers = void (*)(AActor* PlayerController, AActor* Station, std::vector<FOption>& Options);
    using FChoose = bool (*)(AActor* PlayerController, AActor* Station, int32 Option);

    static bool Start(AActor* PlayerController, AActor* Station, const wchar_t* Database, FOffers Offers, FChoose Choose, const wchar_t* Words = L"");

    static void Tick();
};
