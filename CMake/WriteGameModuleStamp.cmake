# Writes the stamp of a game module, WhiteWolfGame.wwmodule, once its library has been linked
# (docs/DECISIONS.md, D-136): what has to be known of the module before its library is loaded. The
# build runs it as a script, by ww_add_game_module (WhiteWolfModule.cmake):
#
#   cmake -DWW_GAME_MODULE_STAMP=<file> -DWW_GAME_MODULE_LIBRARY=<file> -DWW_GAME_MODULE_CLASSES=<file>
#       -DWW_GAME_MODULE_ENGINE_INTERFACE=<file> -DWW_GAME_MODULE_SOURCE_DIRECTORY=<directory>
#       -DWW_GAME_MODULE_COMPILER_ID=<text> -DWW_GAME_MODULE_COMPILER_VERSION=<text>
#       -DWW_GAME_MODULE_CONFIGURATION=<text> -DWW_GAME_MODULE_SANITIZERS=<text> -P WriteGameModuleStamp.cmake
#
# The classes are the file that WhiteWolfHeaderTool writes for --classes, and the engine's interface
# the one that it writes for --interface-hash. A variable that is not given, a file that is not there
# and one that does not hold what it should stop the script, which then writes no stamp.
cmake_minimum_required(VERSION 3.25)

include("${CMAKE_CURRENT_LIST_DIR}/WhiteWolfModule.cmake")

foreach(name IN ITEMS
    STAMP LIBRARY CLASSES ENGINE_INTERFACE SOURCE_DIRECTORY COMPILER_ID COMPILER_VERSION CONFIGURATION SANITIZERS)
    if(NOT DEFINED WW_GAME_MODULE_${name})
        message(FATAL_ERROR "WriteGameModuleStamp.cmake needs WW_GAME_MODULE_${name}.")
    endif()
endforeach()
if(NOT IS_ABSOLUTE "${WW_GAME_MODULE_STAMP}")
    message(FATAL_ERROR "WriteGameModuleStamp.cmake: the stamp needs a whole path: ${WW_GAME_MODULE_STAMP}")
endif()
foreach(name IN ITEMS LIBRARY CLASSES ENGINE_INTERFACE)
    if(NOT EXISTS "${WW_GAME_MODULE_${name}}")
        message(FATAL_ERROR "WriteGameModuleStamp.cmake: there is no file ${WW_GAME_MODULE_${name}}")
    endif()
endforeach()

file(READ "${WW_GAME_MODULE_ENGINE_INTERFACE}" engine_interface)
string(LENGTH "${engine_interface}" engine_interface_length)
if(NOT engine_interface MATCHES "^[0-9a-f]+$" OR NOT engine_interface_length EQUAL 16)
    message(FATAL_ERROR
        "WriteGameModuleStamp.cmake: ${WW_GAME_MODULE_ENGINE_INTERFACE} does not hold the hash of an interface")
endif()

file(READ "${WW_GAME_MODULE_CLASSES}" classes_text)
string(JSON classes_type ERROR_VARIABLE json_error TYPE "${classes_text}" Classes)
if(json_error OR NOT classes_type STREQUAL "ARRAY")
    message(FATAL_ERROR "WriteGameModuleStamp.cmake: ${WW_GAME_MODULE_CLASSES} does not hold a list of classes")
endif()
string(JSON classes GET "${classes_text}" Classes)

file(SIZE "${WW_GAME_MODULE_LIBRARY}" library_size)
# Whole seconds since the beginning of 1970 in UTC, whatever the time zone.
file(TIMESTAMP "${WW_GAME_MODULE_LIBRARY}" library_write_time "%s")

set(stamp "{\n  \"Format\": \"WhiteWolfGameModule\",\n  \"Version\": 1")
ww_append_json_string(stamp CompilerId "${WW_GAME_MODULE_COMPILER_ID}")
ww_append_json_string(stamp CompilerVersion "${WW_GAME_MODULE_COMPILER_VERSION}")
ww_append_json_string(stamp Configuration "${WW_GAME_MODULE_CONFIGURATION}")
ww_append_json_string(stamp Sanitizers "${WW_GAME_MODULE_SANITIZERS}")
ww_append_json_string(stamp EngineInterface "${engine_interface}")
ww_append_json_string(stamp SourceDirectory "${WW_GAME_MODULE_SOURCE_DIRECTORY}")
string(APPEND stamp
    ",\n  \"Library\": {\"Size\": ${library_size}, \"WriteTimeSeconds\": ${library_write_time}}"
    ",\n  \"Classes\": ${classes}\n}\n")
file(WRITE "${WW_GAME_MODULE_STAMP}" "${stamp}")
