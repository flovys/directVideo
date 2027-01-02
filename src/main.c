#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <shlwapi.h>
#include <stdio.h>
#include <wchar.h>

#include "hooks.h"
#include "player.h"

/* -------------------------------------------------------------------------
 * Configuration (editable)
 * ------------------------------------------------------------------------- */
#define TARGET_PROCESSES_PRIMARY \
    L"RobloxPlayerBeta.exe",     \
    L"steam.exe",                \
    L"VALORANT.EXE",             \
    L"Windows10Universal.exe"

/* Set to 1 to also watch Roblox Studio */
#ifndef ENABLE_STUDIO_TARGET
#define ENABLE_STUDIO_TARGET 0
#endif

#define TARGET_PROCESSES_OPTIONAL \
    L"RobloxStudioBeta.exe"

#define APP_NAME                 L"DirectVideo"
#define APP_MUTEX_NAME           L"Global\\" APP_NAME L"_Singleton"
#define MSG_WINDOW_CLASS         APP_NAME L"_MessageHostClass"
#define RUN_REG_SUBKEY           L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define STARTUP_APPROVED_SUBKEY  L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run"
#define RUN_REG_VALUE_NAME       APP_NAME
#define VIDEO_RESOURCE_NAME      L"VIDEO"
#define TEMP_PLAYBACK_PREFIX     L"wdv_playback_"

#define WATCH_INTERVAL_MS   1500
#define ARM_DELAY_MS        3000

#define IDT_WATCHER         101
#define IDT_ARM_DELAY       102

/* 5 seconds tolerance in 100-ns FILETIME units for boot-time comparison */
#define BOOT_TIME_TOLERANCE (5ULL * 10000000ULL)

/* -------------------------------------------------------------------------
 * State Machine
 * ------------------------------------------------------------------------- */
typedef enum AppState {
    STATE_IDLE = 0,
    STATE_ARMING,
    STATE_PLAYING,
    STATE_DONE
} AppState;

static HINSTANCE g_hInst = NULL;
static HWND g_msgHwnd = NULL;
static HANDLE g_mutex = NULL;
static AppState g_state = STATE_IDLE;
static WCHAR g_tempVideoPath[MAX_PATH] = { 0 };

static const WCHAR *const g_primaryTargets[] = {
    TARGET_PROCESSES_PRIMARY
};

#if ENABLE_STUDIO_TARGET
static const WCHAR *const g_optionalTargets[] = {
    TARGET_PROCESSES_OPTIONAL
};
#endif

/* -------------------------------------------------------------------------
 * Command-line & Startup Registry Management
 * ------------------------------------------------------------------------- */
static BOOL GetSessionMarkerPath(WCHAR *dirOut, DWORD dirCap, WCHAR *fileOut, DWORD fileCap);

static BOOL HasUninstallFlag(void)
{
    const WCHAR *fullCmdLine = GetCommandLineW();
    int argc = 0;
    LPWSTR *argv;
    int i;
    BOOL found = FALSE;

    if (fullCmdLine == NULL) {
        return FALSE;
    }

    argv = CommandLineToArgvW(fullCmdLine, &argc);
    if (argv == NULL) {
        return FALSE;
    }

    /* Skip argv[0] (executable path) and match exact "--uninstall" arguments. */
    for (i = 1; i < argc; i++) {
        if (_wcsicmp(argv[i], L"--uninstall") == 0) {
            found = TRUE;
            break;
        }
    }

    LocalFree(argv);
    return found;
}

static BOOL DeleteRegValueIfPresent(HKEY rootKey, const WCHAR *subKey, const WCHAR *valueName)
{
    HKEY hKey = NULL;
    LONG res = RegOpenKeyExW(rootKey, subKey, 0, KEY_SET_VALUE, &hKey);
    if (res == ERROR_FILE_NOT_FOUND) {
        return TRUE;
    }
    if (res != ERROR_SUCCESS) {
        return FALSE;
    }
    res = RegDeleteValueW(hKey, valueName);
    RegCloseKey(hKey);
    return (res == ERROR_SUCCESS || res == ERROR_FILE_NOT_FOUND);
}

