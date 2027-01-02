#include "player.h"

#include <objbase.h>
#include <oleauto.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfmediaengine.h>
#include <mfreadwrite.h>
#include <shlwapi.h>

#define VIDEO_WINDOW_CLASS L"DirectVideo_VideoWindowClass"

#define WM_APP_MF_EVENT     (WM_APP + 2)

#define IDT_TOPMOST_RETRY   201
#define IDT_ERROR_CLOSE     202
#define IDT_LOAD_WATCHDOG   203

#define TOPMOST_MAX_RETRIES 3
#define TOPMOST_RETRY_MS    200
#define ERROR_CLOSE_MS      5000
#define LOAD_WATCHDOG_MS    10000

/* -------------------------------------------------------------------------
 * Pure C implementation of IMFMediaEngineNotify
 * ------------------------------------------------------------------------- */
typedef struct EngineNotify {
    const IMFMediaEngineNotifyVtbl *lpVtbl;
    LONG refCount;
    HWND targetHwnd;
} EngineNotify;

static HRESULT STDMETHODCALLTYPE EngineNotify_QueryInterface(
    IMFMediaEngineNotify *This,
    REFIID riid,
    void **ppvObject)
{
    if (ppvObject == NULL) {
        return E_POINTER;
    }
    *ppvObject = NULL;

    if (IsEqualIID(riid, &IID_IUnknown) ||
        IsEqualIID(riid, &IID_IMFMediaEngineNotify))
    {
        *ppvObject = This;
        This->lpVtbl->AddRef(This);
        return S_OK;
    }
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE EngineNotify_AddRef(IMFMediaEngineNotify *This)
{
    EngineNotify *self = (EngineNotify *)This;
    return (ULONG)InterlockedIncrement(&self->refCount);
}

static ULONG STDMETHODCALLTYPE EngineNotify_Release(IMFMediaEngineNotify *This)
{
    EngineNotify *self = (EngineNotify *)This;
    LONG refs = InterlockedDecrement(&self->refCount);
    if (refs == 0) {
        HeapFree(GetProcessHeap(), 0, self);
    }
    return (ULONG)refs;
}

static HRESULT STDMETHODCALLTYPE EngineNotify_EventNotify(
    IMFMediaEngineNotify *This,
    DWORD event,
    DWORD_PTR param1,
    DWORD param2)
{
    EngineNotify *self = (EngineNotify *)This;
    (void)param2;
    if (self->targetHwnd != NULL) {
        PostMessageW(self->targetHwnd, WM_APP_MF_EVENT, (WPARAM)event, (LPARAM)param1);
    }
    return S_OK;
}

static const IMFMediaEngineNotifyVtbl g_engineNotifyVtbl = {
    EngineNotify_QueryInterface,
    EngineNotify_AddRef,
    EngineNotify_Release,
    EngineNotify_EventNotify
};

static EngineNotify *EngineNotify_Create(HWND targetHwnd)
{
    EngineNotify *obj = (EngineNotify *)HeapAlloc(
        GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(EngineNotify));
    if (obj == NULL) {
        return NULL;
    }
    obj->lpVtbl = &g_engineNotifyVtbl;
    obj->refCount = 1;
    obj->targetHwnd = targetHwnd;
    return obj;
}

/* -------------------------------------------------------------------------
 * Module state
 * ------------------------------------------------------------------------- */
static HWND g_ownerHwnd = NULL;
static HWND g_videoHwnd = NULL;
static IMFMediaEngine *g_engine = NULL;
static EngineNotify *g_notify = NULL;
static BOOL g_mfStarted = FALSE;
static BOOL g_playbackActive = FALSE;
static BOOL g_cursorHidden = FALSE;
static BOOL g_donePosted = FALSE;
static BOOL g_startedPlaying = FALSE;
static BOOL g_classRegistered = FALSE;
static int g_topmostRetries = 0;

/* -------------------------------------------------------------------------
 * Helpers
 * ------------------------------------------------------------------------- */
static void HideSystemCursor(void)
{
    if (!g_cursorHidden) {
        while (ShowCursor(FALSE) >= 0) {
            /* keep decrementing display count until hidden */
        }
        g_cursorHidden = TRUE;
    }
}

static void RestoreSystemCursor(void)
{
    if (g_cursorHidden) {
        while (ShowCursor(TRUE) < 0) {
            /* keep incrementing display count until visible */
        }
        g_cursorHidden = FALSE;
    }
}

static void ForceForegroundAndTopmost(HWND hwnd)
{
    HWND fg = GetForegroundWindow();
    DWORD fgThread = (fg != NULL) ? GetWindowThreadProcessId(fg, NULL) : 0;
    DWORD curThread = GetCurrentThreadId();
    BOOL attached = FALSE;

    if (fgThread != 0 && fgThread != curThread) {
        attached = AttachThreadInput(curThread, fgThread, TRUE);
    }

    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    BringWindowToTop(hwnd);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);

    if (attached) {
        AttachThreadInput(curThread, fgThread, FALSE);
    }
}

