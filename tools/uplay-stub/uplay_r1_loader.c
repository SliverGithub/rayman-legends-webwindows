/* uplay_r1_loader.dll stand-in for running the retail exe under Wine/WebWindows.
 *
 * The exe imports 15 Uplay R1 loader functions (all cdecl, verified at their
 * call sites). It asks "is Uplay there, who am I, any events" — there is no
 * cd-key import. This DLL answers that locally.
 *
 * It also creates the Add/Remove Programs key the game checks first
 * (FUN_004072e0 reads HKLM\...\Uninstall\uplay); without it the game shows a
 * "Uplay is not installed" dialog and skips the online path.
 *
 * Build (32-bit):  make -C tools/uplay-stub
 */
#include <windows.h>
#include <winhttp.h>

#define RET __declspec(dllexport) int __cdecl

static const char *g_name = "Player";
static char g_file_name[64];

/* The runtime injects the page's player name as a virtual text file; read it
 * on each lookup so a changed name takes effect without rebuilding. */
static const char *configured_name(void) {
  HANDLE h = CreateFileA("C:\\app\\uplay_stub_name.txt", GENERIC_READ,
    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
    FILE_ATTRIBUTE_NORMAL, NULL);
  if (h == INVALID_HANDLE_VALUE) return NULL;
  char buf[64];
  DWORD n = 0, i = 0;
  if (ReadFile(h, buf, sizeof(buf), &n, NULL)) {
    while (n > 0 && (buf[n - 1] == '\r' || buf[n - 1] == '\n' || buf[n - 1] == ' ' || buf[n - 1] == '\t')) n--;
    while (i < n && i < 63 && buf[i] >= 0x20 && buf[i] != 0x7f) { g_file_name[i] = buf[i]; i++; }
    g_file_name[i] = 0;
  }
  CloseHandle(h);
  return i ? g_file_name : NULL;
}

/* The game calls some of these with arguments whose meaning we do not know
 * exactly (a count by value where we assumed a pointer, for instance). Never
 * fault on it: only touch memory the guest can actually write.
 * VirtualQuery, not IsBadWritePtr: the latter probes memory and relies on the
 * SEH of a fault being handled, which is not reliable under translated Wine. */
static int can_write(const void *p, unsigned n) {
  MEMORY_BASIC_INFORMATION mbi;
  UINT_PTR a = (UINT_PTR)p, e = a + n;
  if (!p || e < a) return 0;
  while (a < e) {
    if (!VirtualQuery((LPCVOID)a, &mbi, sizeof mbi)) return 0;
    if (mbi.State != MEM_COMMIT) return 0;
    if (!(mbi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)))
      return 0;
    a = (UINT_PTR)mbi.BaseAddress + mbi.RegionSize;
  }
  return 1;
}
static void put_u32(void *p, unsigned v) { if (can_write(p, 4)) *(unsigned *)p = v; }

/* ---- identity / session --------------------------------------------- */
RET UPLAY_Startup(unsigned version, unsigned product, const char *name) {
  (void)version; (void)product;
  if (name && name[0]) g_name = name;   /* keep whatever locale name it gave us */
  return 0;
}
RET UPLAY_Update(void)  { return 0; }
RET UPLAY_Quit(void)    { return 0; }
RET UPLAY_Release(void) { return 0; }
RET UPLAY_USER_IsConnected(void) { return 1; }

RET UPLAY_USER_GetUsername(char *buf) {
  const char *name = configured_name();
  if (!name) name = g_name;
  if (can_write(buf, 64)) { int i = 0; while (name[i] && i < 63) { buf[i] = name[i]; i++; } buf[i] = 0; }
  return 0;
}
RET UPLAY_USER_GetPassword(char *buf) {
  if (can_write(buf, 64)) buf[0] = 0;
  return 0;
}

/* ---- events: the game polls an 8-byte struct ------------------------- */
RET UPLAY_GetNextEvent(void *ev) {
  if (can_write(ev, 8)) { unsigned char *p = ev; for (int i = 0; i < 8; i++) p[i] = 0; }
  return 0;
}
RET UPLAY_HasOverlappedOperationCompleted(unsigned op) { (void)op; return 1; }
RET UPLAY_GetOverlappedOperationResult(unsigned op, unsigned *result) {
  (void)op; put_u32(result, 0); return 0;
}

