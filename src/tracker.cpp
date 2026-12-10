#include "tracker.hpp"

#include <shlobj.h>
#include <shlwapi.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace {
ScreenTimeTracker* g_trackerInstance = nullptr;

void CALLBACK WinEventProc(
    HWINEVENTHOOK,
    DWORD event,
    HWND hwnd,
    LONG idObject,
    LONG idChild,
    DWORD,
    DWORD) {
    if (event == EVENT_SYSTEM_FOREGROUND &&
        idObject == OBJID_WINDOW &&
        idChild == CHILDID_SELF &&
        g_trackerInstance != nullptr) {
        g_trackerInstance->OnForegroundChanged(hwnd);
    }
}
} // namespace

ScreenTimeTracker::ScreenTimeTracker() {
    g_trackerInstance = this;
    m_currentDate = GetCurrentDateString();
    LoadTodayFromDisk();
}

ScreenTimeTracker::~ScreenTimeTracker() {
    CommitCurrentSlice(GetTickCount64());
    UninstallHook();
    FlushToDisk();
    if (g_trackerInstance == this) {
        g_trackerInstance = nullptr;
    }
}

void ScreenTimeTracker::SetMeasuring(bool enabled) {
    if (m_measuring == enabled) {
        return;
    }

    uint64_t now = GetTickCount64();
    if (!enabled) {
        CommitCurrentSlice(now);
        m_activeApp.clear();
        m_measuring = false;
        UninstallHook();
        FlushToDisk();
    } else {
        m_measuring = true;
        if (!m_systemPaused) {
            InstallHook();
            OnForegroundChanged(GetForegroundWindow());
        }
    }
}

void ScreenTimeTracker::SetSystemPaused(bool paused) {
    if (m_systemPaused == paused) {
        return;
    }

    uint64_t now = GetTickCount64();
    if (paused) {
        CommitCurrentSlice(now);
        m_activeApp.clear();
        m_systemPaused = true;
        UninstallHook();
        FlushToDisk();
    } else {
        m_systemPaused = false;
        if (m_measuring) {
            InstallHook();
            OnForegroundChanged(GetForegroundWindow());
        }
    }
}

void ScreenTimeTracker::InstallHook() {
    if (m_hook == nullptr) {
        m_hook = SetWinEventHook(
            EVENT_SYSTEM_FOREGROUND,
            EVENT_SYSTEM_FOREGROUND,
            nullptr,
            WinEventProc,
            0,
            0,
            WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    }
}

void ScreenTimeTracker::UninstallHook() {
    if (m_hook != nullptr) {
        UnhookWinEvent(m_hook);
        m_hook = nullptr;
    }
}

void ScreenTimeTracker::OnForegroundChanged(HWND hwnd) {
    if (!m_measuring || m_systemPaused) {
        return;
    }

    CheckDayRollover();
    uint64_t now = GetTickCount64();
    CommitCurrentSlice(now);

    if (hwnd != nullptr && IsWindow(hwnd)) {
        m_activeApp = ResolveProcessName(hwnd);
        m_sliceStartTick = now;
    } else {
        m_activeApp.clear();
    }
}

void ScreenTimeTracker::CommitCurrentSlice(uint64_t nowTick) {
    if (m_activeApp.empty() || m_sliceStartTick == 0 || nowTick <= m_sliceStartTick) {
        return;
    }
    uint64_t elapsed = nowTick - m_sliceStartTick;
    m_appTotalsMs[m_activeApp] += elapsed;
    m_sliceStartTick = nowTick;
}

void ScreenTimeTracker::CheckDayRollover() {
    std::wstring today = GetCurrentDateString();
    if (today != m_currentDate) {
        CommitCurrentSlice(GetTickCount64());
        FlushToDisk();
        m_appTotalsMs.clear();
        m_currentDate = today;
        m_sliceStartTick = GetTickCount64();
    }
}

std::vector<AppUsageEntry> ScreenTimeTracker::GetTodaySnapshot() {
    CheckDayRollover();
    if (m_measuring && !m_systemPaused) {
        CommitCurrentSlice(GetTickCount64());
    }

    std::vector<AppUsageEntry> entries;
    entries.reserve(m_appTotalsMs.size());
    for (const auto& [name, ms] : m_appTotalsMs) {
        if (ms >= 1000) {
            entries.push_back({name, ms});
        }
    }

    std::sort(entries.begin(), entries.end(), [](const AppUsageEntry& a, const AppUsageEntry& b) {
        return a.milliseconds > b.milliseconds;
    });
    return entries;
}

uint64_t ScreenTimeTracker::GetTodayTotalMs() {
    CheckDayRollover();
    if (m_measuring && !m_systemPaused) {
        CommitCurrentSlice(GetTickCount64());
    }
    uint64_t total = 0;
    for (const auto& [_, ms] : m_appTotalsMs) {
        total += ms;
    }
    return total;
}

void ScreenTimeTracker::ResetToday() {
    m_appTotalsMs.clear();
    m_sliceStartTick = (m_measuring && !m_systemPaused) ? GetTickCount64() : 0;
    FlushToDisk();
}

std::wstring ScreenTimeTracker::GetDataDirectory() const {
    PWSTR localAppData = nullptr;
    std::wstring baseDir = L".";
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData)) && localAppData) {
        baseDir = localAppData;
        CoTaskMemFree(localAppData);
    }
    std::filesystem::path dir = std::filesystem::path(baseDir) / L"QuietTime";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir.wstring();
}

void ScreenTimeTracker::FlushToDisk() {
    std::filesystem::path filePath = std::filesystem::path(GetDataDirectory()) / (L"usage_" + m_currentDate + L".tsv");
    std::wofstream out(filePath, std::ios::trunc);
    if (!out.is_open()) {
        return;
    }
    for (const auto& [name, ms] : m_appTotalsMs) {
        out << name << L"\t" << ms << L"\n";
    }
}

void ScreenTimeTracker::LoadTodayFromDisk() {
    std::filesystem::path filePath = std::filesystem::path(GetDataDirectory()) / (L"usage_" + m_currentDate + L".tsv");
    std::wifstream in(filePath);
    if (!in.is_open()) {
        return;
    }
    std::wstring line;
    while (std::getline(in, line)) {
        size_t tab = line.find(L'\t');
        if (tab == std::wstring::npos) continue;
        std::wstring app = line.substr(0, tab);
        uint64_t ms = _wcstoui64(line.substr(tab + 1).c_str(), nullptr, 10);
        if (!app.empty() && ms > 0) {
            m_appTotalsMs[app] = ms;
        }
    }
}

std::wstring ScreenTimeTracker::GetCurrentDateString() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t buf[16]{};
    swprintf_s(buf, L"%04u-%02u-%02u", st.wYear, st.wMonth, st.wDay);
    return buf;
}

std::wstring ScreenTimeTracker::ResolveProcessName(HWND hwnd) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == 0) {
        return L"System";
    }

    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc) {
        return L"System";
    }

    wchar_t path[MAX_PATH]{};
    DWORD size = MAX_PATH;
    std::wstring name = L"Unknown";
    if (QueryFullProcessImageNameW(proc, 0, path, &size)) {
        const wchar_t* fileName = PathFindFileNameW(path);
        if (fileName && *fileName) {
            name = fileName;
            // Strip .exe suffix for cleaner display
            if (name.size() > 4 && _wcsicmp(name.c_str() + name.size() - 4, L".exe") == 0) {
                name.resize(name.size() - 4);
            }
        }
    }
    CloseHandle(proc);
    return name;
}
