#include "pch.h"
#include "../Public/Overlay.h"
#include "../Public/Configuration.h"
#include "../../FortniteGame/Public/FortPlayerControllerAthena.h"

void Overlay::Send(AActor* PlayerController, EOverlay Kind, const std::wstring& Values)
{
    if (!FConfiguration::bOverlay || !PlayerController || !PlayerController->IsA<AFortPlayerControllerAthena>())
        return;
    static const wchar_t* Names[] = { L"track", L"score", L"charges" };
    auto Packed = std::wstring(L"@AX:") + Names[(int)Kind] + L":0:" + Values;
    ((AFortPlayerControllerAthena*)PlayerController)->ClientMessage(FString(Packed.c_str()), FName(), 1.f);
}
