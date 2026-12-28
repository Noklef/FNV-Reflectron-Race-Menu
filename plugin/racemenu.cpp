// xNVSE plugin for the full-screen race menu. Game addresses: FalloutNV.exe 1.4.0.525, from fnv_decomp.
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

struct NVSEInterface { UINT32 nvseVersion, runtimeVersion, editorVersion, isEditor; };  // first fields only
struct PluginInfo { UINT32 infoVersion; const char* name; UINT32 version; };

// Finds the call to target. Returns it, or 0 unless there is exactly one.
static BYTE* FindCall(BYTE* code, DWORD size, DWORD target) {
    BYTE* found = 0;
    for (BYTE* p = code; p + 5 <= code + size; p++) {
        if (*p != 0xE8 || (DWORD)(p + 5) + *(DWORD*)(p + 1) != target) continue;
        if (found) return 0;
        found = p;
    }
    return found;
}

// The Screen quad fits the view at 75 degrees with the default scale of 0.5 (see build.js).
static float ScreenScale(float fov, float terminalFov) {
    const float kRadians = 3.14159265f / 180;
    return 0.5f * tanf(fov * kRadians * terminalFov) / tanf(75 * kRadians * 0.15f);
}

// The option list whose tab is lit. The lists 10-18 are the parts of the face, below list 9 (Features).
static int TabList(int list) { return list >= 10 && list <= 18 ? 9 : list; }

#ifdef SELFTEST
#include <stdlib.h>
static void Check(bool ok, const char* what) { if (!ok) { printf("FAILED: %s\n", what); exit(1); } }
int main() {
    BYTE code[40];
    memset(code, 0x90, sizeof code);
    const DWORD target = 0x00702680;
    Check(!FindCall(code, sizeof code, target), "no call");
    for (int at = 3; at <= 35; at += 32) {  // the second call ends at the last byte
        code[at] = 0xE8;
        *(DWORD*)(code + at + 1) = target - (DWORD)(code + at + 5);
        if (at == 3) Check(FindCall(code, sizeof code, target) == code + 3 && !FindCall(code, sizeof code, target + 1), "one call");
    }
    Check(!FindCall(code, sizeof code, target), "two calls");
    Check(fabsf(ScreenScale(75, 0.15f) - 0.5f) < 1e-5f, "scale at 75");
    Check(fabsf(ScreenScale(95, 0.15f) - 0.6374f) < 1e-3f, "scale at 95");  // tan(14.25) / tan(11.25) / 2
    Check(TabList(9) == 9 && TabList(10) == 9 && TabList(18) == 9 && TabList(19) == 19, "tab of a list");
    puts("selftest ok");
}
#else
struct Tile;
struct Setting { void* vtable; float value; const char* name; };
struct RaceSexMenu {
    void** vtable;
    Tile* root;
    BYTE pad08[0x78 - 0x08];
    Tile* background;       // 0x78, id 0. The tabs are its children
    BYTE pad7c[0x88 - 0x7C];
    Tile *back, *next;      // 0x88, 0x8C
    BYTE pad90[0xD8 - 0x90];
    void* npc;              // 0xD8
    BYTE padDC[0x120 - 0xDC];
    int lastList;           // 0x120, the list where the next button is DONE
};
static_assert(offsetof(RaceSexMenu, back) == 0x88 && offsetof(RaceSexMenu, npc) == 0xD8 && offsetof(RaceSexMenu, lastList) == 0x120, "layout");

enum { kVisible = 0xFA3, kString = 0xFC4, kClickSound = 0xFCB, kUser0 = 0x1004, kUser7 = 0x100B, kUser8 = 0x100C };
enum { kFirstTabID = 200, kNumTabs = 9 };
enum { kRight = 3, kLeft = 4, kLB = 13, kRB = 14 };  // the game sends Shift + Left / Right as LB / RB
enum { kDoClick = 3, kDoIdle = 11, kDoGamepad = 14 };  // vtable slots