static void CleanupSessionMarkerDir(void)
{
    WCHAR dirPath[MAX_PATH];
    WCHAR filePath[MAX_PATH];

    if (!GetSessionMarkerPath(dirPath, MAX_PATH, filePath, MAX_PATH)) {
        return;
    }

    DeleteFileW(filePath);
    RemoveDirectoryW(dirPath);
}

static void CleanupAllTempPlaybackFiles(void)
{
    WCHAR tempDir[MAX_PATH];
    WCHAR pattern[MAX_PATH];
    WCHAR filePath[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE hFind;
    DWORD len;
    int n;

    len = GetTempPathW(MAX_PATH, tempDir);
    if (len == 0 || len >= MAX_PATH) {
        return;
    }

    n = _snwprintf(pattern, MAX_PATH, L"%s" TEMP_PLAYBACK_PREFIX L"*.mp4", tempDir);
    if (n < 0 || (DWORD)n >= MAX_PATH) {
        return;
    }

    hFind = FindFirstFileW(pattern, &fd);
    if (hFind == INVALID_HANDLE_VALUE) {
        return;
    }

    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            continue;
        }
        n = _snwprintf(filePath, MAX_PATH, L"%s%s", tempDir, fd.cFileName);
        if (n >= 0 && (DWORD)n < MAX_PATH) {
            DeleteFileW(filePath);
        }
    } while (FindNextFileW(hFind, &fd));

    FindClose(hFind);
}

static void PerformUninstall(void)
{
    DeleteRegValueIfPresent(HKEY_CURRENT_USER, RUN_REG_SUBKEY, RUN_REG_VALUE_NAME);
    DeleteRegValueIfPresent(HKEY_CURRENT_USER, STARTUP_APPROVED_SUBKEY, RUN_REG_VALUE_NAME);
    CleanupSessionMarkerDir();
    CleanupAllTempPlaybackFiles();
}

static void EnsureInstalledInStartup(void)
{
    WCHAR exePath[MAX_PATH];
    WCHAR quotedPath[MAX_PATH + 4];
    WCHAR existing[MAX_PATH + 4];
    DWORD existingSize = sizeof(existing);
    DWORD existingType = 0;
    HKEY hKey = NULL;
    DWORD len;
    LONG res;

    len = GetModuleFileNameW(NULL, exePath, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        return;
    }

    _snwprintf(quotedPath, MAX_PATH + 4, L"\"%s\"", exePath);
    quotedPath[MAX_PATH + 3] = L'\0';

    res = RegOpenKeyExW(
        HKEY_CURRENT_USER, RUN_REG_SUBKEY, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &hKey);
    if (res != ERROR_SUCCESS) {
        return;
    }

    existing[0] = L'\0';
    res = RegQueryValueExW(
        hKey, RUN_REG_VALUE_NAME, NULL, &existingType,
        (LPBYTE)existing, &existingSize);

    if (res == ERROR_SUCCESS && existingType == REG_SZ) {
        if (_wcsicmp(existing, quotedPath) == 0) {
            RegCloseKey(hKey);
            return; /* Already registered with the exact same path */
        }
    }

    RegSetValueExW(
        hKey,
        RUN_REG_VALUE_NAME,
        0,
        REG_SZ,
        (const BYTE *)quotedPath,
        (DWORD)((wcslen(quotedPath) + 1) * sizeof(WCHAR)));

    RegCloseKey(hKey);
}

/* -------------------------------------------------------------------------
 * Boot Session Marker
 * ------------------------------------------------------------------------- */
static ULONGLONG GetCurrentBootTime(void)
{
    FILETIME ftNow;
    ULARGE_INTEGER uNow;
    ULONGLONG uptime100ns;

    GetSystemTimeAsFileTime(&ftNow);
    uNow.LowPart = ftNow.dwLowDateTime;
    uNow.HighPart = ftNow.dwHighDateTime;

    uptime100ns = GetTickCount64() * 10000ULL;
    if (uNow.QuadPart > uptime100ns) {
        return uNow.QuadPart - uptime100ns;
    }
    return 0ULL;
}

