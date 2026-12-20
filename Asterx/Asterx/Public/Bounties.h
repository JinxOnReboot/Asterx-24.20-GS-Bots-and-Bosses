#pragma once
#include "../../pch.h"

// Bounty boards
class Bounties
{
public:
    static void Tick();

    static bool OnInteract(AActor* PlayerController, AActor* ReceivingActor);

    static void OnElimination(AActor* VictimPlayerState, AActor* KillerPlayerState);

    static void EndAll();
};
