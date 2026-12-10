#pragma once

#include <windows.h>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

struct AppUsageEntry {
    std::wstring appName;
    uint64_t milliseconds = 0;
};

class ScreenTimeTracker {
public:
    ScreenTimeTracker();
    ~ScreenTimeTracker();

    // Enables or disables measurement ("Measure" vs "Not Measure").
    // When disabled, the WinEventHook is unregistered so CPU usage is 0%.
    void SetMeasuring(bool enabled);
    bool IsMeasuring() const { return m_measuring; }

    // Called on OS lock/sleep/display-off without changing the user's Measure preference.
    void SetSystemPaused(bool paused);
    bool IsSystemPaused() const { return m_systemPaused; }

    // Event callback invoked when the foreground window changes.
    void OnForegroundChanged(HWND hwnd);

    // Flushes current elapsed time and returns a snapshot sorted by usage descending.
    std::vector<AppUsageEntry> GetTodaySnapshot();
    uint64_t GetTodayTotalMs();

    // Resets today's recorded counters.
    void ResetToday();

    // Persists today's counters to %LOCALAPPDATA%\QuietTime\usage_YYYY-MM-DD.tsv.
    void FlushToDisk();

    std::wstring GetDataDirectory() const;

private:
    void InstallHook();
    void UninstallHook();
    void CommitCurrentSlice(uint64_t nowTick);
    void CheckDayRollover();
    void LoadTodayFromDisk();
    static std::wstring GetCurrentDateString();
    static std::wstring ResolveProcessName(HWND hwnd);

    HWINEVENTHOOK m_hook = nullptr;
    bool m_measuring = true;
    bool m_systemPaused = false;

    std::wstring m_currentDate;
    std::wstring m_activeApp;
    uint64_t m_sliceStartTick = 0;

    std::unordered_map<std::wstring, uint64_t> m_appTotalsMs;
};
