#include "flyout.hpp"
#include "tracker.hpp"

#include <shellapi.h>
#include <wtsapi32.h>

namespace {
constexpr wchar_t kHostClass[] = L"QuietTimeTrayHost";
constexpr UINT WM_TRAYICON = WM_APP + 1;
constexpr UINT ID_TRAY_ICON = 1001;

constexpr UINT ID_MENU_TOGGLE = 2001;
constexpr UINT ID_MENU_OPEN_DATA = 2002;
constexpr UINT ID_MENU_EXIT = 2003;

struct AppContext {
    ScreenTimeTracker tracker;
    FlyoutWindow flyout;
    NOTIFYICONDATAW nid{};
    HPOWERNOTIFY powerNotify = nullptr;

    AppContext() : flyout(tracker) {}
};

void EnableEfficiencyMode() {
    PROCESS_POWER_THROTTLING_STATE state{};
    state.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    state.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
    state.StateMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
    SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &state, sizeof(state));
    SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
}

void UpdateTrayTooltip(AppContext* ctx) {
    if (!ctx) return;
    wcscpy_s(ctx->nid.szTip,
        ctx->tracker.IsMeasuring()
            ? L"QuietTime — Measuring (Click to view)"
            : L"QuietTime — Not Measuring (Paused)");
    Shell_NotifyIconW(NIM_MODIFY, &ctx->nid);
}

LRESULT CALLBACK HostWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<AppContext*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        ctx = reinterpret_cast<AppContext*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
        return TRUE;
    }

    if (!ctx) {
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    switch (msg) {
        case WM_TRAYICON:
            if (lParam == WM_LBUTTONUP) {
                ctx->flyout.ToggleVisible();
            } else if (lParam == WM_RBUTTONUP) {
                POINT pt{};
                GetCursorPos(&pt);
                HMENU menu = CreatePopupMenu();
                AppendMenuW(menu, MF_STRING, ID_MENU_TOGGLE,
                    ctx->tracker.IsMeasuring() ? L"Switch to Not Measuring (Pause)" : L"Switch to Measuring (Resume)");
                AppendMenuW(menu, MF_STRING, ID_MENU_OPEN_DATA, L"Open Usage Data Folder");
                AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(menu, MF_STRING, ID_MENU_EXIT, L"Exit QuietTime");

                SetForegroundWindow(hwnd);
                UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, nullptr);
                DestroyMenu(menu);

                if (cmd == ID_MENU_TOGGLE) {
                    ctx->tracker.SetMeasuring(!ctx->tracker.IsMeasuring());
                    UpdateTrayTooltip(ctx);
                } else if (cmd == ID_MENU_OPEN_DATA) {
                    ShellExecuteW(nullptr, L"open", ctx->tracker.GetDataDirectory().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                } else if (cmd == ID_MENU_EXIT) {
                    PostQuitMessage(0);
                }
            }
            return 0;

        case WM_WTSSESSION_CHANGE:
            if (wParam == WTS_SESSION_LOCK || wParam == WTS_SESSION_LOGOFF) {
                ctx->tracker.SetSystemPaused(true);
            } else if (wParam == WTS_SESSION_UNLOCK || wParam == WTS_SESSION_LOGON) {
                ctx->tracker.SetSystemPaused(false);
            }
            return 0;

        case WM_POWERBROADCAST:
            if (wParam == PBT_APMSUSPEND) {
                ctx->tracker.SetSystemPaused(true);
            } else if (wParam == PBT_APMRESUMEAUTOMATIC || wParam == PBT_APMRESUMESUSPEND) {
                ctx->tracker.SetSystemPaused(false);
            } else if (wParam == PBT_POWERSETTINGCHANGE && lParam != 0) {
                const auto* pbs = reinterpret_cast<const POWERBROADCAST_SETTING*>(lParam);
                if (IsEqualGUID(pbs->PowerSetting, GUID_CONSOLE_DISPLAY_STATE) && pbs->DataLength >= sizeof(DWORD)) {
                    DWORD state = *reinterpret_cast<const DWORD*>(pbs->Data);
                    ctx->tracker.SetSystemPaused(state == 0);
                }
            }
            return TRUE;

        case WM_DESTROY:
            Shell_NotifyIconW(NIM_DELETE, &ctx->nid);
            if (ctx->powerNotify) {
                UnregisterPowerSettingNotification(ctx->powerNotify);
            }
            WTSUnRegisterSessionNotification(hwnd);
            PostQuitMessage(0);
            return 0;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}
} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int) {
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\QuietTimeSingleInstanceMutex");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (mutex) CloseHandle(mutex);
        return 0;
    }

    EnableEfficiencyMode();

    AppContext ctx;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = HostWndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = kHostClass;
    RegisterClassExW(&wc);

    HWND hostHwnd = CreateWindowExW(
        0, kHostClass, L"QuietTimeHost", 0,
        0, 0, 0, 0, HWND_MESSAGE, nullptr, hInstance, &ctx);

    if (!hostHwnd) {
        if (mutex) CloseHandle(mutex);
        return 1;
    }

    // Register tray icon
    ctx.nid.cbSize = sizeof(ctx.nid);
    ctx.nid.hWnd = hostHwnd;
    ctx.nid.uID = ID_TRAY_ICON;
    ctx.nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    ctx.nid.uCallbackMessage = WM_TRAYICON;
    ctx.nid.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    UpdateTrayTooltip(&ctx);
    Shell_NotifyIconW(NIM_ADD, &ctx.nid);

    // Create flyout & hook toggle callback
    ctx.flyout.Create(hInstance, hostHwnd);
    FlyoutWindow::SetToggleCallback([](void* data) {
        UpdateTrayTooltip(static_cast<AppContext*>(data));
    }, &ctx);

    // Subscribe to lock/unlock and display-off power events
    WTSRegisterSessionNotification(hostHwnd, NOTIFY_FOR_THIS_SESSION);
    ctx.powerNotify = RegisterPowerSettingNotification(
        hostHwnd, &GUID_CONSOLE_DISPLAY_STATE, DEVICE_NOTIFY_WINDOW_HANDLE);

    // Start measuring immediately on launch
    ctx.tracker.SetMeasuring(false);
    ctx.tracker.SetMeasuring(true);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (mutex) CloseHandle(mutex);
    return static_cast<int>(msg.wParam);
}
