#include "flyout.hpp"

#include <dwmapi.h>
#include <algorithm>
#include <cstdio>

namespace {
constexpr wchar_t kFlyoutClass[] = L"QuietTimeFlyoutWindow";
constexpr int kFlyoutWidth = 340;
constexpr int kFlyoutHeight = 390;

void (*g_onToggleCallback)(void*) = nullptr;
void* g_onToggleUserData = nullptr;

std::wstring FormatDuration(uint64_t ms) {
    uint64_t totalSec = ms / 1000;
    uint64_t hours = totalSec / 3600;
    uint64_t mins = (totalSec % 3600) / 60;
    uint64_t secs = totalSec % 60;

    wchar_t buf[32]{};
    if (hours > 0) {
        swprintf_s(buf, L"%lluh %02llum", hours, mins);
    } else if (mins > 0) {
        swprintf_s(buf, L"%llum %02llus", mins, secs);
    } else {
        swprintf_s(buf, L"%llus", secs);
    }
    return buf;
}

void DrawRoundRect(HDC hdc, const RECT& r, int radius, COLORREF fill, COLORREF border) {
    HBRUSH brush = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ oldBrush = SelectObject(hdc, brush);
    HGDIOBJ oldPen = SelectObject(hdc, pen);
    RoundRect(hdc, r.left, r.top, r.right, r.bottom, radius, radius);
    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
    DeleteObject(brush);
    DeleteObject(pen);
}
} // namespace

void FlyoutWindow::SetToggleCallback(void (*cb)(void*), void* userData) {
    g_onToggleCallback = cb;
    g_onToggleUserData = userData;
}

FlyoutWindow::FlyoutWindow(ScreenTimeTracker& tracker) : m_tracker(tracker) {}

FlyoutWindow::~FlyoutWindow() {
    if (m_hwnd) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
}

bool FlyoutWindow::Create(HINSTANCE hInstance, HWND ownerHwnd) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = kFlyoutClass;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(RGB(32, 32, 32));
    RegisterClassExW(&wc);

    m_hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        kFlyoutClass,
        L"QuietTime",
        WS_POPUP,
        0, 0, kFlyoutWidth, kFlyoutHeight,
        ownerHwnd,
        nullptr,
        hInstance,
        this);

    if (!m_hwnd) {
        return false;
    }

    // Apply Windows 11 rounded corners and dark mode title/border attributes.
    BOOL dark = TRUE;
    DwmSetWindowAttribute(m_hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    DWORD cornerPref = 2 /* DWMWCP_ROUND */;
    DwmSetWindowAttribute(m_hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &cornerPref, sizeof(cornerPref));

    return true;
}

int FlyoutWindow::Scale(int px) const {
    return MulDiv(px, static_cast<int>(m_dpi), 96);
}

