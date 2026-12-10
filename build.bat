@echo off
setlocal

where cl >nul 2>nul
if %errorlevel%==0 (
    echo Building QuietTime.exe with MSVC...
    cl /std:c++20 /O2 /EHsc /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DNOMINMAX ^
       src\main.cpp src\tracker.cpp src\flyout.cpp ^
       /Fe:QuietTime.exe ^
       /link /SUBSYSTEM:WINDOWS user32.lib gdi32.lib shell32.lib dwmapi.lib wtsapi32.lib shlwapi.lib
    goto :done
)

where g++ >nul 2>nul
if %errorlevel%==0 (
    echo Building QuietTime.exe with MinGW g++...
    g++ -std=c++20 -O2 -municode -mwindows -DUNICODE -D_UNICODE -DWIN32_LEAN_AND_MEAN -DNOMINMAX ^
        src\main.cpp src\tracker.cpp src\flyout.cpp ^
        -o QuietTime.exe ^
        -luser32 -lgdi32 -lshell32 -ldwmapi -lwtsapi32 -lshlwapi
    goto :done
)

echo Error: Neither MSVC (cl.exe) nor MinGW (g++) was found in PATH.
echo Run this from "Developer Command Prompt for VS 2022" or install MinGW-w64.
exit /b 1

:done
if %errorlevel%==0 (
    echo Build succeeded: QuietTime.exe
) else (
    echo Build failed.
)
