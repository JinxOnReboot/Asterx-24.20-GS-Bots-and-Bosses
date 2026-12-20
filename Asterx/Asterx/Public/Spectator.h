#pragma once
#include "../../pch.h"

// Spectating after an elimination
class Spectator
{
public:
    static void Tick();
    static void Hook();

    static void OnPlayerDied(AActor* PlayerController, AActor* KillerPawn);

    static void OnElimination(AActor* VictimPawn, AActor* KillerPawn);

    static void OnMatchEnded(AActor* WinnerPawn, uint8 Team);

    static bool IsWatching(const AActor* PlayerController);
};
