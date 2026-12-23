# The build of a project's game module (docs/DECISIONS.md, D-136): a CMake project of its own, which
# makes the library WhiteWolfGame and its stamp from the scripts of a game, against an engine that is
# built already. It is no part of the engine's build. The editor configures it for the project that is
# open, in a directory of that project, with the generator and the compiler that built the engine
# (FScriptBuildCommands):
#
#   cmake -S <engine>/CMake/GameModule -B <directory> -G <generator> ... -DWW_GAME_MODULE_BUILD=<file>
#       -DWW_GAME_SOURCE_DIRECTORY=<directory> -DWW_GAME_OUTPUT_DIRECTORY=<directory>
#
# WW_GAME_MODULE_BUILD is the GameModule.json of the engine's build, WW_GAME_SOURCE_DIRECTORY the
# directory of the scripts, and what is built goes to a directory in WW_GAME_OUTPUT_DIRECTORY that is
# called by the configuration, the one that GameModule.json is of. Each is a whole path, with forward
# slashes.
cmake_minimum_required(VERSION 3.25)

foreach(name IN ITEMS WW_GAME_MODULE_BUILD WW_GAME_SOURCE_DIRECTORY WW_GAME_OUTPUT_DIRECTORY)
    if(NOT DEFINED ${name})
        message(FATAL_ERROR "The build of a game module needs ${name}.")
    endif()
    if(NOT IS_ABSOLUTE "${${name}}")
        message(FATAL_ERROR "The build of a game module needs a whole path as ${name}: ${${name}}")
    endif()
endforeach()
if(NOT EXISTS "${WW_GAME_MODULE_BUILD}" OR IS_DIRECTORY "${WW_GAME_MODULE_BUILD}")
    message(FATAL_ERROR "There is no file ${WW_GAME_MODULE_BUILD}: build the engine.")
endif()
# What the engine's build says of itself decides what is configured here, so a change of it does it again.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${WW_GAME_MODULE_BUILD}")
file(READ "${WW_GAME_MODULE_BUILD}" engine_build)

string(JSON format ERROR_VARIABLE json_error GET "${engine_build}" Format)
if(json_error OR NOT format STREQUAL "WhiteWolfGameModuleBuild")
    message(FATAL_ERROR
        "${WW_GAME_MODULE_BUILD} does not say what a game module is built with: \"Format\" must be "
        "\"WhiteWolfGameModuleBuild\"")
endif()
string(JSON format_version ERROR_VARIABLE json_error GET "${engine_build}" Version)
if(json_error OR NOT format_version STREQUAL "1")
    message(FATAL_ERROR "The \"Version\" of ${WW_GAME_MODULE_BUILD} must be 1")
endif()
foreach(key IN ITEMS Configuration Sanitizers EngineSourceDirectory EngineLibrary EngineImportLibrary HeaderTool
    GlmIncludeDirectory EngineInterface)
    string(JSON build_${key} ERROR_VARIABLE json_error GET "${engine_build}" ${key})
    if(json_error)
        message(FATAL_ERROR "${WW_GAME_MODULE_BUILD} has no \"${key}\"")
    endif()
endforeach()
foreach(key IN ITEMS EngineLibrary EngineImportLibrary HeaderTool EngineInterface)
    if(NOT EXISTS "${build_${key}}")
        message(FATAL_ERROR
            "The \"${key}\" of ${WW_GAME_MODULE_BUILD}, ${build_${key}}, is not there: build the engine.")
    endif()
endforeach()
foreach(directory IN ITEMS "${build_EngineSourceDirectory}/Engine/Public" "${build_GlmIncludeDirectory}")
    if(NOT IS_DIRECTORY "${directory}")
        message(FATAL_ERROR
            "The directory ${directory}, which ${WW_GAME_MODULE_BUILD} needs, is not there: configure the engine.")
    endif()
endforeach()
if(NOT IS_DIRECTORY "${WW_GAME_SOURCE_DIRECTORY}")
    message(FATAL_ERROR "There is no directory ${WW_GAME_SOURCE_DIRECTORY}, which should have the scripts.")
endif()

# The module is built in the configuration of the engine and in no other. A generator that is told the
# configuration by the configure has it from there (CMAKE_BUILD_TYPE).
get_property(is_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(is_multi_config)
    set(CMAKE_CONFIGURATION_TYPES "${build_Configuration}" CACHE STRING "The configuration of the engine" FORCE)
endif()

project(WhiteWolfGame
    DESCRIPTION "The scripts of a White Wolf Engine game"
    LANGUAGES CXX)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/..")
include(WhiteWolfGlobalSettings)
include(WhiteWolfCompilerSettings)
include(WhiteWolfModule)

# The name by which ww_add_game_module writes the sanitizers into the stamp.
set(WW_SANITIZERS "${build_Sanitizers}")
ww_enable_sanitizers("${WW_SANITIZERS}")

find_package(Threads REQUIRED)

# glm, whose headers the engine's include, external to the compiler as in the engine's own build.
add_library(glm INTERFACE IMPORTED)
target_include_directories(glm INTERFACE "${build_GlmIncludeDirectory}")

# The engine as its own build made it. Its headers are not external to the compiler, as they are not for
# the modules of the engine's own build, so that both compile them with the same options.
add_library(Engine SHARED IMPORTED)
set_target_properties(Engine PROPERTIES
    IMPORTED_LOCATION "${build_EngineLibrary}"
    IMPORTED_IMPLIB "${build_EngineImportLibrary}"
    SYSTEM OFF)
target_include_directories(Engine INTERFACE "${build_EngineSourceDirectory}/Engine/Public")
target_compile_definitions(Engine INTERFACE "ENGINE_API=DLLIMPORT")
target_link_libraries(Engine INTERFACE Threads::Threads glm)

ww_add_game_module(WhiteWolfGame
    SOURCE_DIRECTORY "${WW_GAME_SOURCE_DIRECTORY}"
    OUTPUT_DIRECTORY "${WW_GAME_OUTPUT_DIRECTORY}/$<CONFIG>"
    ENGINE_INTERFACE "${build_EngineInterface}"
    HEADER_TOOL "${build_HeaderTool}")