void FlyoutWindow::PositionNearTaskbar() {
    m_dpi = GetDpiForWindow(m_hwnd);
    int w = Scale(kFlyoutWidth);
    int h = Scale(kFlyoutHeight);

    RECT workArea{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
    int margin = Scale(12);

    int x = workArea.right - w - margin;
    int y = workArea.bottom - h - margin;
    SetWindowPos(m_hwnd, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE);
}

void FlyoutWindow::ToggleVisible() {
    if (!m_hwnd) return;
    if (IsVisible()) {
        Hide();
    } else {
        PositionNearTaskbar();
        ShowWindow(m_hwnd, SW_SHOW);
        SetForegroundWindow(m_hwnd);
        InvalidateRect(m_hwnd, nullptr, TRUE);
    }
}

void FlyoutWindow::Hide() {
    if (m_hwnd && IsVisible()) {
        ShowWindow(m_hwnd, SW_HIDE);
    }
}

bool FlyoutWindow::IsVisible() const {
    return m_hwnd && IsWindowVisible(m_hwnd);
}

LRESULT CALLBACK FlyoutWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    FlyoutWindow* self = reinterpret_cast<FlyoutWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<FlyoutWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        return TRUE;
    }

    if (!self) {
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    switch (msg) {
        case WM_ACTIVATE:
            if (LOWORD(wParam) == WA_INACTIVE) {
                self->Hide();
            }
            return 0;

        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) {
                self->Hide();
            }
            return 0;

        case WM_LBUTTONUP: {
            POINT pt{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
            if (PtInRect(&self->m_toggleRect, pt)) {
                self->m_tracker.SetMeasuring(!self->m_tracker.IsMeasuring());
                if (g_onToggleCallback) {
                    g_onToggleCallback(g_onToggleUserData);
                }
                InvalidateRect(hwnd, nullptr, TRUE);
            } else if (PtInRect(&self->m_resetRect, pt)) {
                self->m_tracker.ResetToday();
                InvalidateRect(hwnd, nullptr, TRUE);
            } else if (PtInRect(&self->m_quitRect, pt)) {
                PostQuitMessage(0);
            }
            return 0;
        }

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            self->Paint(hdc);
            EndPaint(hwnd, &ps);
            return 0;
        }
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void FlyoutWindow::Paint(HDC hdc) {
    RECT client{};
    GetClientRect(m_hwnd, &client);

    // Double-buffer to avoid flicker.
    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, client.right, client.bottom);
    HGDIOBJ oldBmp = SelectObject(memDC, bmp);

    HBRUSH bgBrush = CreateSolidBrush(RGB(32, 32, 32));
    FillRect(memDC, &client, bgBrush);
    DeleteObject(bgBrush);

    SetBkMode(memDC, TRANSPARENT);

    auto makeFont = [this](int ptSize, int weight) -> HFONT {
        return CreateFontW(
            -Scale(ptSize), 0, 0, 0, weight, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    };

    HFONT titleFont = makeFont(15, FW_SEMIBOLD);
    HFONT heroFont = makeFont(26, FW_BOLD);
    HFONT bodyFont = makeFont(13, FW_NORMAL);
    HFONT boldFont = makeFont(13, FW_SEMIBOLD);

    int pad = Scale(18);
    int width = client.right - pad * 2;

    // Header: App Name + Measure / Not Measure toggle pill
    SelectObject(memDC, titleFont);
    SetTextColor(memDC, RGB(243, 243, 243));
    RECT headerText{pad, pad, pad + width / 2, pad + Scale(28)};
    DrawTextW(memDC, L"QuietTime", -1, &headerText, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    bool measuring = m_tracker.IsMeasuring();
    m_toggleRect = {client.right - pad - Scale(130), pad, client.right - pad, pad + Scale(30)};
    COLORREF pillFill = measuring ? RGB(0, 120, 212) : RGB(62, 62, 66);
    COLORREF pillBorder = measuring ? RGB(76, 194, 255) : RGB(96, 96, 102);
    DrawRoundRect(memDC, m_toggleRect, Scale(14), pillFill, pillBorder);

    SelectObject(memDC, boldFont);
    SetTextColor(memDC, RGB(255, 255, 255));
    DrawTextW(memDC, measuring ? L"Measuring" : L"Not Measuring", -1, &m_toggleRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    // Total screen time card
    RECT totalCard{pad, pad + Scale(44), client.right - pad, pad + Scale(122)};
    DrawRoundRect(memDC, totalCard, Scale(10), RGB(43, 43, 43), RGB(60, 60, 60));

    SelectObject(memDC, bodyFont);
    SetTextColor(memDC, RGB(180, 180, 180));
    RECT subLabel{totalCard.left + Scale(14), totalCard.top + Scale(10), totalCard.right - Scale(14), totalCard.top + Scale(28)};
    DrawTextW(memDC, measuring ? L"Screen Time Today (0% CPU Hook)" : L"Tracking Paused (Not Measuring)", -1, &subLabel, DT_LEFT | DT_SINGLELINE);

    uint64_t totalMs = m_tracker.GetTodayTotalMs();
    SelectObject(memDC, heroFont);
    SetTextColor(memDC, RGB(255, 255, 255));
    RECT heroRect{totalCard.left + Scale(14), totalCard.top + Scale(32), totalCard.right - Scale(14), totalCard.bottom - Scale(10)};
    std::wstring totalStr = FormatDuration(totalMs);
    DrawTextW(memDC, totalStr.c_str(), -1, &heroRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    // Top Apps list
    int y = totalCard.bottom + Scale(16);
    SelectObject(memDC, boldFont);
    SetTextColor(memDC, RGB(210, 210, 210));
    RECT sectionRect{pad, y, client.right - pad, y + Scale(20)};
    DrawTextW(memDC, L"Top Apps Today", -1, &sectionRect, DT_LEFT | DT_SINGLELINE);
    y += Scale(26);

    auto snapshot = m_tracker.GetTodaySnapshot();
    size_t maxRows = std::min<size_t>(snapshot.size(), 5);
    if (maxRows == 0) {
        SelectObject(memDC, bodyFont);
        SetTextColor(memDC, RGB(150, 150, 150));
        RECT emptyRect{pad, y + Scale(12), client.right - pad, y + Scale(36)};
        DrawTextW(memDC, L"No activity recorded yet today.", -1, &emptyRect, DT_LEFT | DT_SINGLELINE);
    } else {
        uint64_t maxMs = std::max<uint64_t>(snapshot[0].milliseconds, 1);
        for (size_t i = 0; i < maxRows; ++i) {
            const auto& item = snapshot[i];
            RECT rowName{pad, y, client.right - pad - Scale(80), y + Scale(18)};
            RECT rowTime{client.right - pad - Scale(80), y, client.right - pad, y + Scale(18)};

            SelectObject(memDC, bodyFont);
            SetTextColor(memDC, RGB(235, 235, 235));
            DrawTextW(memDC, item.appName.c_str(), -1, &rowName, DT_LEFT | DT_END_ELLIPSIS | DT_SINGLELINE);

            SetTextColor(memDC, RGB(180, 180, 180));
            std::wstring dur = FormatDuration(item.milliseconds);
            DrawTextW(memDC, dur.c_str(), -1, &rowTime, DT_RIGHT | DT_SINGLELINE);

            // Progress bar
            int barTop = y + Scale(20);
            RECT barBg{pad, barTop, client.right - pad, barTop + Scale(5)};
            DrawRoundRect(memDC, barBg, Scale(4), RGB(52, 52, 55), RGB(52, 52, 55));

            int fillWidth = static_cast<int>((static_cast<double>(item.milliseconds) / static_cast<double>(maxMs)) * width);
            fillWidth = std::max(fillWidth, Scale(6));
            RECT barFill{pad, barTop, pad + fillWidth, barTop + Scale(5)};
            DrawRoundRect(memDC, barFill, Scale(4), RGB(76, 194, 255), RGB(76, 194, 255));

            y += Scale(34);
        }
    }

    // Footer buttons: Reset Today | Quit
    int btnH = Scale(30);
    int btnY = client.bottom - pad - btnH;
    m_resetRect = {pad, btnY, pad + Scale(110), btnY + btnH};
    m_quitRect = {client.right - pad - Scale(80), btnY, client.right - pad, btnY + btnH};

    DrawRoundRect(memDC, m_resetRect, Scale(8), RGB(48, 48, 52), RGB(70, 70, 74));
    DrawRoundRect(memDC, m_quitRect, Scale(8), RGB(48, 48, 52), RGB(70, 70, 74));

    SelectObject(memDC, bodyFont);
    SetTextColor(memDC, RGB(230, 230, 230));
    DrawTextW(memDC, L"Reset Today", -1, &m_resetRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    DrawTextW(memDC, L"Quit", -1, &m_quitRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    BitBlt(hdc, 0, 0, client.right, client.bottom, memDC, 0, 0, SRCCOPY);

    DeleteObject(titleFont);
    DeleteObject(heroFont);
    DeleteObject(bodyFont);
    DeleteObject(boldFont);
    SelectObject(memDC, oldBmp);
    DeleteObject(bmp);
    DeleteDC(memDC);
}
