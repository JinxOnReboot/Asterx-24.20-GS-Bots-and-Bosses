#pragma once
#include "../../../../pch.h"

inline thread_local int GCrashGuardDepth = 0;

class FCrashReporter
{
public:
    static void Register();
};