static void NotifyPlaybackDone(void)
{
    if (!g_donePosted && g_ownerHwnd != NULL) {
        g_donePosted = TRUE;
        PostMessageW(g_ownerHwnd, WM_APP_PLAYBACK_DONE, 0, 0);
    }
}

static void ScheduleErrorClose(HWND hwnd)
{
    KillTimer(hwnd, IDT_LOAD_WATCHDOG);
    SetTimer(hwnd, IDT_ERROR_CLOSE, ERROR_CLOSE_MS, NULL);
}

static BOOL InitMediaEngine(HWND hwnd, const WCHAR *videoPath)
{
    HRESULT hr;
    IMFMediaEngineClassFactory *factory = NULL;
    IMFAttributes *attrs = NULL;
    WCHAR urlBuf[2084];
    DWORD urlLen = (DWORD)(sizeof(urlBuf) / sizeof(urlBuf[0]));
    const WCHAR *sourceUrl = videoPath;
    BSTR bstrUrl = NULL;

    hr = MFStartup(MF_VERSION, MFSTARTUP_FULL);
    if (FAILED(hr)) {
        return FALSE;
    }
    g_mfStarted = TRUE;

    g_notify = EngineNotify_Create(hwnd);
    if (g_notify == NULL) {
        return FALSE;
    }

    hr = CoCreateInstance(
        &CLSID_MFMediaEngineClassFactory,
        NULL,
        CLSCTX_INPROC_SERVER,
        &IID_IMFMediaEngineClassFactory,
        (void **)&factory);
    if (FAILED(hr) || factory == NULL) {
        return FALSE;
    }

    hr = MFCreateAttributes(&attrs, 2);
    if (SUCCEEDED(hr) && attrs != NULL) {
        hr = attrs->lpVtbl->SetUINT64(
            attrs, &MF_MEDIA_ENGINE_PLAYBACK_HWND, (UINT64)(UINT_PTR)hwnd);
    }
    if (SUCCEEDED(hr) && attrs != NULL) {
        hr = attrs->lpVtbl->SetUnknown(
            attrs, &MF_MEDIA_ENGINE_CALLBACK, (IUnknown *)g_notify);
    }
    if (SUCCEEDED(hr)) {
        hr = factory->lpVtbl->CreateInstance(
            factory, 0, attrs, &g_engine);
    }

    if (attrs != NULL) {
        attrs->lpVtbl->Release(attrs);
    }
    factory->lpVtbl->Release(factory);

    if (FAILED(hr) || g_engine == NULL) {
        return FALSE;
    }

    g_engine->lpVtbl->SetVolume(g_engine, 1.0);
    g_engine->lpVtbl->SetMuted(g_engine, FALSE);
    g_engine->lpVtbl->SetLoop(g_engine, FALSE);

    /* Convert local filesystem path to file:/// URI for broader MF driver compatibility. */
    hr = UrlCreateFromPathW(videoPath, urlBuf, &urlLen, 0);
    if (SUCCEEDED(hr)) {
        sourceUrl = urlBuf;
    }

    bstrUrl = SysAllocString(sourceUrl);
    if (bstrUrl == NULL) {
        return FALSE;
    }

    hr = g_engine->lpVtbl->SetSource(g_engine, bstrUrl);
    SysFreeString(bstrUrl);
    if (FAILED(hr)) {
        return FALSE;
    }

    hr = g_engine->lpVtbl->Load(g_engine);
    if (FAILED(hr)) {
        return FALSE;
    }

    hr = g_engine->lpVtbl->Play(g_engine);
    if (FAILED(hr)) {
        /* Some drivers reject Play() before CANPLAY; retry on CANPLAY event. */
        return TRUE;
    }

    return TRUE;
}

static void HandleMediaEvent(HWND hwnd, DWORD event)
{
    switch (event) {
        case MF_MEDIA_ENGINE_EVENT_CANPLAY:
            if (g_engine != NULL && !g_startedPlaying) {
                g_engine->lpVtbl->Play(g_engine);
            }
            break;

        case MF_MEDIA_ENGINE_EVENT_PLAYING:
            g_startedPlaying = TRUE;
            KillTimer(hwnd, IDT_LOAD_WATCHDOG);
            break;

        case MF_MEDIA_ENGINE_EVENT_ENDED:
            KillTimer(hwnd, IDT_LOAD_WATCHDOG);
            KillTimer(hwnd, IDT_ERROR_CLOSE);
            NotifyPlaybackDone();
            break;

        case MF_MEDIA_ENGINE_EVENT_ERROR:
            ScheduleErrorClose(hwnd);
            break;

        default:
            break;
    }
}

/* -------------------------------------------------------------------------
 * Video Window Procedure
 * ------------------------------------------------------------------------- */
