#pragma once
#include "../../pch.h"
#include <string>

// Messages sent to the client DLL
enum class EOverlay
{
    Track,
    Score,
    Charges
};

class Overlay
{
public:
    static void Send(AActor* PlayerController, EOverlay Kind, const std::wstring& Values);
};
