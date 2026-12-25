/* dinput8.dll stand-in for WebWindows: exposes one DirectInput gamepad fed
 * by the browser Gamepad API through the WWTGamepad shared-memory pseudo
 * device (runtime/web/app.mjs -> runtime/wine/syscalls.mjs). This gives
 * DirectInput programs real analog axes instead of keyboard-mapped input.
 *
 * Only the entry points and methods Rayman Legends / a typical DirectInput8
 * gamepad program uses are implemented; everything else returns a benign
 * default.
 *
 * Blob from WWTGamepad: [seq u32, connected mask u32, 4 x XINPUT_STATE(16)].
 * Build (32-bit): make -C tools/dinput-stub
 */
#include <windows.h>
#include <dbt.h>
#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <stddef.h>

#define WTT_DINPUT_LOG 0

static const GUID g_iid_iunknown = {0x00000000,0x0000,0x0000,{0xC0,0x00,0x00,0x00,0x00,0x00,0x00,0x46}};
static const GUID g_iid_di8w = {0xBF798031,0x483A,0x4DA2,{0xAA,0x99,0x5D,0x64,0xED,0x36,0x97,0x00}};
static const GUID g_iid_di8a = {0xBF798030,0x483A,0x4DA2,{0xAA,0x99,0x5D,0x64,0xED,0x36,0x97,0x00}};
static const GUID g_iid_dev8w = {0x54D41081,0xDC15,0x4833,{0xA4,0x1B,0x74,0x8F,0x73,0xA3,0x81,0x79}};
static const GUID g_iid_dev8a = {0x54D41080,0xDC15,0x4833,{0xA4,0x1B,0x74,0x8F,0x73,0xA3,0x81,0x79}};
static const GUID g_xaxis = {0xA36D02E0,0xC9F3,0x11CF,{0xBF,0xC7,0x44,0x45,0x53,0x54,0x00,0x00}};
static const GUID g_yaxis = {0xA36D02E1,0xC9F3,0x11CF,{0xBF,0xC7,0x44,0x45,0x53,0x54,0x00,0x00}};
static const GUID g_zaxis = {0xA36D02E2,0xC9F3,0x11CF,{0xBF,0xC7,0x44,0x45,0x53,0x54,0x00,0x00}};
static const GUID g_rxaxis = {0xA36D02F4,0xC9F3,0x11CF,{0xBF,0xC7,0x44,0x45,0x53,0x54,0x00,0x00}};
static const GUID g_ryaxis = {0xA36D02F5,0xC9F3,0x11CF,{0xBF,0xC7,0x44,0x45,0x53,0x54,0x00,0x00}};
static const GUID g_rzaxis = {0xA36D02E3,0xC9F3,0x11CF,{0xBF,0xC7,0x44,0x45,0x53,0x54,0x00,0x00}};
static const GUID g_slider = {0xA36D02E4,0xC9F3,0x11CF,{0xBF,0xC7,0x44,0x45,0x53,0x54,0x00,0x00}};
static const GUID g_pov = {0xA36D02F2,0xC9F3,0x11CF,{0xBF,0xC7,0x44,0x45,0x53,0x54,0x00,0x00}};
static const GUID g_button = {0xA36D02F0,0xC9F3,0x11CF,{0xBF,0xC7,0x44,0x45,0x53,0x54,0x00,0x00}};
static const GUID g_instance = {0x11111111,0x2222,0x3333,{0x44,0x44,0x55,0x55,0x55,0x55,0x55,0x55}};
static const GUID g_product = {0x045E028E,0x0000,0x0000,{0x00,0x00,0x50,0x49,0x44,0x56,0x49,0x44}};

#ifdef WTT_DINPUT_LOG
static void plog(const char *fmt, ...) {
    char buf[512];
    va_list ap;
    int n;
    HANDLE h;
    DWORD written;
    va_start(ap, fmt);
    n = vsnprintf(buf, sizeof(buf) - 2, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n > (int)sizeof(buf) - 2) n = sizeof(buf) - 2;
    buf[n++] = '\n';
    h = GetStdHandle(STD_ERROR_HANDLE);
    if (h == INVALID_HANDLE_VALUE || h == NULL) return;
    WriteFile(h, buf, n, &written, NULL);
}
#define LOGF(...) plog(__VA_ARGS__)
#else
#define LOGF(...) ((void)0)
#endif

static int guid_eq(const GUID *a, const GUID *b) {
    return a && b && memcmp(a, b, sizeof(GUID)) == 0;
}

