<p align="center">
  <img src="assets/ss.png" alt="Open Starline Banner" width="350" />
  <br>
  <font size="6"><b>Open Starline</b></font>
  <br>
  <font size="3">by Skid Solutions</font>
  <br>
  <font size="2">credits to cat;
</p>

---

<p align="center">
  <a href="https://discord.gg/AEwatvnvSf">https://discord.gg/AEwatvnvSf</a>
</p>

<p align="center">
  <img src="assets/jak.jpg" alt="java hooks" height="150" />
  <img src="assets/hack.jpg" alt="unload" height="150" />
  <img src="assets/deobf2.png" alt="symbol recovery" height="150" />
  <img src="assets/deobf.jpg" alt="readable names" height="150" />
</p>

---

## About

Open Starline is a C++ implementation of the Starline client for Minecraft 1.8.9.
The client is injected into the game process as a native DLL; it hooks the game
at the Java bytecode level through JVMTI, dispatches events to the module
system, and renders its interface through NanoVG.

---

## How to build

### Prerequisites

**Client DLL** (`StarlineNative.dll`):

- **LLVM** — clang-cl, lld-link, llvm-rc, llvm-mt
  *or* **llvm-mingw** (`winget install MartinStorsjo.LLVM-MinGW.UCRT`): `build.ps1`
  creates the `clang-cl` / `lld-link` wrappers it needs from `clang.exe` / `ld.lld.exe`
- **CMake** 3.20 or newer
- **Ninja**
- **Windows x64**
- **Java Development Kit 8** — runtime for Minecraft 1.8.9; not required to
  compile the DLL

**Injector** (`Starline.exe`):

- **clang++ from llvm-mingw** (`winget install MartinStorsjo.LLVM-MinGW.UCRT`).
  MSVC is not required — the script uses the MinGW headers/import libraries
  that ship with llvm-mingw.
- **Java Development Kit 8** — runtime for Minecraft 1.8.9; not required to
  compile the DLL

### 1. Configure

```powershell
cmake -S . -B build/cmake -G Ninja `
  -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-windows-clang-cl.cmake
```

If Ninja is not on `PATH`, add
`-DCMAKE_MAKE_PROGRAM=C:/path/to/ninja.exe`.
If LLVM is not found automatically, add
`-DSTARLINE_LLVM_MINGW=C:/path/to/llvm` (or set that environment variable).

### 2. Build

```powershell
cmake --build build/cmake
```

Output:

- `build/cmake/StarlineNative.dll`

### Or use the build script

`build.ps1` finds the toolchain, builds the DLL, builds the injector and copies
`Starline.exe` to `dist\`:

```powershell
.\build.ps1                 # client + injector + local injector
.\build.ps1 -Clean          # wipe build\ first
.\build.ps1 -Client         # DLL only
.\build.ps1 -Injector       # injector only (no DLL needed)
.\build.ps1 -Local          # local injector only (no DLL needed)
.\build.ps1 -Jobs 8         # limit parallelism
```

`build.bat` does the same from Explorer.

The script looks for the tools on `PATH` first, then in their usual install
locations (`C:\Program Files\LLVM\bin`, `C:\Program Files\CMake\bin`,
and the winget package folders). The injector is built with clang++ from
llvm-mingw; MSVC is not needed.

### Running

Inject `StarlineNative.dll` into the running Minecraft 1.8.9 process with
`LoadLibrary`. Start-up runs on its own thread; the client interface is opened
with its GUI key. The last interface tab unloads the client: it saves the
settings, removes the Java hooks and frees the library.

The injector in `injector_imgui/` downloads the library and does this for you:

```powershell
Starline.exe            # find Minecraft, download and inject
Starline.exe --list     # list Java processes
Starline.exe --help     # all options
```

### Local injector (no account, no network)

`StarlineLocal.exe` keeps only the injection step. It looks for
`StarlineNative.dll` next to itself and in the current directory, then loads it
into the running game with `CreateRemoteThread(LoadLibraryW)`:

```powershell
StarlineLocal.exe              # pick the DLL and the game automatically
StarlineLocal.exe --list       # list Java / Minecraft processes
StarlineLocal.exe --pid 1234   # choose the target
StarlineLocal.exe --dll x.dll  # choose the DLL
StarlineLocal.exe --dry-run    # show the choices, inject nothing
```

---

## Project layout

```
src/engine/         hooks, JNI/JVMTI, GUI, module manager, math, shared services
src/logic/          per-module behaviour (.cpp) and its descriptor callbacks / settings page (.h)
src/platform/       Windows layer, GL loader, NanoVG integration
src/data/           data tables (fonts, strings, descriptors) - required to link
include/starline/   public headers
injector_imgui/     standalone ImGui + DX11 injector (current; builds dist\Starline.exe)
injector_local/     local injector: injection only, finds the DLL next to itself
injector/           legacy Qt 6 injector
injector_slint/     legacy Rust + Slint injector
injector_win32/     legacy plain Win32 injector
third_party/        NanoVG, ImGui and GL headers
```

## Notes

- Settings and profiles are stored in `~/.starline` (`settings`, `profiles/`).
- `src/data/*.s` and `src/platform/win/chkstk.s` are data and compiler-support
  sections, not client code.

## Credits

- Original client: Starline

## Legal & disclaimers

- **Affiliation:** This is an independent development. It is **NOT AN OFFICIAL
  STARLINE PRODUCT**, is not approved by or associated with the original authors,
  and is not affiliated with Mojang or Zelix Pty Ltd.
- **Assets & code:** The `src/data` tables are the client's own data required for
  linking; all third-party assets and code belong to their respective owners.
- **Purpose:** research and preservation. Use at your own risk.
