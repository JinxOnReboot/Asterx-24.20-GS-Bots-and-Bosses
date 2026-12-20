// Checks the signature finders against a Fortnite executable without running it. See OfflineScan.ps1.
#define _Inits _OfflineScanInits
#include "pch.h"
#undef _Inits
#include "../Asterx/Asterx/Public/Finders.h"
#include "../Asterx/Asterx/Plugins/CrashReporter/Public/CrashReporter.h"
#include <fstream>

static uint8_t* MapImage(const wchar_t* Path, size_t& OutSize)
{
    std::ifstream File(Path, std::ios::binary | std::ios::ate);
    if (!File)
        return nullptr;
    std::vector<uint8_t> Raw((size_t)File.tellg());
    File.seekg(0);
    File.read((char*)Raw.data(), Raw.size());

    auto Dos = (IMAGE_DOS_HEADER*)Raw.data();
    auto Nt = (IMAGE_NT_HEADERS64*)(Raw.data() + Dos->e_lfanew);
    if (Dos->e_magic != IMAGE_DOS_SIGNATURE || Nt->Signature != IMAGE_NT_SIGNATURE)
        return nullptr;

    OutSize = Nt->OptionalHeader.SizeOfImage;
    auto Base = (uint8_t*)VirtualAlloc(nullptr, OutSize + 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!Base)
        return nullptr;

    memcpy(Base, Raw.data(), Nt->OptionalHeader.SizeOfHeaders);
    auto Section = IMAGE_FIRST_SECTION(Nt);
    for (int i = 0; i < Nt->FileHeader.NumberOfSections; i++, Section++)
        if (Section->SizeOfRawData)
            memcpy(Base + Section->VirtualAddress, Raw.data() + Section->PointerToRawData, (std::min)(Section->SizeOfRawData, Section->Misc.VirtualSize));

    auto Delta = (int64_t)Base - (int64_t)Nt->OptionalHeader.ImageBase;
    auto& Relocs = Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC];
    for (uint32_t Offset = 0; Offset < Relocs.Size;)
    {
        auto Block = (IMAGE_BASE_RELOCATION*)(Base + Relocs.VirtualAddress + Offset);
        if (!Block->SizeOfBlock)
            break;
        auto Entries = (uint16_t*)(Block + 1);
        for (size_t i = 0; i < (Block->SizeOfBlock - sizeof(*Block)) / 2; i++)
            if ((Entries[i] >> 12) == IMAGE_REL_BASED_DIR64)
                *(int64_t*)(Base + Block->VirtualAddress + (Entries[i] & 0xFFF)) += Delta;
        Offset += Block->SizeOfBlock;
    }

    auto& Exceptions = Nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
    RtlAddFunctionTable((PRUNTIME_FUNCTION)(Base + Exceptions.VirtualAddress), Exceptions.Size / sizeof(RUNTIME_FUNCTION), (DWORD64)Base);
    return Base;
}

uintptr_t FindStringUse(const wchar_t* Needle);

static int Found = 0, Missing = 0, RuntimeOnly = 0;

static bool IsFunctionStart(uint64_t Address)
{
    DWORD64 Base = 0;
    auto Entry = RtlLookupFunctionEntry(Address, &Base, nullptr);
    return Entry && Base + Entry->BeginAddress == Address;
}

static uint64_t GuardedCall(uint64_t (*Finder)(), bool& bFaulted)
{
    __try
    {
        return Finder();
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        bFaulted = true;
        return 0;
    }
}

static void Report(const char* Name, uint64_t (*Finder)())
{
    bool bFaulted = false;
    auto Address = GuardedCall(Finder, bFaulted);
    if (bFaulted)
    {
        RuntimeOnly++;
        printf("  RUNTIME  %s\n", Name);
    }
    else if (!Address)
    {
        Missing++;
        printf("  MISSING  %s\n", Name);
    }
    else
    {
        Found++;
        bool bInImage = Address >= ImageBase && Address < ImageBase + Memcury::PE::GetNTHeaders()->OptionalHeader.SizeOfImage;
        if (bInImage)
            printf("  ok       %-42s +0x%llx%s\n", Name, Address - ImageBase, IsFunctionStart(Address) ? "" : "  (not a function start)");
        else
            printf("  ok       %-42s 0x%llx (value)\n", Name, Address);
    }
}

static void ReportChangelist()
{
    auto Text = Memcury::PE::Section::GetSection(".text");
    auto Bytes = (uint8_t*)Text.GetSectionStart().Get();
    int Hits = 0;
    for (uint32_t i = 64; i + 64 < Text.GetSectionSize() && Hits < 4; i++)
    {
        if (*(uint32_t*)(Bytes + i) != (uint32_t)TargetBuild::Changelist)
            continue;
        Hits++;
        printf("  CL immediate at +0x%llx:", (uint64_t)(Bytes + i) - ImageBase);
        for (int j = -40; j < 24; j++)
            printf(" %02X", Bytes[(int64_t)i + j]);
        printf("\n");
    }
    printf("  changelist %llu referenced: %s\n", (unsigned long long)TargetBuild::Changelist, Hits ? "yes" : "NO");
}

