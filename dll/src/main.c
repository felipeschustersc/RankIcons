// RankIcons.dll - an icon above the name of the top 3 players of each ranking (PvP, PK, level, online).
//
// Loaded by l2.exe through its import table (tools/add_import.py). Settings: system/RankIcons.ini.
//
// Server packet (ExRankIcons, sent by RankIconManager): 0xFE, H 0xA1, D tag "RKIC", then
//   C count, count x { S name, C type (0 PvP, 1 PK, 2 level, 3 online), C rank (1-3) }
// It holds the whole ranking and is consumed here: the engine never sees it.
//
// Drawing: UCanvas::DrawTargetName(..., User*, ...) draws the name above a character; it projects the
// position, measures the name and writes it with UCanvas::DrawTextToCanvas. DrawTargetName is hooked to
// know whose name is being drawn (User::GetName), DrawTextToCanvas to draw the icons right after the
// name, centered above it (and above the title, when the character has one).
//
// Icons: src/icons.h (tools/mk_icons.py) holds the pixels. Each one becomes a UTexture on first use:
// StaticConstructObject(UTexture, TransientPackage), Format (+0x578) = RGBA8, UTexture::Init(w, h) with
// power of 2 sizes, pixels copied to mip 0 (TArray of mips at +0x5f0; FMipmap: data +0x1c, bytes +0x20),
// ParseParms, AddToRoot (nothing else references the texture: the garbage collector would free it).
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "MinHook.h"
#include "icons.h"

#define THISCALL __attribute__((thiscall))

#define PACKET_SUB_ID 0xA1
#define PACKET_TAG    0x43494B52u   // "RKIC"

#define TYPES       4               // PvP, PK, level, online
#define RANKS       3
#define MAX_ENTRIES 64
#define NAME_LEN    36

#define VT_CANVAS_DRAWTEXTURE 0xa0  // UCanvas::DrawTexture(x, y, w, h, u, v, ul, vl, UTexture*, alpha, flag)
#define VT_CANVAS_TEXTEXTENT  0xd0  // UCanvas::GetTextExtent(text, SIZE*, 0, 0, 0, font, 0, 0)
#define TEX_FORMAT 0x578
#define TEX_MIPS   0x5f0
#define MIP_DATA   0x1c
#define MIP_SIZE   0x20
#define TEXF_RGBA8 5

typedef struct { wchar_t name[NAME_LEN]; uint8_t rank[TYPES]; } Entry;   // rank 0 = no icon

typedef void* (__cdecl *StaticClassFn)(void);
typedef void* (__cdecl *TransientFn)(void);
typedef void* (__cdecl *ConstructFn)(void* cls, void* outer, int name, uint32_t flags, void* tmpl, void* err, void* subRoot);
typedef void  (THISCALL *TexInitFn)(void* tex, int w, int h);
typedef void  (THISCALL *ParseParmsFn)(void* obj, const wchar_t* parms);
typedef void  (THISCALL *VoidFn)(void* obj);
typedef const wchar_t* (THISCALL *UserStrFn)(void* user);
typedef void  (THISCALL *DrawTargetNameFn)(void* canvas, void* sceneNode, void* ri, float x, float y, float z,
                                           uint32_t color, void* user, int type, int font, uint32_t extra);
typedef uint32_t (THISCALL *DrawTextToCanvasFn)(void* canvas, int x, int y, uint32_t color, const wchar_t* text,
                                                uint32_t a5, uint32_t a6, uint32_t a7, float a8, int a9, int font,
                                                int a11, int a12, uint32_t a13, int a14, int a15, int a16,
                                                void* a17, uint32_t a18, int a19, int a20);
typedef uint32_t (THISCALL *TextExtentFn)(void* canvas, const wchar_t* text, SIZE* size, uint32_t a3, uint32_t a4,
                                          int a5, int font, int a7, uint32_t a8);
typedef void  (THISCALL *DrawTextureFn)(void* canvas, int x, int y, int w, int h, float u, float v, float ul,
                                        float vl, void* tex, uint32_t alpha, uint32_t flag);
typedef int   (THISCALL *AddQueueFn)(void* handler, uint8_t* packet);