static const auto GetFloat = (float(__thiscall*)(Tile*, int))0x00A011B0;
static const auto SetFloat = (void(__thiscall*)(Tile*, int, float, bool))0x00A012D0;
static const auto SetString = (void(__thiscall*)(Tile*, int, const char*, bool))0x00A01350;
static const auto GetChildByID = (Tile*(__thiscall*)(Tile*, int))0x00A03EB0;
static const auto PlayTileSound = (void(__thiscall*)(Tile*, int))0x00A0B110;
static const auto IsTopMenuID = (bool(__cdecl*)(int))0x00702450;
static const auto GetSex = (int(__thiscall*)(void*))0x005F0CC0;  // 1 = female
static const auto SetActiveList = (bool(__thiscall*)(RaceSexMenu*, int))0x007AF180;
static const auto CreateLists = (void(__thiscall*)(RaceSexMenu*, int))0x007ACB60;  // RaceSexMenu::_Create

static void** const kVtable = (void**)0x01075974;
static void(__thiscall* DoClick)(RaceSexMenu*, int, Tile*);
static void(__thiscall* DoIdle)(RaceSexMenu*);
static bool(__thiscall* DoGamepad)(RaceSexMenu*, int, float);

static void Log(const char* text) {
    static const char* mode = "w";
    FILE* f;
    if (fopen_s(&f, "Data\\NVSE\\Plugins\\RaceMenu.log", mode)) return;
    mode = "a";
    fprintf(f, "%s\n", text);
    fclose(f);
}

// Makes the Screen quad fill the view, for the current FOV and for all contexts.
static void FitScreen() {
    Setting* const fov = (Setting*)0x01203150, * const terminalFov = (Setting*)0x011DB5EC;
    Setting* const scale = (Setting*)0x011DB544, * const zoom = (Setting*)0x011DB570;
    Setting* const vPos = (Setting*)0x011DB594, * const hPos = (Setting*)0x011DB5CC;
    if (strcmp(fov->name, "fDefaultFOV:Display") || strcmp(terminalFov->name, "fRenderedTerminalFOV:RenderedTerminal") ||
        strcmp(scale->name, "fRaceSexMenuScale:RenderedTerminal") || strcmp(zoom->name, "fRaceSexMenuZoom:RenderedTerminal") ||
        strcmp(vPos->name, "fRaceSexMenuVPos:RenderedTerminal") || strcmp(hPos->name, "fRaceSexMenuHPos:RenderedTerminal")) {
        Log("screen size NOT set: the game settings are not as expected");
        return;
    }
    scale->value = ScreenScale(fov->value, terminalFov->value);
    zoom->value = 80;  // the barber and surgeon use this distance, a new character always uses 80
    vPos->value = hPos->value = 0;
    char text[64];
    sprintf_s(text, "opened: FOV %g, screen scale %g", fov->value, scale->value);
    Log(text);
}

static void __fastcall OnCreateLists(RaceSexMenu* menu, void*, int context) {
    FitScreen();
    CreateLists(menu, context);
    SetFloat(menu->root, kUser7, (float)context, true);
}

static int CurrentList(RaceSexMenu* menu) { return (int)GetFloat(menu->root, kUser0); }

// Opens the next visible tab in one direction. Returns false if there is none.
static bool ChangeTab(RaceSexMenu* menu, int step) {
    const int list = TabList(CurrentList(menu));
    int tab = 0;
    for (; tab < kNumTabs; tab++) {
        Tile* tile = GetChildByID(menu->background, kFirstTabID + tab);
        if (tile && (int)GetFloat(tile, kUser0) == list) break;
    }
    if (tab == kNumTabs) return false;
    while ((tab += step) >= 0 && tab < kNumTabs) {
        Tile* tile = GetChildByID(menu->background, kFirstTabID + tab);
        if (!tile || !GetFloat(tile, kVisible)) continue;
        SetActiveList(menu, (int)GetFloat(tile, kUser0));
        PlayTileSound(tile, kClickSound);
        return true;
    }
    return false;
}

static void __fastcall OnClick(RaceSexMenu* menu, void*, int id, Tile* tile) {
    if (tile && id >= kFirstTabID && id < kFirstTabID + kNumTabs) SetActiveList(menu, (int)GetFloat(tile, kUser0));
    else DoClick(menu, id, tile);
}