static BOOL GetSessionMarkerPath(WCHAR *dirOut, DWORD dirCap, WCHAR *fileOut, DWORD fileCap)
{
    WCHAR baseDir[MAX_PATH];
    DWORD len = GetEnvironmentVariableW(L"LOCALAPPDATA", baseDir, MAX_PATH);
    int n;

    if (len == 0 || len >= MAX_PATH) {
        len = GetTempPathW(MAX_PATH, baseDir);
        if (len == 0 || len >= MAX_PATH) {
            return FALSE;
        }
        PathRemoveBackslashW(baseDir);
    }

    n = _snwprintf(dirOut, dirCap, L"%s\\" APP_NAME, baseDir);
    if (n < 0 || (DWORD)n >= dirCap) {
        return FALSE;
    }

    n = _snwprintf(fileOut, fileCap, L"%s\\last_session.dat", dirOut);
    if (n < 0 || (DWORD)n >= fileCap) {
        return FALSE;
    }
    return TRUE;
}

static BOOL ReadSessionMarker(ULONGLONG *bootTimeOut)
{
    WCHAR dirPath[MAX_PATH];
    WCHAR filePath[MAX_PATH];
    HANDLE hFile;
    ULONGLONG stored = 0;
    DWORD bytesRead = 0;
    BOOL ok;

    if (!GetSessionMarkerPath(dirPath, MAX_PATH, filePath, MAX_PATH)) {
        return FALSE;
    }

    hFile = CreateFileW(
        filePath, GENERIC_READ, FILE_SHARE_READ, NULL,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE) {
        return FALSE;
    }

    ok = ReadFile(hFile, &stored, sizeof(stored), &bytesRead, NULL);
    CloseHandle(hFile);

    if (!ok || bytesRead != sizeof(stored)) {
        return FALSE;
    }

    *bootTimeOut = stored;
    return TRUE;
}

static BOOL WriteSessionMarker(ULONGLONG bootTime)
{
    WCHAR dirPath[MAX_PATH];
    WCHAR filePath[MAX_PATH];
    HANDLE hFile;
    DWORD bytesWritten = 0;
    BOOL ok;

    if (!GetSessionMarkerPath(dirPath, MAX_PATH, filePath, MAX_PATH)) {
        return FALSE;
    }

    CreateDirectoryW(dirPath, NULL);

    hFile = CreateFileW(
        filePath, GENERIC_WRITE, 0, NULL,
        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE) {
        return FALSE;
    }

    ok = WriteFile(hFile, &bootTime, sizeof(bootTime), &bytesWritten, NULL);
    FlushFileBuffers(hFile);
    CloseHandle(hFile);

    return (ok && bytesWritten == sizeof(bootTime));
}

static BOOL HasTriggeredThisBoot(void)
{
    ULONGLONG recorded = 0;
    ULONGLONG current;
    ULONGLONG diff;

    if (!ReadSessionMarker(&recorded)) {
        return FALSE;
    }

    current = GetCurrentBootTime();
    diff = (current >= recorded) ? (current - recorded) : (recorded - current);
    return (diff <= BOOT_TIME_TOLERANCE);
}

/* -------------------------------------------------------------------------
 * Embedded Resource Extraction & Cleanup
 * ------------------------------------------------------------------------- */