static StaticClassFn pTexClass;
static TransientFn pTransient;
static ConstructFn pConstruct;
static TexInitFn pTexInit;
static ParseParmsFn pParseParms;
static VoidFn pAddToRoot;
static void** pGError;
static UserStrFn pUserGetName, pUserGetNick;
static DrawTargetNameFn pOrigDrawTargetName;
static DrawTextToCanvasFn pOrigDrawText;
static AddQueueFn pOrigAddQueue;

static char g_dir[MAX_PATH], g_ini[MAX_PATH];
static CRITICAL_SECTION g_lock;      // g_entries / g_count: written by the network, read by the render
static CRITICAL_SECTION g_logLock;
static Entry g_entries[MAX_ENTRIES];
static int g_count;

// Render thread only.
static Entry g_cur;                  // character whose name is being drawn (inside DrawTargetName)
static int g_curActive, g_curHasTitle;
static struct { void* tex; int w, h; } g_tex[TYPES][RANKS];
static int g_texDone;
static DWORD g_lastIni;

static struct
{
    int enabled;                     // 0 = no icons (the packet is still consumed: the engine has no handler for it)
    int log;
    int layout;                      // 0 = stacked, 1 = side by side
    int offsetX, offsetY;
    int spacing;                     // pixels between two icons (negative = overlap)
    int titleLine;                   // extra height when the character has a title (drawn above the name)
    int alpha;
    int order[TYPES], orderCount;    // types from the name upward (stacked) or from left to right
} cfg;

// ------------------------------------------------------------------ settings, log

