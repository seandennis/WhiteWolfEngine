# Libraries without classes that exist only for the tests of FNativeLibrary: TestLibrary, which
# needs TestLibraryDependency, and TestUnloadableLibrary, which the tests load and unload (D-138).
# They are built into TestLibraries/ beside the binaries, where the system does not look for
# libraries by itself, so that they are loaded only where a test names them, and none of them is
# loaded before its test runs. They link nothing of the engine and include only
# Core/CoreTypes.h, for DLLEXPORT and int32.

ww_get_binary_directory(binary_directory)

add_library(TestLibraryDependency SHARED TestLibraryDependency.h TestLibraryDependency.cpp)
target_compile_definitions(TestLibraryDependency
    PRIVATE "TESTLIBRARYDEPENDENCY_API=DLLEXPORT"
    INTERFACE "TESTLIBRARYDEPENDENCY_API=DLLIMPORT")
target_include_directories(TestLibraryDependency PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")

add_library(TestLibrary SHARED TestLibrary.cpp)
target_link_libraries(TestLibrary PRIVATE TestLibraryDependency)

add_library(TestUnloadableLibrary SHARED TestUnloadableLibrary.cpp)

foreach(target IN ITEMS TestLibraryDependency TestLibrary TestUnloadableLibrary)
    ww_apply_compiler_settings(${target})
    target_include_directories(${target} PRIVATE "${PROJECT_SOURCE_DIR}/Engine/Public")
    # The test copies TestLibrary alone to another directory, where it must not find its
    # dependency: on Linux the path that the build writes into it is therefore its own directory,
    # $ORIGIN, rather than the build directory.
    set_target_properties(${target} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${binary_directory}/TestLibraries"
        LIBRARY_OUTPUT_DIRECTORY "${binary_directory}/TestLibraries"
        BUILD_RPATH_USE_ORIGIN ON
        FOLDER "Tests/TestLibraries")
endforeach()
