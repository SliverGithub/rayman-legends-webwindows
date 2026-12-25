/* xinput1_3.dll stand-in for WebWindows: controllers come from the browser
 * Gamepad API. The page writes the XInput states to shared memory; the
 * runtime exposes it as the WWTGamepad pseudo-device
 * (runtime/wine/syscalls.mjs, runtime/web/app.mjs).
 *
 * Blob: [seq u32, connected mask u32, 4 x XINPUT_STATE (16 bytes)].
 * Vibration writes { slot u32, left u16, right u16 } back to the device.
 *
 * Build (32-bit): make -C tools/xinput-stub
 */
#include <windows.h>

#define XUSER_MAX_COUNT 4

typedef struct {
    DWORD dwPacketNumber;
    WORD wButtons;
    BYTE bLeftTrigger;
    BYTE bRightTrigger;
    SHORT sThumbLX;
    SHORT sThumbLY;
    SHORT sThumbRX;
    SHORT sThumbRY;
} XINPUT_STATE;

typedef struct {
    WORD wLeftMotorSpeed;
    WORD wRightMotorSpeed;
} XINPUT_VIBRATION;

typedef struct {
    WORD wButtons;
    BYTE bLeftTrigger;
    BYTE bRightTrigger;
    SHORT sThumbLX;
    SHORT sThumbLY;
    SHORT sThumbRX;
    SHORT sThumbRY;
} XINPUT_GAMEPAD;

typedef struct {
    BYTE Type;
    BYTE SubType;
    WORD Flags;
    XINPUT_GAMEPAD Gamepad;
    XINPUT_VIBRATION Vibration;
} XINPUT_CAPABILITIES;

typedef struct {
    BYTE BatteryType;
    BYTE BatteryLevel;
} XINPUT_BATTERY_INFORMATION;

static HANDLE g_dev = INVALID_HANDLE_VALUE;


static HANDLE device(void) {
    if (g_dev == INVALID_HANDLE_VALUE) {
        g_dev = CreateFileW(L"C:\\app\\WWTGamepad", GENERIC_READ | GENERIC_WRITE,
                FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    }
    return g_dev;
}

static int read_blob(unsigned char *blob) {
    HANDLE h = device();
    DWORD got = 0;
    if (h == INVALID_HANDLE_VALUE || h == NULL) return 0;
    if (!ReadFile(h, blob, 8 + XUSER_MAX_COUNT * sizeof(XINPUT_STATE), &got, NULL)) return 0;
    return got >= 8;
}

static int connected(int idx) {
    unsigned char blob[8 + XUSER_MAX_COUNT * 16];
    if (idx < 0 || idx >= XUSER_MAX_COUNT) return 0;
    if (!read_blob(blob)) return 0;
    return (*(unsigned int *)(blob + 4) & (1u << idx)) != 0;
}

DWORD WINAPI XInputGetState(DWORD idx, XINPUT_STATE *state) {
    unsigned char blob[8 + XUSER_MAX_COUNT * sizeof(XINPUT_STATE)];
    if (idx >= XUSER_MAX_COUNT || !state) return ERROR_DEVICE_NOT_CONNECTED;
    if (!read_blob(blob)) return ERROR_DEVICE_NOT_CONNECTED;
    if (!(*(unsigned int *)(blob + 4) & (1u << idx))) return ERROR_DEVICE_NOT_CONNECTED;
    *state = *(XINPUT_STATE *)(blob + 8 + idx * sizeof(XINPUT_STATE));
    return 0;
}

DWORD WINAPI XInputGetStateEx(DWORD idx, XINPUT_STATE *state) {
    return XInputGetState(idx, state);
}

DWORD WINAPI XInputSetState(DWORD idx, XINPUT_VIBRATION *vib) {
    HANDLE h = device();
    DWORD written = 0;
    unsigned char msg[8];
    if (idx >= XUSER_MAX_COUNT || !vib || !connected(idx)) return ERROR_DEVICE_NOT_CONNECTED;
    if (h == INVALID_HANDLE_VALUE || h == NULL) return ERROR_DEVICE_NOT_CONNECTED;
    *(unsigned int *)msg = idx;
    *(unsigned short *)(msg + 4) = vib->wLeftMotorSpeed;
    *(unsigned short *)(msg + 6) = vib->wRightMotorSpeed;
    WriteFile(h, msg, 8, &written, NULL);
    return 0;
}

DWORD WINAPI XInputGetCapabilities(DWORD idx, DWORD flags, XINPUT_CAPABILITIES *caps) {
    (void)flags;
    if (!caps || !connected(idx)) return ERROR_DEVICE_NOT_CONNECTED;
    memset(caps, 0, sizeof(*caps));
    caps->Type = 1;    /* XINPUT_DEVTYPE_GAMEPAD */
    caps->SubType = 1; /* XINPUT_DEVSUBTYPE_GAMEPAD */
    caps->Gamepad.wButtons = 0xF3FF;
    caps->Gamepad.bLeftTrigger = 0xFF;
    caps->Gamepad.bRightTrigger = 0xFF;
    caps->Gamepad.sThumbLX = 0x3F;
    caps->Gamepad.sThumbLY = 0x3F;
    caps->Gamepad.sThumbRX = 0x3F;
    caps->Gamepad.sThumbRY = 0x3F;
    caps->Vibration.wLeftMotorSpeed = 0xFF;
    caps->Vibration.wRightMotorSpeed = 0xFF;
    return 0;
}

void WINAPI XInputEnable(BOOL enable) {
    (void)enable;
}

DWORD WINAPI XInputGetDSoundAudioDeviceGuids(DWORD idx, GUID *render, GUID *capture) {
    (void)render;
    (void)capture;
    return connected(idx) ? 0 : ERROR_DEVICE_NOT_CONNECTED;
}

DWORD WINAPI XInputGetBatteryInformation(DWORD idx, BYTE dev_type, XINPUT_BATTERY_INFORMATION *info) {
    (void)dev_type;
    if (!info || !connected(idx)) return ERROR_DEVICE_NOT_CONNECTED;
    info->BatteryType = 1; /* XINPUT_BATTERY_TYPE_WIRED */
    info->BatteryLevel = 255; /* XINPUT_BATTERY_LEVEL_FULL */
    return 0;
}

DWORD WINAPI XInputGetKeystroke(DWORD idx, DWORD reserved, void *keystroke) {
    (void)reserved;
    (void)keystroke;
    (void)idx;
    return ERROR_DEVICE_NOT_CONNECTED;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved) {
    (void)inst;
    (void)reserved;
    if (reason == DLL_PROCESS_DETACH && g_dev != INVALID_HANDLE_VALUE && g_dev != NULL) {
        CloseHandle(g_dev);
        g_dev = INVALID_HANDLE_VALUE;
    }
    return TRUE;
}
