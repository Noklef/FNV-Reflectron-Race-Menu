// xNVSE plugin for the full-screen race menu. Game addresses: FalloutNV.exe 1.4.0.525, from fnv_decomp.
#include <algorithm>
#include <vector>
#include <windows.h>
#include <d3d9.h>
#include <initializer_list>
#include <math.h>
#include <stdio.h>
#include <string.h>

struct NVSEInterface { UINT32 nvseVersion, runtimeVersion, editorVersion, isEditor; };  // first fields only
struct PluginInfo { UINT32 infoVersion; const char* name; UINT32 version; };

// ---- Calculations, also used by the self-test ----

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

static bool IsGameList(int list) { return list >= 0 && list < 20; }

// The option list whose tab is lit. The lists 10-18 are the parts of the face, below list 9 (Features).
static int TabList(int list) { return list >= 10 && list <= 18 ? 9 : list; }

// How the character is framed. The menu space is 1280 x 960, of which y 120..840 is visible.
// A view is half the picture width at the character, and the height at the picture centre as a fraction of the body height.
struct View { float halfWidth, centre; };
static const View kNear = {22, 0.9f}, kFar = {60, 0.778f};    // the ends of the zoom range, for a body of kBodyHeight: the face, and head to waist
// Half the picture width that shows the whole body. Only camera mode goes that far, up to twice this.
static const float kWholeBody = 150;
static const float kBodyHeight = 128;
static const float kFaceZoom = 0.42f, kBodyZoom = 1;          // one wheel step is 0.125
static const float kLens = 0.5f;                              // half the picture width at distance 1
static const float kShift = (830 - 640) / 640.0f;             // x 380..1280 is free, so the character stands at x 830

// The world camera has the wide lens of the game. Up close that needs a camera almost at the skin, which distorts the face. So the camera stays as
// far away as the nearest studio view, and the lens gets longer instead. halfWidth is half the picture width at the character.
static float WorldLens(float halfWidth, float gameLens) { return min(gameLens, halfWidth * kLens / kNear.halfWidth); }

// Places the world camera so that it shows the character like the studio camera does. The studio camera is at 0, looks north and has the
// character at "studio". In the world the character is at "place" and the studio is turned by "turn". lens = half the picture width at distance 1.
static void PlaceCamera(const float studio[3], const float turn[3][3], const float place[3], float lens, float (&camera)[3]) {
    // The world camera has no shifted picture, so it stands to the left.
    const float offset[3] = {-studio[0] - kShift * kLens * studio[1], -studio[1] * kLens / lens, -studio[2]};
    for (int i = 0; i < 3; i++) camera[i] = place[i] + turn[i][0] * offset[0] + turn[i][1] * offset[1] + turn[i][2] * offset[2];
}

static void Multiply(const float a[3][3], const float b[3][3], float (&result)[3][3]) {
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) result[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
}

// The camera of camera mode. It looks at a point on the vertical axis of the body and goes around that point.
struct FreeView {
    float halfWidth, wantedWidth;  // half the picture width at the character, now and after the zoom
    float side, height, pitch;     // the character is this far right of the centre, the point is this high, the camera looks down by this angle

    void Zoom(float steps) { wantedWidth = min(max(wantedWidth * powf(0.85f, steps), kNear.halfWidth), 2 * kWholeBody); }

    // x and y are in menu units and the character follows them.
    void Move(float x, float y) {
        side += x * halfWidth / 640;
        height += y * halfWidth / 640 / cosf(pitch);
    }

    // Keeps the character near the picture and the camera above the feet.
    void Limit(float lens) {
        side = min(max(side, -kWholeBody), kWholeBody);
        height = min(max(height, 0), 1.2f * kBodyHeight);
        const float lowest = asinf(min(max((10 - height) * lens / halfWidth, -1), 1));
        pitch = min(max(pitch, max(lowest, -1.2f)), 1.2f);
    }

    void Place(const float turn[3][3], const float place[3], float lens, float (&look)[3][3], float (&camera)[3]) const {
        const float c = cosf(pitch), s = sinf(pitch), tilt[3][3] = {{1, 0, 0}, {0, c, s}, {0, -s, c}};
        Multiply(turn, tilt, look);
        for (int i = 0; i < 3; i++) camera[i] = place[i] - look[i][0] * side - look[i][1] * halfWidth / lens;
        camera[2] += height;
    }
};

// Where the body goes for a barber chair, and the direction in which it looks (second column). The chair's own place is the middle of the chair.
static void SeatInChair(const float chair[3], float heading, float place[3], float facing[3][3]) {
    const float s = sinf(heading), c = cosf(heading), turned[3][3] = {{c, s, 0}, {-s, c, 0}, {0, 0, 1}};
    memcpy(facing, turned, sizeof turned);
    memcpy(place, chair, 3 * sizeof(float));
    place[2] -= 33.9f;  // to the floor, from the furniture markers in OfficeChairRuined01.nif
}

// The opposite of a turn around the vertical axis. The turn can also contain the width of the body. Returns false if there is no turn to read.
static bool TurnBack(const float turn[3][3], float (&back)[3][3]) {
    const float size = sqrtf(turn[0][0] * turn[0][0] + turn[1][0] * turn[1][0]);
    if (size == 0) return false;
    const float result[3][3] = {{turn[0][0] / size, turn[1][0] / size, 0}, {turn[0][1] / size, turn[1][1] / size, 0}, {0, 0, 1}};
    memcpy(back, result, sizeof back);
    return true;
}

// Finds the one place in the code that loads a float constant, by address or as part of the instruction. Returns 0 unless there is exactly one.
static BYTE* FindConstant(BYTE* code, DWORD size, float value) {
    BYTE* found = 0;
    for (BYTE* p = code + 2; p + 4 <= code + size; p++) {
        const bool load = p[-1] == 0x05 && (p[-2] == 0xD9 || p[-2] == 0x10);  // fld or movss
        const float* source = load ? *(float**)p : (float*)p;
        if ((load && IsBadReadPtr(source, 4)) || *source != value) continue;
        if (found) return 0;
        found = p;
    }
    return found;
}

// The face data of a character: 4 matrices of up to 50 numbers.
struct FaceMatrix { DWORD pad00[3]; float *first, *last, *end; DWORD rows, columns; };
static_assert(sizeof(FaceMatrix) == 32, "layout");
struct Face { DWORD count[4]; float values[4][50]; };

static void SaveFace(Face& saved, const FaceMatrix* face) {
    for (int i = 0; i < 4; i++) {
        saved.count[i] = min((DWORD)(face[i].last - face[i].first), 50);
        memcpy(saved.values[i], face[i].first, saved.count[i] * sizeof(float));
    }
}

static void RestoreFace(const Face& saved, FaceMatrix* face) {
    for (int i = 0; i < 4; i++)
        if ((DWORD)(face[i].last - face[i].first) == saved.count[i]) memcpy(face[i].first, saved.values[i], saved.count[i] * sizeof(float));
}

// The look of the character. All members are 4 bytes wide, so memcmp meets no padding.
struct Look {
    Face face;
    DWORD hairColor;
    void *hair, *eyes, *race;
    float hairLength;
    int sex, preset, age, hairPreset;  // the last three are slider values. hairPreset is -1 for "Custom"
};
struct Start { bool valid; Face face; DWORD hairColor; int age; };
struct Step { Look look; Start start; std::vector<void*> headParts; };

struct History {
    Step steps[32], current;
    int count;
    bool ready, merge;
    DWORD changed;

    // Keeps the look from before a change. Changes within half a second are one step, such as a key that is held down.
    void Track(const Step& now, DWORD time) {
        if (ready && (memcmp(&now.look, &current.look, sizeof(Look)) || now.headParts != current.headParts)) {
            if (!merge || time - changed > 500) {
                if (count == ARRAYSIZE(steps)) {
                    std::move(steps + 1, steps + count, steps);
                    --count;
                }
                steps[count++] = current;
            }
            merge = true;
            changed = time;
        }
        current = now;
        ready = true;
    }

    bool Undo(Step& step) {
        if (!count) return false;
        step = steps[--count];
        ready = merge = false;  // the restored look is not a change
        return true;
    }
};

// The line of key hints: only the keys that do something on this page. Lists from 20 up belong to Character Preset Menu.
static void WriteHint(char (&text)[200], int list, bool controller, bool cameraMode) {
    if (cameraMode) {
        strcpy_s(text, controller ? "Right stick: rotate  |  Left stick: move  |  LT/RT: zoom" : "Drag: rotate  |  Right-drag: move  |  Wheel: zoom");
        return;
    }
    const bool ours = IsGameList(list), sliders = list == 6 || (list >= 10 && ours);
    sprintf_s(text, controller ? "%s%s%s%sRight stick: rotate, zoom" : "%s%s%s%sDrag: rotate  |  Wheel: zoom",
              !ours ? "" : controller ? "LT/RT: category  |  " : "Shift + Left/Right: category  |  ",
              sliders ? controller ? "X: reset  |  " : "R: reset  |  " : controller ? "A: select  |  " : "Enter: select  |  ",
              !ours ? "" : controller ? "Back: undo  |  " : "Z: undo  |  ",
              controller && TabList(list) != list ? "B: back  |  " : "");
}

static const char* CameraButton(bool controller, bool cameraMode) {
    return controller ? cameraMode ? "Start: BACK" : "Start: CAMERA" : cameraMode ? "C: BACK" : "C: CAMERA";
}

struct Tile;
struct Option { Tile* tile; int type; void* data; };
struct OptionNode { OptionNode *next, *previous; Option* option; };
struct OptionList { OptionNode* head; };

// The game adds a slider at the end of its list. Moves that one up, below the slider of another face control.
static void MoveLastBelow(OptionList* list, int control) {
    OptionNode *last = list->head, *above = 0;
    for (;; last = last->next) {
        if ((int)last->option->data == control) above = last;
        if (!last->next) break;
    }
    if (!above) return;
    Option* moved = last->option;
    for (; last->previous != above; last = last->previous) last->option = last->previous->option;
    last->option = moved;
}

static void Log(const char* text);

static void LogWriteError(const char* action, void* address) {
    const DWORD error = GetLastError();
    char text[96];
    sprintf_s(text, "%s failed at %p (Windows error %lu)", action, address, error);
    Log(text);
}

struct Patch { void* address; DWORD value; };

// Obtain access to the entire group before writing anything. Restore in reverse order
// because several addresses can share a page. Once installed, hooks require the DLL to stay loaded.
template<size_t N> static bool WriteAll(const Patch (&changes)[N]) {
    DWORD old[N];
    size_t count = 0;
    for (const Patch& change : changes) {
        if (!VirtualProtect(change.address, sizeof(DWORD), PAGE_EXECUTE_READWRITE, &old[count])) {
            LogWriteError("VirtualProtect", change.address);
            break;
        }
        ++count;
    }
    const bool installed = count == N;
    if (installed)
        for (const Patch& change : changes) memcpy(change.address, &change.value, sizeof(DWORD));
    while (count) {
        void* address = changes[--count].address;
        DWORD ignored;
        if (!VirtualProtect(address, sizeof(DWORD), old[count], &ignored)) LogWriteError("restore protection", address);
        if (installed && !FlushInstructionCache(GetCurrentProcess(), address, sizeof(DWORD))) LogWriteError("flush cache", address);
    }
    return installed;
}