static void ReportWideString(const wchar_t* Needle)
{
    auto RData = Memcury::PE::Section::GetSection(".rdata");
    auto Start = (const wchar_t*)RData.GetSectionStart().Get();
    auto Count = RData.GetSectionSize() / 2;
    auto Length = wcslen(Needle);
    for (size_t i = 0; i + Length < Count; i++)
    {
        if (Start[i] != Needle[0] || wcsncmp(Start + i, Needle, Length) != 0)
            continue;
        printf("  ok       \"%ls\" at +0x%llx\n", Needle, (uint64_t)(Start + i) - ImageBase);
        return;
    }
    printf("  MISSING  \"%ls\"\n", Needle);
}

int wmain(int ArgCount, wchar_t** Args)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (ArgCount < 3)
    {
        printf("usage: offline_scan <FortniteClient-Win64-Shipping.exe> <engine version>\n");
        return 2;
    }

    size_t Size = 0;
    auto Base = MapImage(Args[1], Size);
    if (!Base)
    {
        printf("Couldn't map the executable.\n");
        return 2;
    }

    ImageBase = (uint64_t)Base;
    VersionInfo.EngineVersion = _wtof(Args[2]);
    VersionInfo.FortniteVersion = TargetBuild::FortniteVersion;
    VersionInfo.Changelist = TargetBuild::Changelist;
    printf("Mapped %zu bytes, checking as FN %.2f UE %.1f\n", Size, VersionInfo.FortniteVersion, VersionInfo.EngineVersion);

    printf("\n[build]\n");
    ReportChangelist();

    printf("\n[sdk]\n");
    auto ProcessEvent = ResolveOffsets();
#define SDK_ADDRESS(Name) Report(#Name, []() -> uint64_t { return Offsets::Name; })
    printf("  ResolveOffsets: %s (ProcessEvent +0x%llx)\n", ProcessEvent ? "complete" : "INCOMPLETE", ProcessEvent ? ProcessEvent - ImageBase : 0);
    SDK_ADDRESS(Realloc);
    SDK_ADDRESS(AppendString);
    SDK_ADDRESS(GObjectsChunked);
    SDK_ADDRESS(Step);
    SDK_ADDRESS(StepExplicitProperty);
    SDK_ADDRESS(GetInterfaceAddress);
    SDK_ADDRESS(StaticFindObject);
    SDK_ADDRESS(StaticLoadObject);
    SDK_ADDRESS(FNameConstructor);
    SDK_ADDRESS(SpawnActor);

    if (Offsets::StepExplicitProperty)
        for (int i = 0; i < 40; i++)
        {
            auto Code = (uint8_t*)Offsets::StepExplicitProperty + i;
            if (Code[0] == 0x41 && Code[1] == 0x8B && Code[2] == 0x40)
            {
                printf("  PropertyFlags: exe 0x%x, asterx 0x%x -> %s\n", Code[3], Offsets::PropertyFlags, Code[3] == Offsets::PropertyFlags ? "match" : "MISMATCH");
                break;
            }
        }

    printf("\n[finders]\n");
#define FINDER(Name) Report(#Name, []() -> uint64_t { return (uint64_t)Find##Name(); })
#include "finder_list.inl"

    printf("\n[null / return true patches]\n");
    bool bFaulted = false;
    GuardedCall([]() -> uint64_t { FindNullsAndRetTrues(); return 1; }, bFaulted);
    int NullCount = 0, RetTrueCount = 0;
    for (auto& Address : NullFuncs)
        NullCount += Address != 0;
    for (auto& Address : RetTrueFuncs)
        RetTrueCount += Address != 0;
    printf("  null %d/%zu, return true %d/%zu%s\n", NullCount, NullFuncs.size(), RetTrueCount, RetTrueFuncs.size(), bFaulted ? " (stopped early, needs the live game)" : "");
    for (auto& Address : NullFuncs)
        if (Address)
            printf("    null     +0x%llx%s\n", Address - ImageBase, IsFunctionStart(Address) ? "" : "  (not a function start)");
    for (auto& Address : RetTrueFuncs)
        if (Address)
            printf("    ret true +0x%llx%s\n", Address - ImageBase, IsFunctionStart(Address) ? "" : "  (not a function start)");

    printf("\n[bots]\n");
    ReportWideString(L"Can't create/initialize inventory on AI");
    Report("bot inventory setup function", []() -> uint64_t {
        DWORD64 Image = 0;
        auto Use = FindStringUse(L"Can't create/initialize inventory on AI");
        auto Entry = Use ? RtlLookupFunctionEntry(Use, &Image, nullptr) : nullptr;
        return Entry ? Image + Entry->BeginAddress : 0;
    });

    printf("\n[scans outside Finders.cpp]\n");