static BOOL ExtractEmbeddedVideo(HINSTANCE hInst, WCHAR *outPath, DWORD outCap)
{
    HRSRC hRes;
    HGLOBAL hMem;
    const void *pData;
    DWORD dataSize;
    WCHAR tempDir[MAX_PATH];
    DWORD len;
    HANDLE hFile;
    DWORD written = 0;
    BOOL ok;

    hRes = FindResourceW(hInst, VIDEO_RESOURCE_NAME, RT_RCDATA);
    if (hRes == NULL) {
        return FALSE;
    }

    dataSize = SizeofResource(hInst, hRes);
    if (dataSize == 0) {
        return FALSE;
    }

    hMem = LoadResource(hInst, hRes);
    if (hMem == NULL) {
        return FALSE;
    }

    pData = LockResource(hMem);
    if (pData == NULL) {
        return FALSE;
    }

    len = GetTempPathW(MAX_PATH, tempDir);
    if (len == 0 || len >= MAX_PATH) {
        return FALSE;
    }

    if (_snwprintf(outPath, outCap, L"%s" TEMP_PLAYBACK_PREFIX L"%lu.mp4",
                   tempDir, (unsigned long)GetCurrentProcessId()) < 0)
    {
        return FALSE;
    }
    outPath[outCap - 1] = L'\0';

    hFile = CreateFileW(
        outPath, GENERIC_WRITE, 0, NULL,
        CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, NULL);
    if (hFile == INVALID_HANDLE_VALUE) {
        outPath[0] = L'\0';
        return FALSE;
    }

    ok = WriteFile(hFile, pData, dataSize, &written, NULL);
    CloseHandle(hFile);

    if (!ok || written != dataSize) {
        DeleteFileW(outPath);
        outPath[0] = L'\0';
        return FALSE;
    }

    return TRUE;
}

static void CleanupTempVideo(void)
{
    if (g_tempVideoPath[0] != L'\0') {
        DeleteFileW(g_tempVideoPath);
        g_tempVideoPath[0] = L'\0';
    }
}

/* -------------------------------------------------------------------------
 * Process Watcher
 * ------------------------------------------------------------------------- */
static BOOL IsTargetProcessName(const WCHAR *exeName)
{
    size_t i;
    size_t primaryCount = sizeof(g_primaryTargets) / sizeof(g_primaryTargets[0]);

    for (i = 0; i < primaryCount; i++) {
        if (_wcsicmp(exeName, g_primaryTargets[i]) == 0) {
            return TRUE;
        }
    }

#if ENABLE_STUDIO_TARGET
    {
        size_t optCount = sizeof(g_optionalTargets) / sizeof(g_optionalTargets[0]);
        for (i = 0; i < optCount; i++) {
            if (_wcsicmp(exeName, g_optionalTargets[i]) == 0) {
                return TRUE;
            }
        }
    }
#endif

    return FALSE;
}

static BOOL IsTargetProcessRunning(void)
{
    HANDLE hSnap;
    PROCESSENTRY32W pe;
    BOOL found = FALSE;

    hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnap == INVALID_HANDLE_VALUE) {
        return FALSE; /* Resilient: skip this tick and retry next interval */
    }

    ZeroMemory(&pe, sizeof(pe));
    pe.dwSize = sizeof(pe);

    if (Process32FirstW(hSnap, &pe)) {
        do {
            if (IsTargetProcessName(pe.szExeFile)) {
                found = TRUE;
                break;
            }
        } while (Process32NextW(hSnap, &pe));
    }

    CloseHandle(hSnap);
    return found;
}

/* -------------------------------------------------------------------------
 * Playback Lifecycle
 * ------------------------------------------------------------------------- */
static void BeginPlayback(HWND hwnd)
{
    if (!ExtractEmbeddedVideo(g_hInst, g_tempVideoPath, MAX_PATH)) {
        /* Extraction failed: do not write session marker and do not lock input. */
        g_state = STATE_DONE;
        SetTimer(hwnd, IDT_WATCHER, WATCH_INTERVAL_MS, NULL);
        return;
    }

    g_state = STATE_PLAYING;

    if (!Player_Start(hwnd, g_tempVideoPath, g_hInst)) {
        Player_Stop();
        Hooks_Remove();
        CleanupTempVideo();
        g_state = STATE_DONE;
        SetTimer(hwnd, IDT_WATCHER, WATCH_INTERVAL_MS, NULL);
        return;
    }

    /* Mark boot session and lock input only after the player window is created. */
    WriteSessionMarker(GetCurrentBootTime());
    if (!Hooks_Install(g_hInst)) {
        Hooks_Remove();
    }
}

static void EndPlayback(HWND hwnd)
{
    Player_Stop();
    Hooks_Remove();
    CleanupTempVideo();
    g_state = STATE_DONE;

    /* Resume idle watcher loop (no more triggers until reboot). */
    SetTimer(hwnd, IDT_WATCHER, WATCH_INTERVAL_MS, NULL);
}

