# The settings that hold for every target of a build of the engine's code: the language, which
# symbols a library shows, the C runtime, and where what is built goes. The top-level CMakeLists.txt
# includes this file before anything else declares a target, and a build of a module that is loaded
# into the engine has to include it too, so that both are built alike (docs/DECISIONS.md, D-136).
# The options of the compiler are WhiteWolfCompilerSettings.cmake's.

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Engine modules are DLLs. Hiding symbols by default gives GCC and Clang the same export
# semantics as MSVC, so a missing <MODULE>_API annotation fails to link on every compiler.
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Every module and executable shares one C runtime, so objects can cross DLL boundaries.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")

# Executables and DLLs share one output directory so Windows finds the DLLs without PATH changes.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/Binaries")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/Binaries")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/Libraries")

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)
