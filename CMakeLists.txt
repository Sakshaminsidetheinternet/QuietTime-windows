cmake_minimum_required(VERSION 3.20)
project(QuietTime LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(QuietTime WIN32
    src/main.cpp
    src/tracker.cpp
    src/flyout.cpp
    src/app.manifest
)

target_compile_definitions(QuietTime PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)

target_link_libraries(QuietTime PRIVATE
    user32
    gdi32
    shell32
    dwmapi
    wtsapi32
    shlwapi
)

if(MSVC)
    target_compile_options(QuietTime PRIVATE /O2 /W4)
else()
    target_compile_options(QuietTime PRIVATE -O2 -Wall -Wextra -municode)
    target_link_options(QuietTime PRIVATE -mwindows -municode)
endif()
