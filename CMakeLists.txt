cmake_minimum_required(VERSION 3.25)

project(WhiteWolfEngine
    VERSION 0.1.0
    DESCRIPTION "A simple, production-grade 3D game engine for Windows"
    LANGUAGES CXX)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_BINARY_DIR)
    message(FATAL_ERROR
        "In-source builds are not supported. Use a preset, for example: cmake --workflow --preset windows-debug")
endif()

if(NOT (MSVC OR CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang)$"))
    message(FATAL_ERROR
        "Unsupported compiler '${CMAKE_CXX_COMPILER_ID}'. White Wolf Engine targets MSVC (Visual Studio); "
        "GCC and Clang are supported for development builds only.")
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/CMake")

option(WW_BUILD_TESTS "Build the unit tests and register them with CTest" ON)
set(WW_SANITIZERS "" CACHE STRING
    "Sanitizers for GCC/Clang development builds, as a semicolon-separated list (for example: address;undefined)")

include(WhiteWolfGlobalSettings)
include(WhiteWolfCompilerSettings)
include(WhiteWolfModule)

ww_enable_sanitizers("${WW_SANITIZERS}")

include(WhiteWolfThirdParty)
if(WW_BUILD_TESTS)
    enable_testing()
    include(WhiteWolfThirdPartyTesting)
endif()

# The header tool comes first: every module runs it to generate its reflection code.
add_subdirectory(Tools/ToolSupport)
add_subdirectory(Tools/HeaderTool)
add_subdirectory(Tools/ShaderCompiler)
add_subdirectory(Engine)
add_subdirectory(Editor)
# The optional plugins, each behind an option of its own.
add_subdirectory(Plugins)

# Code style. `format` rewrites the sources with clang-format and `format-check` verifies them;
# CTest runs the same check, so a passing test run also means the code is formatted.
set(format_script "${CMAKE_CURRENT_SOURCE_DIR}/Tools/Format.cmake")
add_custom_target(format
    COMMAND "${CMAKE_COMMAND}" -P "${format_script}"
    COMMENT "Formatting C++ sources with clang-format"
    VERBATIM)
add_custom_target(format-check
    COMMAND "${CMAKE_COMMAND}" -DCHECK=ON -P "${format_script}"
    COMMENT "Checking C++ source formatting with clang-format"
    VERBATIM)
set_target_properties(format format-check PROPERTIES FOLDER "Tools")

if(WW_BUILD_TESTS)
    add_test(NAME CodeStyle.ClangFormat
        COMMAND "${CMAKE_COMMAND}" -DCHECK=ON -DALLOW_SKIP=ON -P "${format_script}")
    set_tests_properties(CodeStyle.ClangFormat PROPERTIES SKIP_REGULAR_EXPRESSION "FORMAT CHECK SKIPPED")

    # ww_remove_stale_plugin_descriptors, run as a script on directories that the test lays out.
    add_test(NAME CMake.RemovesStalePluginDescriptors
        COMMAND "${CMAKE_COMMAND}"
            "-DOUTPUT=${CMAKE_BINARY_DIR}/TestOutput"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/CMake/Tests/StalePluginDescriptorsTests.cmake")

    # ww_fix_pinned_source, run as a script on files that the test writes, also where every plugin is off.
    add_test(NAME CMake.FixesPinnedSources
        COMMAND "${CMAKE_COMMAND}"
            "-DOUTPUT=${CMAKE_BINARY_DIR}/TestOutput"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/CMake/Tests/ChronoSourceFixesTests.cmake")

    # What ww_add_plugin refuses, and what it makes of a plugin that keeps every rule, by calls from a script
    # and by projects that the test lays out and configures (D-116), and WritePluginDescriptor.cmake, run as a
    # script on files that the test lays out (D-214).
    add_test(NAME CMake.BuildsPlugins
        COMMAND "${CMAKE_COMMAND}"
            "-DOUTPUT=${CMAKE_BINARY_DIR}/TestOutput"
            "-DGENERATOR=${CMAKE_GENERATOR}"
            "-DGENERATOR_PLATFORM=${CMAKE_GENERATOR_PLATFORM}"
            "-DGENERATOR_TOOLSET=${CMAKE_GENERATOR_TOOLSET}"
            "-DGENERATOR_INSTANCE=${CMAKE_GENERATOR_INSTANCE}"
            "-DMAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/CMake/Tests/PluginBuildTests.cmake")

    # What a build of a game module is made from and what it makes: the files that this build has left are
    # checked, WriteGameModuleStamp.cmake is run as a script, and ww_add_game_module and CMake/GameModule
    # are given what they refuse (D-136). The whole build comes first.
    ww_get_binary_directory(binary_directory)
    get_property(is_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
    add_test(NAME CMake.BuildsGameModules
        COMMAND "${CMAKE_COMMAND}"
            "-DOUTPUT=${CMAKE_BINARY_DIR}/TestOutput"
            "-DBINARY_DIRECTORY=${binary_directory}"
            "-DGENERATOR=${CMAKE_GENERATOR}"
            "-DGENERATOR_PLATFORM=${CMAKE_GENERATOR_PLATFORM}"
            "-DGENERATOR_TOOLSET=${CMAKE_GENERATOR_TOOLSET}"
            "-DGENERATOR_INSTANCE=${CMAKE_GENERATOR_INSTANCE}"
            "-DMAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
            "-DIS_MULTI_CONFIG=${is_multi_config}"
            "-DCXX_COMPILER=${CMAKE_CXX_COMPILER}"
            "-DCOMPILER_ID=${CMAKE_CXX_COMPILER_ID}"
            "-DCOMPILER_VERSION=${CMAKE_CXX_COMPILER_VERSION}"
            "-DCONFIGURATION=$<CONFIG>"
            "-DSANITIZERS=${WW_SANITIZERS}"
            "-DENGINE_LIBRARY=$<TARGET_FILE:Engine>"
            "-DENGINE_IMPORT_LIBRARY=$<TARGET_LINKER_FILE:Engine>"
            "-DHEADER_TOOL=$<TARGET_FILE:WhiteWolfHeaderTool>"
            "-DLIBRARY_NAME=${CMAKE_SHARED_LIBRARY_PREFIX}WhiteWolfGame${CMAKE_SHARED_LIBRARY_SUFFIX}"
            "-DHAS_PROGRAM_DATABASE=$<AND:$<BOOL:${MSVC}>,$<CONFIG:Debug,RelWithDebInfo>>"
            "-DWARNINGS_AS_ERRORS=$<TARGET_PROPERTY:TestGameModuleFirst,COMPILE_WARNING_AS_ERROR>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/CMake/Tests/GameModuleBuildTests.cmake")
endif()