// ---- Self-test, only in selftest.exe ----

#ifdef SELFTEST
#include <stdlib.h>
static bool writeError;
static void Log(const char*) { writeError = true; }
static void Check(bool ok, const char* what) { if (!ok) { printf("FAILED: %s\n", what); exit(1); } }
int main() {
    DWORD* page = (DWORD*)VirtualAlloc(nullptr, 8, MEM_COMMIT | MEM_RESERVE, PAGE_READONLY);
    Check(page != nullptr, "allocate test page");
    Check(!WriteAll({{page, 1}, {nullptr, 2}}) && writeError && !page[0], "failed group writes nothing");
    writeError = false;
    Check(WriteAll({{page, 1}, {page + 1, 2}}) && !writeError && page[0] == 1 && page[1] == 2, "write two values on one page");
    MEMORY_BASIC_INFORMATION info;
    Check(VirtualQuery(page, &info, sizeof info) && info.Protect == PAGE_READONLY, "restore page protection");
    VirtualFree(page, 0, MEM_RELEASE);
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
    Check(!IsGameList(-1) && IsGameList(0) && IsGameList(19) && !IsGameList(20), "option list bounds");
    Check(TabList(9) == 9 && TabList(10) == 9 && TabList(18) == 9 && TabList(19) == 19, "tab of a list");
    // A point of the body, as a fraction of its height, must be in the free area between the bars (y 172..796).
    const struct { float zoom, low, high; const char* what; } views[] = {
        {0, 0.836f, 0.97f, "chin to hair, nearest"}, {kFaceZoom, 0.75f, 0.985f, "shoulders to hair"}, {kBodyZoom, 0.56f, 0.985f, "waist to hair"}};
    for (const auto& v : views) {
        const float half = kNear.halfWidth + (kFar.halfWidth - kNear.halfWidth) * v.zoom, centre = kNear.centre + (kFar.centre - kNear.centre) * v.zoom;
        const float top = 480 - (v.high - centre) * kBodyHeight / half * 640, bottom = 480 - (v.low - centre) * kBodyHeight / half * 640;
        Check(top > 172 && bottom < 796, v.what);
    }
    const float studio[3] = {0, 300, -60}, place[3] = {1000, 2000, 500};
    float camera[3];
    static const float north[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, west[3][3] = {{0, -1, 0}, {1, 0, 0}, {0, 0, 1}};
    PlaceCamera(studio, north, place, 1.09f, camera);
    const float distance = place[1] - camera[1];
    Check(fabsf((place[0] - camera[0]) / (distance * 1.09f) - kShift) < 1e-4f && camera[2] == 560, "world camera shows the character right of the panel");
    Check(fabsf(distance * 1.09f - studio[1] * kLens) < 1e-2f, "world camera shows the same width as the studio");
    float turned[3], back[3][3], none[3][3];
    PlaceCamera(studio, west, place, 1.09f, turned);
    Check(fabsf(turned[0] - place[0] - distance) < 1e-2f && fabsf(turned[1] - place[1] - (camera[0] - place[0])) < 1e-2f, "camera goes around the character");
    const float wide[3][3] = {{0, -2, 0}, {2, 0, 0}, {0, 0, 1.5f}};  // west, for a body of twice the width
    Check(TurnBack(wide, back), "turn found");
    Multiply(west, back, none);
    Check(!memcmp(none, north, sizeof none), "turn and back is no turn");
    FreeView free = {60, 60, 0, 100, 0};
    float aim[3][3], level[3];
    free.Place(west, place, 1.09f, aim, level);
    Check(!memcmp(aim, west, sizeof aim) && fabsf(level[0] - place[0] - 60 / 1.09f) < 1e-2f && fabsf(level[1] - place[1]) < 1e-2f && level[2] == 600, "free camera, level");
    free.pitch = 0.5f;
    free.Place(west, place, 1.09f, aim, camera);
    Check(camera[2] > level[2] && camera[0] < level[0] && aim[2][1] < 0, "free camera, from above it looks down");
    const float to[3] = {place[0] - camera[0], place[1] - camera[1], place[2] + 100 - camera[2]};
    Check(fabsf(to[0] * aim[0][1] + to[1] * aim[1][1] + to[2] * aim[2][1] - 60 / 1.09f) < 1e-2f, "free camera looks at the point");
    // The point of the body in the picture centre must move down with the mouse by the same 64 units, seen along "up" of the camera.
    free.Move(64, 64);
    Check(fabsf(free.side - 6) < 1e-4f && fabsf((free.height - 100) * aim[2][2] - 6) < 1e-3f, "the character follows the mouse");
    free.Place(west, place, 1.09f, aim, level);
    Check(fabsf(camera[1] - level[1] - 6) < 1e-2f, "the camera goes left for a character on the right");
    free.pitch = -1.2f;
    free.height = 0;
    free.Limit(1.09f);
    free.Place(west, place, 1.09f, aim, camera);
    Check(camera[2] > place[2] + 9.9f, "free camera stays above the feet");
    free.Zoom(1);
    Check(free.wantedWidth < 60, "wheel up goes nearer");
    free.Zoom(100);
    Check(free.wantedWidth == kNear.halfWidth, "nearest");
    const float chair[3] = {100, 200, 333.9f};
    float seat[3], facing[3][3];
    SeatInChair(chair, 1.5707963f, seat, facing);  // the game counts clockwise from north
    Check(fabsf(facing[0][1] - 1) < 1e-5f && fabsf(facing[1][1]) < 1e-5f && fabsf(facing[1][0] + 1) < 1e-5f && fabsf(seat[2] - 300) < 1e-3f, "sits in a chair and looks east");
    Check(WorldLens(kNear.halfWidth, 1.2f) == kLens && WorldLens(kFar.halfWidth, 1.2f) == 1.2f, "long lens up close, lens of the game far away");
    static float constant = 0.161f;
    BYTE load[24];
    memset(load, 0x90, sizeof load);
    Check(!FindConstant(load, sizeof load, constant), "no constant");
    load[3] = 0xD9; load[4] = 0x05; *(float**)(load + 5) = &constant;
    Check(FindConstant(load, sizeof load, constant) == load + 5, "constant by address");
    *(float*)(load + 20) = constant;
    Check(!FindConstant(load, sizeof load, constant), "two constants");
    load[3] = 0x90;
    Check(FindConstant(load, sizeof load, constant) == load + 20, "constant in the code");
    float numbers[4][50];
    FaceMatrix face[4] = {};
    for (int i = 0; i < 4; i++) {
        for (int k = 0; k < 50; k++) numbers[i][k] = i * 100.0f + k;
        face[i].first = numbers[i];
        face[i].last = numbers[i] + (i == 3 ? 0 : i == 1 ? 30 : 50);  // the sizes in the game
    }
    static Face saved;
    SaveFace(saved, face);
    numbers[0][49] = numbers[1][29] = numbers[1][30] = numbers[2][0] = numbers[3][0] = -1;
    RestoreFace(saved, face);
    Check(numbers[0][49] == 49 && numbers[1][29] == 129 && numbers[2][0] == 200, "face restored");
    Check(numbers[1][30] == -1 && numbers[3][0] == -1, "nothing written past the end");
    static History history;
    static Step step;
    const auto look = [](int age, DWORD time) { static Step now; now.look.age = age; history.Track(now, time); };
    look(1, 0);
    look(1, 1000);
    Check(!history.Undo(step), "no change, no undo");
    look(1, 1000); look(2, 1100); look(3, 1500); look(4, 2900);  // 2 and 3 are one step
    Check(history.count == 2 && history.Undo(step) && step.look.age == 3, "undo the last change");
    look(3, 2950); look(5, 3000);
    Check(history.count == 2 && history.Undo(step) && step.look.age == 3, "a change right after an undo is a new step");
    Check(history.Undo(step) && step.look.age == 1 && !history.Undo(step), "undo to the start");
    for (int i = 0; i < 40; i++) look(i, i * 1000);
    Check(history.count == 32 && history.Undo(step) && step.look.age == 38 && history.steps[0].look.age == 7, "the oldest steps go first");
    int parts[10] = {};
    for (int& part : parts) step.headParts.push_back(&part);
    history.Track(step, 41000);
    step.headParts.pop_back();
    history.Track(step, 42000);
    Check(history.Undo(step) && step.headParts.size() == 10 && step.headParts.back() == &parts[9], "undo a change beyond head part eight");
    Option options[4];
    OptionNode nodes[4];
    OptionList list = {nodes};
    for (int i = 0; i < 4; i++) {
        options[i].data = (void*)i;
        nodes[i] = {i < 3 ? &nodes[i + 1] : 0, i ? &nodes[i - 1] : 0, &options[i]};
    }
    const auto order = [&](int a, int b, int c, int d) { return nodes[0].option == &options[a] && nodes[1].option == &options[b] && nodes[2].option == &options[c] && nodes[3].option == &options[d]; };
    MoveLastBelow(&list, 9);
    Check(order(0, 1, 2, 3), "a slider without its neighbour stays last");
    MoveLastBelow(&list, 0);
    Check(order(0, 3, 1, 2), "a slider moves up");
    MoveLastBelow(&list, 1);
    Check(order(0, 3, 1, 2), "a slider that is in place stays");
    char hint[200];
    WriteHint(hint, 5, false, false);
    Check(!strcmp(hint, "Shift + Left/Right: category  |  Enter: select  |  Z: undo  |  Drag: rotate  |  Wheel: zoom"), "hint, hair");
    WriteHint(hint, 14, false, false);
    Check(!strcmp(hint, "Shift + Left/Right: category  |  R: reset  |  Z: undo  |  Drag: rotate  |  Wheel: zoom"), "hint, nose");
    WriteHint(hint, 14, true, false);
    Check(!strcmp(hint, "LT/RT: category  |  X: reset  |  Back: undo  |  B: back  |  Right stick: rotate, zoom"), "hint, controller");
    WriteHint(hint, 14, false, true);
    Check(!strcmp(hint, "Drag: rotate  |  Right-drag: move  |  Wheel: zoom"), "hint, camera mode");
    WriteHint(hint, 14, true, true);
    Check(!strcmp(hint, "Right stick: rotate  |  Left stick: move  |  LT/RT: zoom"), "hint, camera mode, controller");
    WriteHint(hint, 0x60, false, false);
    Check(!strcmp(hint, "Enter: select  |  Drag: rotate  |  Wheel: zoom"), "hint, presets");
    Check(!strcmp(CameraButton(false, false), "C: CAMERA") && !strcmp(CameraButton(true, true), "Start: BACK"), "camera button");
    puts("selftest ok");
}
#else

// ---- Layouts, functions and variables of the game ----

struct Object {  // NiAVObject. A place in the scene
    void** vtable;
    LONG owners;
    BYTE pad08[0x18 - 0x08];
    Object* parent;                          // 0x18
    BYTE pad1C[0x34 - 0x1C];
    float rotate[3][3], translate[3], scale; // 0x34, relative to the parent
    float worldRotate[3][3], worldTranslate[3];
};
struct Frustum { float left, right, top, bottom, nearPlane, farPlane; bool ortho; };
// NiCamera. rotate and translate are in the world.
struct Camera { BYTE pad00[0x68]; float rotate[3][3], translate[3]; BYTE pad98[0xDC - 0x98]; Frustum frustum; };
// FORenderedMenuRaceSex. The last three are where the character was in the world.
struct RenderedMenu { BYTE pad00[0x100]; Object* scene; Camera* camera; Object *lights, *worldParent; float worldPlace[3], worldRotate[3][3]; };
// NiPointLight
struct Light { BYTE pad00[4]; LONG owners; BYTE pad08[0x58 - 0x08]; float place[3]; BYTE pad64[0xC4 - 0x64]; float strength, ambient[3], colour[3], radius; };
struct Setting { void* vtable; float value; const char* name; };
struct FormList { void* form; FormList* next; };
struct SceneGraph { BYTE pad00[0xAC]; Camera* camera; };
struct Animation { BYTE pad00[0x128]; void* loadingIdle; };
struct Reference {  // TESObjectREFR, a person or thing in the world
    BYTE pad00[4], type, pad05[3];
    DWORD flags;            // 0x08
    BYTE pad0C[0x24 - 0x0C];
    float turn[3], place[3], scale;  // 0x24, 0x30. turn[2] is the heading
    void* room;             // 0x40
};
struct Npc {  // TESNPC
    BYTE pad000[0x1B8];
    void* hair;             // 0x1B8
    float hairLength;
    void* eyes;             // 0x1C0
    BYTE pad1C4[0x1D8 - 0x1C4];
    DWORD hairColor;        // 0x1D8
    FormList headParts;     // 0x1DC
};
struct RaceSexMenu {
    void** vtable;
    Tile* root;
    BYTE pad08[0x28 - 0x08];
    OptionList* lists[20];  // 0x28
    Tile* background;       // 0x78, id 0. The tabs are its children
    BYTE pad7c[0x88 - 0x7C];
    Tile *back, *next;      // 0x88, 0x8C
    BYTE pad90[0xA0 - 0x90];
    float start[3], end[3]; // 0xA0, 0xAC, where the character stands at zoom 0 and 1. The third value is a fraction of its height
    float dragX;            // 0xB8, the mouse x where a drag started
    BYTE padBC[0xC4 - 0xBC];
    Option* active;         // 0xC4, the slider that the mouse moves, or the one for SliderRelease
    float zoomTarget, zoomSpeed, zoom;  // 0xC8
    Object* scene;          // 0xD4, holds the character and its lights
    Npc* npc;               // 0xD8
    BYTE padDC[0x120 - 0xDC];
    int lastList;           // 0x120, the list where the next button is DONE
};
static_assert(offsetof(Light, place) == 0x58 && offsetof(Light, strength) == 0xC4 && offsetof(Light, radius) == 0xE0, "layout");
static_assert(offsetof(Object, parent) == 0x18 && offsetof(Object, rotate) == 0x34 && offsetof(Object, worldTranslate) == 0x8C, "layout");
static_assert(offsetof(Reference, turn) == 0x24 && offsetof(Reference, place) == 0x30 && offsetof(Reference, room) == 0x40, "layout");
static_assert(offsetof(Npc, hair) == 0x1B8 && offsetof(Npc, eyes) == 0x1C0 && offsetof(Npc, hairColor) == 0x1D8 && offsetof(Npc, headParts) == 0x1DC, "layout");
static_assert(offsetof(Camera, frustum) == 0xDC && offsetof(RenderedMenu, worldPlace) == 0x110, "layout");
static_assert(offsetof(RaceSexMenu, back) == 0x88 && offsetof(RaceSexMenu, start) == 0xA0 && offsetof(RaceSexMenu, dragX) == 0xB8 && offsetof(RaceSexMenu, active) == 0xC4 && offsetof(Object, scale) == 0x64 && offsetof(RaceSexMenu, npc) == 0xD8 && offsetof(RaceSexMenu, lastList) == 0x120, "layout");

enum { kY = 0xFA2, kID = 0xFAA, kVisible = 0xFA3, kString = 0xFC4, kHeight = 0xFB0, kClickSound = 0xFCB, kUser0 = 0x1004, kUser3 = 0x1007, kUser4 = 0x1008, kUser5 = 0x1009, kUser6 = 0x100A, kUser7 = 0x100B, kUser8 = 0x100C, kUser9 = 0x100D };
enum { kFirstTabID = 200, kNumTabs = 9, kGrabID = 1, kResetID = 210, kUndoID = 211, kCameraID = 212, kLightID = 213 };
// Option types. The last one is ours.
enum { kMale = 21, kFemale = 22, kRace = 23, kPreset = 24, kAge = 26, kHairPreset = 29, kRed = 30, kBlue = 32, kShape = 34, kTone = 35, kResetAll = 36 };
// Buttons. The game sends Shift + Left / Right as LT / RT.
enum { kRight = 3, kLeft = 4, kStart = 5, kBack = 6, kB = 10, kX = 11, kYButton = 12, kLT = 13, kRT = 14 };
enum { kPauseMenu = 0x3F5, kRaceMenu = 0x40C };  // menu numbers
enum { kFramesToSettle = 10 };
enum { kDoClick = 3, kDoStillDown = 8, kDoIdle = 11, kDoGamepad = 14 };  // vtable slots

static const auto GetFloat = (float(__thiscall*)(Tile*, int))0x00A011B0;
static const auto SetFloat = (void(__thiscall*)(Tile*, int, float, bool))0x00A012D0;
static const auto GetString = (const char*(__thiscall*)(Tile*, int))0x00A011F0;
static const auto SetString = (void(__thiscall*)(Tile*, int, const char*, bool))0x00A01350;
static const auto GetChildByID = (Tile*(__thiscall*)(Tile*, int))0x00A03EB0;
static const auto GetModel = (Object*(__thiscall*)(Tile*))0x0056C7F0;
static const auto GetMouseX = (float(__thiscall*)(void*))0x007697F0;  // InterfaceManager::GetPipboyMouseX, 0..1280
static const auto GetMouseY = (float(__thiscall*)(void*))0x007983C0;  // 0..960, from the top
static const auto GetMouseWheel = (int(__thiscall*)(void*))0x0070EC70;
static const auto GetControls = (void*(__thiscall*)(void*))0x00877720;
static const auto GetMouseButton = (int(__thiscall*)(void*, int, int))0x00A23A50;  // button, 0 = is down
static const auto GetStick = (int(__thiscall*)(void*, int, int))0x00A23390;        // controller, 7..10 = left x, left y, right x, right y
static const auto PlayTileSound = (void(__thiscall*)(Tile*, int))0x00A0B110;
static const auto IsTopMenuID = (bool(__cdecl*)(int))0x00702450;
static const auto IsMenuVisible = (bool(__cdecl*)(int, unsigned))0x00702680;
static const auto GetSex = (int(__thiscall*)(void*))0x005F0CC0;  // 1 = female
static const auto GetRace = (void*(__thiscall*)(void*))0x004AC110;
static const auto SetActiveList = (bool(__thiscall*)(RaceSexMenu*, int))0x007AF180;
static const auto GetInterface = (void*(__cdecl*)())0x004B7210;
static const auto GetRenderedMenu = (RenderedMenu*(__thiscall*)(void*))0x00707AF0;
static const auto HasController = (bool(__cdecl*)())0x004B71D0;
static const auto GetActorHeight = (float(__thiscall*)(void*))0x008853A0;
static const auto Animate = (void(__thiscall*)(void*, void*, float))0x008885E0;  // Actor::UpdateAnimationMovement
static bool(__thiscall* previousUpdate)(void*);
static const auto ZoomPlayer = (bool(__thiscall*)(RaceSexMenu*, float, bool))0x007B1B60;
static const auto RotatePlayer = (bool(__thiscall*)(RaceSexMenu*, float, bool))0x007B1970;
static const auto SetFrustum = (void(__thiscall*)(Camera*, const Frustum*))0x00A6FAF0;
static const auto InitUpdate = (void(__thiscall*)(void*, float, bool, bool))0x0043D410;  // NiUpdateData
static const auto UpdateObject = (void(__thiscall*)(void*, void*))0x00A59C60;
static const auto CreateLists = (void(__thiscall*)(RaceSexMenu*, int))0x007ACB60;  // RaceSexMenu::_Create

static const auto AddOption = (Option*(__thiscall*)(OptionList*, const char*, int))0x007B3B80;
static const auto AddSlider = (Option*(__thiscall*)(OptionList*, const char*, int, int, int, int, float))0x007B3CA0;
static const auto SetValue = (bool(__thiscall*)(Option*, int))0x007B3760;
static const auto GetValue = (int(__thiscall*)(Option*))0x007B3740;
static const auto SliderRelease = (void(__thiscall*)(RaceSexMenu*))0x007B4B50;
static const auto SyncFaceSliders = (void(__thiscall*)(RaceSexMenu*, int))0x007B18F0;
static const auto UpdateHead = (void(__thiscall*)(RaceSexMenu*, int, int, int))0x007B1E70;
static const auto UpdatePlayer3D = (void(__thiscall*)(RaceSexMenu*))0x007B1AE0;
static const auto UpdateBody = (void(__thiscall*)(RaceSexMenu*))0x007B25A0;
static const auto UpdateHair = (bool(__thiscall*)(RaceSexMenu*, bool))0x007B2B50;
static const auto UpdateEyes = (bool(__thiscall*)(RaceSexMenu*))0x007B27C0;
static const auto UpdateSelection = (void(__thiscall*)(OptionList*))0x007B40D0;
static const auto ChangeHairPreset = (void(__thiscall*)(RaceSexMenu*, Option*))0x007AF900;  // OnHairColorSliderChange
static const auto RemoveAll = (void(__thiscall*)(FormList*))0x00470470;
static const auto AddHead = (void(__thiscall*)(FormList*, void* const*))0x005AE3D0;
static const auto SetHairColorSliders = (void(__thiscall*)(RaceSexMenu*, DWORD))0x007AFA40;
static const auto ChangeHairColor = (void(__thiscall*)(RaceSexMenu*))0x007B3660;
static const auto SetFlag = (void(__thiscall*)(RaceSexMenu*, int, bool))0x007ADC60;
static const auto GetFace = (FaceMatrix*(__thiscall*)(void*))0x00601800;
static const auto CopyHeadData = (void(__thiscall*)(void*, void*))0x00603790;
static const auto ShowMessageBox = (bool(__cdecl*)(const char*, int, int, void(__cdecl*)(), int, int, float, float, ...))0x00703E80;
static const auto GetMessageButton = (char(__cdecl*)())0x00703FA0;
static const auto DrawWorldPicture = (void(__thiscall*)(void*))0x00871DC0;  // Main::RenderMenuBackground
static const auto GetSceneNode = (Object*(__cdecl*)(int))0x00450B80;  // 0 = the world, 3 = the studio
static const auto GetPlayer3D = (Object*(__thiscall*)(void*, bool))0x00950BB0;  // true = first person
static const auto IsHidden = (bool(__thiscall*)(Object*))0x00456610;
static const auto SetHidden = (void(__thiscall*)(Object*, bool))0x00450F90;
static const auto QueueLighting = (void(__thiscall*)(void*, Object*, bool))0x00B5D9F0;
static const auto GetAnimation = (Animation*(__thiscall*)(void*, bool))0x00950A60;  // of the player, true = first person
static const auto GetGroup = (WORD(__thiscall*)(void*, int))0x004301B0;        // the animation group that plays in a section
static const auto PlayGroup = (void*(__thiscall*)(void*, WORD, int, int, int))0x00494740;
static const auto LoadIdle = (void(__thiscall*)(void*, void*, void*, int))0x00498030;  // Animation::SpecialIdleReplace. The game seats actors with it
static const auto AddLoadedIdle = (bool(__thiscall*)(void*))0x00498170;
static const auto GetStage = (bool(__cdecl*)(void*, void* quest, void*, double*))0x0059E420;  // Script::GetStageConditionFunction
// TESObjectREFR::HasFreeMarker, true = also seats that someone is on the way to
static const auto HasFreeSeat = (bool(__thiscall*)(void*, bool))0x00568260;
static const auto LookupForm = (void*(__cdecl*)(DWORD))0x004839C0;
static const auto ProcessLighting = (void(__thiscall*)(void*))0x00B5FD60;  // ShadowSceneNode::ProcessQueuedLights
static const auto CreateLight = (Light*(__cdecl*)())0x00A7D6E0;                 // NiPointLight::CreateObject
// AddLight, MoveLight and RemoveLight only queue the work for ProcessLighting.
static const auto AddLight = (void*(__thiscall*)(void*, Light*, bool))0x00B5C940;
static const auto GetLight = (void*(__thiscall*)(void*, Light*))0x00B5B4A0;
static const auto MoveLight = (void(__thiscall*)(void*, void*))0x00B5D270;       // ShadowSceneNode::UpdateLight, takes what GetLight returns
static const auto RemoveLight = (void(__thiscall*)(void*, Light*))0x00B5EED0;
static const auto SetStrength = (void(__thiscall*)(Light*, float))0x0050DD20;    // NiLight::SetDimmer, also marks the light as changed
static const auto UpdateCameraMatrix = (void(__thiscall*)(Camera*))0x00A70BA0;
static const auto GetTextures = (void*(__cdecl*)())0x004A0EA0;  // BSTextureManager
static const auto GetRenderer = (void*(__cdecl*)())0x0043C4B0;
static const auto BorrowTexture = (BYTE*(__thiscall*)(void*, void*, int, int, int, int))0x00B6E110;
static const auto ReturnTexture = (void(__thiscall*)(void*, BYTE*))0x00B6DA10;
static const auto ResetVisibility = (void(__thiscall*)(void*, bool, bool))0x0045BC80;      // TES::ResetAllMultiBoundNodes
static const auto UpdateOcclusion = (void(__thiscall*)(Object*, Camera*))0x00B5AC90;       // of the scene node of the world
static const auto UpdateVisibility = (void(__thiscall*)(void*, Camera*))0x0045B070;       // TES::UpdateMultiBoundVisibility
static void(__thiscall* DrawTiles)(void*, void*, int, BYTE*);
static void(__thiscall* Swap)(void*);
static void*(__thiscall* GetPauseEffect)(void*);
static void(__thiscall* CloseRendered)(RenderedMenu*);

// Variables of the game.
static RaceSexMenu*& theMenu = *(RaceSexMenu**)0x011DA634;
static Reference*& thePlayer = *(Reference**)0x011DEA3C;
static void*& theGame = *(void**)0x011DEA0C;                  // Main
static void*& theWorld = *(void**)0x011DEA10;                 // TES
static SceneGraph*& theSceneGraph = *(SceneGraph**)0x011DEB7C;  // of the world
static BYTE*& theWorldPicture = *(BYTE**)0x011DED3C;          // BSRenderedTexture
static bool& useFootPlacement = *(bool*)0x01267C34;           // bFootIK:RagdollAnim
static Setting& sliderMin = *(Setting*)0x011DA6A4;            // fRSMFaceSliderDefaultMin
static Setting& sliderMax = *(Setting*)0x011DA6DC;            // fRSMFaceSliderDefaultMax
// Texts in the game language.
static const char*& textCustom = *(const char**)0x011D352C;
static const char*& textNo = *(const char**)0x011D3688;
static const char*& textYes = *(const char**)0x011D34FC;
static const char*& textDone = *(const char**)0x011DA70C;

static void** const kVtable = (void**)0x01075974;
static void(__thiscall* DoClick)(RaceSexMenu*, int, Tile*);
static void(__thiscall* DoStillDown)(RaceSexMenu*, int, Tile*);
static void(__thiscall* DoIdle)(RaceSexMenu*);
static bool(__thiscall* DoGamepad)(RaceSexMenu*, int, float);

// ---- Log and memory ----

static void Log(const char* text) {
    static const char* mode = "w";
    FILE* f;
    if (fopen_s(&f, "Data\\NVSE\\Plugins\\Reflectron.log", mode)) return;
    mode = "a";
    fprintf(f, "%s\n", text);
    fclose(f);
}

static bool Write(void* address, DWORD value) {
    return WriteAll({{address, value}});
}

// ---- Screen, camera and character ----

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

static float background[3] = {0.045f, 0.052f, 0.048f};  // the studio behind the character
static bool worldHooksReady;  // rendering and the matching close hook must all be installed

// What belongs to one opening of the menu. OnCreateLists resets all of it.
static struct Session {
    bool animate;            // the MCM settings
    float guiScale;
    bool worldEnabled;
    bool cameraReady;
    int view;                // 1 = body, 0 = face
    bool zoomMoving;
    DWORD lastFrame;
    float mouseX, mouseY;
    float placedHeight = -1; // the height for which the character was placed last, or -1
    int framesToSettle;      // without animation, a new body still gets some frames to take its pose
    bool cameraMode;
    struct { float start[3], end[3], zoomTarget, zoom, rotate[3][3]; } beforeCamera;
    FreeView freeView;
    bool sitting;
    void* seated;            // the animation that got the sitting pose
    Reference* chair;        // the barber chair in which the character sits, or 0
    bool inWorld;            // the world picture is ready
    bool copyFailed;         // switch to the studio at the next main-thread update
    DWORD idleThread;        // the thread that updated the menu in this frame. It is a worker thread while the game is not paused
    Start start;             // what the reset controls go back to: the character at the opening, or after the last new sex, race or preset
    Tile* resetAll;
} session;

// At Doc Mitchell's the player sits on the bed, but the game only animates the first-person camera for that. The body stands next to the bed.
static const float kBedside[3] = {2257.04f, 2318.22f, 7360};  // VCG01PlayerStartMarkerREF
// From there to the edge of the bed, in world directions. The mattress is 4 higher than a chair.
static const float kSeat[3] = {28, 28, 4};
static const float kSitDrop = 31.4f;                          // how much lower the head is than that of a standing character

// The chair of the barber in front of the player, if nobody sits in it.
// shortcut: only the two barbers of the game with a chair, search the room for one if mods with barber chairs need it.
static Reference* FindBarberChair(const float place[3]) {
    for (DWORD id : {0x001175DB, 0x06054E81}) {  // Sergio in Freeside, Snowflake in Underworld. TTW always loads Fallout3.esm as 06
        Reference* found = (Reference*)LookupForm(id);
        if (!found || found->type != 0x3A || found->flags & 0x820) continue;  // an object in the world, not deleted or disabled
        if (found->room != thePlayer->room) continue;
        const float* at = found->place;
        const float x = at[0] - place[0], y = at[1] - place[1], z = at[2] - place[2];
        if (x * x + y * y + z * z < 300 * 300 && HasFreeSeat(found, true)) return found;
    }
    return 0;
}

static bool IsAtBed(const float place[3]) {
    return fabsf(place[0] - kBedside[0]) < 1 && fabsf(place[1] - kBedside[1]) < 1 && fabsf(place[2] - kBedside[2]) < 1;
}

static bool IsAtBirth() {
    void* quest = LookupForm(0x1F388);  // CG00
    double stage = 0;
    return quest && GetStage(0, quest, 0, &stage) && stage >= 42 && stage < 62;  // from the name until this menu closes
}

static float ViewZoom() { return session.view ? kBodyZoom : kFaceZoom; }

// Sets where the character stands. Returns false if its height did not change, because lStewieAl's Tweaks pans the view with the same values.
static bool PlaceCharacter(RaceSexMenu* menu) {
    const float height = GetActorHeight(thePlayer);
    if (height == session.placedHeight) return false;
    session.placedHeight = height;
    const float scale = height > 0 ? height / kBodyHeight : 1;
    const float start[3] = {0, kNear.halfWidth * scale / kLens, -kNear.centre}, end[3] = {0, kFar.halfWidth * scale / kLens, -kFar.centre};
    memcpy(menu->start, start, sizeof start);
    memcpy(menu->end, end, sizeof end);
    return true;
}

static void Update(void* object) {
    DWORD data[4];
    InitUpdate(data, 0, false, false);
    UpdateObject(object, data);
}

// Shrinks the whole menu towards its top left corner. The game finds clicks with the same shapes, so they stay right.
static void ScaleMenu(RaceSexMenu* menu) {
    Object* model = GetModel(menu->root);
    if (!model || model->scale == session.guiScale) return;
    model->scale = session.guiScale;
    Update(model);
}

static void UpdateView(RaceSexMenu* menu, int list, DWORD elapsed) {
    RenderedMenu* rendered = GetRenderedMenu(GetInterface());
    if (!menu->scene || !rendered || rendered->scene != menu->scene || !rendered->camera || !rendered->lights) return;  // not open yet
    if (!session.cameraReady) {
        session.cameraReady = true;
        if (session.worldEnabled) {
            if (GetFloat(menu->root, kUser7) >= 2) session.chair = FindBarberChair(rendered->worldPlace);
            if (session.chair) Log("sits in the barber chair");
            session.sitting = session.chair || IsAtBed(rendered->worldPlace);
        }
        session.seated = 0;
        // The original view is square, but the picture is 4:3, so the character looks too wide. The shift moves the character to
        // the right of the panel and still shows it from the front.
        Frustum frustum = rendered->camera->frustum;
        frustum.left = -(1 + kShift) * kLens;
        frustum.right = (1 - kShift) * kLens;
        frustum.top = kLens * 0.75f;
        frustum.bottom = -frustum.top;
        SetFrustum(rendered->camera, &frustum);
        Update(rendered->camera);
        RotatePlayer(menu, -0.5235988f, true);  // the game starts with the character turned by 30 degrees
    }
    if (IsGameList(list) && session.view != (list <= 1)) {  // Sex and Race show the body, the other lists the face
        session.view = list <= 1;
        menu->zoomTarget = ViewZoom();
        session.zoomMoving = HasController();
        session.placedHeight = -1;  // also ends panning
    }
    if (PlaceCharacter(menu)) ZoomPlayer(menu, 0, true);
    // With a mouse the game moves the character to zoomTarget. With a controller it does not use zoomTarget.
    if (HasController()) {
        const float left = menu->zoomTarget - menu->zoom, step = elapsed * 0.002f;
        if (session.zoomMoving) ZoomPlayer(menu, max(-step, min(step, left)), false);
        session.zoomMoving = session.zoomMoving && fabsf(left) > step;
        if (!session.zoomMoving) menu->zoomTarget = menu->zoom;
    }

    // The lights hang on the scene that turns with the character. Turn them back, so they stay fixed to the camera.
    float back[3][3];
    if (!TurnBack(menu->scene->rotate, back)) return;
    if (!memcmp(rendered->lights->rotate, back, sizeof back)) return;
    memcpy(rendered->lights->rotate, back, sizeof back);
    Update(rendered->lights);
}

// ---- World picture ----

// NiNode::AttachChild, which also takes the child away from its old parent.
static void Attach(Object* parent, Object* child) { ((void(__thiscall*)(Object*, Object*, bool))parent->vtable[0x37])(parent, child, true); }

static bool drawing;  // the world picture is being drawn

// The white light in front of the face, which the player can turn on, like in RaceMenu for Skyrim. It casts no shadow, and also reaches the room.
static const float kLampDistance = 60, kLampRadius = 250, kLampStrength[] = {0, 0.4f, 0.8f, 1.4f};  // off, low, medium, high
static int lampLevel;  // as long as the game runs
static Light* lamp;  // made once and kept

static void UpdateLamp(const float place[3], const float rotate[3][3]) {
    void* world = GetSceneNode(0);
    if (!lampLevel) {
        if (lamp) RemoveLight(world, lamp);
        return;
    }
    if (!lamp) {
        lamp = CreateLight();
        if (!lamp) return;
        InterlockedIncrement(&lamp->owners);
        for (float& part : lamp->colour) part = 1;
        lamp->radius = kLampRadius;
    }
    SetStrength(lamp, kLampStrength[lampLevel]);
    // The second column is the direction in which the character looks.
    for (int i = 0; i < 3; i++) lamp->place[i] = place[i] + rotate[i][1] * kLampDistance;
    lamp->place[2] += (session.placedHeight > 0 ? session.placedHeight : kBodyHeight) * kNear.centre - (session.sitting ? kSitDrop : 0);
    Update(lamp);
    if (void* added = GetLight(world, lamp)) MoveLight(world, added);
    else AddLight(world, lamp, true);
}

// Where the body goes in the world, and the direction in which it looks (second column).
static void FindPlace(const RenderedMenu* rendered, float (&place)[3], float (&facing)[3][3]) {
    if (session.chair) return SeatInChair(session.chair->place, session.chair->turn[2], place, facing);
    for (int i = 0; i < 3; i++) place[i] = rendered->worldPlace[i] + (session.sitting ? kSeat[i] : 0);
    memcpy(facing, rendered->worldRotate, sizeof facing);
}

// The game can write the place of the player in the world into the body (TESObjectREFR::Update3DPosition), also while it is in the menu.
static void PutBodyBack(Object* body) {
    static const float home[3] = {0, -5, 0}, upright[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};  // as FORenderedMenuRaceSex sets them
    static bool logged;
    if (!logged && memcmp(body->translate, home, sizeof home)) {
        logged = true;
        Log("the game moved the body in the menu, it goes back");
    }
    memcpy(body->translate, home, sizeof home);
    memcpy(body->rotate, upright, sizeof upright);
}

// Points the camera of the game at the character. "studio" is where the character stands for the camera of the studio.
static void AimCamera(Camera* camera, const float studio[3], const float turn[3][3], const float place[3]) {
    Frustum frustum = camera->frustum;
    const float lens = WorldLens(session.cameraMode ? session.freeView.halfWidth : studio[1] * kLens, frustum.right), size = lens / frustum.right;
    for (float* side : {&frustum.left, &frustum.right, &frustum.top, &frustum.bottom}) *side *= size;
    SetFrustum(camera, &frustum);
    float look[3][3], rotate[3][3];
    if (session.cameraMode) {
        session.freeView.Limit(lens);
        session.freeView.Place(turn, place, lens, look, camera->translate);
    } else {
        const float head[3] = {place[0], place[1], place[2] - (session.sitting ? kSitDrop : 0)};
        PlaceCamera(studio, turn, head, lens, camera->translate);
        memcpy(look, turn, sizeof look);
    }
    static const float north[3][3] = {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}};  // columns: forward, up, right
    Multiply(look, north, rotate);
    memcpy(camera->rotate, rotate, sizeof rotate);
    UpdateCameraMatrix(camera);
}

