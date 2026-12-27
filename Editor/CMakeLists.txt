# The editor module: WhiteWolfEditorCore.dll.
#
# Everything the editor can do lives in this module, as commands that need no window (see
# docs/DECISIONS.md, D-040), so that the unit tests and the agent interface drive the same code
# as the editor's user interface.

ww_add_module(Editor
    OUTPUT_NAME WhiteWolfEditorCore
    PUBLIC_DEPENDENCIES Engine
    PRIVATE_DEPENDENCIES imgui)

# The editor's executable is an entry point and nothing more.
add_executable(WhiteWolfEditor Main.cpp)
ww_apply_compiler_settings(WhiteWolfEditor)
target_link_libraries(WhiteWolfEditor PRIVATE Editor)
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES Main.cpp)

ww_add_module_tests(Editor)
if(TARGET EditorTests)
    # The tests borrow the engine tests' FScopedLogCapture and FScopedTempDirectory, which are
    # headers without dependencies.
    target_include_directories(EditorTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/Tests")

    # The engine's test plugins, which the tests load by their paths (D-116).
    add_dependencies(EditorTests TestPluginBase TestPluginDependent)

    # The program that stands in for CMake where a test builds scripts, and the game modules that it
    # leaves as what was built (D-139).
    add_dependencies(EditorTests ProcessTestProgram
        TestGameModuleFirstStamp TestGameModuleSecondStamp TestGameModuleClashingStamp
        TestGameModuleEagerStamp)

    # Pictures of the user interface are compared with reference images kept beside the tests. A
    # picture that does not match is written to the build directory, never into the repository.
    set_source_files_properties(Tests/Ui/EditorUiTests.cpp PROPERTIES
        COMPILE_DEFINITIONS
            "WW_REFERENCE_IMAGE_DIRECTORY=\"${CMAKE_CURRENT_SOURCE_DIR}/Tests/Ui/ReferenceImages\";WW_TEST_OUTPUT_DIRECTORY=\"${CMAKE_BINARY_DIR}/TestOutput\"")

    # Runs the compiler on the scripts of a project, with the commands that FScriptBuildCommands makes,
    # and loads what it made: a test case by itself, which the run of all tests skips. Its logs stay in
    # TestOutput/CompilesAGameModule.
    set_source_files_properties(Tests/Scripts/GameModuleCompileTests.cpp PROPERTIES
        COMPILE_DEFINITIONS "WW_TEST_OUTPUT_DIRECTORY=\"${CMAKE_BINARY_DIR}/TestOutput\"")
    add_test(NAME EditorTests.CompilesAGameModule
        COMMAND EditorTests
            "--test-case=The scripts of a project are compiled into a module that the engine loads"
            --no-skip)
    set_tests_properties(EditorTests.CompilesAGameModule PROPERTIES
        FAIL_REGULAR_EXPRESSION "Detected memory leaks!;test cases: *0 [|]")

    # An editor that ends while its scripts cannot be unloaded leaves their classes registered until
    # the process ends: a test case by itself, in a process of its own, which the run of all tests skips.
    # The process cannot remove a library that is loaded, so a script gives it a temporary directory of
    # its own and removes that after it.
    add_test(NAME EditorTests.LeavesScriptsThatCannotBeUnloaded
        COMMAND "${CMAKE_COMMAND}"
            "-DTESTS=$<TARGET_FILE:EditorTests>"
            "-DTEST_CASE=An editor that ends while its scripts cannot be unloaded says so and leaves them loaded"
            "-DOUTPUT=${CMAKE_BINARY_DIR}/TestOutput"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/Tests/Scripts/RunTestThatLeavesScripts.cmake")
    set_tests_properties(EditorTests.LeavesScriptsThatCannotBeUnloaded PROPERTIES
        FAIL_REGULAR_EXPRESSION "Detected memory leaks!;test cases: *0 [|]")

    # Starts the executable as an agent would, with messages on its standard input, and checks
    # what it writes to its standard output. The unit tests cover what the server answers; this
    # covers the wiring of the process: the command line, the streams and a clean exit.
    add_test(NAME WhiteWolfEditor.ServesAnAgent
        COMMAND "${CMAKE_COMMAND}"
            "-DEDITOR=$<TARGET_FILE:WhiteWolfEditor>"
            "-DMESSAGES=${CMAKE_CURRENT_SOURCE_DIR}/Tests/Agent/AgentSession.jsonl"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/Tests/Agent/RunAgentSession.cmake")
    set_tests_properties(WhiteWolfEditor.ServesAnAgent PROPERTIES
        FAIL_REGULAR_EXPRESSION "Detected memory leaks!")

    # Starts the executable with a path of letters of other languages on its command line, which it
    # has to take as it was given: Windows keeps a command line in UTF-16.
    add_test(NAME WhiteWolfEditor.TakesPathsOfAnyLetters
        COMMAND "${CMAKE_COMMAND}"
            "-DEDITOR=$<TARGET_FILE:WhiteWolfEditor>"
            "-DOUTPUT=${CMAKE_BINARY_DIR}/TestOutput"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/Tests/RunScreenshotOfAnyName.cmake")
    set_tests_properties(WhiteWolfEditor.TakesPathsOfAnyLetters PROPERTIES
        FAIL_REGULAR_EXPRESSION "Detected memory leaks!")
endif()
