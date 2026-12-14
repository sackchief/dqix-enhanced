/* Updates from the project's GitHub repository: see update.h. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "update.h"

/* "v27" -> 27, 0, 9999; "v34.2" -> 34, 2, 9999; "v27-nightly9" -> 27, 0, 9
 * (the number after the dot counts too: before v34.2, v34.1 and v34.2 were the same) */
static long long version_key(const char* v) {
    int major = 0, minor = 0, nightly = 9999;
    if (!v || (v[0] != 'v' && v[0] != 'V')) return -1;
    char* end; major = (int)strtol(v + 1, &end, 10);
    if (*end == '.') minor = atoi(end + 1);
    const char* n = strstr(v, "nightly");
    if (n) nightly = atoi(n + 7);
    return ((long long)major * 1000 + minor) * 100000 + nightly;
}
int update_newer(const char* a, const char* b) { return version_key(a) > version_key(b); }

#ifdef _WIN32
/* the DQIX_VERSION line of a version.h */
static int parse_version(const char* text, char* out, size_t n) {
    const char* p = text ? strstr(text, "#define DQIX_VERSION \"") : NULL;
    if (!p) return 0;
    p += strlen("#define DQIX_VERSION \"");
    size_t i = 0;
    while (p[i] && p[i] != '"' && i + 1 < n) { out[i] = p[i]; i++; }
    out[i] = 0;
    return i > 1 && out[0] == 'v';
}

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>
#include <shellapi.h>                                          /* ShellExecuteExW */

/* GET https://host/path into memory (at most `max` bytes) */
static int https_get(const wchar_t* host, const wchar_t* path, char** out, size_t* len, size_t max, char* err, size_t en) {
    *out = NULL; *len = 0;
    int ok = 0;
    HINTERNET s = WinHttpOpen(L"dqix-enhanced-updater", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    HINTERNET c = NULL, r = NULL;
    if (!s) { snprintf(err, en, "no internet access (WinHTTP %lu)", GetLastError()); goto done; }
    WinHttpSetTimeouts(s, 8000, 8000, 15000, 60000);
    c = WinHttpConnect(s, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!c) { snprintf(err, en, "can't reach GitHub (%lu)", GetLastError()); goto done; }
    r = WinHttpOpenRequest(c, L"GET", path, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!r || !WinHttpSendRequest(r, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(r, NULL)) {
        snprintf(err, en, "can't reach GitHub (are you online? error %lu)", GetLastError()); goto done;
    }
    DWORD code = 0, sz = sizeof code;
    WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &sz, WINHTTP_NO_HEADER_INDEX);
    if (code != 200) { snprintf(err, en, code == 404 ? "not found on GitHub (is the repository public?)" : "GitHub answered %lu", code); goto done; }
    size_t cap = 1 << 16, n = 0;
    char* b = malloc(cap + 1);
    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(r, &avail)) { snprintf(err, en, "the download broke off (%lu)", GetLastError()); free(b); goto done; }
        if (!avail) break;
        if (n + avail > max) { snprintf(err, en, "the download is too big"); free(b); goto done; }
        if (n + avail > cap) { while (n + avail > cap) cap *= 2; b = realloc(b, cap + 1); }
        DWORD got = 0;
        if (!WinHttpReadData(r, b + n, avail, &got)) { snprintf(err, en, "the download broke off (%lu)", GetLastError()); free(b); goto done; }
        n += got;
    }
    b[n] = 0;
    *out = b; *len = n; ok = 1;
done:
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    if (s) WinHttpCloseHandle(s);
    return ok;
}

static void read_version(const char* branch, char* out, size_t n, char* err, size_t en) {
    wchar_t path[256];
    swprintf(path, 256, L"/%hs/%hs/runtime/version.h", UPDATE_REPO, branch);
    char* t; size_t len;
    out[0] = 0;
    if (!https_get(L"raw.githubusercontent.com", path, &t, &len, 1 << 16, err, en)) return;
    if (!parse_version(t, out, n)) snprintf(err, en, "the %s version on GitHub couldn't be read", branch);
    free(t);
}

void update_check_now(UpdateInfo* o) {
    memset(o, 0, sizeof *o);
    read_version("stable", o->stable, sizeof o->stable, o->error, sizeof o->error);
    if (!o->error[0]) read_version("main", o->nightly, sizeof o->nightly, o->error, sizeof o->error);
    o->ok = o->stable[0] && o->nightly[0] && !o->error[0];
}

static UpdateInfo g_async;
static volatile LONG g_async_state;            /* 0 idle, 1 running, 2 done */
static DWORD WINAPI check_thread(LPVOID u) { (void)u; update_check_now(&g_async); InterlockedExchange(&g_async_state, 2); return 0; }
void update_check_async(void) {
    if (InterlockedCompareExchange(&g_async_state, 1, 0) != 0) return;
    HANDLE h = CreateThread(NULL, 0, check_thread, NULL, 0, NULL);
    if (h) CloseHandle(h); else InterlockedExchange(&g_async_state, 0);
}
int update_poll(UpdateInfo* out) {
    if (g_async_state != 2) return 0;
    *out = g_async;
    InterlockedExchange(&g_async_state, 3);       /* reported once */
    return 1;
}