static LRESULT CALLBACK VideoWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
        case WM_CLOSE:
            if (g_playbackActive) {
                return 0; /* Block closing during playback */
            }
            break;

        case WM_SYSCOMMAND:
            if (g_playbackActive && (wParam & 0xFFF0) == SC_CLOSE) {
                return 0; /* Disable SC_CLOSE during playback */
            }
            break;

        case WM_NCHITTEST:
            return HTCLIENT; /* Prevent dragging or resizing */

        case WM_SETCURSOR:
            if (g_playbackActive) {
                SetCursor(NULL);
                return TRUE;
            }
            break;

        case WM_ACTIVATEAPP:
            if (wParam && g_playbackActive) {
                SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                             SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
                SetForegroundWindow(hwnd);
            }
            break;

        case WM_ERASEBKGND: {
            HDC hdc = (HDC)wParam;
            RECT rc;
            GetClientRect(hwnd, &rc);
            FillRect(hdc, &rc, (HBRUSH)GetStockObject(BLACK_BRUSH));
            return 1;
        }

        case WM_TIMER:
            if (wParam == IDT_TOPMOST_RETRY) {
                if (g_playbackActive && g_topmostRetries < TOPMOST_MAX_RETRIES) {
                    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                                 SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
                    SetForegroundWindow(hwnd);
                    g_topmostRetries++;
                }
                if (g_topmostRetries >= TOPMOST_MAX_RETRIES) {
                    KillTimer(hwnd, IDT_TOPMOST_RETRY);
                }
                return 0;
            }
            if (wParam == IDT_ERROR_CLOSE || wParam == IDT_LOAD_WATCHDOG) {
                KillTimer(hwnd, wParam);
                NotifyPlaybackDone();
                return 0;
            }
            break;

        case WM_APP_MF_EVENT:
            HandleMediaEvent(hwnd, (DWORD)wParam);
            return 0;

        default:
            break;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

/* -------------------------------------------------------------------------
 * Public API
 * ------------------------------------------------------------------------- */
BOOL Player_Start(HWND ownerHwnd, const WCHAR *videoPath, HINSTANCE hInstance)
{
    WNDCLASSEXW wc;
    int screenW;
    int screenH;

    if (g_playbackActive) {
        return TRUE;
    }

    g_ownerHwnd = ownerHwnd;
    g_donePosted = FALSE;
    g_startedPlaying = FALSE;
    g_topmostRetries = 0;

    if (!g_classRegistered) {
        ZeroMemory(&wc, sizeof(wc));
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = VideoWndProc;
        wc.hInstance = hInstance;
        wc.lpszClassName = VIDEO_WINDOW_CLASS;
        wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
        wc.hCursor = NULL;

        if (RegisterClassExW(&wc) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            return FALSE;
        }
        g_classRegistered = TRUE;
    }

    screenW = GetSystemMetrics(SM_CXSCREEN);
    screenH = GetSystemMetrics(SM_CYSCREEN);

    g_videoHwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        VIDEO_WINDOW_CLASS,
        L"",
        WS_POPUP,
        0, 0, screenW, screenH,
        NULL,
        NULL,
        hInstance,
        NULL);
    if (g_videoHwnd == NULL) {
        return FALSE;
    }

    g_playbackActive = TRUE;
    HideSystemCursor();

    ShowWindow(g_videoHwnd, SW_SHOW);
    UpdateWindow(g_videoHwnd);
    ForceForegroundAndTopmost(g_videoHwnd);

    /* Repeat HWND_TOPMOST 3x at 200 ms intervals to win against borderless games */
    SetTimer(g_videoHwnd, IDT_TOPMOST_RETRY, TOPMOST_RETRY_MS, NULL);

    /* Safety watchdog if media fails to start playing without raising ERROR */
    SetTimer(g_videoHwnd, IDT_LOAD_WATCHDOG, LOAD_WATCHDOG_MS, NULL);

    if (!InitMediaEngine(g_videoHwnd, videoPath)) {
        ScheduleErrorClose(g_videoHwnd);
    }

    return TRUE;
}

void Player_Stop(void)
{
    g_playbackActive = FALSE;

    if (g_notify != NULL) {
        g_notify->targetHwnd = NULL;
    }

    if (g_videoHwnd != NULL) {
        KillTimer(g_videoHwnd, IDT_TOPMOST_RETRY);
        KillTimer(g_videoHwnd, IDT_ERROR_CLOSE);
        KillTimer(g_videoHwnd, IDT_LOAD_WATCHDOG);
    }

    if (g_engine != NULL) {
        g_engine->lpVtbl->Shutdown(g_engine);
        g_engine->lpVtbl->Release(g_engine);
        g_engine = NULL;
    }

    if (g_notify != NULL) {
        g_notify->lpVtbl->Release((IMFMediaEngineNotify *)g_notify);
        g_notify = NULL;
    }

    if (g_mfStarted) {
        MFShutdown();
        g_mfStarted = FALSE;
    }

    if (g_videoHwnd != NULL) {
        DestroyWindow(g_videoHwnd);
        g_videoHwnd = NULL;
    }

    RestoreSystemCursor();
    g_ownerHwnd = NULL;
}

BOOL Player_IsPlaying(void)
{
    return g_playbackActive;
}