static void DrawFrom(Camera* camera) {
    // Main::OnIdle has hidden what the camera of the game does not see, such as the road behind the player. It does this again in the next frame.
    ResetVisibility(theWorld, true, true);
    UpdateOcclusion(GetSceneNode(0), camera);
    UpdateVisibility(theWorld, camera);
    Object* arms = GetPlayer3D(thePlayer, true);
    const bool hidden = !arms || IsHidden(arms);
    if (!hidden) SetHidden(arms, true);
    drawing = true;
    DrawWorldPicture(theGame);
    drawing = false;
    if (!hidden) SetHidden(arms, false);
}

// Puts the character in the world and draws the world as seen by a camera in front of it. In the menu the character turns in front of a
// fixed camera. Here the whole studio turns the other way, so the character keeps its direction and the camera goes around it.
// The camera goes through walls and the ground on purpose, so nothing stops it.
static void DrawWorld(RaceSexMenu* menu) {
    session.inWorld = false;
    if (!session.worldEnabled) return;
    RenderedMenu* rendered = GetRenderedMenu(GetInterface());
    Camera* camera = theSceneGraph ? theSceneGraph->camera : 0;
    Object *scene = menu->scene, *body = GetPlayer3D(thePlayer, false);
    if (!camera || !scene || !body || !rendered || rendered->scene != scene || !rendered->worldParent) return;
    float back[3][3], turn[3][3], rotate[3][3], facing[3][3], place[3];
    if (!TurnBack(scene->rotate, back)) return;
    FindPlace(rendered, place, facing);
    Multiply(facing, back, turn);

    // The picture needs other values here. The game gets its own back at the end: zoom, panning and turning keep working with those of the scene.
    float studio[3], studioRotate[3][3], cameraRotate[3][3], cameraPlace[3];
    memcpy(studio, scene->translate, sizeof studio);
    memcpy(studioRotate, scene->rotate, sizeof studioRotate);
    memcpy(cameraRotate, camera->rotate, sizeof cameraRotate);
    memcpy(cameraPlace, camera->translate, sizeof cameraPlace);
    const Frustum gameFrustum = camera->frustum;

    const bool moved = scene->parent != rendered->worldParent;
    if (moved) Attach(rendered->worldParent, scene);
    PutBodyBack(body);
    memcpy(scene->translate, place, sizeof place);
    Multiply(turn, studioRotate, rotate);
    memcpy(scene->rotate, rotate, sizeof rotate);
    Update(scene);
    if (moved) {
        const float* result = body->worldTranslate;
        char text[128];
        sprintf_s(text, "in world: character at %g %g %g, wanted %g %g %g, lens %g", result[0], result[1], result[2], place[0], place[1], place[2], gameFrustum.right);
        Log(text);
    }
    // A zoom or a new face gives the character the lights of the studio, which do not reach it here. Without the second call it is black for a frame.
    UpdateLamp(place, facing);
    QueueLighting(GetSceneNode(0), body, false);
    ProcessLighting(GetSceneNode(0));
    AimCamera(camera, studio, turn, place);
    DrawFrom(camera);

    memcpy(camera->rotate, cameraRotate, sizeof cameraRotate);
    memcpy(camera->translate, cameraPlace, sizeof cameraPlace);
    SetFrustum(camera, &gameFrustum);
    UpdateCameraMatrix(camera);
    memcpy(scene->translate, studio, sizeof studio);
    memcpy(scene->rotate, studioRotate, sizeof studioRotate);
    session.inWorld = true;
}