static void Log(const char* fmt, ...)
{
    if (!cfg.log) return;
    char path[MAX_PATH], line[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    snprintf(path, sizeof(path), "%sRankIcons.log", g_dir);
    EnterCriticalSection(&g_logLock);
    FILE* f = fopen(path, "a");
    if (f)
    {
        SYSTEMTIME st;
        GetLocalTime(&st);
        fprintf(f, "%02d:%02d:%02d.%03d %s\n", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, line);
        fclose(f);
    }
    LeaveCriticalSection(&g_logLock);
}

static int IniInt(const char* key, int def)
{
    char buf[32];
    GetPrivateProfileStringA("RankIcons", key, "", buf, sizeof(buf), g_ini);
    if (!buf[0]) return def;
    return (int)strtol(buf, NULL, 0);
}

static void LoadConfig(void)
{
    static const char* names[TYPES] = { "pvp", "pk", "level", "online" };
    char order[128];

    cfg.enabled   = IniInt("Enabled", 1);
    cfg.log       = IniInt("Log", 0);
    cfg.layout    = IniInt("Layout", 0);
    cfg.offsetX   = IniInt("OffsetX", 0);
    cfg.offsetY   = IniInt("OffsetY", 2);
    cfg.spacing   = IniInt("Spacing", 0);
    cfg.titleLine = IniInt("TitleLine", 14);
    cfg.alpha     = IniInt("Alpha", 255);
    if (cfg.alpha < 0) cfg.alpha = 0;
    if (cfg.alpha > 255) cfg.alpha = 255;

    GetPrivateProfileStringA("RankIcons", "Order", "PvP,PK,Level,Online", order, sizeof(order), g_ini);
    cfg.orderCount = 0;
    for (char* tok = strtok(order, ", "); tok && cfg.orderCount < TYPES; tok = strtok(NULL, ", "))
    {
        for (int t = 0; t < TYPES; t++)
        {
            int used = 0;
            for (int i = 0; i < cfg.orderCount; i++) used |= cfg.order[i] == t;
            if (!used && !_stricmp(tok, names[t])) cfg.order[cfg.orderCount++] = t;
        }
    }
}

// ------------------------------------------------------------------ icons

static int Readable(const void* p, size_t n)
{
    MEMORY_BASIC_INFORMATION mbi;
    if (!p || !VirtualQuery(p, &mbi, sizeof(mbi))) return 0;
    if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return 0;
    return (const uint8_t*)p + n <= (const uint8_t*)mbi.BaseAddress + mbi.RegionSize;
}

static int Pow2(int v)
{
    int p = 1;
    while (p < v) p <<= 1;
    return p;
}

static void* NewTexture(const IconData* d)
{
    int tw = Pow2(d->w), th = Pow2(d->h);
    void* tex = pConstruct(pTexClass(), pTransient(), 0, 0, NULL, pGError ? *pGError : NULL, NULL);
    if (!tex) { Log("StaticConstructObject(UTexture) failed"); return NULL; }

    *((uint8_t*)tex + TEX_FORMAT) = TEXF_RGBA8;
    pTexInit(tex, tw, th);

    uint8_t* mips = *(uint8_t**)((uint8_t*)tex + TEX_MIPS);
    int count = *(int*)((uint8_t*)tex + TEX_MIPS + 4);
    if (count <= 0 || !Readable(mips, MIP_SIZE + 4)) { Log("texture without mip (%dx%d)", tw, th); return NULL; }
    uint8_t* data = *(uint8_t**)(mips + MIP_DATA);
    int size = *(int*)(mips + MIP_SIZE);
    if (size != tw * th * 4 || !Readable(data, size)) { Log("unexpected mip (%dx%d, %d bytes)", tw, th, size); return NULL; }

    memset(data, 0, size);
    for (int y = 0; y < d->h; y++)
        memcpy(data + y * tw * 4, d->bgra + y * d->w * 4, d->w * 4);

    pParseParms(tex, L"bAlphaTexture=True bMasked=False LODSet=LODSET_Interface");
    pAddToRoot(tex);
    return tex;
}

static void LoadTextures(void)
{
    g_texDone = 1;
    for (int t = 0; t < TYPES; t++)
    {
        for (int r = 0; r < RANKS; r++)
        {
            const IconData* d = &g_iconData[t][r];
            if (!d->bgra) continue;
            g_tex[t][r].tex = NewTexture(d);
            g_tex[t][r].w = d->w;
            g_tex[t][r].h = d->h;
        }
    }
    Log("icons loaded");
}

static void DrawRankIcon(void* canvas, int t, int r, int x, int y)
{
    DrawTextureFn draw = (DrawTextureFn)(*(void***)canvas)[VT_CANVAS_DRAWTEXTURE / 4];
    int w = g_tex[t][r].w, h = g_tex[t][r].h;
    draw(canvas, x, y, w, h, 0.0f, 0.0f, (float)w, (float)h, g_tex[t][r].tex, (uint32_t)cfg.alpha, 1);
}

// Draws the icons of g_cur above the name written at (x, y).
static void DrawIcons(void* canvas, int x, int y, const wchar_t* text, int font)
{
    SIZE size = { 0, 0 };
    TextExtentFn extent = (TextExtentFn)(*(void***)canvas)[VT_CANVAS_TEXTEXTENT / 4];
    extent(canvas, text, &size, 0, 0, 0, font, 0, 0);

    int list[TYPES], n = 0, total = 0;
    for (int i = 0; i < cfg.orderCount; i++)
    {
        int t = cfg.order[i], r = g_cur.rank[t] - 1;
        if (r < 0 || r >= RANKS || !g_tex[t][r].tex) continue;
        list[n++] = t;
        total += g_tex[t][r].w;
    }
    if (!n) return;

    int cx = x + size.cx / 2 + cfg.offsetX;
    int bottom = y + cfg.offsetY - (g_curHasTitle ? cfg.titleLine : 0);
    if (cfg.layout == 1)
    {
        int left = cx - (total + cfg.spacing * (n - 1)) / 2;
        for (int i = 0; i < n; i++)
        {
            int t = list[i], r = g_cur.rank[t] - 1;
            DrawRankIcon(canvas, t, r, left, bottom - g_tex[t][r].h);
            left += g_tex[t][r].w + cfg.spacing;
        }
    }
    else
    {
        for (int i = 0; i < n; i++)
        {
            int t = list[i], r = g_cur.rank[t] - 1;
            int top = bottom - g_tex[t][r].h;
            DrawRankIcon(canvas, t, r, cx - g_tex[t][r].w / 2, top);
            bottom = top - cfg.spacing;
        }
    }
}

// ------------------------------------------------------------------ render hooks

static void THISCALL HkDrawTargetName(void* canvas, void* sceneNode, void* ri, float x, float y, float z,
                                      uint32_t color, void* user, int type, int font, uint32_t extra)
{
    g_curActive = 0;
    DWORD now = GetTickCount();
    if (now - g_lastIni > 2000) { g_lastIni = now; LoadConfig(); }   // live tuning of the ini
    if (cfg.enabled && user && g_count > 0)
    {
        const wchar_t* name = pUserGetName(user);
        if (name && name[0])
        {
            EnterCriticalSection(&g_lock);
            for (int i = 0; i < g_count; i++)
            {
                if (_wcsicmp(g_entries[i].name, name)) continue;
                g_cur = g_entries[i];
                g_curActive = 1;
                break;
            }
            LeaveCriticalSection(&g_lock);
        }
        if (g_curActive)
        {
            const wchar_t* nick = pUserGetNick(user);
            g_curHasTitle = nick && nick[0];
        }
    }
    pOrigDrawTargetName(canvas, sceneNode, ri, x, y, z, color, user, type, font, extra);
    g_curActive = 0;
}

static uint32_t THISCALL HkDrawText(void* canvas, int x, int y, uint32_t color, const wchar_t* text,
                                    uint32_t a5, uint32_t a6, uint32_t a7, float a8, int a9, int font,
                                    int a11, int a12, uint32_t a13, int a14, int a15, int a16,
                                    void* a17, uint32_t a18, int a19, int a20)
{
    uint32_t ret = pOrigDrawText(canvas, x, y, color, text, a5, a6, a7, a8, a9, font, a11, a12, a13, a14, a15,
                                 a16, a17, a18, a19, a20);
    if (!g_curActive || !text || _wcsicmp(text, g_cur.name))
        return ret;
    g_curActive = 0;   // once per name

    if (!g_texDone) LoadTextures();
    DrawIcons(canvas, x, y, text, font);
    return ret;
}

// ------------------------------------------------------------------ server packet

static void OnPacket(const uint8_t* p, int len)
{
    static Entry list[MAX_ENTRIES];
    const uint8_t* end = p + len;
    int n = 0;
    if (len < 1) return;
    int count = *p++;
    memset(list, 0, sizeof(list));

    for (int i = 0; i < count; i++)
    {
        wchar_t name[NAME_LEN];
        int k = 0;
        for (;;)
        {
            if (end - p < 2) return;
            wchar_t c = (wchar_t)(p[0] | (p[1] << 8));
            p += 2;
            if (!c) break;
            if (k < NAME_LEN - 1) name[k++] = c;
        }
        name[k] = 0;
        if (end - p < 2) return;
        int type = *p++, rank = *p++;
        if (!k || type >= TYPES || rank < 1 || rank > RANKS) continue;

        Entry* e = NULL;
        for (int j = 0; j < n && !e; j++)
            if (!_wcsicmp(list[j].name, name)) e = &list[j];
        if (!e && n < MAX_ENTRIES)
        {
            e = &list[n++];
            wcscpy(e->name, name);
        }
        if (e) e->rank[type] = (uint8_t)rank;
    }

    EnterCriticalSection(&g_lock);
    memcpy(g_entries, list, sizeof(Entry) * n);
    g_count = n;
    LeaveCriticalSection(&g_lock);
    Log("ranking received: %d players", n);
}

// NetworkPacket: +0 opcode, +2 sub-opcode (0xFE), +4 size, +8 data
static int THISCALL HkAddQueue(void* handler, uint8_t* packet)
{
    if (packet && packet[0] == 0xFE && *(uint16_t*)(packet + 2) == PACKET_SUB_ID)
    {
        int len = *(int*)(packet + 4);
        const uint8_t* data = *(uint8_t**)(packet + 8);
        if (len >= 5 && len < 65536 && Readable(data, len))
        {
            for (int off = 0; off <= 4 && off + 4 <= len; off++)
            {
                if (*(const uint32_t*)(data + off) != PACKET_TAG) continue;
                OnPacket(data + off + 4, len - off - 4);
                return 0;
            }
        }
    }
    return pOrigAddQueue(handler, packet);
}

// ------------------------------------------------------------------ start

static void* Need(HMODULE mod, const char* name, int* ok)
{
    void* p = (void*)GetProcAddress(mod, name);
    if (!p) { Log("export not found: %s", name); *ok = 0; }
    return p;
}

static int Hook(void* target, void* detour, void** orig, const char* name)
{
    if (MH_CreateHook(target, detour, orig) == MH_OK && MH_EnableHook(target) == MH_OK) return 1;
    Log("hook of %s failed", name);
    return 0;
}

static DWORD WINAPI InitThread(LPVOID param)
{
    HMODULE core = NULL, engine = NULL;
    for (int i = 0; i < 12000 && !(core = GetModuleHandleA("Core.dll")); i++) Sleep(5);
    for (int i = 0; i < 12000 && !(engine = GetModuleHandleA("Engine.dll")); i++) Sleep(5);
    if (!core || !engine) { Log("Core.dll / Engine.dll not loaded"); return 0; }

    // Other DLLs loaded with the game (ArmorGlow.dll) hook UNetworkHandler::AddNetworkQueue too, right at
    // start: wait for them, so that two hooks are never written to the same function at the same time.
    Sleep(1500);

    int ok = 1;
    pTexClass   = (StaticClassFn)Need(engine, "?StaticClass@UTexture@@SAPAVUClass@@XZ", &ok);
    pTexInit    = (TexInitFn)Need(engine, "?Init@UTexture@@UAEXHH@Z", &ok);
    pUserGetName = (UserStrFn)Need(engine, "?GetName@User@@QAEPAGXZ", &ok);
    pUserGetNick = (UserStrFn)Need(engine, "?GetNickName@User@@QAEPAGXZ", &ok);
    void* drawTargetName = Need(engine,
        "?DrawTargetName@UCanvas@@UAEXPAVFLevelSceneNode@@PAVFRenderInterface@@VFVector@@KPAUUser@@W4TargetRenderType@@W4L2FontType@@K@Z", &ok);
    void* drawText = Need(engine,
        "?DrawTextToCanvas@UCanvas@@UAEKHHKPBGKKKMHW4L2FontType@@HHKHHHPAV?$TArray@PAVFL2ColorFontInfo@@@@GW4EFontExceptionType@@H@Z", &ok);
    void* addQueue = Need(engine, "?AddNetworkQueue@UNetworkHandler@@UAEHPAUNetworkPacket@@@Z", &ok);
    pTransient  = (TransientFn)Need(core, "?GetTransientPackage@UObject@@SAPAVUPackage@@XZ", &ok);
    pConstruct  = (ConstructFn)Need(core,
        "?StaticConstructObject@UObject@@SAPAV1@PAVUClass@@PAV1@VFName@@K1PAVFOutputDevice@@1@Z", &ok);
    pParseParms = (ParseParmsFn)Need(core, "?ParseParms@UObject@@QAEXPBG@Z", &ok);
    pAddToRoot  = (VoidFn)Need(core, "?AddToRoot@UObject@@QAEXXZ", &ok);
    pGError     = (void**)Need(core, "?GError@@3PAVFOutputDeviceError@@A", &ok);
    if (!ok) return 0;

    MH_STATUS st = MH_Initialize();
    if (st != MH_OK && st != MH_ERROR_ALREADY_INITIALIZED) { Log("MinHook failed"); return 0; }

    // The packet hook last: no ranking is stored before the drawing hooks are in place.
    if (!Hook(drawTargetName, (void*)HkDrawTargetName, (void**)&pOrigDrawTargetName, "UCanvas::DrawTargetName")
        || !Hook(drawText, (void*)HkDrawText, (void**)&pOrigDrawText, "UCanvas::DrawTextToCanvas")
        || !Hook(addQueue, (void*)HkAddQueue, (void**)&pOrigAddQueue, "UNetworkHandler::AddNetworkQueue"))
        return 0;

    Log("ready");
    return 0;
}

// Imported by l2.exe (tools/add_import.py) only so that the DLL gets loaded with the game.
__declspec(dllexport) void RankIcons(void)
{
}

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(hinst);
        InitializeCriticalSection(&g_lock);
        InitializeCriticalSection(&g_logLock);
        GetModuleFileNameA(hinst, g_dir, MAX_PATH);
        char* slash = strrchr(g_dir, '\\');
        if (slash) slash[1] = 0;
        snprintf(g_ini, sizeof(g_ini), "%sRankIcons.ini", g_dir);
        LoadConfig();
        // Enabled=0 only hides the icons: the hooks go in anyway, because the server still sends ExRankIcons
        // (0xFE 0xA1), which the engine has no handler for (it would call a null pointer: critical error).
        if (!cfg.enabled) Log("icons disabled in RankIcons.ini");
        CreateThread(NULL, 0, InitThread, NULL, 0, NULL);
    }
    return TRUE;
}
