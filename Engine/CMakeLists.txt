# The core engine module: WhiteWolfEngine.dll.

find_package(Threads REQUIRED)

ww_add_module(Engine
    OUTPUT_NAME WhiteWolfEngine
    PUBLIC_DEPENDENCIES Threads::Threads glm::glm-header-only
    PRIVATE_DEPENDENCIES glfw nvrhi nvrhi_vk Vulkan::Headers stb cgltf miniaudio ${CMAKE_DL_LIBS})

# Where a user's own directories are is asked of the shell of Windows (FUserDirectories): the function is in
# shell32, what frees its answer in ole32, and the identifiers of the directories in uuid.
if(WIN32)
    target_link_libraries(Engine PRIVATE shell32 ole32 uuid)
endif()

# The engine's shaders are compiled while it is built and become part of the DLL.
ww_add_shaders(Engine ROOT "${CMAKE_CURRENT_SOURCE_DIR}/Shaders")

# The engine's interface: a hash of its public headers, which the build writes beside the library, so
# that a module which was compiled against other headers can be told from one that fits this library
# (D-136). The header tool works it out on every build and writes the file only when it has changed.
ww_get_binary_directory(engine_binary_directory)
set(engine_interface_file "${engine_binary_directory}/WhiteWolfEngine.wwinterface")
add_custom_target(EngineInterface
    COMMAND WhiteWolfHeaderTool --interface-hash "${engine_interface_file}" --root "${CMAKE_CURRENT_SOURCE_DIR}/Public"
    BYPRODUCTS "${engine_interface_file}"
    COMMENT "Hashing the public headers of Engine"
    VERBATIM)
set_target_properties(EngineInterface PROPERTIES FOLDER "Generated")
add_dependencies(Engine EngineInterface)

# What a build of a game module has to know of this build, so that the module fits the engine that loads
# it: the tools and the compiler, the configuration, and where the files of the engine are. The configure
# writes a file for each configuration, beside the engine's library (D-136). The hash of the engine's
# interface is made while the engine is built, so the file names the one that holds it.
set(game_module_build "{\n  \"Format\": \"WhiteWolfGameModuleBuild\",\n  \"Version\": 1")
ww_append_json_string(game_module_build CMake "${CMAKE_COMMAND}")
ww_append_json_string(game_module_build Generator "${CMAKE_GENERATOR}")
ww_append_json_string(game_module_build GeneratorPlatform "${CMAKE_GENERATOR_PLATFORM}")
ww_append_json_string(game_module_build GeneratorToolset "${CMAKE_GENERATOR_TOOLSET}")
ww_append_json_string(game_module_build GeneratorInstance "${CMAKE_GENERATOR_INSTANCE}")
ww_append_json_string(game_module_build MakeProgram "${CMAKE_MAKE_PROGRAM}")
ww_append_json_string(game_module_build CxxCompiler "${CMAKE_CXX_COMPILER}")
ww_append_json_string(game_module_build CompilerId "${CMAKE_CXX_COMPILER_ID}")
ww_append_json_string(game_module_build CompilerVersion "${CMAKE_CXX_COMPILER_VERSION}")
ww_append_json_string(game_module_build Configuration "$<CONFIG>")
ww_append_json_string(game_module_build Sanitizers "${WW_SANITIZERS}")
ww_append_json_string(game_module_build EngineSourceDirectory "${PROJECT_SOURCE_DIR}")
ww_append_json_string(game_module_build EngineLibrary "$<TARGET_FILE:Engine>")
ww_append_json_string(game_module_build EngineImportLibrary "$<TARGET_LINKER_FILE:Engine>")
ww_append_json_string(game_module_build HeaderTool "$<TARGET_FILE:WhiteWolfHeaderTool>")
ww_append_json_string(game_module_build GlmIncludeDirectory
    "$<TARGET_PROPERTY:glm::glm-header-only,INTERFACE_INCLUDE_DIRECTORIES>")
ww_append_json_string(game_module_build EngineInterface "${engine_interface_file}")
file(GENERATE OUTPUT "${engine_binary_directory}/GameModule.json" CONTENT "${game_module_build}\n}\n")

# The engine version comes from the top-level project() call and nowhere else.
set_source_files_properties(Private/Core/EngineVersion.cpp PROPERTIES
    COMPILE_DEFINITIONS
        "WW_ENGINE_VERSION_MAJOR=${PROJECT_VERSION_MAJOR};WW_ENGINE_VERSION_MINOR=${PROJECT_VERSION_MINOR};WW_ENGINE_VERSION_PATCH=${PROJECT_VERSION_PATCH}")

# With what this engine is built, which a game module has to be built with too: FGameModule holds the stamp
# of a module against it (D-138). A semicolon between two sanitizers is not to divide the definitions.
string(REPLACE ";" "\\;" engine_sanitizers "${WW_SANITIZERS}")
set_source_files_properties(Private/Scripting/GameModule.cpp PROPERTIES
    COMPILE_DEFINITIONS
        "WW_ENGINE_COMPILER_ID=\"${CMAKE_CXX_COMPILER_ID}\";WW_ENGINE_COMPILER_VERSION=\"${CMAKE_CXX_COMPILER_VERSION}\";WW_ENGINE_CONFIGURATION=\"$<CONFIG>\";WW_ENGINE_SANITIZERS=\"${engine_sanitizers}\"")

