#include "../SDK/TargetBuild.h"

static_assert(TargetBuild::IsSupported(24.20, 25156858));
static_assert(!TargetBuild::IsSupported(26.30, 28509302));
static_assert(!TargetBuild::IsSupported(24.10, 25156858));
static_assert(!TargetBuild::IsSupported(24.20, 1));
static_assert(TargetBuild::DesiredBots(100, true, 1, 100) == 99);
static_assert(TargetBuild::DesiredBots(100, true, 4, 100) == 96);
static_assert(TargetBuild::DesiredBots(100, true, 0, 100) == 100);
static_assert(TargetBuild::DesiredBots(100, true, 100, 100) == 0);
static_assert(TargetBuild::DesiredBots(100, true, 101, 100) == 0);
static_assert(TargetBuild::DesiredBots(95, false, 1, 100) == 95);
static_assert(TargetBuild::DesiredBots(1000, false, 1, 100) == 99);
static_assert(TargetBuild::DesiredBots(100, true, 1, 16) == 15);
static_assert(TargetBuild::DesiredBots(0, true, 1, 100) == 0);
static_assert(TargetBuild::DesiredBots(-5, false, 1, 100) == 0);
static_assert(TargetBuild::DesiredBots(100, true, 1, 0) == 0);
static_assert(TargetBuild::DesiredBots(100, true, -1, 100) == 100);
static_assert(TargetBuild::DesiredBots(100, true, 1, -1) == 0);

int main() { return 0; }
