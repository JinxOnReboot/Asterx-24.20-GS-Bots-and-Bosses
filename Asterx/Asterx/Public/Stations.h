#pragma once
#include "../../pch.h"

// Upgrade benches and vending machines
class Stations
{
public:
    static bool IsUpgradeBench(AActor* Actor);
    static bool IsVendingMachine(AActor* Actor);

    static bool OnInteract(AActor* PlayerController, AActor* Actor);

    static void Tick();
};