static IDirect3DSurface9* GetSurface(BYTE* rendered) {  // of a BSRenderedTexture. The caller releases it
    BYTE* texture = rendered ? *(BYTE**)(rendered + 0x30) : 0;
    BYTE* data = texture ? *(BYTE**)(texture + 0x24) : 0;
    IDirect3DTexture9* direct3d = data ? *(IDirect3DTexture9**)(data + 0x64) : 0;
    IDirect3DSurface9* surface = 0;
    if (direct3d) direct3d->GetSurfaceLevel(0, &surface);
    return surface;
}

// Main::RenderMenuBackground -> InterfaceManager::GetCurrentImagespaceMod. The game blurs the world behind its own menus (PopupBackgroundFX).
// The pause menu can open on top of the race menu and shows the same picture, so it keeps the blur.
static void* __fastcall OnGetPauseEffect(void* interfaceManager) { return drawing && !IsMenuVisible(kPauseMenu, 0) ? 0 : GetPauseEffect(interfaceManager); }

// Wait for the first world view so Real Time Menus can install its hook after plugin load.
static void HookPauseEffect() {
    if (GetPauseEffect) return;  // a later hook may already call us
    BYTE* call = (BYTE*)0x0087212D;
    const DWORD target = (DWORD)(call + 5) + *(DWORD*)(call + 1);
    if (*call != 0xE8) return Log("the world stays blurred: the game code is not as expected");
    if (!target || target == (DWORD)&OnGetPauseEffect) return;
    *(DWORD*)&GetPauseEffect = target;
    if (!Write(call + 1, (DWORD)&OnGetPauseEffect - (DWORD)(call + 5))) {
        GetPauseEffect = nullptr;
        return;
    }
    char text[64];
    sprintf_s(text, "background effect: was chosen by %08X", target);  // 00718AB0 = the game
    Log(text);
}

