// ============================================================
// TLFileMultiLoader — Multi-PATCH TLFILE Loader for TOS
//
// Proxy DLL (dinput8.dll) that hooks the PATCH archive loading
// in Tales of Symphonia to enumerate ALL subdirectories under
// Files\WIN\PATCH\ and load each as a separate archive root.
//
// Directory structure:
//   {game_root}\Files\WIN\PATCH\{ANY_NAME}\FILEHEADER.TOFHDB
//   {game_root}\Files\WIN\PATCH\{ANY_NAME}\TLFILE.TLDAT
//
// The normal R01 PATCH loading still occurs via sub_625890.
// Custom folders get incrementing priorities above R01's.
// ============================================================

#include <Windows.h>
#include <cstdio>
#include <cstring>

// ============================================================
// Game addresses (TOS.exe, Steam release, non-ASLR, base 0x400000)
// ============================================================

// Hook site: inside sub_5A1C10 (main init), the call to sub_625890 for PATCH tier
//   5a2170  push    3000h           ; priority offset
//   5a2175  mov     ecx, eax        ; ECX = PATCH path string
//   5a2177  call    sub_625890      ; <-- we overwrite this 5-byte call
//   5a217c  add     esp, 4          ; caller cleanup (we must not touch this)
static constexpr DWORD ADDR_HOOK_SITE      = 0x5A2177;

// sub_625890 — AddRootPath
// Convention: ECX = path string, stack arg = priority offset, caller cleanup, plain retn
static constexpr DWORD ADDR_SUB_625890     = 0x625890;

// sub_5AAE50 — ArchiveRootInit
// Convention: ECX = full folder path, EDX = separator string ptr,
//             stack arg = absolute priority, caller cleanup, plain retn
static constexpr DWORD ADDR_SUB_5AAE50     = 0x5AAE50;

// Empty string in .rdata, used as separator argument to sub_5AAE50
static constexpr DWORD ADDR_SEPARATOR      = 0x72EA39;

// Base priority global (always 0x10000 at runtime)
static constexpr DWORD ADDR_BASE_PRIORITY  = 0x1C3D0F0;

// I/O buffer size patch sites in sub_5C1350:
//   0x5C1380 — immediate in "push 10000000h" (VirtualAlloc size)
//   0x5C13F0 — immediate in "mov [edi+0Ch], 10000000h" (capacity field)
static constexpr DWORD ADDR_IO_ALLOC_SIZE_IMM  = 0x5C1380;  // 4-byte LE immediate
static constexpr DWORD ADDR_IO_CAP_FIELD_IMM   = 0x5C13F0;  // 4-byte LE immediate
static constexpr DWORD IO_ORIG_SIZE            = 0x10000000; // 256 MB
static constexpr DWORD IO_NEW_SIZE             = 0x40000000; // 1024 MB


// Debug logging
static FILE* g_logFile = nullptr;

static void LogInit()
{
    if (!g_logFile)
        g_logFile = fopen("TLFileMultiLoader.log", "w");
}

