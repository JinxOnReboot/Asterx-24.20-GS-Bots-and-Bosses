#pragma once
#include "../../pch.h"

// Item stacks carried by a player
class Items
{
public:
    static int32 Count(AActor* PlayerController, const class UFortItemDefinition* Definition);
    static int32 Give(AActor* PlayerController, const class UFortItemDefinition* Definition, int32 Amount);
    static bool Take(AActor* PlayerController, const class UFortItemDefinition* Definition, int32 Amount);

    static const class UFortItemDefinition* Gold();
    static const class UFortItemDefinition* LlamaCoin();
};
