#pragma once

#include "tracker.hpp"
#include <windows.h>

class FlyoutWindow {
public:
    explicit FlyoutWindow(ScreenTimeTracker& tracker);
    ~FlyoutWindow();

    bool Create(HINSTANCE hInstance, HWND ownerHwnd);
    void ToggleVisible();
    void Hide();
    bool IsVisible() const;
    HWND GetHwnd() const { return m_hwnd; }

    static void SetToggleCallback(void (*cb)(void*), void* userData);

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    void Paint(HDC hdc);
    void PositionNearTaskbar();
    int Scale(int px) const;

    ScreenTimeTracker& m_tracker;
    HWND m_hwnd = nullptr;
    UINT m_dpi = 96;

    RECT m_toggleRect{};
    RECT m_resetRect{};
    RECT m_quitRect{};
};