static HANDLE g_gp = INVALID_HANDLE_VALUE;
static HANDLE gp_handle(void) {
    if (g_gp == INVALID_HANDLE_VALUE || g_gp == NULL)
        g_gp = CreateFileW(L"C:\\app\\WWTGamepad", GENERIC_READ | GENERIC_WRITE,
                FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    return g_gp == INVALID_HANDLE_VALUE ? NULL : g_gp;
}

typedef struct {
    DWORD connected;
    DWORD buttons;
    BYTE lt, rt;
    SHORT lx, ly, rx, ry;
} PadState;

/** Reads slot 0..3, or -1 for the first connected slot. `connected` is the full mask. */
static void read_pad_slot(PadState *p, int slot) {
    unsigned char blob[72];
    DWORD got = 0;
    HANDLE h;
    memset(p, 0, sizeof(*p));
    h = gp_handle();
    if (!h) return;
    if (!ReadFile(h, blob, sizeof(blob), &got, NULL) || got < 8 + 16) {
        static int errs;
        if (errs++ < 2) LOGF("  read_pad failed got %u", (unsigned)got);
        CloseHandle(h);
        g_gp = INVALID_HANDLE_VALUE;
        return;
    }
    {
        DWORD mask = *(DWORD *)(blob + 4);
        p->connected = mask;
        if (slot < 0) {
            slot = 0;
            while (slot < 4 && !(mask & (1u << slot))) slot++;
        }
        if (slot >= 0 && slot < 4 && (mask & (1u << slot))) {
            const unsigned char *s = blob + 8 + slot * 16;
            p->buttons = *(WORD *)(s + 4);
            p->lt = s[6];
            p->rt = s[7];
            p->lx = *(SHORT *)(s + 8);
            p->ly = *(SHORT *)(s + 10);
            p->rx = *(SHORT *)(s + 12);
            p->ry = *(SHORT *)(s + 14);
        }
    }
}

/** Whether the browser has a real gamepad connected in a given slot (or any slot for -1). */
static int pad_connected(int slot) {
    PadState p;
    read_pad_slot(&p, slot);
    return slot < 0 ? (p.connected & 0xF) != 0 : (p.connected & (1u << slot)) != 0;
}

/* Each browser pad slot gets its own DirectInput device identity, so a game
 * can keep up to four players (and their per-hardware bindings) apart. */
static GUID slot_instance_guid(int slot) {
    GUID g = g_instance;
    g.Data1 = 0x11111111u + (unsigned)slot;
    return g;
}
static GUID slot_product_guid(int slot) {
    GUID g = g_product;
    g.Data1 = 0x045E028Eu + (unsigned)slot;
    return g;
}

/* Hotplug: watch the shared-memory connection mask from a guest thread and
 * broadcast WM_DEVICECHANGE (DBT_DEVNODES_CHANGED), which makes DirectInput
 * games re-enumerate devices. The thread also reads the WWTGamepad device,
 * which tells the page a real pad appeared (disable its keyboard fallback). */
static volatile LONG g_hotplug_started;

static BOOL CALLBACK notify_window(HWND hwnd, LPARAM lp) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == GetCurrentProcessId()) PostMessageW(hwnd, WM_DEVICECHANGE, DBT_DEVNODES_CHANGED, 0);
    (void)lp;
    return TRUE;
}