// Without a world picture the menu shows the studio, so the character must be there.
static void ReturnToStudio(RaceSexMenu* menu) {
    Object* studio = GetSceneNode(3);
    if (!menu->scene || !menu->scene->parent || menu->scene->parent == studio) return;
    Attach(studio, menu->scene);
    Update(menu->scene);
    QueueLighting(studio, GetPlayer3D(thePlayer, false), false);
    ProcessLighting(studio);
    Log("no world picture: back to the studio");
}

static void SetCameraMode(RaceSexMenu* menu, bool on);

static void StopWorldView() {
    if (session.sitting) {
        if (Animation* animation = GetAnimation(thePlayer, false)) PlayGroup(animation, 0, 1, -1, -1);
        session.framesToSettle = kFramesToSettle * 6;
    }
    session.sitting = false;
    session.chair = 0;
    if (lamp && session.worldEnabled) RemoveLight(GetSceneNode(0), lamp);
    session.worldEnabled = false;
    session.inWorld = false;
    session.copyFailed = false;
}

// Main::OnIdle -> Main::Swap, on the main thread. The wait menu of the game also draws its world picture at this point.
static void __fastcall OnSwap(void* main) {
    if (session.idleThread == GetCurrentThreadId() && theMenu) {
        if (session.copyFailed) {
            // The studio picture was already rendered when the copy failed. Retry on the next opening.
            StopWorldView();
            if (session.cameraMode) SetCameraMode(theMenu, false);
            SetFloat(theMenu->root, kUser3, -1, true);
        }
        DrawWorld(theMenu);
        if (!session.inWorld) ReturnToStudio(theMenu);
    }
    session.idleThread = 0;
    Swap(main);
}