static void Log(const char* fmt, ...)
{
    char buf[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    OutputDebugStringA(buf);
    if (g_logFile)
    {
        fputs(buf, g_logFile);
        fflush(g_logFile);
    }
}

// Game function wrappers
//
// Both sub_625890 and sub_5AAE50 use a non-standard convention:
// register params (ECX, EDX) + one stack arg + caller cleanup + plain retn.
// This requires inline ASM on MSVC x86.
static void __declspec(noinline) CallAddRootPath(const char* path, int priorityOffset)
{
    DWORD fn = ADDR_SUB_625890;
    __asm {
        push priorityOffset
        mov  ecx, path
        call fn
        add  esp, 4
    }
}

static void __declspec(noinline) CallArchiveRootInit(const char* path, const char* separator, int absPriority)
{
    DWORD fn = ADDR_SUB_5AAE50;
    __asm {
        push absPriority
        mov  edx, separator
        mov  ecx, path
        call fn
        add  esp, 4
    }
}


// Core logic: enumerate PATCH subdirectories and load
// Priority scheme:
//   Release tier:       base + 0x1000
//   DEVELOP tier:       base + 0x2000
//   PATCH R01 (normal): base + 0x3000
//   Custom folder 1:    base + 0x3010
//   Custom folder 2:    base + 0x3020
//   Custom folder N:    base + 0x3000 + N*0x10
static void __cdecl LoadMultiPatchArchives(const char* patchPath)
{
    Log("[TLFileMultiLoader] patchPath = \"%s\"\n", patchPath);

    CallAddRootPath(patchPath, 0x3000);

    char wildcard[MAX_PATH];
    sprintf_s(wildcard, "%s\\*", patchPath);

    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA(wildcard, &fd);
    if (hFind == INVALID_HANDLE_VALUE)
    {
        Log("[TLFileMultiLoader] PATCH directory not found or empty, skipping.\n");
        return;
    }

    const char* separator = (const char*)ADDR_SEPARATOR;
    int priorityOffset = 0x3010;

    do
    {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            continue;
        if (fd.cFileName[0] == '.')
        {
            if (fd.cFileName[1] == '\0') continue;
            if (fd.cFileName[1] == '.' && fd.cFileName[2] == '\0') continue;
        }

        char fullPath[MAX_PATH];
        sprintf_s(fullPath, "%s\\%s", patchPath, fd.cFileName);

        // Log TLDAT file size for diagnostics
        {
            char tldatPath[MAX_PATH];
            sprintf_s(tldatPath, "%s\\TLFILE.TLDAT", fullPath);
            HANDLE hFile = CreateFileA(tldatPath, GENERIC_READ, FILE_SHARE_READ,
                                       NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
            if (hFile != INVALID_HANDLE_VALUE)
            {
                DWORD sizeHigh = 0;
                DWORD sizeLow = GetFileSize(hFile, &sizeHigh);
                CloseHandle(hFile);
                Log("[TLFileMultiLoader]   TLDAT \"%s\": size = 0x%X%08X (%u high, %u low)\n",
                    fd.cFileName, sizeHigh, sizeLow, sizeHigh, sizeLow);
                Log("[TLFileMultiLoader]   *** Low-32 truncated = 0x%08X (%u bytes, %.1f MB) ***\n",
                    sizeLow, sizeLow, sizeLow / (1024.0 * 1024.0));
            }
        }

        int absPriority = *(int*)ADDR_BASE_PRIORITY + priorityOffset;
        Log("[TLFileMultiLoader] Loading \"%s\" (priority 0x%X)\n", fullPath, absPriority);

        CallArchiveRootInit(fullPath, separator, absPriority);
        priorityOffset += 0x10;

    } while (FindNextFileA(hFind, &fd));

    FindClose(hFind);
    Log("[TLFileMultiLoader] Finished enumerating PATCH subdirectories.\n");
}


// I/O buffer size increase
//
// The game allocates a 256 MB VirtualAlloc I/O buffer in sub_5C1350.
// With multiple large PATCH archives the async read requests can
// exceed this capacity, causing NoMemory. We patch the two
// immediate values (VirtualAlloc size + capacity field) before
// the game’s init runs, increasing the buffer to 1 GB.
static void IncreaseIOBufferSize()
{
    DWORD oldProt;

    // 1. Patch VirtualAlloc size: push 10000000h → push 40000000h
    DWORD* pAllocImm = (DWORD*)ADDR_IO_ALLOC_SIZE_IMM;
    VirtualProtect(pAllocImm, 4, PAGE_EXECUTE_READWRITE, &oldProt);
    if (*pAllocImm == IO_ORIG_SIZE)
    {
        *pAllocImm = IO_NEW_SIZE;
        Log("[TLFileMultiLoader] Patched I/O VirtualAlloc size: 0x%X → 0x%X (%u MB)\n",
            IO_ORIG_SIZE, IO_NEW_SIZE, IO_NEW_SIZE / (1024 * 1024));
    }
    else
    {
        Log("[TLFileMultiLoader] WARNING: expected 0x%X at 0x%X, got 0x%X — skipping alloc patch!\n",
            IO_ORIG_SIZE, ADDR_IO_ALLOC_SIZE_IMM, *pAllocImm);
    }
    VirtualProtect(pAllocImm, 4, oldProt, &oldProt);

    // 2. Patch capacity field: mov [edi+0Ch], 10000000h → 40000000h
    DWORD* pCapImm = (DWORD*)ADDR_IO_CAP_FIELD_IMM;
    VirtualProtect(pCapImm, 4, PAGE_EXECUTE_READWRITE, &oldProt);
    if (*pCapImm == IO_ORIG_SIZE)
    {
        *pCapImm = IO_NEW_SIZE;
        Log("[TLFileMultiLoader] Patched I/O capacity field: 0x%X → 0x%X (%u MB)\n",
            IO_ORIG_SIZE, IO_NEW_SIZE, IO_NEW_SIZE / (1024 * 1024));
    }
    else
    {
        Log("[TLFileMultiLoader] WARNING: expected 0x%X at 0x%X, got 0x%X — skipping cap patch!\n",
            IO_ORIG_SIZE, ADDR_IO_CAP_FIELD_IMM, *pCapImm);
    }
    VirtualProtect(pCapImm, 4, oldProt, &oldProt);
}

// VEH crash diagnosis (safety net)
static LONG CALLBACK VehHandler(PEXCEPTION_POINTERS pExInfo)
{
    DWORD code = pExInfo->ExceptionRecord->ExceptionCode;
    if (code == 0xE06D7363)  // C++ exception
    {
        DWORD eip = (DWORD)pExInfo->ExceptionRecord->ExceptionAddress;
        Log("[VEH] C++ exception at 0x%08X\n", eip);
    }
    else if (code == 0xC0000005)  // Access violation
    {
        DWORD eip = (DWORD)pExInfo->ExceptionRecord->ExceptionAddress;
        Log("[VEH] ACCESS VIOLATION at EIP=0x%08X\n", eip);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}


__declspec(naked) static void HookPatchLoad()
{
    __asm {
        push ecx
        call LoadMultiPatchArchives
        add  esp, 4
        ret
    }
}

static void InstallHook()
{
    Log("[TLFileMultiLoader] Installing hook at 0x%X...\n", ADDR_HOOK_SITE);

    BYTE* hookSite = (BYTE*)ADDR_HOOK_SITE;
    DWORD oldProtect;

    VirtualProtect(hookSite, 5, PAGE_EXECUTE_READWRITE, &oldProtect);
    hookSite[0] = 0xE8;
    *(DWORD*)(hookSite + 1) = (DWORD)&HookPatchLoad - (DWORD)(hookSite + 5);
    VirtualProtect(hookSite, 5, oldProtect, &oldProtect);

    Log("[TLFileMultiLoader] Hook installed.\n");
}

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved)
{
    if (fdwReason != DLL_PROCESS_ATTACH)
        return TRUE;

    LogInit();
    Log("[TLFileMultiLoader] DLL loaded.\n");

    IncreaseIOBufferSize();
    InstallHook();

    // VEH crash diagnosis — kept as safety net
    AddVectoredExceptionHandler(1, VehHandler);
    Log("[TLFileMultiLoader] VEH installed for crash diagnosis.\n");

    return TRUE;
}
