#ifndef WDV_HOOKS_H
#define WDV_HOOKS_H

#include <windows.h>

/* Set to 1 to also call BlockInput(TRUE/FALSE) around playback.
 * Note: BlockInput requires appropriate privilege (usually elevated) to take effect.
 * Default is 0 (disabled). */
#ifndef USE_BLOCKINPUT
#define USE_BLOCKINPUT 0
#endif

/* Installs global low-level keyboard and mouse hooks on the calling thread.
 * All keyboard/mouse events are swallowed until Hooks_Remove() is called.
 * Returns TRUE if at least the hooks were attempted and active. */
BOOL Hooks_Install(HINSTANCE hInstance);

/* Removes active low-level hooks and restores BlockInput if enabled.
 * Safe to call multiple times (idempotent). */
void Hooks_Remove(void);

/* Returns TRUE while hooks are currently active. */
BOOL Hooks_IsActive(void);

#endif /* WDV_HOOKS_H */
