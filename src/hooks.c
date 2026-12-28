#include "hooks.h"

static HHOOK g_kbHook = NULL;
static HHOOK g_mouseHook = NULL;
static BOOL g_hooksActive = FALSE;

static LRESULT CALLBACK KeyboardLLProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode >= 0 && g_hooksActive) {
        return 1; /* Swallow all keyboard input */
    }
    return CallNextHookEx(g_kbHook, nCode, wParam, lParam);
}

static LRESULT CALLBACK MouseLLProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode >= 0 && g_hooksActive) {
        return 1; /* Swallow all mouse movement, clicks, and wheel events */
    }
    return CallNextHookEx(g_mouseHook, nCode, wParam, lParam);
}

BOOL Hooks_Install(HINSTANCE hInstance) {
    if (g_hooksActive) {
        return TRUE;
    }

    g_hooksActive = TRUE;

    g_kbHook = SetWindowsHookExW(WH_KEYBOARD_LL, KeyboardLLProc, hInstance, 0);
    g_mouseHook = SetWindowsHookExW(WH_MOUSE_LL, MouseLLProc, hInstance, 0);

#if USE_BLOCKINPUT
    BlockInput(TRUE);
#endif

    if (g_kbHook == NULL && g_mouseHook == NULL) {
#if USE_BLOCKINPUT
        BlockInput(FALSE);
#endif
        g_hooksActive = FALSE;
        return FALSE;
    }

    return TRUE;
}

void Hooks_Remove(void) {
    g_hooksActive = FALSE;

    if (g_kbHook != NULL) {
        UnhookWindowsHookEx(g_kbHook);
        g_kbHook = NULL;
    }

    if (g_mouseHook != NULL) {
        UnhookWindowsHookEx(g_mouseHook);
        g_mouseHook = NULL;
    }

#if USE_BLOCKINPUT
    BlockInput(FALSE);
#endif
}

BOOL Hooks_IsActive(void) {
    return g_hooksActive;
}