static DWORD WINAPI hotplug_thread(LPVOID param) {
    HANDLE h = INVALID_HANDLE_VALUE;
    DWORD hadMask = 0;
    int first = 1;
    (void)param;
    for (;;) {
        unsigned char blob[72];
        DWORD got = 0;
        Sleep(150);
        if (h == INVALID_HANDLE_VALUE || h == NULL) {
            h = CreateFileW(L"C:\\app\\WWTGamepad", GENERIC_READ | GENERIC_WRITE,
                    FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
            if (h == INVALID_HANDLE_VALUE || h == NULL) {
                h = INVALID_HANDLE_VALUE;
                continue;
            }
        }
        if (!ReadFile(h, blob, sizeof(blob), &got, NULL) || got < 8) {
            CloseHandle(h);
            h = INVALID_HANDLE_VALUE;
            continue;
        }
        {
            DWORD mask = *(DWORD *)(blob + 4) & 0xFu;
            if (first) {
                hadMask = mask;
                first = 0;
            } else if (mask != hadMask) {
                EnumWindows(notify_window, 0);
                hadMask = mask;
            }
        }
    }
    return 0;
}

static void start_hotplug_thread(void) {
    if (InterlockedExchange(&g_hotplug_started, 1)) return;
    HANDLE t = CreateThread(NULL, 0, hotplug_thread, NULL, 0, NULL);
    if (t && t != INVALID_HANDLE_VALUE) CloseHandle(t);
    else g_hotplug_started = 0;
}

/* ---- DirectInput device objects ------------------------------------------- */

enum {
    AXIS_X, AXIS_Y, AXIS_Z, AXIS_RX, AXIS_RY, AXIS_RZ, AXIS_SLIDER0, AXIS_SLIDER1, AXIS_COUNT
};
enum { FMT_AXIS, FMT_BUTTON, FMT_POV };
typedef struct {
    int kind;
    int num;
    DWORD ofs;
} FmtObj;

#define MAX_FMT_OBJS 96
typedef struct WttDevice WttDevice;
typedef struct {
    HRESULT (WINAPI *QueryInterface)(WttDevice *, REFIID, void **);
    ULONG (WINAPI *AddRef)(WttDevice *);
    ULONG (WINAPI *Release)(WttDevice *);
    HRESULT (WINAPI *GetCapabilities)(WttDevice *, LPDIDEVCAPS);
    HRESULT (WINAPI *EnumObjects)(WttDevice *, LPDIENUMDEVICEOBJECTSCALLBACKW, LPVOID, DWORD);
    HRESULT (WINAPI *GetProperty)(WttDevice *, REFGUID, LPDIPROPHEADER);
    HRESULT (WINAPI *SetProperty)(WttDevice *, REFGUID, LPCDIPROPHEADER);
    HRESULT (WINAPI *Acquire)(WttDevice *);
    HRESULT (WINAPI *Unacquire)(WttDevice *);
    HRESULT (WINAPI *GetDeviceState)(WttDevice *, DWORD, LPVOID);
    HRESULT (WINAPI *GetDeviceData)(WttDevice *, DWORD, LPDIDEVICEOBJECTDATA, LPDWORD, DWORD);
    HRESULT (WINAPI *SetDataFormat)(WttDevice *, LPCDIDATAFORMAT);
    HRESULT (WINAPI *SetEventNotification)(WttDevice *, HANDLE);
    HRESULT (WINAPI *SetCooperativeLevel)(WttDevice *, HWND, DWORD);
    HRESULT (WINAPI *GetObjectInfo)(WttDevice *, LPDIDEVICEOBJECTINSTANCEW, DWORD, DWORD);
    HRESULT (WINAPI *GetDeviceInfo)(WttDevice *, LPDIDEVICEINSTANCEW);
    HRESULT (WINAPI *RunControlPanel)(WttDevice *, HWND, DWORD);
    HRESULT (WINAPI *Initialize)(WttDevice *, HINSTANCE, DWORD, REFGUID);
    HRESULT (WINAPI *CreateEffect)(WttDevice *, REFGUID, LPCDIEFFECT, LPDIRECTINPUTEFFECT *, LPUNKNOWN);
    HRESULT (WINAPI *EnumEffects)(WttDevice *, LPDIENUMEFFECTSCALLBACKW, LPVOID, DWORD);
    HRESULT (WINAPI *GetEffectInfo)(WttDevice *, LPDIEFFECTINFOW, REFGUID);
    HRESULT (WINAPI *GetForceFeedbackState)(WttDevice *, LPDWORD);
    HRESULT (WINAPI *SendForceFeedbackCommand)(WttDevice *, DWORD);
    HRESULT (WINAPI *EnumCreatedEffectObjects)(WttDevice *, LPDIENUMCREATEDEFFECTOBJECTSCALLBACK, LPVOID, DWORD);
    HRESULT (WINAPI *Escape)(WttDevice *, LPDIEFFESCAPE);
    HRESULT (WINAPI *Poll)(WttDevice *);
    HRESULT (WINAPI *SendDeviceData)(WttDevice *, DWORD, LPCDIDEVICEOBJECTDATA, LPDWORD, DWORD);
    HRESULT (WINAPI *EnumEffectsInFile)(WttDevice *, LPCWSTR, LPDIENUMEFFECTSINFILECALLBACK, LPVOID, DWORD);
    HRESULT (WINAPI *WriteEffectToFile)(WttDevice *, LPCWSTR, DWORD, LPDIFILEEFFECT, DWORD);
    HRESULT (WINAPI *BuildActionMap)(WttDevice *, LPDIACTIONFORMATW, LPCWSTR, DWORD);
    HRESULT (WINAPI *SetActionMap)(WttDevice *, LPDIACTIONFORMATW, LPCWSTR, DWORD);
    HRESULT (WINAPI *GetImageInfo)(WttDevice *, LPDIDEVICEIMAGEINFOHEADERW);
} WttDeviceVtbl;

struct WttDevice {
    const WttDeviceVtbl *lpVtbl;
    LONG ref;
    int slot;
    int acquired;
    int fmtCount;
    FmtObj fmt[MAX_FMT_OBJS];
    DWORD dataSize;
    LONG rangeMin[AXIS_COUNT];
    LONG rangeMax[AXIS_COUNT];
    DWORD axisObjects; /* bitmask of axes exposed */
};

static const WttDeviceVtbl device_vtbl;

static void device_init(WttDevice *d, int slot) {
    int i;
    d->lpVtbl = &device_vtbl;
    d->slot = slot;
    d->ref = 1;
    d->acquired = 0;
    d->fmtCount = 0;
    d->dataSize = sizeof(DIJOYSTATE);
    for (i = 0; i < AXIS_COUNT; i++) {
        if (i == AXIS_SLIDER0 || i == AXIS_SLIDER1 || i == AXIS_Z) {
            d->rangeMin[i] = 0;
            d->rangeMax[i] = 1000;
        } else {
            d->rangeMin[i] = -1000;
            d->rangeMax[i] = 1000;
        }
    }
    d->axisObjects = 0xff;
}

static LONG pad_button_map(int idx, const PadState *p) {
    // Rayman Legends' DirectInput layout (as observed in-game):
    // 0 Square (hit) <- X, 1 Circle (back) <- B, 2 Cross (accept/jump) <- A,
    // 3 Triangle <- Y, 4/5 L1/R1, 6/7 L2/R2 (RT = sprint), 8 Select <- Back,
    // 9 Start (pause/menu) <- Start.
    DWORD b = p->buttons;
    switch (idx) {
    case 0: return (b & 0x4000) ? 0x80 : 0; // Square <- X
    case 1: return (b & 0x2000) ? 0x80 : 0; // Circle/back <- B
    case 2: return (b & 0x1000) ? 0x80 : 0; // Cross/accept <- A
    case 3: return (b & 0x8000) ? 0x80 : 0; // Triangle <- Y
    case 4: return (b & 0x0100) ? 0x80 : 0; // L1 <- LB
    case 5: return (b & 0x0200) ? 0x80 : 0; // R1 <- RB
    case 6: return p->lt > 64 ? 0x80 : 0;   // L2 <- LT
    case 7: return p->rt > 64 ? 0x80 : 0;   // R2 <- RT (sprint/run)
    case 8: return (b & 0x0020) ? 0x80 : 0; // Select <- Back
    case 9: return (b & 0x0010) ? 0x80 : 0; // Start <- Start (pause/menu)
    case 10: return (b & 0x0040) ? 0x80 : 0; // L3 <- left thumb
    case 11: return (b & 0x0080) ? 0x80 : 0; // R3 <- right thumb
    default: return 0;
    }
}

static DWORD pad_pov(DWORD xbuttons) {
    int up = (xbuttons & 0x0001) != 0, down = (xbuttons & 0x0002) != 0;
    int left = (xbuttons & 0x0004) != 0, right = (xbuttons & 0x0008) != 0;
    if (!up && !down && !left && !right) return 0xFFFFFFFF;
    if (up && right) return 4500;
    if (right && down) return 13500;
    if (down && left) return 22500;
    if (left && up) return 31500;
    if (up) return 0;
    if (right) return 9000;
    if (down) return 18000;
    if (left) return 27000;
    return 0xFFFFFFFF;
}

static LONG pad_axis(int axis, LONG rmin, LONG rmax, const PadState *p) {
    LONG v;
    switch (axis) {
    case AXIS_X:
        v = p->lx;
        if (p->buttons & 0x0004) v = -32767; /* D-pad left */
        if (p->buttons & 0x0008) v = 32767;  /* D-pad right */
        break;
    case AXIS_Y:
        /* DirectInput vertical axes: up is negative (the page's XInput blob
         * has up positive); same for the D-pad folded into the axes. */
        v = -p->ly;
        if (p->buttons & 0x0001) v = -32767; /* D-pad up */
        if (p->buttons & 0x0002) v = 32767;  /* D-pad down */
        break;
    case AXIS_Z: v = ((LONG)p->rt - (LONG)p->lt) * 128; break;
    case AXIS_RX: v = p->rx; break;
    case AXIS_RY: v = p->ry; break; /* vertical up is negative here too */
    case AXIS_RZ: return 0;
    case AXIS_SLIDER0: return rmin + ((LONG)p->lt * (rmax - rmin)) / 255;
    case AXIS_SLIDER1: return rmin + ((LONG)p->rt * (rmax - rmin)) / 255;
    default: return 0;
    }
    if (v < -32767) v = -32767;
    if (v > 32767) v = 32767;
    {
        long long num = ((long long)v + 32767) * (rmax - rmin);
        return rmin + (LONG)(num / 65534);
    }
}

static void get_ident(DIDEVICEINSTANCEW *di, int slot) {
    DWORD size = di->dwSize;
    memset(di, 0, size < sizeof(*di) ? size : sizeof(*di));
    di->dwSize = size;
    di->guidInstance = slot_instance_guid(slot);
    di->guidProduct = slot_product_guid(slot);
    di->dwDevType = DI8DEVTYPE_GAMEPAD | (DI8DEVTYPEGAMEPAD_STANDARD << 8);
    lstrcpynW(di->tszInstanceName, L"Xbox 360 Controller", MAX_PATH);
    lstrcpynW(di->tszProductName, L"Xbox 360 Controller", MAX_PATH);
}

static HRESULT WINAPI dev_QueryInterface(WttDevice *d, REFIID riid, void **out) {
    LOGF("dev_QI %08x", (unsigned)riid->Data1);
    if (!out) return DIERR_INVALIDPARAM;
    if (guid_eq(riid, &g_iid_iunknown) || guid_eq(riid, &g_iid_dev8w) || guid_eq(riid, &g_iid_dev8a)) {
        *out = d;
        d->ref++;
        return DI_OK;
    }
    *out = NULL;
    return DIERR_NOINTERFACE;
}
static ULONG WINAPI dev_AddRef(WttDevice *d) { return ++d->ref; }
static ULONG WINAPI dev_Release(WttDevice *d) { LOGF("dev_Release"); return d->ref > 1 ? --d->ref : 1; }

static HRESULT WINAPI dev_GetCapabilities(WttDevice *d, LPDIDEVCAPS caps) {
    DWORD size = caps ? caps->dwSize : 0;
    LOGF("dev_GetCapabilities size %u", (unsigned)size);
    if (!caps) return DIERR_INVALIDPARAM;
    memset(caps, 0, size < sizeof(*caps) ? size : sizeof(*caps));
    caps->dwSize = size;
    caps->dwFlags = DIDC_ATTACHED | DIDC_POLLEDDEVICE;
    caps->dwDevType = DI8DEVTYPE_GAMEPAD | (DI8DEVTYPEGAMEPAD_STANDARD << 8);
    caps->dwAxes = 8;
    caps->dwButtons = 16;
    caps->dwPOVs = 1;
    (void)d;
    return DI_OK;
}

static HRESULT WINAPI dev_EnumObjects(WttDevice *d, LPDIENUMDEVICEOBJECTSCALLBACKW cb, LPVOID ref, DWORD flags) {
    DIDEVICEOBJECTINSTANCEW obj;
    static const struct { const GUID *g; DWORD ofs; int axis; const WCHAR *name; } ax[] = {
        {&g_xaxis, DIJOFS_X, AXIS_X, L"X Axis"},
        {&g_yaxis, DIJOFS_Y, AXIS_Y, L"Y Axis"},
        {&g_zaxis, DIJOFS_Z, AXIS_Z, L"Z Axis"},
        {&g_rxaxis, DIJOFS_RX, AXIS_RX, L"X Rotation"},
        {&g_ryaxis, DIJOFS_RY, AXIS_RY, L"Y Rotation"},
        {&g_rzaxis, DIJOFS_RZ, AXIS_RZ, L"Z Rotation"},
        {&g_slider, DIJOFS_SLIDER(0), AXIS_SLIDER0, L"Slider 0"},
        {&g_slider, DIJOFS_SLIDER(1), AXIS_SLIDER1, L"Slider 1"},
    };
    int i;
    (void)d;
    LOGF("dev_EnumObjects flags %x", (unsigned)flags);
    if (!cb) return DI_OK;
    for (i = 0; i < 8; i++) {
        if (!(flags & (DIDFT_AXIS | DIDFT_ABSAXIS | DIDFT_RELAXIS)) && flags) continue;
        memset(&obj, 0, sizeof(obj));
        obj.dwSize = sizeof(obj);
        obj.guidType = *ax[i].g;
        obj.dwOfs = ax[i].ofs;
        obj.dwType = DIDFT_AXIS | DIDFT_ABSAXIS | DIDFT_MAKEINSTANCE(i);
        obj.dwFlags = DIDOI_ASPECTPOSITION;
        lstrcpynW(obj.tszName, ax[i].name, MAX_PATH);
        if (cb(&obj, ref) == DIENUM_STOP) return DI_OK;
    }
    memset(&obj, 0, sizeof(obj));
    obj.dwSize = sizeof(obj);
    obj.guidType = g_pov;
    obj.dwOfs = DIJOFS_POV(0);
    obj.dwType = DIDFT_POV | DIDFT_MAKEINSTANCE(0);
    lstrcpynW(obj.tszName, L"POV 1", MAX_PATH);
    if (cb(&obj, ref) == DIENUM_STOP) return DI_OK;
    for (i = 0; i < 16; i++) {
        if (flags && !(flags & (DIDFT_BUTTON | DIDFT_PSHBUTTON | DIDFT_TGLBUTTON))) continue;
        memset(&obj, 0, sizeof(obj));
        obj.dwSize = sizeof(obj);
        obj.guidType = g_button;
        obj.dwOfs = DIJOFS_BUTTON(i);
        obj.dwType = DIDFT_BUTTON | DIDFT_MAKEINSTANCE(i);
        lstrcpynW(obj.tszName, L"Button", MAX_PATH);
        if (cb(&obj, ref) == DIENUM_STOP) return DI_OK;
    }
    return DI_OK;
}

static int axis_from_ofs(WttDevice *d, DWORD ofs) {
    int i;
    for (i = 0; i < d->fmtCount; i++)
        if (d->fmt[i].kind == FMT_AXIS && d->fmt[i].ofs == ofs) return d->fmt[i].num;
    if (ofs == DIJOFS_X) return AXIS_X;
    if (ofs == DIJOFS_Y) return AXIS_Y;
    if (ofs == DIJOFS_Z) return AXIS_Z;
    if (ofs == DIJOFS_RX) return AXIS_RX;
    if (ofs == DIJOFS_RY) return AXIS_RY;
    if (ofs == DIJOFS_RZ) return AXIS_RZ;
    if (ofs == DIJOFS_SLIDER(0)) return AXIS_SLIDER0;
    if (ofs == DIJOFS_SLIDER(1)) return AXIS_SLIDER1;
    return -1;
}

static HRESULT WINAPI dev_GetProperty(WttDevice *d, REFGUID prop, LPDIPROPHEADER ph) {
    LOGF("dev_GetProperty %p obj %x how %x", (const void *)prop, (unsigned)(ph ? ph->dwObj : 0), (unsigned)(ph ? ph->dwHow : 0));
    if (!ph) return DIERR_INVALIDPARAM;
    if (prop == DIPROP_RANGE) {
        LPDIPROPRANGE pr = (LPDIPROPRANGE)ph;
        int axis = -1;
        if (ph->dwHow == DIPH_BYOFFSET) axis = axis_from_ofs(d, ph->dwObj);
        else if (ph->dwHow == DIPH_BYID) axis = (int)DIDFT_GETINSTANCE(ph->dwObj);
        if (axis < 0 || axis >= AXIS_COUNT) axis = AXIS_X;
        pr->lMin = d->rangeMin[axis];
        pr->lMax = d->rangeMax[axis];
        return DI_OK;
    }
    if (prop == DIPROP_DEADZONE) { ((LPDIPROPDWORD)ph)->dwData = 0; return DI_OK; }
    if (prop == DIPROP_SATURATION) { ((LPDIPROPDWORD)ph)->dwData = 10000; return DI_OK; }
    if (prop == DIPROP_GRANULARITY) { ((LPDIPROPDWORD)ph)->dwData = 1; return DI_OK; }
    if (prop == DIPROP_BUFFERSIZE) { ((LPDIPROPDWORD)ph)->dwData = 0; return DI_OK; }
    if (prop == DIPROP_AXISMODE) { ((LPDIPROPDWORD)ph)->dwData = DIPROPAXISMODE_ABS; return DI_OK; }
    if (prop == DIPROP_VIDPID) { ((LPDIPROPDWORD)ph)->dwData = 0x028e045e; return DI_OK; }
    if (prop == DIPROP_JOYSTICKID) { ((LPDIPROPDWORD)ph)->dwData = 0; return DI_OK; }
    if (prop == DIPROP_PRODUCTNAME || prop == DIPROP_INSTANCENAME) {
        LPDIPROPSTRING ps = (LPDIPROPSTRING)ph;
        lstrcpynW(ps->wsz, L"Xbox 360 Controller", MAX_PATH);
        return DI_OK;
    }
    return DI_PROPNOEFFECT;
}

static HRESULT WINAPI dev_SetProperty(WttDevice *d, REFGUID prop, LPCDIPROPHEADER ph) {
    LOGF("dev_SetProperty %p obj %x how %x", (const void *)prop, (unsigned)(ph ? ph->dwObj : 0), (unsigned)(ph ? ph->dwHow : 0));
    if (prop == DIPROP_RANGE && ph) {
        const DIPROPRANGE *pr = (const DIPROPRANGE *)ph;
        int axis = -1;
        if (ph->dwHow == DIPH_BYOFFSET) axis = axis_from_ofs(d, ph->dwObj);
        else if (ph->dwHow == DIPH_BYID) axis = (int)DIDFT_GETINSTANCE(ph->dwObj);
        LOGF("  range %ld..%ld axis %d", pr->lMin, pr->lMax, axis);
        if (axis >= 0 && axis < AXIS_COUNT) {
            d->rangeMin[axis] = pr->lMin;
            d->rangeMax[axis] = pr->lMax;
        }
    }
    return DI_OK;
}

static HRESULT WINAPI dev_Acquire(WttDevice *d) {
        if (!pad_connected(d->slot)) { d->acquired = 0; return DIERR_INPUTLOST; }
        d->acquired = 1; LOGF("dev_Acquire"); return DI_OK;
}
static HRESULT WINAPI dev_Unacquire(WttDevice *d) { d->acquired = 0; LOGF("dev_Unacquire"); return DI_OK; }

static HRESULT WINAPI dev_GetDeviceState(WttDevice *d, DWORD cb, LPVOID data) {
    static int calls;
    static DWORD lastButtons;
    static SHORT lastLx, lastLy;
    PadState pad;
    int i;
    BYTE *out = (BYTE *)data;
    if (!data) return DIERR_INVALIDPARAM;
    if (calls++ < 2) LOGF("dev_GetDeviceState cb %u fmt %d acquired %d", (unsigned)cb, d->fmtCount, d->acquired);
    if (cb > 1024) cb = 1024;
    memset(out, 0, cb);
    read_pad_slot(&pad, d->slot);
    if (!(pad.connected & (1u << d->slot))) { d->acquired = 0; return DIERR_INPUTLOST; }
    if (pad.buttons != lastButtons || pad.lx != lastLx || pad.ly != lastLy) {
        lastButtons = pad.buttons; lastLx = pad.lx; lastLy = pad.ly;
        LOGF("  pad slot %d mask %x buttons %x lx %d ly %d rx %d ry %d lt %u rt %u", d->slot, (unsigned)pad.connected, (unsigned)pad.buttons, pad.lx, pad.ly, pad.rx, pad.ry, pad.lt, pad.rt);
    }
    for (i = 0; i < d->fmtCount; i++) {
        FmtObj *o = &d->fmt[i];
        if (o->kind == FMT_AXIS) {
            if (o->ofs + 4 <= cb) {
                LONG v = pad_axis(o->num, d->rangeMin[o->num], d->rangeMax[o->num], &pad);
                *(LONG *)(out + o->ofs) = v;
            }
        } else if (o->kind == FMT_POV) {
            if (o->ofs + 4 <= cb) *(DWORD *)(out + o->ofs) = pad_pov(pad.buttons);
        } else if (o->kind == FMT_BUTTON) {
            if (o->ofs < cb) out[o->ofs] = (BYTE)pad_button_map(o->num, &pad);
        }
    }
    return DI_OK;
}

static HRESULT WINAPI dev_GetDeviceData(WttDevice *d, DWORD cb, LPDIDEVICEOBJECTDATA od, LPDWORD n, DWORD flags) {
    (void)d; (void)cb; (void)od; (void)flags;
    LOGF("dev_GetDeviceData");
    if (!pad_connected(d->slot)) { d->acquired = 0; return DIERR_INPUTLOST; }
    if (n) *n = 0;
    return DI_OK;
}

static HRESULT WINAPI dev_SetDataFormat(WttDevice *d, LPCDIDATAFORMAT df) {
    DWORD i;
    int buttons = 0, povs = 0, sliders = 0;
    if (!df) return DIERR_INVALIDPARAM;
    LOGF("dev_SetDataFormat objs %u dataSize %u flags %x", (unsigned)df->dwNumObjs, (unsigned)df->dwDataSize, (unsigned)df->dwFlags);
    d->fmtCount = 0;
    d->dataSize = df->dwDataSize;
    for (i = 0; i < df->dwNumObjs && d->fmtCount < MAX_FMT_OBJS; i++) {
        const DIOBJECTDATAFORMAT *of = (const DIOBJECTDATAFORMAT *)((const BYTE *)df->rgodf + i * (df->dwObjSize ? df->dwObjSize : sizeof(DIOBJECTDATAFORMAT)));
        FmtObj *o = &d->fmt[d->fmtCount];
        const GUID *g = of->pguid;
        o->ofs = of->dwOfs;
        if (i < 24) LOGF("  raw[%u] ofs %x type %x guid %08x", (unsigned)i, (unsigned)of->dwOfs, (unsigned)of->dwType, (unsigned)(g ? g->Data1 : 0));
        if (g && guid_eq(g, &g_xaxis)) o->kind = FMT_AXIS, o->num = AXIS_X;
        else if (g && guid_eq(g, &g_yaxis)) o->kind = FMT_AXIS, o->num = AXIS_Y;
        else if (g && guid_eq(g, &g_zaxis)) o->kind = FMT_AXIS, o->num = AXIS_Z;
        else if (g && guid_eq(g, &g_rxaxis)) o->kind = FMT_AXIS, o->num = AXIS_RX;
        else if (g && guid_eq(g, &g_ryaxis)) o->kind = FMT_AXIS, o->num = AXIS_RY;
        else if (g && guid_eq(g, &g_rzaxis)) o->kind = FMT_AXIS, o->num = AXIS_RZ;
        else if (g && guid_eq(g, &g_slider)) o->kind = FMT_AXIS, o->num = AXIS_SLIDER0 + (sliders++ & 1);
        else if (g && guid_eq(g, &g_pov)) o->kind = FMT_POV, o->num = povs++;
        else if ((of->dwType & DIDFT_BUTTON) == DIDFT_BUTTON && (of->dwType & DIDFT_BUTTON) != 0) o->kind = FMT_BUTTON, o->num = buttons++;
        else continue;
        if (i < 8) LOGF("  fmt[%u] ofs %x type %x kind %d num %d", (unsigned)i, (unsigned)of->dwOfs, (unsigned)of->dwType, o->kind, o->num);
        d->fmtCount++;
    }
    return DI_OK;
}

static HRESULT WINAPI dev_SetEventNotification(WttDevice *d, HANDLE ev) { (void)d; (void)ev; return DI_OK; }
static HRESULT WINAPI dev_SetCooperativeLevel(WttDevice *d, HWND hwnd, DWORD flags) {
    LOGF("dev_SetCooperativeLevel hwnd %p flags %x", (void *)hwnd, (unsigned)flags);
    (void)d; return DI_OK;
}

static HRESULT WINAPI dev_GetObjectInfo(WttDevice *d, LPDIDEVICEOBJECTINSTANCEW oi, DWORD obj, DWORD how) {
    LOGF("dev_GetObjectInfo obj %x how %x", (unsigned)obj, (unsigned)how);
    if (!oi) return DIERR_INVALIDPARAM;
    memset(oi, 0, oi->dwSize < sizeof(*oi) ? oi->dwSize : sizeof(*oi));
    oi->dwSize = sizeof(*oi);
    oi->dwOfs = obj;
    oi->guidType = g_xaxis;
    oi->dwType = DIDFT_AXIS | DIDFT_ABSAXIS;
    (void)d; (void)how;
    return DI_OK;
}

static HRESULT WINAPI dev_GetDeviceInfo(WttDevice *d, LPDIDEVICEINSTANCEW di) {
    LOGF("dev_GetDeviceInfo");
    if (!di) return DIERR_INVALIDPARAM;
    get_ident(di, d->slot);
    return DI_OK;
}

static HRESULT WINAPI dev_RunControlPanel(WttDevice *d, HWND h, DWORD f) { (void)d; (void)h; (void)f; return DI_OK; }
static HRESULT WINAPI dev_Initialize(WttDevice *d, HINSTANCE h, DWORD v, REFGUID g) { (void)d; (void)h; (void)v; (void)g; return DI_OK; }
static HRESULT WINAPI dev_CreateEffect(WttDevice *d, REFGUID g, LPCDIEFFECT e, LPDIRECTINPUTEFFECT *o, LPUNKNOWN u) {
    (void)d; (void)g; (void)e; (void)u;
    if (o) *o = NULL;
    return DIERR_UNSUPPORTED;
}
static HRESULT WINAPI dev_EnumEffects(WttDevice *d, LPDIENUMEFFECTSCALLBACKW cb, LPVOID r, DWORD f) { (void)d; (void)cb; (void)r; (void)f; return DI_OK; }
static HRESULT WINAPI dev_GetEffectInfo(WttDevice *d, LPDIEFFECTINFOW e, REFGUID g) { (void)d; (void)e; (void)g; return DIERR_UNSUPPORTED; }
static HRESULT WINAPI dev_GetForceFeedbackState(WttDevice *d, LPDWORD s) { (void)d; if (s) *s = 0; return DI_OK; }
static HRESULT WINAPI dev_SendForceFeedbackCommand(WttDevice *d, DWORD f) { (void)d; (void)f; return DI_OK; }
static HRESULT WINAPI dev_EnumCreatedEffectObjects(WttDevice *d, LPDIENUMCREATEDEFFECTOBJECTSCALLBACK cb, LPVOID r, DWORD f) { (void)d; (void)cb; (void)r; (void)f; return DI_OK; }
static HRESULT WINAPI dev_Escape(WttDevice *d, LPDIEFFESCAPE e) { (void)d; (void)e; return DIERR_UNSUPPORTED; }
static HRESULT WINAPI dev_Poll(WttDevice *d) {
    static int n;
    if (!pad_connected(d->slot)) { d->acquired = 0; return DIERR_INPUTLOST; }
    if (n++ % 120 == 0) LOGF("dev_Poll");
    return DI_OK;
}
static HRESULT WINAPI dev_SendDeviceData(WttDevice *d, DWORD cb, LPCDIDEVICEOBJECTDATA od, LPDWORD n, DWORD f) { (void)d; (void)cb; (void)od; (void)f; if (n) *n = 0; return DI_OK; }
static HRESULT WINAPI dev_EnumEffectsInFile(WttDevice *d, LPCWSTR f, LPDIENUMEFFECTSINFILECALLBACK cb, LPVOID r, DWORD fl) { (void)d; (void)f; (void)cb; (void)r; (void)fl; return DI_OK; }
static HRESULT WINAPI dev_WriteEffectToFile(WttDevice *d, LPCWSTR f, DWORD n, LPDIFILEEFFECT e, DWORD fl) { (void)d; (void)f; (void)n; (void)e; (void)fl; return DIERR_UNSUPPORTED; }
static HRESULT WINAPI dev_BuildActionMap(WttDevice *d, LPDIACTIONFORMATW a, LPCWSTR u, DWORD f) { (void)d; (void)a; (void)u; (void)f; return DI_OK; }
static HRESULT WINAPI dev_SetActionMap(WttDevice *d, LPDIACTIONFORMATW a, LPCWSTR u, DWORD f) { (void)d; (void)a; (void)u; (void)f; return DI_OK; }
static HRESULT WINAPI dev_GetImageInfo(WttDevice *d, LPDIDEVICEIMAGEINFOHEADERW h) { (void)d; (void)h; return DI_OK; }

static const WttDeviceVtbl device_vtbl = {
    dev_QueryInterface, dev_AddRef, dev_Release, dev_GetCapabilities, dev_EnumObjects,
    dev_GetProperty, dev_SetProperty, dev_Acquire, dev_Unacquire, dev_GetDeviceState,
    dev_GetDeviceData, dev_SetDataFormat, dev_SetEventNotification, dev_SetCooperativeLevel,
    dev_GetObjectInfo, dev_GetDeviceInfo, dev_RunControlPanel, dev_Initialize,
    dev_CreateEffect, dev_EnumEffects, dev_GetEffectInfo, dev_GetForceFeedbackState,
    dev_SendForceFeedbackCommand, dev_EnumCreatedEffectObjects, dev_Escape, dev_Poll,
    dev_SendDeviceData, dev_EnumEffectsInFile, dev_WriteEffectToFile, dev_BuildActionMap,
    dev_SetActionMap, dev_GetImageInfo,
};

static WttDevice g_devices[4];

/* ---- IDirectInput8W -------------------------------------------------------- */

typedef struct WttDI WttDI;
typedef struct {
    HRESULT (WINAPI *QueryInterface)(WttDI *, REFIID, void **);
    ULONG (WINAPI *AddRef)(WttDI *);
    ULONG (WINAPI *Release)(WttDI *);
    HRESULT (WINAPI *CreateDevice)(WttDI *, REFGUID, LPDIRECTINPUTDEVICE8W *, LPUNKNOWN);
    HRESULT (WINAPI *EnumDevices)(WttDI *, DWORD, LPDIENUMDEVICESCALLBACKW, LPVOID, DWORD);
    HRESULT (WINAPI *GetDeviceStatus)(WttDI *, REFGUID);
    HRESULT (WINAPI *RunControlPanel)(WttDI *, HWND, DWORD);
    HRESULT (WINAPI *Initialize)(WttDI *, HINSTANCE, DWORD);
    HRESULT (WINAPI *FindDevice)(WttDI *, REFGUID, LPCWSTR, LPGUID);
    HRESULT (WINAPI *EnumDevicesBySemantics)(WttDI *, LPCWSTR, LPDIACTIONFORMATW, LPDIENUMDEVICESBYSEMANTICSCBW, LPVOID, DWORD);
    HRESULT (WINAPI *ConfigureDevices)(WttDI *, LPDICONFIGUREDEVICESCALLBACK, LPDICONFIGUREDEVICESPARAMSW, DWORD, LPVOID);
} WttDIVtbl;

struct WttDI { const WttDIVtbl *lpVtbl; LONG ref; };
static const WttDIVtbl di_vtbl;
static WttDI g_di;

static HRESULT WINAPI di_QueryInterface(WttDI *di, REFIID riid, void **out) {
    LOGF("di_QI %08x", (unsigned)riid->Data1);
    if (!out) return DIERR_INVALIDPARAM;
    if (guid_eq(riid, &g_iid_iunknown) || guid_eq(riid, &g_iid_di8w) || guid_eq(riid, &g_iid_di8a)) {
        *out = di;
        di->ref++;
        return DI_OK;
    }
    *out = NULL;
    return DIERR_NOINTERFACE;
}
static ULONG WINAPI di_AddRef(WttDI *di) { return ++di->ref; }
static ULONG WINAPI di_Release(WttDI *di) { return di->ref > 1 ? --di->ref : 1; }

static HRESULT WINAPI di_CreateDevice(WttDI *di, REFGUID guid, LPDIRECTINPUTDEVICE8W *out, LPUNKNOWN outer) {
    int slot;
    LOGF("di_CreateDevice %08x outer %p", (unsigned)(guid ? guid->Data1 : 0), (void *)outer);
    (void)di;
    if (outer) return DIERR_NOAGGREGATION;
    if (!out) return DIERR_INVALIDPARAM;
    slot = -1;
    if (guid) {
        for (int i = 0; i < 4; ++i) {
            GUID g = slot_instance_guid(i);
            if (guid_eq(guid, &g)) {
                slot = i;
                break;
            }
        }
    }
    if (slot < 0) return DIERR_DEVICENOTREG;
    if (!pad_connected(slot)) return DIERR_DEVICENOTREG;
    device_init(&g_devices[slot], slot);
    *out = (LPDIRECTINPUTDEVICE8W)&g_devices[slot];
    return DI_OK;
}

static HRESULT WINAPI di_EnumDevices(WttDI *di, DWORD type, LPDIENUMDEVICESCALLBACKW cb, LPVOID ref, DWORD flags) {
    DIDEVICEINSTANCEW inst;
    DWORD cls = type & 0xff;
    int want = (type == 0) || cls == DI8DEVCLASS_ALL || cls == DI8DEVCLASS_GAMECTRL ||
            cls == DI8DEVTYPE_JOYSTICK || cls == DI8DEVTYPE_GAMEPAD || cls == DI8DEVTYPE_DEVICE;
    LOGF("di_EnumDevices type %x flags %x want %d", (unsigned)type, (unsigned)flags, want);
    if (!want || !cb) return DI_OK;
    for (int slot = 0; slot < 4; ++slot) {
        if (!pad_connected(slot)) continue;
        memset(&inst, 0, sizeof(inst));
        inst.dwSize = sizeof(inst);
        get_ident(&inst, slot);
        if (cb(&inst, ref) == DIENUM_STOP) break;
    }
    (void)di;
    return DI_OK;
}

static HRESULT WINAPI di_GetDeviceStatus(WttDI *di, REFGUID guid) {
    LOGF("di_GetDeviceStatus");
    (void)di;
    {
            int slot = -1;
            for (int s = 0; s < 4; s++) {
                    GUID sg = slot_instance_guid(s);
                    if (guid_eq(guid, &sg)) { slot = s; break; }
            }
            if (slot >= 0) return pad_connected(slot) ? DI_OK : DIERR_DEVICENOTREG;
    }
    return DI_OK;
}
static HRESULT WINAPI di_RunControlPanel(WttDI *di, HWND h, DWORD f) { (void)di; (void)h; (void)f; return DI_OK; }
static HRESULT WINAPI di_Initialize(WttDI *di, HINSTANCE h, DWORD v) { (void)di; (void)h; (void)v; return DI_OK; }
static HRESULT WINAPI di_FindDevice(WttDI *di, REFGUID g, LPCWSTR n, LPGUID out) { (void)di; (void)g; (void)n; if (out) *out = g_instance; return DI_OK; }
static HRESULT WINAPI di_EnumDevicesBySemantics(WttDI *di, LPCWSTR u, LPDIACTIONFORMATW f, LPDIENUMDEVICESBYSEMANTICSCBW cb, LPVOID r, DWORD fl) {
    (void)di; (void)u; (void)f; (void)cb; (void)r; (void)fl; return DI_OK;
}
static HRESULT WINAPI di_ConfigureDevices(WttDI *di, LPDICONFIGUREDEVICESCALLBACK cb, LPDICONFIGUREDEVICESPARAMSW p, DWORD f, LPVOID r) {
    (void)di; (void)cb; (void)p; (void)f; (void)r; return DI_OK;
}

static const WttDIVtbl di_vtbl = {
    di_QueryInterface, di_AddRef, di_Release, di_CreateDevice, di_EnumDevices,
    di_GetDeviceStatus, di_RunControlPanel, di_Initialize, di_FindDevice,
    di_EnumDevicesBySemantics, di_ConfigureDevices,
};

HRESULT WINAPI DirectInput8Create(HINSTANCE hinst, DWORD version, REFIID riid, LPVOID *out, LPUNKNOWN outer) {
    LOGF("DirectInput8Create hinst %p ver %x iid %08x", (void *)hinst, (unsigned)version, (unsigned)riid->Data1);
    if (outer) return DIERR_NOAGGREGATION;
    if (!out) return DIERR_INVALIDPARAM;
    if (!guid_eq(riid, &g_iid_di8w) && !guid_eq(riid, &g_iid_di8a)) return DIERR_NOINTERFACE;
    memset(&g_di, 0, sizeof(g_di));
    g_di.lpVtbl = &di_vtbl;
    g_di.ref = 1;
    *out = &g_di;
    start_hotplug_thread();
    return DI_OK;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved) {
    (void)inst;
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        LOGF("DllMain attach");
    }
    if (reason == DLL_PROCESS_DETACH && g_gp != INVALID_HANDLE_VALUE && g_gp != NULL) {
        CloseHandle(g_gp);
        g_gp = INVALID_HANDLE_VALUE;
    }
    return TRUE;
}
