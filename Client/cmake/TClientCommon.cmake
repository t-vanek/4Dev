# Shared settings for the x64 client on Windows and Linux.
set(TCLIENT_ROOT "${CMAKE_CURRENT_LIST_DIR}/../..")
cmake_path(NORMAL_PATH TCLIENT_ROOT)

set(TCLIENT_LIB_OWN "${TCLIENT_ROOT}/Lib/Own")
set(TCLIENT_LIB_3RD "${TCLIENT_ROOT}/Lib/3rdParty")

# Validate the actual compiler target even when presets are bypassed.
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "TClient requires an x64 target (64-bit pointers).")
endif()
include(CheckCXXSourceCompiles)
check_cxx_source_compiles("
#if !defined(_M_X64) && !defined(__x86_64__)
#error Expected x64
#endif
static_assert(sizeof(void*) == 8, \"Expected 64-bit pointers\");
int main() { return 0; }" TCLIENT_TARGET_X64)
if(NOT TCLIENT_TARGET_X64)
    message(FATAL_ERROR "TClient requires an x64 compiler target.")
endif()
if(DEFINED TCLIENT_NO_D3D9 AND NOT TCLIENT_NO_D3D9)
    message(FATAL_ERROR "Direct3D 9 has been removed. Use a fresh x64 preset.")
endif()

# No MFC: TAfx.h (Engine Lib) gives its core classes, on top of ATL's CString/CRect/CTime.

add_library(tclient_options INTERFACE)
target_compile_definitions(tclient_options INTERFACE _MBCS TCLIENT_NO_MFC)

if(WIN32)
    # Windows platform defines and compiler settings.
    set(TCLIENT_WIN32_DEFS WIN32 _WINDOWS)
    set(TCLIENT_NO_GS /GS-)

    # /MT everywhere (RuntimeLibrary=MultiThreaded).
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

    # With Ninja, CMake scans .rc dependencies by running the C compiler with the RC flags, and
    # clang-cl rejects rc-only options such as /l0x0412. Let rc.exe alone see them.
    set(CMAKE_NINJA_CMCLDEPS_RC OFF)

    # PDBs for every configuration (DebugInformationFormat=ProgramDatabase).
    set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "ProgramDatabase")

    # Replace the CMake defaults: no implicit WIN32/_WINDOWS/NDEBUG, every target states its own
    # defines.
    set(CMAKE_CXX_FLAGS "/EHsc")
    set(CMAKE_C_FLAGS "")
    set(CMAKE_CXX_FLAGS_RELEASE "/O2")
    set(CMAKE_C_FLAGS_RELEASE "/O2")
    set(CMAKE_CXX_FLAGS_DEBUG "/Od /RTC1")
    set(CMAKE_C_FLAGS_DEBUG "/Od /RTC1")

    target_compile_options(tclient_options INTERFACE
        /source-charset:utf-8
        /W3
        /GF
        /Oy-
        /Zc:inline
        /Zc:wchar_t
        /Zc:forScope
        /fp:precise
    )
    # Narrow string literals are CP949 for MSVC. clang-cl only supports UTF-8, so the few
    # non-ASCII literals that reach the game are written as CP949 \x escapes (same bytes with both
    # compilers); only TRACE/ASSERT texts and comments are left as UTF-8.
    if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
        target_compile_options(tclient_options INTERFACE /execution-charset:.949)
    else()
        # -ferror-limit=0: report every error of a file, not only the first 20.
        target_compile_options(tclient_options INTERFACE /execution-charset:utf-8 -ferror-limit=0)

        # A 64-bit audit build: warns on every implicit 64 to 32-bit narrowing (very verbose).
        option(TCLIENT_WARN_SHORTEN "Warn on implicit 64 to 32-bit conversions (clang)" OFF)
        if(TCLIENT_WARN_SHORTEN)
            target_compile_options(tclient_options INTERFACE -Wshorten-64-to-32)
        endif()
    endif()

    # Ninja runs one compiler per file; MSBuild needs /MP to compile files in parallel.
    if(CMAKE_GENERATOR MATCHES "Visual Studio")
        target_compile_options(tclient_options INTERFACE /MP)
    endif()

else()
    set(TCLIENT_WIN32_DEFS "")
    set(TCLIENT_NO_GS "")

    # The compat headers stand in for windows.h and the other Windows headers the sources include.
    target_include_directories(tclient_options BEFORE INTERFACE "${TCLIENT_LIB_OWN}/Engine Lib/Engine Lib/Linux")
    target_compile_options(tclient_options INTERFACE
        # In every file, as windows.h is in every file of the Windows build (some take the CRT's
        # functions from it without including it, like the generated TCML parser).
        "SHELL:-include TWinCompat.h"
        # The game's sources are UTF-8; their narrow strings are CP949 \x escapes, as for clang-cl.
        -finput-charset=UTF-8
        -fexec-charset=UTF-8
        -fms-extensions
        -fno-strict-aliasing
        -ferror-limit=0
        -Wno-everything
    )
    find_package(Threads REQUIRED)
    find_package(ZLIB REQUIRED)
    target_link_libraries(tclient_options INTERFACE Threads::Threads ${CMAKE_DL_LIBS})
    # The sources' #pragma comment(lib) name Windows libraries: the linker ignores them.
    target_link_options(tclient_options INTERFACE "LINKER:--no-dependent-libraries" "LINKER:--error-limit=0")
endif()