/* the project folder: one up from the game's, with BUILD.bat in it */
static wchar_t g_root[MAX_PATH];
static int exists_w(const wchar_t* dir, const wchar_t* name) {
    wchar_t p[MAX_PATH + 64]; swprintf(p, MAX_PATH + 64, L"%ls\\%ls", dir, name);
    return GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES;
}
static const wchar_t* project_dir_w(void) {
    if (g_root[0]) return g_root;
    wchar_t exe[MAX_PATH];
    DWORD l = GetModuleFileNameW(NULL, exe, MAX_PATH);
    if (!l || l >= MAX_PATH) return NULL;
    for (int up = 0; up < 2; up++) { wchar_t* s = wcsrchr(exe, L'\\'); if (!s) return NULL; *s = 0; }   /* ...\game\dqix.exe -> ... */
    if (!exists_w(exe, L"BUILD.bat") || !exists_w(exe, L"tools\\build-game.sh")) return NULL;
    wcscpy(g_root, exe);
    return g_root;
}
const char* update_project_dir(void) {
    static char a[MAX_PATH * 3];
    const wchar_t* w = project_dir_w();
    if (!w) return NULL;
    WideCharToMultiByte(CP_UTF8, 0, w, -1, a, sizeof a, NULL, NULL);
    return a;
}

/* The updater, run after the game closes: tools\update\apply.bat, copied to update\ (the copy that
 * runs isn't among the files the update replaces) with rollback.bat; arguments: the game's process
 * id and the version. The scripts are files of the project, not text inside the game (a program
 * carrying a script it hands to cmd.exe looks like a remote-control trojan to Windows Defender). */
static int write_file_w(const wchar_t* path, const void* d, size_t n) {
    FILE* f = _wfopen(path, L"wb");
    if (!f) return 0;
    int ok = fwrite(d, 1, n, f) == n;
    return fclose(f) == 0 && ok;
}

int update_install(const char* branch, const char* version, char* err, size_t en) {
    const wchar_t* root = project_dir_w();
    if (!root) { snprintf(err, en, "This copy wasn't made with BUILD.bat, so it can't update itself. Download the new version instead."); return 0; }
    wchar_t dir[MAX_PATH + 32], p[MAX_PATH + 64];
    swprintf(dir, MAX_PATH + 32, L"%ls\\update", root);
    CreateDirectoryW(dir, NULL);
    wchar_t path[256];
    swprintf(path, 256, L"/%hs/zip/refs/heads/%hs", UPDATE_REPO, branch);
    char* zip; size_t len;
    if (!https_get(L"codeload.github.com", path, &zip, &len, 256u << 20, err, en)) return 0;
    if (len < 4 || memcmp(zip, "PK", 2)) { free(zip); snprintf(err, en, "GitHub didn't send a zip file"); return 0; }
    swprintf(p, MAX_PATH + 64, L"%ls\\download.zip", dir);
    int ok = write_file_w(p, zip, len);
    free(zip);
    if (!ok) { snprintf(err, en, "couldn't write to the update folder"); return 0; }
    static const wchar_t* const scripts[] = { L"apply.bat", L"rollback.bat" };
    for (int i = 0; i < 2; i++) {
        wchar_t from[MAX_PATH + 64];
        swprintf(from, MAX_PATH + 64, L"%ls\\tools\\update\\%ls", root, scripts[i]);
        swprintf(p, MAX_PATH + 64, L"%ls\\%ls", dir, scripts[i]);
        if (!CopyFileW(from, p, FALSE)) { snprintf(err, en, "couldn't copy tools\\update\\%ls (%lu)", scripts[i], GetLastError()); return 0; }
    }
    wchar_t args[96];
    swprintf(args, 96, L"%lu %hs", (unsigned long)GetCurrentProcessId(), version && version[0] ? version : branch);
    swprintf(p, MAX_PATH + 64, L"%ls\\apply.bat", dir);
    SHELLEXECUTEINFOW se; memset(&se, 0, sizeof se); se.cbSize = sizeof se;
    se.fMask = SEE_MASK_NOASYNC; se.lpVerb = L"open"; se.lpFile = p; se.lpParameters = args; se.lpDirectory = root; se.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&se)) { snprintf(err, en, "couldn't start the updater (%lu)", GetLastError()); return 0; }
    return 1;
}

#else  /* elsewhere: update by hand (git pull, or a new download) */
void update_check_now(UpdateInfo* o) { memset(o, 0, sizeof *o); snprintf(o->error, sizeof o->error, "updating from the game works on Windows"); }
void update_check_async(void) {}
int update_poll(UpdateInfo* out) { (void)out; return 0; }
const char* update_project_dir(void) { return NULL; }
int update_install(const char* branch, const char* version, char* err, size_t n) { (void)branch; (void)version; snprintf(err, n, "updating from the game works on Windows"); return 0; }
#endif
