// xNVSE plugin for the full-screen race menu. Game addresses: FalloutNV.exe 1.4.0.525, from fnv_decomp.
#include <windows.h>
#include <stdio.h>
#include <string.h>

struct NVSEInterface { UINT32 nvseVersion, runtimeVersion, editorVersion, isEditor; };  // first fields only
struct PluginInfo { UINT32 infoVersion; const char* name; UINT32 version; };

const DWORD kPick = 0x007fb790, kPickSize = 621;    // FORenderedMenu::Pick: cursor position -> menu position
const DWORD kIsMenuIDVisible = 0x00702680;          // bool __cdecl (int id, unsigned)

// Finds "push 0x40C; call target". Returns the call, or 0 unless there is exactly one.
static BYTE* FindCall(BYTE* code, DWORD size, DWORD target) {
    static const BYTE kPush[] = {0x68, 0x0C, 0x04, 0x00, 0x00, 0xE8};
    BYTE* found = 0;
    for (BYTE* p = code; p + 10 <= code + size; p++) {
        if (memcmp(p, kPush, sizeof kPush) || (DWORD)(p + 10) + *(DWORD*)(p + 6) != target) continue;
        if (found) return 0;
        found = p + 5;
    }
    return found;
}

#ifdef SELFTEST
#include <stdlib.h>
static void Check(bool ok, const char* what) { if (!ok) { printf("FAILED: %s\n", what); exit(1); } }
int main() {
    BYTE code[40];
    memset(code, 0x90, sizeof code);
    const DWORD target = 0x00702680;
    Check(!FindCall(code, sizeof code, target), "no call");
    for (int at = 3; at <= 30; at += 27) {  // the second call ends at the last byte
        BYTE call[10] = {0x68, 0x0C, 0x04, 0x00, 0x00, 0xE8};
        *(DWORD*)(call + 6) = target - (DWORD)(code + at + 10);
        memcpy(code + at, call, 10);
        if (at == 3) Check(FindCall(code, sizeof code, target) == code + 8 && !FindCall(code, sizeof code, target + 1), "one call");
    }
    Check(!FindCall(code, sizeof code, target), "two calls");
    puts("selftest ok");
}
#else
// The mouse half of the screen split in the original ISTV shader: while the race menu (0x40C) is open, Pick maps the
// cursor into the enlarged panel (u * 0.63 + 0.37, v * 0.65 + 0.34). Our shader has no split, so Pick must not do it.
static bool __cdecl RaceMenuNotVisible(int, unsigned) { return false; }

static void Log(const char* text) {
    FILE* f;
    if (fopen_s(&f, "Data\\NVSE\\Plugins\\RaceMenu.log", "w")) return;
    fprintf(f, "RaceMenu, built " __DATE__ " " __TIME__ "\n%s\n", text);
    fclose(f);
}

extern "C" __declspec(dllexport) bool NVSEPlugin_Query(const NVSEInterface* nvse, PluginInfo* info) {
    info->infoVersion = 1;
    info->name = "RaceMenu";
    info->version = 1;
    return !nvse->isEditor && nvse->runtimeVersion == 0x040020D0;  // 1.4.0.525
}

extern "C" __declspec(dllexport) bool NVSEPlugin_Load(const NVSEInterface*) {
    BYTE* call = FindCall((BYTE*)kPick, kPickSize, kIsMenuIDVisible);
    DWORD old;
    if (!call || !VirtualProtect(call, 5, PAGE_EXECUTE_READWRITE, &old)) {
        Log("mouse fix NOT applied: the game code is not as expected. Clicks in the race menu will miss.");
        return false;
    }
    *(DWORD*)(call + 1) = (DWORD)&RaceMenuNotVisible - (DWORD)(call + 5);
    VirtualProtect(call, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), call, 5);
    char text[64];
    sprintf_s(text, "mouse fix applied at %08X", (DWORD)call);
    Log(text);
    return true;
}
#endif