// FORenderedMenuRaceSex::Draw -> FORenderedMenu::Draw: the picture of the studio is done, the menu comes on top. Uses the world picture instead.
static void __fastcall OnDrawTiles(void* rendered, void*, void* target, int clear, BYTE* picture) {
    // The picture of the studio is anti-aliased, so the game would draw the menu on a hidden copy without the world.
    // Type 49 has the same size and is not anti-aliased. The other terminals use it.
    BYTE* world = session.inWorld ? BorrowTexture(GetTextures(), GetRenderer(), 49, 0, 0, 0) : 0;
    if (world) {
        IDirect3DSurface9 *from = GetSurface(theWorldPicture), *to = GetSurface(world);
        HRESULT result = E_FAIL;
        IDirect3DDevice9* device;
        D3DSURFACE_DESC size = {}, worldSize = {};
        if (from && to && SUCCEEDED(to->GetDevice(&device))) {
            from->GetDesc(&worldSize);
            to->GetDesc(&size);
            // The picture is 4:3, the screen shows 16:9 of it.
            const RECT visible = {0, (LONG)size.Height / 8, (LONG)size.Width, (LONG)size.Height * 7 / 8};
            result = device->StretchRect(from, 0, to, &visible, D3DTEXF_LINEAR);
            device->Release();
        }
        if (from) from->Release();
        if (to) to->Release();
        static HRESULT logged = S_FALSE;
        if (result != logged) {
            char text[96];
            // The first number is the result, 0 = shown.
            sprintf_s(text, "world picture: %08X, %u x %u shown on %u x %u", (DWORD)(logged = result), worldSize.Width, worldSize.Height, size.Width, size.Height);
            Log(text);
        }
        if (SUCCEEDED(result)) picture = world;
    }
    if (session.inWorld && (!world || picture != world)) session.copyFailed = true;
    DrawTiles(rendered, target, clear, picture);
    if (world) ReturnTexture(GetTextures(), world);
}

// The game takes the character out of the studio when the menu closes, so the scene must be there.
static void __fastcall OnCloseRendered(RenderedMenu* rendered) {
    session.idleThread = 0;
    if (rendered->scene && rendered->scene->parent != GetSceneNode(3)) Attach(GetSceneNode(3), rendered->scene);
    StopWorldView();
    CloseRendered(rendered);
    Log("closed");
}

// ---- Animation and camera mode ----

// lStewieAl's Tweaks (bImprovedRaceMenu) raises the zoom limit from 1, for the original view. It writes "push [its limit]" in two places.
static void LimitZoom() {
    static const float limit = kBodyZoom;
    for (DWORD code : {0x007AE90C, 0x007B1B8B})  // DoIdle, ZoomPlayer
        if (*(WORD*)code == 0x35FF && *(const float**)(code + 2) != &limit) Write((void*)(code + 2), (DWORD)&limit);
}

// Lets the character sit instead of stand. The game loads the pose in the background, so this runs in each frame.
static void Sit(void* player, Animation* animation) {
    if (session.seated != animation) {  // a new body has a new animation
        void* idle = LookupForm(0x3BCB);  // ChairDynamicIdle
        if (!idle) return;
        session.seated = animation;
        LoadIdle(animation, idle, player, 0);
    }
    if (animation->loadingIdle && !AddLoadedIdle(animation)) return;  // still loading
    if ((BYTE)GetGroup(animation, 0) == 1) return;                          // DynamicIdle
    PlayGroup(animation, 1, 1, -1, -1);
    session.framesToSettle = kFramesToSettle * 6;  // the game blends from standing to sitting
}

// FORenderedMenuRaceSex::OnIdle -> Actor::UpdateAnimationMovement.
static void __fastcall OnAnimate(void* player, void*, Animation* animation, float time) {
    if (IsMenuVisible(kPauseMenu, 0)) return;  // the pause menu on top. The character keeps the pose
    if (session.sitting) Sit(player, animation);
    if (session.framesToSettle) session.framesToSettle--;
    else if (!session.animate) return;
    // The character stands in a scene of its own, but foot placement still lowers it to fit the ground in the world, such as a slope.
    const bool saved = useFootPlacement;
    useFootPlacement = false;
    Animate(player, animation, time);
    useFootPlacement = saved;
}

// RaceSexMenu::UpdatePlayerBody, which builds a new body for a new sex, race, preset or face, -> NiUpdatePlayer3D.
static void __fastcall OnNewBody(RaceSexMenu* menu) {
    session.framesToSettle = kFramesToSettle;
    session.seated = 0;
    UpdatePlayer3D(menu);
}

static int ReadSetting(const char* name, int standard) {  // written by MCM
    return GetPrivateProfileIntA("General", name, standard, ".\\Data\\Config\\Reflectron.ini");
}

// At each opening, because lStewieAl's Tweaks (bNoAnims) puts its own call here, which always stops the character.
static void HookAnimation() {
    BYTE* call = (BYTE*)0x007FE545;
    if (*call == 0xE8) Write(call + 1, (DWORD)&OnAnimate - (DWORD)(call + 5));
    else Log("the setting for the animation has no effect: the game code is not as expected");
    session.animate = ReadSetting("bAnimate", 1) != 0;
    session.framesToSettle = kFramesToSettle;
}

// Camera mode hides the panel and has a camera of its own. Its end brings back the view from before.
// shortcut: the free camera only works in the world, give it to the camera of the studio if the birth in Vault 101 needs it.
static void SetCameraMode(RaceSexMenu* menu, bool on) {
    auto& before = session.beforeCamera;
    session.cameraMode = on;
    SetFloat(menu->root, kUser3, on, true);
    if (!menu->scene) return;  // the scene may have gone away during fallback
    if (on) {
        session.mouseX = GetMouseX(GetInterface());
        session.mouseY = GetMouseY(GetInterface());
        memcpy(before.start, menu->start, sizeof before.start);
        memcpy(before.end, menu->end, sizeof before.end);
        memcpy(before.rotate, menu->scene->rotate, sizeof before.rotate);
        before.zoomTarget = menu->zoomTarget;
        before.zoom = menu->zoom;
        const float *place = menu->scene->translate, width = place[1] * kLens;
        // Without the panel, the character stands in the middle.
        session.freeView = {width, width, 0, -place[2] - (session.sitting ? kSitDrop : 0), 0};
        return;
    }
    memcpy(menu->start, before.start, sizeof before.start);
    memcpy(menu->end, before.end, sizeof before.end);
    memcpy(menu->scene->rotate, before.rotate, sizeof before.rotate);
    menu->zoomTarget = before.zoomTarget;
    menu->zoom = before.zoom;
    ZoomPlayer(menu, 0, true);
}

// Moves the free camera. The game itself turns the character for a drag to the side or the right stick, and the camera goes around with it.
static void MoveCamera(DWORD elapsed) {
    if (!session.cameraMode) return;
    void* mouse = GetInterface();
    const float x = GetMouseX(mouse), y = GetMouseY(mouse), moveX = x - session.mouseX, moveY = y - session.mouseY;
    const float seconds = elapsed * 0.001f;
    session.mouseX = x;
    session.mouseY = y;
    if (!IsTopMenuID(kRaceMenu)) return;
    void* controls = GetControls(theGame);
    if (GetMouseButton(controls, 1, 0)) session.freeView.Move(moveX, moveY);
    else if (GetMouseButton(controls, 0, 0)) session.freeView.pitch += moveY * 0.006f;
    if (const int wheel = GetMouseWheel(mouse)) session.freeView.Zoom(wheel > 0 ? 1.0f : -1.0f);
    if (HasController()) {
        const auto stick = [&](int axis) {
            const int value = GetStick(controls, 0, axis);
            return abs(value) > 8689 ? (value - (value > 0 ? 8689 : -8689)) / 24079.0f * seconds : 0;  // the game ignores the same range
        };
        session.freeView.Move(stick(7) * 640, -stick(8) * 640);
        session.freeView.pitch -= stick(10) * 1.5f;
    }
    session.freeView.halfWidth += (session.freeView.wantedWidth - session.freeView.halfWidth) * min(seconds * 12, 1);
}

// lStewieAl's Tweaks pans the view here with the right mouse button (or Y). Undoes that: only camera mode moves the view, with its own camera.
static bool __fastcall OnUpdate(void* rendered) {
    RaceSexMenu* menu = theMenu;
    if (!menu) return previousUpdate(rendered);
    const float x = menu->start[0], z = menu->start[2];
    const bool result = previousUpdate(rendered);
    const float moveX = menu->start[0] - x, moveZ = menu->start[2] - z;
    if (moveX || moveZ) {
        for (float* end : {menu->start, menu->end}) {
            end[0] -= moveX;
            end[2] -= moveZ;
        }
        ZoomPlayer(menu, 0, true);
    }
    return result;
}

static void HookPanning() {
    BYTE* call = (BYTE*)0x007FE4EA;  // the first call of FORenderedMenuRaceSex::OnIdle
    const DWORD target = (DWORD)(call + 5) + *(DWORD*)(call + 1);
    if (previousUpdate) return;  // once only, or two plugins that chain here call each other forever
    if (*call != 0xE8) return Log("another mod can still move the view with the right mouse button: the game code is not as expected");
    *(DWORD*)&previousUpdate = target;
    if (!Write(call + 1, (DWORD)&OnUpdate - (DWORD)(call + 5))) previousUpdate = nullptr;
}

// ---- Reset and undo ----

static History history;

static int CurrentList(RaceSexMenu* menu) { return (int)GetFloat(menu->root, kUser0); }

static Option* FindOption(OptionList* list, int type, const void* data = 0) {
    for (OptionNode* node = list->head; node; node = node->next)
        if (node->option->type == type && (!data || node->option->data == data)) return node->option;
    return 0;
}

static void SaveStartValues(RaceSexMenu* menu) {
    for (OptionList* list : menu->lists)
        for (OptionNode* node = list->head; node; node = node->next)
            if (node->option->type >= kRed && node->option->type <= kTone) SetFloat(node->option->tile, kUser8, (float)GetValue(node->option), true);
}

static void SaveStart(RaceSexMenu* menu) {
    session.start.valid = true;
    SaveFace(session.start.face, GetFace(menu->npc));
    session.start.hairColor = menu->npc->hairColor;
    if (Option* age = FindOption(menu->lists[2], kAge)) session.start.age = GetValue(age);
    SaveStartValues(menu);
}

// SliderRelease -> TESNPC::CopyHeadData: a new preset, also after a new sex or race. The sliders follow later in the same frame.
static void __fastcall OnCopyHeadData(void* npc, void*, void* preset) {
    CopyHeadData(npc, preset);
    session.start.valid = false;
}

