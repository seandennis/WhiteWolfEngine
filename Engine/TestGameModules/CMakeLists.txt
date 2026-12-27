# Game modules that exist only for the tests of what loads one (docs/DECISIONS.md, D-136), each built
# from a directory of its own as a project's scripts are: First; Second, which has the module's classes
# as they are after somebody has gone on writing, one of them changed, one new and one gone;
# Clashing, which has a class of the name of a class of the plugin TestPluginBase; and Eager, whose code
# gives the log two sinks and a handler of fatal errors while the system loads it. Nothing links them.
# All of them are the library WhiteWolfGame, so each is built into a directory of its own,
# TestGameModules/<Name>/ beside the binaries.

ww_get_binary_directory(binary_directory)

foreach(name IN ITEMS First Second Clashing Eager)
    ww_add_game_module(TestGameModule${name}
        SOURCE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/${name}"
        OUTPUT_DIRECTORY "${binary_directory}/TestGameModules/${name}"
        ENGINE_INTERFACE "${binary_directory}/WhiteWolfEngine.wwinterface"
        WARNINGS_AS_ERRORS)
    set_target_properties(TestGameModule${name} TestGameModule${name}Stamp PROPERTIES FOLDER "Tests/TestGameModules")
endforeach()
