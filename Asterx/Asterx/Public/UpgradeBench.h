#pragma once
#include "../../pch.h"

// Weapon upgrades
class UpgradeBench
{
public:
    static bool TryUpgrade(AActor* PlayerController, AActor* ReceivingActor);
};
