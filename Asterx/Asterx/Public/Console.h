#pragma once
#include <Windows.h>

// Server console: mode selection, and no freeze when someone clicks in the window
namespace Console
{
    inline DWORD WINAPI KeepRunning(LPVOID)
    {
        while (true)
        {
            auto Input = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
            if (Input != INVALID_HANDLE_VALUE)
            {
                DWORD Mode = 0;
                if (GetConsoleMode(Input, &Mode) && (Mode & (ENABLE_QUICK_EDIT_MODE | ENABLE_MOUSE_INPUT | ENABLE_INSERT_MODE)))
                    SetConsoleMode(Input, (Mode & ~(ENABLE_QUICK_EDIT_MODE | ENABLE_MOUSE_INPUT | ENABLE_INSERT_MODE)) | ENABLE_EXTENDED_FLAGS);
                CloseHandle(Input);
            }
            Sleep(1000);
        }
    }

    inline HANDLE Page = INVALID_HANDLE_VALUE;

    inline void OpenPage()
    {
        Page = CreateConsoleScreenBuffer(GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, CONSOLE_TEXTMODE_BUFFER, nullptr);
        if (Page != INVALID_HANDLE_VALUE && !SetConsoleActiveScreenBuffer(Page))
        {
            CloseHandle(Page);
            Page = INVALID_HANDLE_VALUE;
        }
        if (Page == INVALID_HANDLE_VALUE)
            Page = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        CONSOLE_CURSOR_INFO Cursor{ 25, FALSE };
        SetConsoleCursorInfo(Page, &Cursor);
    }

    inline void Show(const wchar_t* Text)
    {
        CONSOLE_SCREEN_BUFFER_INFO Info{};
        if (Page == INVALID_HANDLE_VALUE || !GetConsoleScreenBufferInfo(Page, &Info))
            return;
        DWORD Done = 0;
        FillConsoleOutputCharacterW(Page, L' ', (DWORD)Info.dwSize.X * Info.dwSize.Y, COORD{ 0, 0 }, &Done);
        SetConsoleCursorPosition(Page, COORD{ 0, 0 });
        WriteConsoleW(Page, Text, (DWORD)wcslen(Text), &Done, nullptr);
    }

    inline wchar_t AskKey(const wchar_t* Keys, int Seconds)
    {
        auto Input = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (Input == INVALID_HANDLE_VALUE)
            return 0;
        FlushConsoleInputBuffer(Input);
        wchar_t Pressed = 0;
        auto End = GetTickCount64() + Seconds * 1000ull;
        while (!Pressed && GetTickCount64() < End)
        {
            if (WaitForSingleObject(Input, 250) != WAIT_OBJECT_0)
                continue;
            INPUT_RECORD Record{};
            DWORD Read = 0;
            if (!ReadConsoleInputW(Input, &Record, 1, &Read))
                break;
            if (!Read || Record.EventType != KEY_EVENT || !Record.Event.KeyEvent.bKeyDown)
                continue;
            auto& Key = Record.Event.KeyEvent;
            for (auto Wanted = Keys; *Wanted && !Pressed; Wanted++)
                if (Key.uChar.UnicodeChar == *Wanted || Key.wVirtualKeyCode == *Wanted || Key.wVirtualKeyCode == *Wanted - L'0' + VK_NUMPAD0)
                    Pressed = *Wanted;
        }
        CloseHandle(Input);
        return Pressed;
    }

    inline void NeverFreeze()
    {
        if (auto Thread = CreateThread(nullptr, 0, KeepRunning, nullptr, 0, nullptr))
            CloseHandle(Thread);
    }
}
