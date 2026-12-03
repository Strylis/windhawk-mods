// ==WindhawkMod==
// @id              windows-motion-plus
// @name            Windows Motion+
// @description     Windows 11 Liquid Glass animations
// @version         1.0.3
// @author          Custom
// @include         explorer.exe
// ==/WindhawkMod==

// ==WindhawkModSettings==
/*
- taskbarEnabled: true
  $name: Taskbar animations
- startMenuEnabled: true
  $name: Start Menu animations
- duration: 220
  $name: Animation duration (80-600 ms)
- effect: 1
  $name: Animation effect
  $options:
  - 0: Fade
  - 1: Fade + Slide
  - 2: Slide
*/
// ==/WindhawkModSettings==

#include <windows.h>
#include <cwchar>

// --------------------------------------------------
// GLOBAL SETTINGS
// --------------------------------------------------

static HANDLE g_thread = nullptr;
static HANDLE g_readyEvent = nullptr;

static DWORD g_threadId = 0;

static HWINEVENTHOOK g_showHook = nullptr;
static HWINEVENTHOOK g_hideHook = nullptr;

static volatile LONG g_running = 1;
static volatile LONG g_taskbarEnabled = 1;
static volatile LONG g_startMenuEnabled = 1;
static volatile LONG g_duration = 220;
static volatile LONG g_effect = 1;

static const wchar_t* PROP_ANIMATED =
    L"WindowsMotionPlus_Animated";

// --------------------------------------------------
// SETTINGS
// --------------------------------------------------

void LoadSettings() {

    InterlockedExchange(
        &g_taskbarEnabled,
        Wh_GetIntSetting(L"taskbarEnabled") ? 1 : 0
    );

    InterlockedExchange(
        &g_startMenuEnabled,
        Wh_GetIntSetting(L"startMenuEnabled") ? 1 : 0
    );

    int duration = Wh_GetIntSetting(L"duration");

    if (duration < 80)
        duration = 80;

    if (duration > 600)
        duration = 600;

    int effect = Wh_GetIntSetting(L"effect");

    if (effect < 0 || effect > 2)
        effect = 1;

    InterlockedExchange(&g_duration, duration);
    InterlockedExchange(&g_effect, effect);
}

// --------------------------------------------------
// WINDOW DETECTION
// --------------------------------------------------

bool IsTaskbarWindow(HWND hwnd) {

    wchar_t className[128] = {};

    GetClassNameW(
        hwnd,
        className,
        ARRAYSIZE(className)
    );

    return
        wcscmp(className, L"Shell_TrayWnd") == 0 ||
        wcscmp(className, L"Shell_SecondaryTrayWnd") == 0;
}

bool IsStartMenuProcess(DWORD pid) {

    HANDLE process = OpenProcess(
        PROCESS_QUERY_LIMITED_INFORMATION,
        FALSE,
        pid
    );

    if (!process)
        return false;

    wchar_t path[MAX_PATH] = {};
    DWORD size = MAX_PATH;

    bool result = false;

    if (QueryFullProcessImageNameW(
            process,
            0,
            path,
            &size
        )) {

        const wchar_t* filename =
            wcsrchr(path, L'\\');

        filename = filename
            ? filename + 1
            : path;

        result = (
            _wcsicmp(
                filename,
                L"StartMenuExperienceHost.exe"
            ) == 0
        );
    }

    CloseHandle(process);

    return result;
}

bool IsStartMenuWindow(HWND hwnd) {

    wchar_t className[128] = {};

    GetClassNameW(
        hwnd,
        className,
        ARRAYSIZE(className)
    );

    return
        wcscmp(
            className,
            L"Windows.UI.Core.CoreWindow"
        ) == 0 ||

        wcscmp(
            className,
            L"XamlExplorerHostIslandWindow"
        ) == 0 ||

        wcscmp(
            className,
            L"ApplicationFrameWindow"
        ) == 0;
}

// --------------------------------------------------
// ANIMATION ENGINE
// --------------------------------------------------

void AnimateWindowIn(HWND hwnd) {

    if (!IsWindow(hwnd))
        return;

    if (!IsWindowVisible(hwnd))
        return;

    if (GetPropW(hwnd, PROP_ANIMATED))
        return;

    SetPropW(
        hwnd,
        PROP_ANIMATED,
        reinterpret_cast<HANDLE>(1)
    );

    int duration = InterlockedCompareExchange(
        &g_duration,
        0,
        0
    );

    int effect = InterlockedCompareExchange(
        &g_effect,
        0,
        0
    );

    DWORD flags = AW_ACTIVATE;

    switch (effect) {

        case 0:
            flags |= AW_BLEND;
            break;

        case 1:
            flags |= AW_BLEND |
                     AW_SLIDE |
                     AW_VER_POSITIVE;
            break;

        case 2:
            flags |= AW_SLIDE |
                     AW_VER_POSITIVE;
            break;
    }

    if (!AnimateWindow(
            hwnd,
            static_cast<DWORD>(duration),
            flags
        )) {

        RemovePropW(hwnd, PROP_ANIMATED);
    }
}

// --------------------------------------------------
// WINDOWS EVENT CALLBACK
// --------------------------------------------------

