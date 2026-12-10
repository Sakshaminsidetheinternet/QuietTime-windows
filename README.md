# QuietTime for Windows

A lightweight, native Windows screen-time tracker built with **C++20 and the Win32 API**. QuietTime runs from the system tray, records which application is in the foreground, and stores daily usage totals locally.

> **Windows Quick Settings note:** Windows does not provide a supported public API for third-party apps to add custom tiles to the built-in `Win + A` Quick Settings panel. QuietTime instead opens its own compact, rounded flyout from the notification-area (system-tray) icon.

## Features

- **System-tray interface** — open the QuietTime flyout from the notification-area icon.
- **Measure / Not Measure control** — pause or resume tracking from the flyout or tray context menu.
- **Event-driven tracking** — listens for foreground-window changes with `SetWinEventHook(EVENT_SYSTEM_FOREGROUND)` rather than polling on a timer.
- **Automatic system pause** — responds to session lock/unlock notifications and console display power-state changes.
- **Windows power throttling hint** — the application opts into execution-speed throttling (EcoQoS-related process power throttling) where supported by the implementation.
- **Daily local records** — application totals are stored as tab-separated text files under `%LOCALAPPDATA%\QuietTime`.
- **No account or cloud service** — the included implementation writes usage data locally and does not include a telemetry or sync service.

## How tracking works

QuietTime observes the foreground window and resolves its owning process name. When the foreground application changes, it closes the previous time slice and adds the elapsed duration to that process's daily total. The tracker persists the totals when tracking is paused, the system pauses tracking, the date rolls over, or the application exits.

The data directory is:

```text
%LOCALAPPDATA%\QuietTime\
```

Daily files use this naming format:

```text
usage_YYYY-MM-DD.tsv
```

Each line contains an application/process name, a tab, and the accumulated duration in milliseconds.

## Requirements

- Windows 10 or Windows 11
- A C++20 compiler:
  - Microsoft Visual C++ (Visual Studio 2022 Build Tools / Developer Command Prompt), or
  - MinGW-w64 with `g++`
- CMake 3.20+ (only if using the CMake build route)

The application uses Windows-specific APIs and is not intended to build or run on Linux or macOS.

## Build

### Option 1: Build script

Open a **Developer Command Prompt for Visual Studio** (for MSVC) or a terminal where MinGW-w64 `g++` is on `PATH`. From the repository root, run:

```bat
build.bat
```

The script detects `cl.exe` first and falls back to `g++`. On success, it produces `QuietTime.exe` in the repository root.

### Option 2: CMake

```powershell
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

With a multi-configuration generator such as Visual Studio, the executable is typically placed under `build\Release\`.

## Run

Launch `QuietTime.exe`. The app adds an icon to the Windows notification area. Use that icon to open the flyout or access the tray context menu.

Tracking starts when the application launches. Use **Not Measure** to stop collecting foreground-application time; choose **Measure** to resume. Windows session/display events can pause tracking automatically.

## Project layout

```text
.
├── .gitignore
├── CMakeLists.txt
├── build.bat
├── LICENSE
├── README.md
└── src/
    ├── app.manifest
    ├── flyout.cpp
    ├── flyout.hpp
    ├── main.cpp
    ├── tracker.cpp
    └── tracker.hpp
```

| File | Responsibility |
|---|---|
| `src/main.cpp` | Application entry point, tray icon, Windows messages, session and power notifications |
| `src/tracker.cpp` / `tracker.hpp` | Foreground-window tracking, time aggregation, and local persistence |
| `src/flyout.cpp` / `flyout.hpp` | Compact tray flyout UI and tracking controls |
| `src/app.manifest` | Windows compatibility and DPI-awareness settings |
| `CMakeLists.txt` | CMake build configuration |
| `build.bat` | MSVC / MinGW convenience build script |

## Privacy

QuietTime's included source stores daily usage totals on the local Windows account. It does not implement cloud upload, account login, analytics, or telemetry. The recorded process names and durations may still reveal aspects of computer use, so protect the Windows account and local files appropriately.

## Current scope and notes

- QuietTime tracks the foreground process name and duration; it is not a website-level browser tracker.
- The repository contains source code and build configuration, not a prebuilt installer or signed executable.
- The current interface is a custom tray flyout, not an extension of Windows Quick Settings.
- CPU and battery usage depend on the Windows environment and compiler/build; event-driven design avoids a periodic polling loop, but no universal power-consumption figure is claimed here.

## Contributing

Issues and pull requests are welcome. For changes to tracking or power-event handling, please include the Windows version, compiler, build steps, and reproduction details.

## License

This project is licensed under the MIT License. See [LICENSE](LICENSE).