static void SetHairColor(RaceSexMenu* menu, DWORD color) {
    SetHairColorSliders(menu, color);
    ChangeHairColor(menu);
    if (Option* preset = FindOption(menu->lists[6], kHairPreset)) {
        SetString(preset->tile, kUser5, textCustom, true);
        SetValue(preset, 0);
    }
}

static void SyncSliders(RaceSexMenu* menu) {
    SyncFaceSliders(menu, kShape);
    SyncFaceSliders(menu, kTone);
}

// Shows a new face, with the same steps as the game's own Randomize.
static void UpdateFace(RaceSexMenu* menu) {
    SyncSliders(menu);
    UpdateHead(menu, 1, 1, 0);
    UpdateBody(menu);
    SetFlag(menu, 7, false);  // Randomize must ask before replacing a restored face
    SetFlag(menu, 8, false);
    SetFlag(menu, 9, false);
}

// Resets the highlighted slider. Preset and Age are left alone: the game does not know their value when the menu opens.
static void ResetSlider(RaceSexMenu* menu) {
    const int list = CurrentList(menu);
    if (!IsGameList(list) || !session.start.valid || menu->active) return;
    for (OptionNode* node = menu->lists[list]->head; node; node = node->next) {
        Option* option = node->option;
        if (!GetFloat(option->tile, kUser7)) continue;
        if (option->type == kHairPreset) SetHairColor(menu, session.start.hairColor);
        else if (option->type >= kRed && option->type <= kTone && SetValue(option, (int)GetFloat(option->tile, kUser8))) {
            menu->active = option;
            SliderRelease(menu);
            menu->active = 0;
        }
        return;
    }
}

static void __cdecl OnResetAllAnswer() {
    RaceSexMenu* menu = theMenu;
    if (GetMessageButton() != 1 || !menu || !session.start.valid || menu->active) return;
    RestoreFace(session.start.face, GetFace(menu->npc));
    // Restore the displayed position only. The saved face already contains the age.
    if (Option* age = FindOption(menu->lists[2], kAge)) SetValue(age, session.start.age);
    UpdateFace(menu);
    SetHairColor(menu, session.start.hairColor);
}

// Compares the character with the last frame, so undo also knows the changes that other plugins make.
static void TrackChanges(RaceSexMenu* menu) {
    static Step now;
    now.look = {};
    now.start = session.start;
    Look& look = now.look;
    SaveFace(look.face, GetFace(menu->npc));
    look.hairColor = menu->npc->hairColor;
    look.hair = menu->npc->hair;
    look.hairLength = menu->npc->hairLength;
    look.eyes = menu->npc->eyes;
    look.race = GetRace(menu->npc);
    look.sex = GetSex(menu->npc);
    now.headParts.clear();
    for (FormList* part = &menu->npc->headParts; part; part = part->next)
        if (part->form) now.headParts.push_back(part->form);
    if (Option* preset = FindOption(menu->lists[2], kPreset)) look.preset = GetValue(preset);
    if (Option* age = FindOption(menu->lists[2], kAge)) look.age = GetValue(age);
    if (Option* preset = FindOption(menu->lists[6], kHairPreset)) {
        const char* name = GetString(preset->tile, kUser5);
        look.hairPreset = name && strcmp(name, textCustom) ? GetValue(preset) : -1;
    }
    history.Track(now, GetTickCount());
}

// A click does all that a new sex or race needs: the body, the animations, the race effects, the presets, and the lists of hair and eyes.
static void ClickOption(RaceSexMenu* menu, int list, int type, const void* data) {
    Option* option = FindOption(menu->lists[list], type, data);
    if (!option) return;
    SetActiveList(menu, list);  // stays open, so the player sees what changed
    DoClick(menu, (int)GetFloat(option->tile, kID), option->tile);
}

static void Undo(RaceSexMenu* menu) {
    static Step step;
    if (menu->active || !IsGameList(CurrentList(menu))) return;
    const Look& look = step.look;
    do {  // skips the steps with a race that the menu does not offer
        if (!history.Undo(step)) return;
    } while (GetRace(menu->npc) != look.race && !FindOption(menu->lists[1], kRace, look.race));
    if (GetSex(menu->npc) != look.sex) ClickOption(menu, 0, look.sex == 1 ? kFemale : kMale, 0);
    if (GetRace(menu->npc) != look.race) ClickOption(menu, 1, kRace, look.race);

    // The start values of the sliders come from the start face.
    session.start = step.start;
    RestoreFace(session.start.face, GetFace(menu->npc));
    SyncSliders(menu);
    SetHairColorSliders(menu, session.start.hairColor);
    SaveStartValues(menu);

    RestoreFace(look.face, GetFace(menu->npc));
    menu->npc->hair = look.hair;
    menu->npc->hairLength = look.hairLength;
    menu->npc->eyes = look.eyes;
    RemoveAll(&menu->npc->headParts);
    for (size_t i = step.headParts.size(); i--;) AddHead(&menu->npc->headParts, &step.headParts[i]);
    if (Option* preset = FindOption(menu->lists[2], kPreset)) SetValue(preset, look.preset);
    if (Option* age = FindOption(menu->lists[2], kAge)) SetValue(age, look.age);
    UpdateFace(menu);
    UpdateHair(menu, true);
    UpdateEyes(menu);
    Option* preset = FindOption(menu->lists[6], kHairPreset);
    if (preset && look.hairPreset >= 0) {
        SetValue(preset, look.hairPreset);
        ChangeHairPreset(menu, preset);
    }
    if (look.hairPreset < 0 || menu->npc->hairColor != look.hairColor) SetHairColor(menu, look.hairColor);
    for (OptionList* list : menu->lists) UpdateSelection(list);
}

// ---- Opening the menu ----

// The face controls of the game (facegen\si.ctl) that its own menu leaves out, by their number in that file.
// Not here: shape 10, 34 and 51, which do nearly the same as others, and tone 20 and 21, the colour of the eyes, which has no visible effect.
static const struct { int list, type, control, after; const char* name; } kMoreSliders[] = {  // after = the control it goes below
    {10, kShape, 22, 23, "Round/Gaunt"}, {10, kShape, 19, 22, "Brow-Nose-Chin Ratio"}, {10, kShape, 20, 19, "Forehead-Nose Ratio"},
    {11, kShape, 55, 26, "Temples Thin/Wide"},
    {13, kShape, 17, 18, "Tilt Inward/Outward"},
    {14, kShape, 42, 41, "Bridge Short/Long"}, {14, kShape, 54, 43, "Tilt Down/Up"}, {14, kShape, 48, 44, "Concave/Convex"},
    {14, kShape, 46, 47, "Nostrils Small/Large"}, {14, kShape, 50, 49, "Sellion Depth"}, {14, kShape, 52, 50, "Sellion Thin/Wide"},
    {15, kShape, 31, 39, "Drawn/Pursed"}, {15, kShape, 32, 31, "Happy/Sad"}, {15, kShape, 33, 32, "High/Low"}, {15, kShape, 36, 33, "Puckered/Retracted"},
    {15, kShape, 37, 36, "Protruding/Retracted"}, {15, kShape, 38, 37, "Tilt Up/Down"}, {15, kShape, 40, 38, "Chin Distance"},
    {16, kShape, 5, 4, "Thin/Wide"}, {16, kShape, 7, 6, "Round/Gaunt"},
    {18, kShape, 12, 13, "Small/Large"}, {18, kShape, 14, 12, "Wide/Thin"},
    {19, kTone, 32, 31, "Green Tint"}, {19, kTone, 7, 8, "Eye Sockets Bruised"},
    {19, kTone, 10, 9, "Eyebrows Low/High"}, {19, kTone, 11, 10, "Eyebrows Thick/Thin"}, {19, kTone, 12, 11, "Eyebrows Fine/Full"},
    {19, kTone, 15, 12, "Eyebrows Upper"}, {19, kTone, 13, 15, "Eyebrows Lower"}, {19, kTone, 14, 13, "Eyebrows Outer"},
    {19, kTone, 16, 18, "Eyelids Light/Dark"}, {19, kTone, 17, 16, "Eyelids Pale/Red"}, {19, kTone, 19, 17, "Eyeshadow"}, {19, kTone, 26, 27, "Nostrils"},
    {19, kTone, 23, 22, "Lipstick Red/Blue"}, {19, kTone, 24, 23, "Lipstick Blue/Red"}, {19, kTone, 25, 24, "Smile Lines"},
    {19, kTone, 1, 3, "Beard Light/Dark"}, {19, kTone, 0, 1, "Beard Flushed/Pale"}, {19, kTone, 2, 0, "Beard Cheeks"}, {19, kTone, 4, 2, "Beard Goatee"},
};

static void AddMoreSliders(RaceSexMenu* menu) {
    const int low = (int)(sliderMin.value * 10), high = (int)(sliderMax.value * 10);
    for (const auto& slider : kMoreSliders) {
        Option* option = AddSlider(menu->lists[slider.list], slider.name, slider.type, low, high, 0, 0.25f);
        option->data = (void*)slider.control;
        MoveLastBelow(menu->lists[slider.list], slider.after);
    }
    for (int list = 10; list <= 19; list++)
        for (OptionNode* node = menu->lists[list]->head; node && node->next; node = node->next)
            SetFloat(node->next->option->tile, kY, GetFloat(node->option->tile, kY) + GetFloat(node->option->tile, kHeight), true);
    SyncSliders(menu);
}

// Nothing in the game owns the scene node of the studio, so whatever takes and releases it also deletes it. Then the menu crashes
// when it opens or closes. Seen without this plugin too. Owns the node from the first opening on.
static void KeepStudio() {
    Object* studio = GetSceneNode(3);
    if (!studio) return Log("the game has lost the scene of the studio, a crash follows");
    if (!studio->owners) InterlockedIncrement(&studio->owners);
}

static void __fastcall OnCreateLists(RaceSexMenu* menu, void*, int context) {
    session = {};
    history.count = 0;
    history.ready = history.merge = false;
    KeepStudio();
    FitScreen();
    LimitZoom();
    HookAnimation();
    HookPanning();
    session.guiScale = min(max(ReadSetting("iGuiScale", 80), 60), 100) / 100.0f;
    SetFloat(menu->root, kUser9, session.guiScale, true);  // the layout uses it to fill the screen
    ScaleMenu(menu);
    CreateLists(menu, context);
    Option* option = AddOption(menu->lists[2], "Reset all sliders", kResetAll);
    session.resetAll = option ? option->tile : 0;
    AddMoreSliders(menu);
    session.view = context < 2;  // the barber and surgeon start with a face list
    PlaceCharacter(menu);
    menu->zoom = menu->zoomTarget = ViewZoom();
    const bool atBirth = IsAtBirth();
    if (atBirth) Log("birth in Vault 101: keeps the studio");
    session.worldEnabled = worldHooksReady && !atBirth;
    if (session.worldEnabled) HookPauseEffect();
    SetFloat(menu->root, kUser3, session.worldEnabled ? 0.0f : -1.0f, true);
    SetFloat(menu->root, kUser7, (float)context, true);
}