/* ---- achievements / friends ------------------------------------------ */
RET UPLAY_ACH_EarnAchievement(unsigned id, void *data) { (void)id; (void)data; return 0; }
RET UPLAY_ACH_GetAchievements(unsigned *count, void *a, void *b, void *c) {
  (void)a; (void)b; (void)c;
  put_u32(count, 0);
  return 0;
}
RET UPLAY_FRIENDS_Init(void *a) { (void)a; return 0; }

static int uplay_http(int post, const char *name, char *out, int outsz) {
  HINTERNET ses = WinHttpOpen(L"uplay-stub", WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (!ses) return -1;
  HINTERNET con = WinHttpConnect(ses, L"127.0.0.1", 80, 0);
  if (!con) { WinHttpCloseHandle(ses); return -1; }
  HINTERNET req = WinHttpOpenRequest(con, post ? L"POST" : L"GET", L"/api/uplay/friends", NULL,
    WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0);
  if (!req) { WinHttpCloseHandle(con); WinHttpCloseHandle(ses); return -1; }
  DWORD blen = (post && name) ? (DWORD)strlen(name) : 0;
  BOOL ok = WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
    (LPVOID)(blen ? name : NULL), blen, blen, 0);
  if (ok) ok = WinHttpReceiveResponse(req, NULL);
  DWORD status = 0, slen = sizeof(status), pos = 0;
  if (ok) {
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
      WINHTTP_HEADER_NAME_BY_INDEX, &status, &slen, WINHTTP_NO_HEADER_INDEX);
    while (pos + 1 < (DWORD)outsz) {
      DWORD got = 0;
      if (!WinHttpReadData(req, out + pos, (DWORD)(outsz - 1 - pos), &got) || !got) break;
      pos += got;
    }
  }
  if (out && outsz > 0) out[pos] = 0;
  WinHttpCloseHandle(req);
  WinHttpCloseHandle(con);
  WinHttpCloseHandle(ses);
  return ok && status == 200 ? (int)pos : -1;
}

#define MAX_UPLAY_FRIENDS 32
static char g_friend_names[MAX_UPLAY_FRIENDS][64];
struct UplayFriendEntry { const char *name; char pad[12]; };
static struct UplayFriendEntry g_friend_entries[MAX_UPLAY_FRIENDS];
static void *g_friend_entry_ptrs[MAX_UPLAY_FRIENDS];

static int load_friend_names(void) {
  static char body[4096];
  if (uplay_http(0, NULL, body, sizeof(body)) < 0) return 0;
  int count = 0;
  unsigned pos = 0, n = (unsigned)strlen(body);
  while (pos < n && count < MAX_UPLAY_FRIENDS) {
    while (pos < n && (body[pos] == '\r' || body[pos] == '\n')) pos++;
    if (pos >= n) break;
    int j = 0;
    while (pos < n && body[pos] != '\r' && body[pos] != '\n') {
      char c = body[pos++];
      if (c >= 0x20 && c != 0x7f && j < 63) g_friend_names[count][j++] = c;
    }
    g_friend_names[count][j] = 0;
    if (j > 0) {
      g_friend_entries[count].name = g_friend_names[count];
      g_friend_entry_ptrs[count] = &g_friend_entries[count];
      count++;
    }
  }
  return count;
}

RET UPLAY_FRIENDS_GetFriendList(unsigned max, void *out) {
  (void)max;
  int count = load_friend_names();
  if (out && can_write(out, 8)) {
    *(unsigned *)out = (unsigned)count;
    *(void **)((char *)out + 4) = count ? (void *)g_friend_entry_ptrs : NULL;
  }
  return 1;
}

RET UPLAY_FRIENDS_RequestFriendship(const char *name, void *a) {
  (void)a;
  if (!name || !name[0]) return 1;
  char target[64], response[64];
  int i = 0;
  while (i < 63 && name[i]) { target[i] = name[i]; i++; }
  target[i] = 0;
  return uplay_http(1, target, response, sizeof(response)) < 0 ? 1 : 0;
}

/* ---- the registry marker the game checks before calling us ----------- */
static void create_marker(void) {
  HKEY k;
  if (RegCreateKeyExW(HKEY_LOCAL_MACHINE,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\uplay",
        0, NULL, 0, KEY_WRITE, NULL, &k, NULL) == ERROR_SUCCESS)
    RegCloseKey(k);
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved) {
  (void)inst; (void)reserved;
  if (reason == DLL_PROCESS_ATTACH) create_marker();
  return TRUE;
}
