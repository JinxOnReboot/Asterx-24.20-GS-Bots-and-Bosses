#pragma once
#include "../../pch.h"

// Arena HUD, bounty card and weapon charges
class ClientOverlay
{
public:
    static bool Install();
    static void Prepare();
};

void ClientLog(const char* Text);