ww_add_module_tests(Engine)
if(TARGET EngineTests)
    set_source_files_properties(Tests/Core/EngineVersionTests.cpp PROPERTIES
        COMPILE_DEFINITIONS
            "WW_EXPECTED_VERSION_MAJOR=${PROJECT_VERSION_MAJOR};WW_EXPECTED_VERSION_MINOR=${PROJECT_VERSION_MINOR};WW_EXPECTED_VERSION_PATCH=${PROJECT_VERSION_PATCH}")

    # The renderer's test scene is compared with reference images kept beside the tests. A picture
    # that does not match is written to the build directory, never into the repository.
    set_source_files_properties(Tests/Rendering/RendererTestSceneTests.cpp PROPERTIES
        COMPILE_DEFINITIONS
            "WW_REFERENCE_IMAGE_DIRECTORY=\"${CMAKE_CURRENT_SOURCE_DIR}/Tests/Rendering/ReferenceImages\";WW_TEST_OUTPUT_DIRECTORY=\"${CMAKE_BINARY_DIR}/TestOutput\"")

    # The plugins and libraries that the tests load by their paths, which nothing links. Building
    # the tests builds them (D-116).
    add_subdirectory(TestPlugins)
    add_subdirectory(TestLibraries)
    add_dependencies(EngineTests
        TestPluginBase TestPluginDependent TestLibrary TestLibraryDependency TestUnloadableLibrary)

    # The program that the tests of FProcess start (D-137). Building the tests builds it.
    add_subdirectory(TestPrograms)
    add_dependencies(EngineTests ProcessTestProgram)

    # The game modules that the tests load by their paths, which nothing links (D-136). Building the
    # tests builds them, each with its stamp.
    add_subdirectory(TestGameModules)
    add_dependencies(EngineTests
        TestGameModuleFirstStamp TestGameModuleSecondStamp TestGameModuleClashingStamp
        TestGameModuleEagerStamp)

    # Proves that the classes of a plugin's library that the system loads without the plugin
    # manager are hidden. The test needs a process that has loaded no test plugin's library yet, so
    # it is skipped in the run of all tests and runs here by itself. A run in which no test case
    # matched the name fails, as does a leak.
    add_test(NAME EngineTests.HidesClassesLoadedWithoutTheManager
        COMMAND EngineTests
            "--test-case=The classes of a plugin's library loaded without the manager are hidden once classes are looked for"
            --no-skip)
    set_tests_properties(EngineTests.HidesClassesLoadedWithoutTheManager PROPERTIES
        FAIL_REGULAR_EXPRESSION "Detected memory leaks!;test cases: *0 [|]")

    # Proves that such classes are hidden also where as many classes were unregistered as the library
    # registers, so that the number of classes says nothing of it. A class that was hidden once stays
    # so until the plugin is active, so it needs a process of its own too (D-138).
    add_test(NAME EngineTests.HidesClassesThatTakeThePlaceOfOthers
        COMMAND EngineTests
            "--test-case=The classes of a plugin's library are hidden also where as many others were unregistered before"
            --no-skip)
    set_tests_properties(EngineTests.HidesClassesThatTakeThePlaceOfOthers PROPERTIES
        FAIL_REGULAR_EXPRESSION "Detected memory leaks!;test cases: *0 [|]")

    # Proves that WClass::GetClassesOfPlugin names the classes of such a library, also when it is the
    # first to look for classes after the library was loaded. It needs a process of its own too (D-119).
    add_test(NAME EngineTests.NamesClassesLoadedWithoutTheManager
        COMMAND EngineTests
            "--test-case=GetClassesOfPlugin names the classes of a plugin's library that was loaded without the manager"
            --no-skip)
    set_tests_properties(EngineTests.NamesClassesLoadedWithoutTheManager PROPERTIES
        FAIL_REGULAR_EXPRESSION "Detected memory leaks!;test cases: *0 [|]")

    # Proves that a set of plugins that lacks a dependency is refused before any library is loaded,
    # with libraries that the system can load. It needs a process of its own too (D-116).
    add_test(NAME EngineTests.RefusesBeforeItLoads
        COMMAND EngineTests
            "--test-case=A set that lacks a dependency is refused before libraries that the system can load are loaded"
            --no-skip)
    set_tests_properties(EngineTests.RefusesBeforeItLoads PROPERTIES
        FAIL_REGULAR_EXPRESSION "Detected memory leaks!;test cases: *0 [|]")

    # Proves that a plugin with a class whose name is taken is refused before its library is loaded,
    # with a library that the system can load, and that the plugins that were active stay so. It needs
    # a process of its own too (D-215).
    add_test(NAME EngineTests.RefusesATakenClassNameBeforeItLoads
        COMMAND EngineTests
            "--test-case=The active plugins stay where a plugin whose library can be loaded is refused for the name of a class"
            --no-skip)
    set_tests_properties(EngineTests.RefusesATakenClassNameBeforeItLoads PROPERTIES
        FAIL_REGULAR_EXPRESSION "Detected memory leaks!;test cases: *0 [|]")

    # Proves that leak detection is switched on, by leaking on purpose and requiring the report.
    # Registered only where a leak can be detected: MSVC Debug builds (the debug heap of the C
    # runtime) and GCC or Clang builds with AddressSanitizer (LeakSanitizer).
    set(leak_probe_command EngineTests "--test-case=Deliberately leaks memory" --no-skip)
    set(leak_report_pattern "Detected memory leaks!|LeakSanitizer: detected memory leaks")
    if(MSVC)
        add_test(NAME EngineTests.DetectsMemoryLeaks COMMAND ${leak_probe_command} CONFIGURATIONS Debug)
        set_tests_properties(EngineTests.DetectsMemoryLeaks PROPERTIES
            PASS_REGULAR_EXPRESSION "${leak_report_pattern}")
    elseif("address" IN_LIST WW_SANITIZERS)
        add_test(NAME EngineTests.DetectsMemoryLeaks COMMAND ${leak_probe_command})
        set_tests_properties(EngineTests.DetectsMemoryLeaks PROPERTIES
            PASS_REGULAR_EXPRESSION "${leak_report_pattern}")
    endif()
endif()