void CALLBACK WinEventProc(
    HWINEVENTHOOK hook,
    DWORD event,
    HWND hwnd,
    LONG idObject,
    LONG idChild,
    DWORD eventThread,
    DWORD eventTime
) {

    if (!hwnd)
        return;

    if (idObject != OBJID_WINDOW ||
        idChild != CHILDID_SELF)
        return;

    if (event == EVENT_OBJECT_HIDE) {

        RemovePropW(hwnd, PROP_ANIMATED);
        return;
    }

    if (event != EVENT_OBJECT_SHOW)
        return;

    if (!IsWindow(hwnd))
        return;

    DWORD pid = 0;

    GetWindowThreadProcessId(hwnd, &pid);

    if (!pid)
        return;

    // TASKBAR

    if (pid == GetCurrentProcessId()) {

        if (InterlockedCompareExchange(
                &g_taskbarEnabled, 0, 0
            ) &&
            IsTaskbarWindow(hwnd)) {

            AnimateWindowIn(hwnd);
        }

        return;
    }

    // START MENU

    if (InterlockedCompareExchange(
            &g_startMenuEnabled, 0, 0
        ) &&
        IsStartMenuProcess(pid) &&
        IsStartMenuWindow(hwnd)) {

        AnimateWindowIn(hwnd);
    }
}

// --------------------------------------------------
// EVENT MONITOR THREAD
// --------------------------------------------------

DWORD WINAPI AnimationThread(LPVOID) {

    g_threadId = GetCurrentThreadId();

    PeekMessageW(
        nullptr,
        nullptr,
        0,
        0,
        PM_NOREMOVE
    );

    g_showHook = SetWinEventHook(
        EVENT_OBJECT_SHOW,
        EVENT_OBJECT_SHOW,
        nullptr,
        WinEventProc,
        0,
        0,
        WINEVENT_OUTOFCONTEXT
    );

    g_hideHook = SetWinEventHook(
        EVENT_OBJECT_HIDE,
        EVENT_OBJECT_HIDE,
        nullptr,
        WinEventProc,
        0,
        0,
        WINEVENT_OUTOFCONTEXT
    );

    SetEvent(g_readyEvent);

    if (!g_showHook || !g_hideHook) {

        Wh_Log(
            L"Windows Motion+: Failed to install event hooks."
        );

        return 1;
    }

    Wh_Log(
        L"Windows Motion+: Animation engine started."
    );

    MSG msg;

    while (
        InterlockedCompareExchange(
            &g_running, 0, 0
        ) &&
        GetMessageW(
            &msg,
            nullptr,
            0,
            0
        ) > 0
    ) {

        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (g_showHook) {

        UnhookWinEvent(g_showHook);
        g_showHook = nullptr;
    }

    if (g_hideHook) {

        UnhookWinEvent(g_hideHook);
        g_hideHook = nullptr;
    }

    return 0;
}

// --------------------------------------------------
// WINDHAWK INITIALIZATION
// --------------------------------------------------

BOOL Wh_ModInit() {

    Wh_Log(
        L"Windows Motion+: Initializing..."
    );

    LoadSettings();

    InterlockedExchange(&g_running, 1);

    g_readyEvent = CreateEventW(
        nullptr,
        TRUE,
        FALSE,
        nullptr
    );

    if (!g_readyEvent)
        return FALSE;

    g_thread = CreateThread(
        nullptr,
        0,
        AnimationThread,
        nullptr,
        0,
        nullptr
    );

    if (!g_thread) {

        CloseHandle(g_readyEvent);
        g_readyEvent = nullptr;

        return FALSE;
    }

    WaitForSingleObject(
        g_readyEvent,
        5000
    );

    if (!g_showHook || !g_hideHook) {

        InterlockedExchange(&g_running, 0);

        PostThreadMessageW(
            g_threadId,
            WM_QUIT,
            0,
            0
        );

        WaitForSingleObject(g_thread, 3000);

        CloseHandle(g_thread);
        CloseHandle(g_readyEvent);

        g_thread = nullptr;
        g_readyEvent = nullptr;

        return FALSE;
    }

    Wh_Log(
        L"Windows Motion+: Successfully initialized."
    );

    return TRUE;
}

// --------------------------------------------------
// SETTINGS CHANGED
// --------------------------------------------------

void Wh_ModSettingsChanged() {

    LoadSettings();

    Wh_Log(
        L"Windows Motion+: Settings updated."
    );
}

// --------------------------------------------------
// WINDHAWK SHUTDOWN
// --------------------------------------------------

void Wh_ModUninit() {

    Wh_Log(
        L"Windows Motion+: Shutting down..."
    );

    InterlockedExchange(&g_running, 0);

    if (g_thread && g_threadId) {

        PostThreadMessageW(
            g_threadId,
            WM_QUIT,
            0,
            0
        );

        WaitForSingleObject(
            g_thread,
            3000
        );

        CloseHandle(g_thread);
        g_thread = nullptr;
    }

    if (g_readyEvent) {

        CloseHandle(g_readyEvent);
        g_readyEvent = nullptr;
    }

    Wh_Log(
        L"Windows Motion+: Stopped."
    );
}