// ---- Input and updates of the menu ----

static bool OpenTab(RaceSexMenu* menu, Tile* tile) {
    const int list = (int)GetFloat(tile, kUser0);
    return IsGameList(list) && SetActiveList(menu, list);
}

// Opens the next visible tab in one direction. Returns false if there is none.
static bool ChangeTab(RaceSexMenu* menu, int step) {
    const int list = TabList(CurrentList(menu));
    if (!IsGameList(list)) return false;
    int tab = 0;
    for (; tab < kNumTabs; tab++) {
        Tile* tile = GetChildByID(menu->background, kFirstTabID + tab);
        if (tile && (int)GetFloat(tile, kUser0) == list) break;
    }
    if (tab == kNumTabs) return false;
    while ((tab += step) >= 0 && tab < kNumTabs) {
        Tile* tile = GetChildByID(menu->background, kFirstTabID + tab);
        if (!tile || !GetFloat(tile, kVisible)) continue;
        if (!OpenTab(menu, tile)) continue;
        PlayTileSound(tile, kClickSound);
        return true;
    }
    return false;
}

static bool HasBarButtons(RaceSexMenu* menu) { return session.worldEnabled && IsGameList(CurrentList(menu)); }  // like in bar_button.xml

static void __fastcall OnClick(RaceSexMenu* menu, void*, int id, Tile* tile) {
    if (id == kCameraID) {
        if (HasBarButtons(menu) && menu->scene && !menu->active) SetCameraMode(menu, !session.cameraMode);
    } else if (id == kLightID) {
        if (HasBarButtons(menu)) lampLevel = (lampLevel + 1) % ARRAYSIZE(kLampStrength);
    } else if (session.cameraMode && id != kGrabID) return;  // a key for something on the hidden panel
    else if (tile && id >= kFirstTabID && id < kFirstTabID + kNumTabs) OpenTab(menu, tile);
    else if (id == kResetID) ResetSlider(menu);
    else if (id == kUndoID) Undo(menu);
    else if (tile && tile == session.resetAll)
        ShowMessageBox("Set all sliders back to their start values?", 0, 0, OnResetAllAnswer, 0, 0x12, 0, 0,
                       textNo, textYes, 0);  // the same call as for Randomize, where Yes is button 1
    else {
        const bool load = CurrentList(menu) == 0x60 && (id < 0 || id > 5);  // a preset in the list of Character Preset Menu
        DoClick(menu, id, tile);
        if (load) session.start.valid = false;
    }
}

// The game compares the mouse, in screen units, with the width of a tile, in menu units.
static void __fastcall OnDrag(RaceSexMenu* menu, void*, int id, Tile* tile) {
    const float x = GetMouseX(GetInterface()), from = menu->dragX, scaled = x - (x - from) / session.guiScale;
    menu->dragX = scaled;
    DoStillDown(menu, id, tile);
    if (menu->dragX == scaled) menu->dragX = from;  // a slider measures from the start of the drag, rotation sets a new start
}

static bool __fastcall OnGamepad(RaceSexMenu* menu, void*, int button, float value) {
    const bool top = IsTopMenuID(kRaceMenu);
    if (top && ((button == kStart && HasBarButtons(menu)) || (session.cameraMode && button == kB))) {
        OnClick(menu, 0, kCameraID, 0);
        return true;
    }
    if (top && button == kYButton && HasBarButtons(menu)) {
        OnClick(menu, 0, kLightID, 0);
        return true;
    }
    if (top && session.cameraMode && button && button != -1) {  // the hidden panel must not react. 0 and -1 are no buttons
        if (button == kLT || button == kRT) session.freeView.Zoom(button == kRT ? 1.0f : -1.0f);
        return true;
    }
    // After the last tab, RT does what it does in the original menu: it asks if the character is done.
    if (top && (button == kLT || button == kRT) && ChangeTab(menu, button == kRT ? 1 : -1)) return true;
    if (top && (button == kX || button == kBack)) {
        button == kX ? ResetSlider(menu) : Undo(menu);
        return true;
    }
    if (DoGamepad(menu, button, value)) return true;
    return top && (button == kLeft || button == kRight) && ChangeTab(menu, button == kRight ? 1 : -1);
}

static void ShowText(RaceSexMenu* menu, int trait, const char* text) {
    const char* shown = GetString(menu->root, trait);
    if (!shown || strcmp(shown, text)) SetString(menu->root, trait, text, true);
}

static void __fastcall OnIdle(RaceSexMenu* menu, void*) {
    if (!menu->active) {
        if (!session.start.valid) SaveStart(menu);
        TrackChanges(menu);
    }
    ScaleMenu(menu);
    int list = CurrentList(menu);
    // The lists 3 (Hair) and 4 (Customize) only link to lists that have a tab.
    if (list == 3 || list == 4) SetActiveList(menu, list = list == 3 ? 5 : 9);
    // Character Preset Menu may add lists of its own from 20 up. Leave those alone.
    if (IsGameList(list) && list != menu->lastList) {
        menu->lastList = list;  // the menu can be finished from every list
        SetFloat(menu->next, kVisible, 1, true);
        SetString(menu->next, kString, textDone, true);
    }
    // Lists with a tab need no back button. On list 0 it belongs to Character Preset Menu.
    // Every frame, because SetActiveList shows it again, also for the list that is already open.
    if (list && IsGameList(list) && TabList(list) == list) SetFloat(menu->back, kVisible, 0, true);
    SetFloat(menu->root, kUser8, GetSex(menu->npc) == 1 ? 1.0f : 0.0f, true);
    char hint[200];
    WriteHint(hint, list, HasController(), session.cameraMode);
    ShowText(menu, kUser6, hint);
    ShowText(menu, kUser5, CameraButton(HasController(), session.cameraMode));
    ShowText(menu, kUser4, HasController() ? "Y: LIGHT" : "L: LIGHT");
    const DWORD now = GetTickCount(), elapsed = session.lastFrame ? min(now - session.lastFrame, 100) : 0;
    session.lastFrame = now;
    MoveCamera(elapsed);
    DoIdle(menu);
    UpdateView(menu, list, elapsed);
    session.idleThread = GetCurrentThreadId();
}

// ---- Loading the plugin ----

// The mouse half of the screen split in the original ISTV shader: while the race menu (0x40C) is open, FORenderedMenu::Pick
// maps the cursor into the enlarged panel (u * 0.63 + 0.37, v * 0.65 + 0.34). Our shader has no split, so Pick must not do it.
static bool __cdecl RaceMenuNotVisible(int, unsigned) { return false; }

extern "C" __declspec(dllexport) bool NVSEPlugin_Query(const NVSEInterface* nvse, PluginInfo* info) {
    info->infoVersion = 1;
    info->name = "Reflectron";
    info->version = 1;
    return !nvse->isEditor && nvse->runtimeVersion == 0x040020D0;  // 1.4.0.525
}

extern "C" __declspec(dllexport) bool NVSEPlugin_Load(const NVSEInterface*) {
    Log("Reflectron, built " __DATE__ " " __TIME__);
    BYTE* visibleCall = FindCall((BYTE*)0x007FB790, 621, 0x00702680);  // FORenderedMenu::Pick -> Interface_IsMenuIDVisible
    BYTE* createCall = FindCall((BYTE*)0x007AC730, 644, 0x007ACB60);   // RaceSexMenu::Create -> _Create
    if (!visibleCall || !createCall) {
        Log("NOT active: the game code is not as expected. The category bar does not work and clicks miss.");
        return false;
    }
    *(void**)&DoClick = kVtable[kDoClick];
    *(void**)&DoStillDown = kVtable[kDoStillDown];
    *(void**)&DoIdle = kVtable[kDoIdle];
    *(void**)&DoGamepad = kVtable[kDoGamepad];
    if (!WriteAll({{visibleCall + 1, (DWORD)&RaceMenuNotVisible - (DWORD)(visibleCall + 5)},
                   {createCall + 1, (DWORD)&OnCreateLists - (DWORD)(createCall + 5)},
                   {&kVtable[kDoClick], (DWORD)&OnClick}, {&kVtable[kDoStillDown], (DWORD)&OnDrag},
                   {&kVtable[kDoIdle], (DWORD)&OnIdle}, {&kVtable[kDoGamepad], (DWORD)&OnGamepad}})) {
        Log("NOT active: cannot install the menu hooks");
        return false;
    }
    // FORenderedMenuRaceSex::Draw has the background colour in its code.
    BYTE* colour[3];
    const float original[3] = {0.125f, 0.161f, 0.141f};
    for (int i = 0; i < 3; i++) colour[i] = FindConstant((BYTE*)0x007FE1F0, 743, original[i]);
    if (colour[0] && colour[1] && colour[2]) {
        Patch colours[3];
        for (int i = 0; i < 3; i++) colours[i] = {colour[i], *(float*)colour[i] == original[i] ? *(DWORD*)&background[i] : (DWORD)&background[i]};
        WriteAll(colours);
    } else Log("background NOT changed: the game code is not as expected");
    BYTE* copyCall = FindCall((BYTE*)0x007B4B50, 1582, 0x00603790);  // RaceSexMenu::SliderRelease -> TESNPC::CopyHeadData
    if (copyCall) Write(copyCall + 1, (DWORD)&OnCopyHeadData - (DWORD)(copyCall + 5));
    else Log("reset always goes back to the opening of the menu: the game code is not as expected");
    BYTE* bodyCall = FindCall((BYTE*)0x007B25A0, 0x220, 0x007B1AE0);  // RaceSexMenu::UpdatePlayerBody -> NiUpdatePlayer3D
    if (bodyCall) Write(bodyCall + 1, (DWORD)&OnNewBody - (DWORD)(bodyCall + 5));
    else Log("without animation, a new body may miss its pose: the game code is not as expected");
    BYTE* tilesCall = FindCall((BYTE*)0x007FE1F0, 743, 0x007FBA00);  // FORenderedMenuRaceSex::Draw -> FORenderedMenu::Draw
    void** closeSlot = (void**)0x01075A20;                           // FORenderedMenuRaceSex::OnMenuClose
    BYTE* swapCall = FindCall((BYTE*)0x0086E650, 2272, 0x0086FF70);  // Main::OnIdle -> Main::Swap
    if (tilesCall && swapCall && *closeSlot == (void*)0x007FDF40) {
        *(DWORD*)&DrawTiles = 0x007FBA00;
        *(DWORD*)&CloseRendered = 0x007FDF40;
        *(DWORD*)&Swap = 0x0086FF70;
        worldHooksReady = WriteAll({{swapCall + 1, (DWORD)&OnSwap - (DWORD)(swapCall + 5)},
                                    {tilesCall + 1, (DWORD)&OnDrawTiles - (DWORD)(tilesCall + 5)},
                                    {closeSlot, (DWORD)&OnCloseRendered}});
        if (!worldHooksReady) Log("studio instead of the world: cannot install the rendering hooks");
    } else Log("studio instead of the world: the game code is not as expected");
    char text[96];
    sprintf_s(text, "active: calls at %08X and %08X", (DWORD)visibleCall, (DWORD)createCall);
    Log(text);
    return true;
}
#endif
