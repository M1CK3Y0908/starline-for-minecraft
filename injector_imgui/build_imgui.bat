@echo off
REM Builds the Starline standalone injector (ImGui + DirectX 11) into dist\Starline.exe
REM
REM No MSVC installation is required: the script uses clang++ from llvm-mingw (GNU target),
REM which ships its own Windows headers/import libraries. MSVC cl.exe is used as a fallback
REM when it is available.
setlocal EnableDelayedExpansion

set "ROOT=%~dp0.."
for %%I in ("%ROOT%") do set "ROOT=%%~fI"
set "IMGUI=%ROOT%\third_party\imgui"
set "NANOVG=%ROOT%\third_party\nanovg\src"
set "SRC=%ROOT%\injector_imgui"
set "OUT_EXE=%ROOT%\dist\Starline.exe"

if not exist "%ROOT%\dist" mkdir "%ROOT%\dist"

REM ---- locate a compiler -------------------------------------------------
set "CXX="
for %%I in (clang++.exe) do if not defined CXX set "CXX=%%~$PATH:I"
if not defined CXX (
    for /d %%D in ("%LOCALAPPDATA%\Microsoft\WinGet\Packages\MartinStorsjo.LLVM-MinGW.UCRT_*") do (
        for /d %%E in ("%%~D\llvm-mingw-*") do (
            if exist "%%~E\bin\clang++.exe" set "CXX=%%~E\bin\clang++.exe"
        )
    )
)
if not defined CXX if exist "%ProgramFiles%\LLVM\bin\clang++.exe" set "CXX=%ProgramFiles%\LLVM\bin\clang++.exe"
if not defined CXX (
    echo [build] clang++ not found. Install llvm-mingw: winget install MartinStorsjo.LLVM-MinGW.UCRT
    exit /b 1
)
echo [build] compiler: %CXX%

set "SOURCES=%IMGUI%\imgui.cpp %IMGUI%\imgui_draw.cpp %IMGUI%\imgui_tables.cpp %IMGUI%\imgui_widgets.cpp %IMGUI%\backends\imgui_impl_win32.cpp %IMGUI%\backends\imgui_impl_dx11.cpp %SRC%\starline_net.cpp %SRC%\main.cpp"

"%CXX%" -O2 -std=c++17 -w ^
    -DUNICODE -D_UNICODE -DNOMINMAX -DWIN32_LEAN_AND_MEAN -D_WIN32_WINNT=0x0601 ^
    -I"%IMGUI%" -I"%IMGUI%\backends" -I"%NANOVG%" -I"%SRC%" ^
    %SOURCES% ^
    -o "%OUT_EXE%" -mwindows -municode -static -static-libgcc -static-libstdc++ ^
    -ld3d11 -ldxgi -ld3dcompiler -ldwmapi -lgdiplus -lcomdlg32 -lole32 -lshell32 ^
    -lwinhttp -lcrypt32 -ladvapi32 -lpsapi -luser32 -lgdi32 -lshlwapi -luuid

if errorlevel 1 (
    echo [build] FAILED
    exit /b 1
)
echo [build] OK: %OUT_EXE%
