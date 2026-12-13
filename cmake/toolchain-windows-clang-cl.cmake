# Cross-compile the Windows client DLL with clang-cl + lld-link.
# No Windows SDK is needed: the code declares the few Win32 / UCRT functions it uses itself and links against
# import libraries that CMakeLists.txt generates from cmake/imports/*.def (llvm-dlltool).
#
#   cmake -S . -B build/cmake -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-windows-clang-cl.cmake \
#         -DSTARLINE_LLVM_MINGW=C:/path/to/llvm-mingw
#   cmake --build build/cmake            ->  build/cmake/StarlineNative.dll
#
# The LLVM root is taken from STARLINE_LLVM_MINGW, then from the usual install locations.
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR AMD64)

# ---- locate an LLVM/llvm-mingw installation that has clang-cl -------------------------------
set(_starline_llvm_candidates "")
if(STARLINE_LLVM_MINGW)
    list(APPEND _starline_llvm_candidates "${STARLINE_LLVM_MINGW}")
endif()
if(DEFINED ENV{STARLINE_LLVM_MINGW})
    list(APPEND _starline_llvm_candidates "$ENV{STARLINE_LLVM_MINGW}")
endif()
if(DEFINED ENV{LLVM_DIR})
    list(APPEND _starline_llvm_candidates "$ENV{LLVM_DIR}")
endif()
file(GLOB _starline_winget_pkgs
    "$ENV{LOCALAPPDATA}/Microsoft/WinGet/Packages/MartinStorsjo.LLVM-MinGW.*")
foreach(_pkg IN LISTS _starline_winget_pkgs)
    file(GLOB _sub "${_pkg}/*")
    foreach(_s IN LISTS _sub)
        if(IS_DIRECTORY "${_s}")
            list(APPEND _starline_llvm_candidates "${_s}")
        endif()
    endforeach()
endforeach()
list(APPEND _starline_llvm_candidates
    "C:/Program Files/LLVM"
    "C:/Program Files (x86)/LLVM")

set(STARLINE_LLVM_BIN "")
foreach(_cand IN LISTS _starline_llvm_candidates)
    if(EXISTS "${_cand}/bin/clang-cl.exe" OR EXISTS "${_cand}/bin/clang-cl.cmd")
        set(STARLINE_LLVM_BIN "${_cand}/bin")
        break()
    endif()
endforeach()
if(NOT STARLINE_LLVM_BIN)
    message(FATAL_ERROR
        "clang-cl not found. Install LLVM/llvm-mingw, or pass\n"
        "  -DSTARLINE_LLVM_MINGW=<llvm root>\n"
        "The client DLL needs clang-cl, lld-link, llvm-dlltool and llvm-mt (the injector does not).")
endif()
# CMake writes these into its generated compiler files unquoted, so they must use forward slashes
file(TO_CMAKE_PATH "${STARLINE_LLVM_BIN}" STARLINE_LLVM_BIN)

if(EXISTS "${STARLINE_LLVM_BIN}/clang-cl.exe")
    set(_starline_cl "${STARLINE_LLVM_BIN}/clang-cl.exe")
else()
    set(_starline_cl "${STARLINE_LLVM_BIN}/clang-cl.cmd")
endif()
set(CMAKE_C_COMPILER   "${_starline_cl}")
set(CMAKE_CXX_COMPILER "${_starline_cl}")
set(CMAKE_C_COMPILER_TARGET   x86_64-pc-windows-msvc)
set(CMAKE_CXX_COMPILER_TARGET x86_64-pc-windows-msvc)
if(EXISTS "${STARLINE_LLVM_BIN}/lld-link.exe")
    set(CMAKE_LINKER "${STARLINE_LLVM_BIN}/lld-link.exe")
endif()
if(EXISTS "${STARLINE_LLVM_BIN}/llvm-lib.exe")
    set(CMAKE_AR "${STARLINE_LLVM_BIN}/llvm-lib.exe")
endif()
if(EXISTS "${STARLINE_LLVM_BIN}/llvm-rc.exe")
    set(CMAKE_RC_COMPILER "${STARLINE_LLVM_BIN}/llvm-rc.exe")
endif()

# the compiler check must not need the SDK's libraries
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
# the flags the engine code was verified with are set explicitly in CMakeLists.txt: drop CMake's MSVC defaults
# (/EHsc, /GR, /MD, /O2 /Ob2 /DNDEBUG ...)
set(CMAKE_C_FLAGS_INIT "")
set(CMAKE_CXX_FLAGS_INIT "")
set(CMAKE_C_FLAGS_RELEASE_INIT "")
set(CMAKE_CXX_FLAGS_RELEASE_INIT "")
set(CMAKE_MSVC_RUNTIME_LIBRARY "")
set(CMAKE_C_STANDARD_LIBRARIES "" CACHE STRING "" FORCE)
set(CMAKE_CXX_STANDARD_LIBRARIES "" CACHE STRING "" FORCE)
