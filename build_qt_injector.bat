@echo off
REM Builds the legacy Qt 6 injector (injector/) into dist\Starline.exe.
REM Requires: Qt 6 (set QT_DIR or pass CMAKE_PREFIX_PATH), MSVC 2019+ (vcvars64), CMake, Ninja.
setlocal EnableDelayedExpansion

echo ========================================================
echo        Building Starline Qt UI Injector (MSVC + Qt6)
echo ========================================================

set "ROOT=%~dp0"
for %%I in ("%ROOT%.") do set "ROOT=%%~fI"
set "INJECTOR_SRC=%ROOT%\injector"
set "BUILD_DIR=%ROOT%\build\injector_qt"
set "DIST_DIR=%ROOT%\dist"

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

if not defined QT_DIR (
    echo [ERROR] Qt 6 not configured. Set QT_DIR to your Qt msvc2019_64 directory.
    exit /b 1
)

set "CMAKE=cmake"
set "NINJA=ninja"
set "GEN_ARGS=-G Ninja"
where ninja >nul 2>&1
if errorlevel 1 (
    echo [WARN] ninja not on PATH: letting CMake choose the default generator.
    set "GEN_ARGS="
)

if not exist "%BUILD_DIR%" mkdir "%BUILD_DIR%"
if not exist "%DIST_DIR%" mkdir "%DIST_DIR%"

echo [1/3] Configuring CMake project...
%CMAKE% -S "%INJECTOR_SRC%" -B "%BUILD_DIR%" %GEN_ARGS% ^
    -DCMAKE_PREFIX_PATH="%QT_DIR%" ^
    -DCMAKE_BUILD_TYPE=Release
if errorlevel 1 (
    echo [ERROR] CMake configuration failed!
    exit /b 1
)

echo [2/3] Building Starline.exe...
%CMAKE% --build "%BUILD_DIR%" --config Release
if errorlevel 1 (
    echo [ERROR] Build failed!
    exit /b 1
)

echo [3/3] Copying to dist...
if exist "%BUILD_DIR%\Starline.exe" copy /y "%BUILD_DIR%\Starline.exe" "%DIST_DIR%\Starline.exe" >nul
echo Done: %DIST_DIR%\Starline.exe
