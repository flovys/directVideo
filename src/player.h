#ifndef WDV_PLAYER_H
#define WDV_PLAYER_H

#include <windows.h>

/* Message posted to ownerHwnd when playback finishes or errors out after timeout. */
#define WM_APP_PLAYBACK_DONE (WM_APP + 1)

/* Creates the fullscreen topmost borderless window and starts Media Foundation
 * playback of videoPath (once, full volume, unmuted, cursor hidden).
 * Posts WM_APP_PLAYBACK_DONE to ownerHwnd when complete or after error timeout.
 * Returns TRUE if the video window was created and playback/fallback timer started. */
BOOL Player_Start(HWND ownerHwnd, const WCHAR *videoPath, HINSTANCE hInstance);

/* Stops playback, releases Media Foundation resources, restores the cursor,
 * and destroys the fullscreen video window. Safe to call multiple times. */
void Player_Stop(void);

/* Returns TRUE if the video window is currently active. */
BOOL Player_IsPlaying(void);

#endif /* WDV_PLAYER_H */
