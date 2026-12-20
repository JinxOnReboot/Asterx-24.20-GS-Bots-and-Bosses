#pragma once
#include "../../pch.h"
#include <vector>

// Chapter 4 Reality Augments
class Augments
{
public:
    static void Tick();

    static void OnElimination(AActor* KillerController);

    static void HandleCommand(AActor* PlayerController, const std::vector<UEAllocatedString>& Args);

    static bool TryEquipSelector(AActor* PlayerController, const void* ItemGuid);
};
