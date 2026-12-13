@echo off
REM Legacy plain-Win32 injector (injector_win32/). It links against the Rust crate's native library,
REM so build that first:  cd injector_slint && cargo build --release
REM Then point STARLINE_NATIVE_LIB at the produced starline_native.lib.
setlocal EnableDelayedExpansion

set "ROOT=%~dp0.."
for %%I in ("%ROOT%") do set "ROOT=%%~fI"
set "SRC_DIR=%ROOT%\injector_win32"
set "OUT_EXE=%ROOT%\dist\Starline.exe"

REM ---- locate the MSVC environment (vcvars64.bat) -------------------------
set "VCVARS="
for /f "usebackq delims=" %%V in (`where /r "C:\Program Files\Microsoft Visual Studio" vcvars64.bat 2^>nul`) do if not defined VCVARS set "VCVARS=%%V"
for /f "usebackq delims=" %%V in (`where /r "C:\Program Files (x86)\Microsoft Visual Studio" vcvars64.bat 2^>nul`) do if not defined VCVARS set "VCVARS=%%V"
if not defined VCVARS (
    echo [ERROR] vcvars64.bat not found. Install Visual Studio Build Tools with the C++ workload.
    exit /b 1
)
call "%VCVARS%" >nul
if errorlevel 1 (
    echo [ERROR] failed to load the MSVC environment.
    exit /b 1
)

if not defined STARLINE_NATIVE_LIB (
    echo [ERROR] STARLINE_NATIVE_LIB is not set.
    echo         Build the Rust crate first: cd injector_slint ^&^& cargo build --release
    echo         then set STARLINE_NATIVE_LIB to the produced starline_native.lib.
    exit /b 1
)

if not exist "%ROOT%\dist" mkdir "%ROOT%\dist"

cd /d "%SRC_DIR%"
cl.exe /nologo /O2 /MD /utf-8 /W3 ^
    /Tc main.c /Tc net.c ^
    /Fe:"%OUT_EXE%" ^
    /link "%STARLINE_NATIVE_LIB%" ^
    user32.lib gdi32.lib gdiplus.lib dwmapi.lib comctl32.lib ole32.lib winhttp.lib crypt32.lib advapi32.lib psapi.lib ^
    /SUBSYSTEM:WINDOWS /OPT:REF /OPT:ICF

if errorlevel 1 (
    echo Build failed!
    exit /b 1
)
del /q *.obj 2>nul
echo Build succeeded: %OUT_EXE%
