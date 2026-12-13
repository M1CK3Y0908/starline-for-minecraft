@echo off
REM Builds the Starline local injector (console, injection only) into dist\StarlineLocal.exe.
REM Uses clang++ from llvm-mingw; no MSVC or Windows SDK needed.
setlocal EnableDelayedExpansion

set "ROOT=%~dp0.."
for %%I in ("%ROOT%") do set "ROOT=%%~fI"
set "SRC=%ROOT%\injector_local"
set "OUT_EXE=%ROOT%\dist\StarlineLocal.exe"

if not exist "%ROOT%\dist" mkdir "%ROOT%\dist"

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

"%CXX%" -O2 -std=c++17 -w ^
    -DUNICODE -D_UNICODE -DNOMINMAX -DWIN32_LEAN_AND_MEAN -D_WIN32_WINNT=0x0601 ^
    "%SRC%\main.cpp" ^
    -o "%OUT_EXE%" -mconsole -municode -static -static-libgcc -static-libstdc++ ^
    -lpsapi -luser32 -ladvapi32

if errorlevel 1 (
    echo [build] FAILED
    exit /b 1
)
echo [build] OK: %OUT_EXE%