/* -------------------------------------------------------------------------
 * Message-Only Host Window Procedure
 * ------------------------------------------------------------------------- */
static void CleanupAndQuitHost(HWND hwnd)
{
    KillTimer(hwnd, IDT_WATCHER);
    KillTimer(hwnd, IDT_ARM_DELAY);
    Player_Stop();
    Hooks_Remove();
    CleanupTempVideo();
    g_state = STATE_DONE;
    PostQuitMessage(0);
}

static LRESULT CALLBACK HostWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
        case WM_TIMER:
            if (wParam == IDT_WATCHER) {
                if (g_state == STATE_IDLE && IsTargetProcessRunning()) {
                    KillTimer(hwnd, IDT_WATCHER);
                    g_state = STATE_ARMING;
                    SetTimer(hwnd, IDT_ARM_DELAY, ARM_DELAY_MS, NULL);
                }
                return 0;
            }
            if (wParam == IDT_ARM_DELAY) {
                KillTimer(hwnd, IDT_ARM_DELAY);
                if (g_state == STATE_ARMING) {
                    BeginPlayback(hwnd);
                }
                return 0;
            }
            break;

        case WM_APP_PLAYBACK_DONE:
            if (g_state == STATE_PLAYING) {
                EndPlayback(hwnd);
            }
            return 0;

        case WM_ENDSESSION:
            if (wParam) {
                CleanupAndQuitHost(hwnd);
            }
            return 0;

        case WM_DESTROY:
            CleanupAndQuitHost(hwnd);
            return 0;

        default:
            break;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

/* -------------------------------------------------------------------------
 * Entry Point
 * ------------------------------------------------------------------------- */
int APIENTRY wWinMain(
    HINSTANCE hInstance,
    HINSTANCE hPrevInstance,
    LPWSTR lpCmdLine,
    int nCmdShow)
{
    WNDCLASSEXW wc;
    MSG msg;
    HRESULT hrCom;

    (void)hPrevInstance;
    (void)lpCmdLine;
    (void)nCmdShow;

    g_hInst = hInstance;

    /* Handle --uninstall before mutex/startup install */
    if (HasUninstallFlag()) {
        PerformUninstall();
        return 0;
    }

    /* Enforce single instance */
    g_mutex = CreateMutexW(NULL, TRUE, APP_MUTEX_NAME);
    if (g_mutex == NULL) {
        return 1;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(g_mutex);
        g_mutex = NULL;
        return 0;
    }

    /* Initialize COM once on the UI/message-loop thread */
    hrCom = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    /* Idempotently register in HKCU Run */
    EnsureInstalledInStartup();

    /* Determine initial state based on boot session marker */
    if (HasTriggeredThisBoot()) {
        g_state = STATE_DONE;
    } else {
        g_state = STATE_IDLE;
    }

    /* Register and create message-only window (no taskbar, no Alt+Tab, no UI) */
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = HostWndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = MSG_WINDOW_CLASS;

    if (RegisterClassExW(&wc) == 0) {
        if (SUCCEEDED(hrCom)) {
            CoUninitialize();
        }
        ReleaseMutex(g_mutex);
        CloseHandle(g_mutex);
        return 1;
    }

    g_msgHwnd = CreateWindowExW(
        0,
        MSG_WINDOW_CLASS,
        L"",
        0,
        0, 0, 0, 0,
        HWND_MESSAGE,
        NULL,
        hInstance,
        NULL);
    if (g_msgHwnd == NULL) {
        if (SUCCEEDED(hrCom)) {
            CoUninitialize();
        }
        ReleaseMutex(g_mutex);
        CloseHandle(g_mutex);
        return 1;
    }

    SetTimer(g_msgHwnd, IDT_WATCHER, WATCH_INTERVAL_MS, NULL);

    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    /* Final safety cleanup */
    Player_Stop();
    Hooks_Remove();
    CleanupTempVideo();

    if (SUCCEEDED(hrCom)) {
        CoUninitialize();
    }

    ReleaseMutex(g_mutex);
    CloseHandle(g_mutex);
    return 0;
}