#define PATTERN(Name, ...)                                                                                                                                                                                            \
    Report(Name, []() -> uint64_t {                                                                                                                                                                                   \
        for (auto Pattern : { __VA_ARGS__ })                                                                                                                                                                          \
            if (auto Address = Memcury::Scanner::FindPattern(Pattern).Get())                                                                                                                                          \
                return Address;                                                                                                                                                                                       \
        return 0;                                                                                                                                                                                                     \
    })
    PATTERN("CheckCheckpointHeartBeat", "48 89 5C 24 10 48 89 6C 24 20 56 57 41 54 41 56 41 57 48 81 EC ? ? ? ? 65 48 8B 04 25 ? ? ? ? 4C 8B F9",
            "48 89 5C 24 ? 48 89 6C 24 ? 48 89 74 24 ? 57 41 54 41 55 41 56 41 57 48 81 EC ? ? ? ? 65 48 8B 04 25 ? ? ? ? 4C 8B E9",
            "48 89 5C 24 ? 48 89 6C 24 ? 56 57 41 54 41 55 41 56 48 81 EC ? ? ? ? 65 48 8B 04 25");
    Report("net mode check (Misc.cpp)", []() -> uint64_t {
        auto Pattern = Memcury::Scanner::FindPattern("48 8B 01 FF 90 ? ? ? ? 48 8B 8B ? ? ? ? 48 85 C9 74 ? 48 8B 01 FF 90 ? ? ? ? 48 8D 8B");
        if (!Pattern.Get())
            return 0;
        auto Patch = (uint8_t*)Pattern.ScanFor({ 0x48, 0x89, 0x5C }, false).ScanFor({ 0x83, 0xF8, 0x02 }).Get();
        return Patch[0] == 0x83 && Patch[1] == 0xF8 && Patch[2] == 2 ? (uint64_t)Patch : 0;
    });
    PATTERN("SetOwningInventory", "48 85 D2 74 ? 80 BA ? ? ? ? ? 75 ? 48 89 91", "48 83 EC ? 48 85 D2 74 ? 80 BA ? ? ? ? ? 75 ? 48 81 C1");
    PATTERN("SetIsInsideSafeZone", "74 ? 33 D2 48 8B ? E8 ? ? ? ? 48 8B ? 41 8A ? 48 8B ? FF 90", "74 ? 33 D2 48 8B ? E8 ? ? ? ? 48 8B ? B2 01 48 8B ? FF 90");
    PATTERN("EquipVehicleWeapon", "48 89 5C 24 ? 57 48 83 EC ? 41 80 78 ? ? 48 8B DA 48 8B F9");

    printf("\n[native functions behind exec thunks]\n");
#define NATIVE(Name, ...) Report(Name, []() -> uint64_t { return FindFunctionCall(L"" Name, std::vector<uint8_t>{ __VA_ARGS__ }); })
    NATIVE("OnDamageServer", 0x48, 0x8B, 0xC4);
    NATIVE("ClientOnPawnDied", 0x48, 0x8B, 0xC4);
    NATIVE("K2_OnUnEquip", 0x48, 0x89, 0x5C);
    NATIVE("OnAuthorityRandomUpgradeApplied", 0x48, 0x89, 0x5C);

    printf("\n[client]\n");
    Report("SelectReset", []() -> uint64_t {
        auto Scanner = Memcury::Scanner::FindStringRef<const wchar_t*>(L"EditModeInputComponent0");
        if (!Scanner.Get())
            return 0;
        Scanner.ScanFor({ 0x48, 0x8D, 0x05 }, true, 1);
        return Scanner.ScanFor({ 0x48, 0x8D, 0x05 }, true).RelativeOffset(3).Get();
    });
    Report("CompleteBuildingEditInteraction", []() -> uint64_t {
        auto Start = Memcury::Scanner::FindStringRef<const wchar_t*>(L"EditModeInputComponent0").Get();
        auto RData = Memcury::PE::Section::GetSection(".rdata");
        for (int i = 1; Start && i < 0x5000; i++)
        {
            auto Code = (uint8_t*)Start + i;
            if (Code[0] != 0x48 || Code[1] != 0x8D)
                continue;
            auto Target = Memcury::Scanner(Code).RelativeOffset(3).Get();
            if (RData.isInSection(Target) && strcmp((char*)Target, "CompleteBuildingEditInteraction") == 0)
                return Memcury::Scanner(Code).ScanFor({ 0x48, 0x8D }, false).RelativeOffset(3).Get();
        }
        return 0;
    });

    printf("\n%d found, %d missing, %d need the live game\n", Found, Missing, RuntimeOnly);
    return ProcessEvent ? 0 : 1;
}