static bool __fastcall OnGamepad(RaceSexMenu* menu, void*, int button, float value) {
    const bool top = IsTopMenuID(0x40C);
    // After the last tab, RB does what it does in the original menu: it asks if the character is done.
    if (top && (button == kLB || button == kRB) && ChangeTab(menu, button == kRB ? 1 : -1)) return true;
    if (DoGamepad(menu, button, value)) return true;
    return top && (button == kLeft || button == kRight) && ChangeTab(menu, button == kRight ? 1 : -1);
}

static void __fastcall OnIdle(RaceSexMenu* menu, void*) {
    int list = CurrentList(menu);
    // The lists 3 (Hair) and 4 (Customize) only link to lists that have a tab.
    if (list == 3 || list == 4) SetActiveList(menu, list = list == 3 ? 5 : 9);
    // Character Preset Menu may add lists of its own from 20 up. Leave those alone.
    if (list < 20 && list != menu->lastList) {
        menu->lastList = list;  // the menu can be finished from every list
        SetFloat(menu->next, kVisible, 1, true);
        SetString(menu->next, kString, *(const char**)0x011DA70C, true);  // "DONE" in the game language
    }
    // Lists with a tab need no back button. On list 0 it belongs to Character Preset Menu.
    // Every frame, because SetActiveList shows it again, also for the list that is already open.
    if (list && list < 20 && TabList(list) == list) SetFloat(menu->back, kVisible, 0, true);
    SetFloat(menu->root, kUser8, GetSex(menu->npc) == 1 ? 1.0f : 0.0f, true);
    DoIdle(menu);
}

// The mouse half of the screen split in the original ISTV shader: while the race menu (0x40C) is open, FORenderedMenu::Pick
// maps the cursor into the enlarged panel (u * 0.63 + 0.37, v * 0.65 + 0.34). Our shader has no split, so Pick must not do it.
static bool __cdecl RaceMenuNotVisible(int, unsigned) { return false; }

static void Write(void* address, DWORD value) {
    DWORD old;
    VirtualProtect(address, 4, PAGE_EXECUTE_READWRITE, &old);
    *(DWORD*)address = value;
    VirtualProtect(address, 4, old, &old);
    FlushInstructionCache(GetCurrentProcess(), address, 4);
}

// Puts the hook in a vtable slot and returns what was there, so hooks of other plugins still run.
static void* HookSlot(int slot, void* hook) {
    void* previous = kVtable[slot];
    Write(&kVtable[slot], (DWORD)hook);
    return previous;
}

extern "C" __declspec(dllexport) bool NVSEPlugin_Query(const NVSEInterface* nvse, PluginInfo* info) {
    info->infoVersion = 1;
    info->name = "RaceMenu";
    info->version = 1;
    return !nvse->isEditor && nvse->runtimeVersion == 0x040020D0;  // 1.4.0.525
}

extern "C" __declspec(dllexport) bool NVSEPlugin_Load(const NVSEInterface*) {
    Log("RaceMenu, built " __DATE__ " " __TIME__);
    BYTE* visibleCall = FindCall((BYTE*)0x007FB790, 621, 0x00702680);  // FORenderedMenu::Pick -> Interface_IsMenuIDVisible
    BYTE* createCall = FindCall((BYTE*)0x007AC730, 644, 0x007ACB60);   // RaceSexMenu::Create -> _Create
    if (!visibleCall || !createCall) {
        Log("NOT active: the game code is not as expected. The category bar does not work and clicks miss.");
        return false;
    }
    Write(visibleCall + 1, (DWORD)&RaceMenuNotVisible - (DWORD)(visibleCall + 5));
    Write(createCall + 1, (DWORD)&OnCreateLists - (DWORD)(createCall + 5));
    *(void**)&DoClick = HookSlot(kDoClick, &OnClick);
    *(void**)&DoIdle = HookSlot(kDoIdle, &OnIdle);
    *(void**)&DoGamepad = HookSlot(kDoGamepad, &OnGamepad);
    char text[96];
    sprintf_s(text, "active: calls at %08X and %08X", (DWORD)visibleCall, (DWORD)createCall);
    Log(text);
    return true;
}
#endif
