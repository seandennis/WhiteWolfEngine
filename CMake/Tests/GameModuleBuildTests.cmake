# Tests what a build of a game module is made from and what it makes (docs/DECISIONS.md, D-136). CTest
# runs it as CMake.BuildsGameModules, once the engine and its test modules are built:
#
#   cmake -DOUTPUT=<directory> -DBINARY_DIRECTORY=<directory> -D<value of the build>=... -P GameModuleBuildTests.cmake
#
# The top-level CMakeLists.txt gives the values of the build, by which GameModule.json and the stamps of
# the test modules (Engine/TestGameModules/) are checked. WriteGameModuleStamp.cmake is then run as a
# script on files that the test lays out in <OUTPUT>/GameModuleBuild, ww_add_game_module is called with
# what it refuses, and CMake/GameModule is configured with what it refuses. Everything that is not as it
# should be is named in one message. Nothing is compiled.
cmake_minimum_required(VERSION 3.25)

# Everything that the entry gives is asked for before anything is written, also what decides only whether
# something is checked. What a build can be without has to be given all the same, and may be empty.
foreach(name IN ITEMS OUTPUT BINARY_DIRECTORY GENERATOR MAKE_PROGRAM CXX_COMPILER COMPILER_ID COMPILER_VERSION
    ENGINE_LIBRARY ENGINE_IMPORT_LIBRARY HEADER_TOOL LIBRARY_NAME)
    if(NOT ${name})
        message(FATAL_ERROR "GameModuleBuildTests.cmake needs ${name}; see the top-level CMakeLists.txt.")
    endif()
endforeach()
foreach(name IN ITEMS GENERATOR_PLATFORM GENERATOR_TOOLSET GENERATOR_INSTANCE IS_MULTI_CONFIG CONFIGURATION SANITIZERS
    HAS_PROGRAM_DATABASE WARNINGS_AS_ERRORS)
    if(NOT DEFINED ${name})
        message(FATAL_ERROR "GameModuleBuildTests.cmake needs ${name}; see the top-level CMakeLists.txt.")
    endif()
endforeach()

if(NOT IS_ABSOLUTE "${OUTPUT}")
    message(FATAL_ERROR "GameModuleBuildTests.cmake writes below OUTPUT, which must be a whole path: ${OUTPUT}")
endif()

get_filename_component(source_directory "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
include("${source_directory}/CMake/WhiteWolfModule.cmake")

set(root "${OUTPUT}/GameModuleBuild")
file(REMOVE_RECURSE "${root}")
file(MAKE_DIRECTORY "${root}")

set(problems "")

# Ends the script with every problem that was found, in one message.
macro(ww_report_problems)
    list(JOIN problems "\n  " problem_lines)
    message(FATAL_ERROR "These are not as the build of game modules should leave them:\n  ${problem_lines}")
endmacro()

# Adds a problem unless the value at a path of keys, the arguments after <expected>, in the JSON <text> is
# <expected>.
function(ww_expect_value what text expected)
    string(JSON value ERROR_VARIABLE json_error GET "${text}" ${ARGN})
    if(json_error)
        list(APPEND problems "${what}: ${json_error}")
    elseif(NOT value STREQUAL expected)
        list(APPEND problems "${what}: ${ARGN} is \"${value}\", and should be \"${expected}\"")
    endif()
    set(problems "${problems}" PARENT_SCOPE)
endfunction()

# Adds a problem unless the list "Classes" of the JSON <text> is the classes given, in their order.
function(ww_expect_classes what text)
    string(JSON count ERROR_VARIABLE json_error LENGTH "${text}" Classes)
    set(classes "")
    if(NOT json_error AND count GREATER 0)
        math(EXPR last_index "${count} - 1")
        foreach(index RANGE ${last_index})
            string(JSON class ERROR_VARIABLE json_error GET "${text}" Classes ${index})
            list(APPEND classes "${class}")
        endforeach()
    endif()
    list(JOIN classes " " class_names)
    list(JOIN ARGN " " expected_names)
    if(json_error OR NOT class_names STREQUAL expected_names)
        list(APPEND problems "${what}: the classes are \"${class_names}\", and should be \"${expected_names}\"")
    endif()
    set(problems "${problems}" PARENT_SCOPE)
endfunction()

# Sets <variable> to the text of a file that the build makes. Where it is not there, that is a problem, and
# the text is an empty object.
function(ww_read_built_file variable path)
    set(text "{}")
    if(EXISTS "${path}")
        file(READ "${path}" text)
    else()
        list(APPEND problems "${path} is not there: build the whole build, not a part of it")
    endif()
    set(${variable} "${text}" PARENT_SCOPE)
    set(problems "${problems}" PARENT_SCOPE)
endfunction()

# GameModule.json: the values of this build, and files and a directory that are there.
set(interface_file "${BINARY_DIRECTORY}/WhiteWolfEngine.wwinterface")
ww_read_built_file(build "${BINARY_DIRECTORY}/GameModule.json")
ww_expect_value("GameModule.json" "${build}" "WhiteWolfGameModuleBuild" Format)
ww_expect_value("GameModule.json" "${build}" "1" Version)
ww_expect_value("GameModule.json" "${build}" "${CMAKE_COMMAND}" CMake)
ww_expect_value("GameModule.json" "${build}" "${GENERATOR}" Generator)
ww_expect_value("GameModule.json" "${build}" "${GENERATOR_PLATFORM}" GeneratorPlatform)
ww_expect_value("GameModule.json" "${build}" "${GENERATOR_TOOLSET}" GeneratorToolset)
ww_expect_value("GameModule.json" "${build}" "${GENERATOR_INSTANCE}" GeneratorInstance)
ww_expect_value("GameModule.json" "${build}" "${MAKE_PROGRAM}" MakeProgram)
ww_expect_value("GameModule.json" "${build}" "${CXX_COMPILER}" CxxCompiler)
ww_expect_value("GameModule.json" "${build}" "${COMPILER_ID}" CompilerId)
ww_expect_value("GameModule.json" "${build}" "${COMPILER_VERSION}" CompilerVersion)
ww_expect_value("GameModule.json" "${build}" "${CONFIGURATION}" Configuration)
ww_expect_value("GameModule.json" "${build}" "${SANITIZERS}" Sanitizers)
ww_expect_value("GameModule.json" "${build}" "${source_directory}" EngineSourceDirectory)
ww_expect_value("GameModule.json" "${build}" "${ENGINE_LIBRARY}" EngineLibrary)
ww_expect_value("GameModule.json" "${build}" "${ENGINE_IMPORT_LIBRARY}" EngineImportLibrary)
ww_expect_value("GameModule.json" "${build}" "${HEADER_TOOL}" HeaderTool)
ww_expect_value("GameModule.json" "${build}" "${interface_file}" EngineInterface)
foreach(key IN ITEMS CMake MakeProgram CxxCompiler EngineLibrary EngineImportLibrary HeaderTool EngineInterface)
    string(JSON path ERROR_VARIABLE json_error GET "${build}" ${key})
    if(json_error OR NOT EXISTS "${path}" OR IS_DIRECTORY "${path}")
        list(APPEND problems "GameModule.json: ${key} names \"${path}\", which is no file that is there")
    endif()
endforeach()
string(JSON glm_directory ERROR_VARIABLE json_error GET "${build}" GlmIncludeDirectory)
if(json_error OR NOT EXISTS "${glm_directory}/glm/glm.hpp")
    list(APPEND problems "GameModule.json: GlmIncludeDirectory is \"${glm_directory}\", which has no glm/glm.hpp")
endif()

# The test modules, each with its library, its stamp and its program database in a directory of its own.
set(First_classes
    WTestGameFastMover WTestGameMover WTestGameCounter WTestGameOnlyFirst WTestGameRootedObject WTestGameRooter)
set(Second_classes WTestGameMover WTestGameNew)
set(Clashing_classes WTestPluginComponent)
set(Eager_classes WTestGameEager)
ww_read_built_file(engine_interface "${interface_file}")
foreach(name IN ITEMS First Second Clashing Eager)
    set(directory "${BINARY_DIRECTORY}/TestGameModules/${name}")
    set(library "${directory}/${LIBRARY_NAME}")
    ww_read_built_file(stamp "${directory}/WhiteWolfGame.wwmodule")
    ww_expect_value("${name}" "${stamp}" "WhiteWolfGameModule" Format)
    ww_expect_value("${name}" "${stamp}" "1" Version)
    ww_expect_value("${name}" "${stamp}" "${COMPILER_ID}" CompilerId)
    ww_expect_value("${name}" "${stamp}" "${COMPILER_VERSION}" CompilerVersion)
    ww_expect_value("${name}" "${stamp}" "${CONFIGURATION}" Configuration)
    ww_expect_value("${name}" "${stamp}" "${SANITIZERS}" Sanitizers)
    ww_expect_value("${name}" "${stamp}" "${engine_interface}" EngineInterface)
    ww_expect_value("${name}" "${stamp}" "${source_directory}/Engine/TestGameModules/${name}" SourceDirectory)
    ww_expect_classes("${name}" "${stamp}" ${${name}_classes})
    if(NOT EXISTS "${library}")
        list(APPEND problems "${library} is not there: build the whole build, not a part of it")
        continue()
    endif()
    file(SIZE "${library}" library_size)
    file(TIMESTAMP "${library}" library_write_time "%s")
    ww_expect_value("${name}" "${stamp}" "${library_size}" Library Size)
    ww_expect_value("${name}" "${stamp}" "${library_write_time}" Library WriteTimeSeconds)
    if(HAS_PROGRAM_DATABASE)
        if(NOT EXISTS "${directory}/WhiteWolfGame.pdb")
            list(APPEND problems "${name}: there is no program database beside the library")
        endif()
        # The library names its program database by its file name and nothing else.
        file(STRINGS "${library}" database_names REGEX "WhiteWolfGame[.]pdb")
        if(NOT database_names STREQUAL "WhiteWolfGame.pdb")
            list(APPEND problems "${name}: the library names its program database as \"${database_names}\"")
        endif()
    endif()
endforeach()
# First exports a class, so MSVC makes an import library, which goes where the library goes.
if(COMPILER_ID STREQUAL "MSVC" AND NOT EXISTS "${BINARY_DIRECTORY}/TestGameModules/First/WhiteWolfGame.lib")
    list(APPEND problems "First: there is no import library beside the library")
endif()
if(NOT WARNINGS_AS_ERRORS)
    list(APPEND problems "First: warnings are not errors in a test module")
endif()

# A module's files as WriteGameModuleStamp.cmake finds them, in a directory of letters of another language.
set(module_directory "${root}/Моя игра")
set(stamp_file "${module_directory}/WhiteWolfGame.wwmodule")
set(all_stamp_arguments
    "-DWW_GAME_MODULE_STAMP=${stamp_file}"
    "-DWW_GAME_MODULE_LIBRARY=${module_directory}/Library.bin"
    "-DWW_GAME_MODULE_CLASSES=${module_directory}/Classes.json"
    "-DWW_GAME_MODULE_ENGINE_INTERFACE=${module_directory}/Engine.wwinterface"
    "-DWW_GAME_MODULE_SOURCE_DIRECTORY=${module_directory}/Source"
    "-DWW_GAME_MODULE_COMPILER_ID=Compiler"
    "-DWW_GAME_MODULE_COMPILER_VERSION=1.2.3"
    "-DWW_GAME_MODULE_CONFIGURATION=Debug"
    "-DWW_GAME_MODULE_SANITIZERS=address,undefined")

# Runs the script with <stamp_arguments> and then the arguments given, which win over those before them, and
# sets <result> and <output> to how it ended and what it said.
function(ww_write_stamp)
    execute_process(
        COMMAND "${CMAKE_COMMAND}" ${stamp_arguments} ${ARGN}
            -P "${source_directory}/CMake/WriteGameModuleStamp.cmake"
        WORKING_DIRECTORY "${root}"
        RESULT_VARIABLE result
        OUTPUT_VARIABLE output
        ERROR_VARIABLE output)
    set(result "${result}" PARENT_SCOPE)
    set(output "${output}" PARENT_SCOPE)
endfunction()

# Adds a problem unless what ran last failed with a message that has <words> in it, and wrote no stamp.
function(ww_expect_refused words)
    # CMake breaks the lines of a message where it likes.
    string(REGEX REPLACE "[ \n]+" " " output "${output}")
    string(FIND "${output}" "${words}" position)
    if(result EQUAL 0 OR position EQUAL -1)
        list(APPEND problems "nothing was refused with \"${words}\": the run ended with ${result}: ${output}")
    endif()
    if(EXISTS "${stamp_file}")
        list(APPEND problems "a stamp was written, and should have been refused with \"${words}\"")
        file(REMOVE "${stamp_file}")
    endif()
    set(problems "${problems}" PARENT_SCOPE)
endfunction()

# A library of five bytes that was written at a time known beforehand, 981173106 seconds after the
# beginning of 1970: a file that comes out of an archive has the time that the archive was given. The
# script runs five hours east of Greenwich, so that a time that is not UTC is another number.
set(ENV{TZ} "TST-5")
file(WRITE "${root}/Library.bin" "Bytes")
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E tar cf Library.tar --format=paxr "--mtime=2001-02-03 04:05:06 UTC" Library.bin
    WORKING_DIRECTORY "${root}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE output)
if(NOT result EQUAL 0)
    # What follows needs the library with its time, so the script ends here and names what it found. Without
    # the archive, file(ARCHIVE_EXTRACT) would end it in CMake's own words, with nothing of the list.
    list(APPEND problems "the archive of the library was not made, and nothing after it was tried: ${output}")
    ww_report_problems()
endif()
file(ARCHIVE_EXTRACT INPUT "${root}/Library.tar" DESTINATION "${module_directory}")
file(WRITE "${module_directory}/Classes.json" "{\"Classes\": [\"WSecond\", \"WFirst\"]}\n")
file(WRITE "${module_directory}/Engine.wwinterface" "0123456789abcdef")
set(stamp_arguments ${all_stamp_arguments})
ww_write_stamp()
if(NOT result EQUAL 0)
    list(APPEND problems "WriteGameModuleStamp.cmake failed: ${output}")
endif()
ww_read_built_file(stamp "${stamp_file}")
ww_expect_value("the stamp" "${stamp}" "WhiteWolfGameModule" Format)
ww_expect_value("the stamp" "${stamp}" "1" Version)
ww_expect_value("the stamp" "${stamp}" "Compiler" CompilerId)
ww_expect_value("the stamp" "${stamp}" "1.2.3" CompilerVersion)
ww_expect_value("the stamp" "${stamp}" "Debug" Configuration)
ww_expect_value("the stamp" "${stamp}" "address,undefined" Sanitizers)
ww_expect_value("the stamp" "${stamp}" "0123456789abcdef" EngineInterface)
ww_expect_value("the stamp" "${stamp}" "${module_directory}/Source" SourceDirectory)
ww_expect_value("the stamp" "${stamp}" "5" Library Size)
ww_expect_value("the stamp" "${stamp}" "981173106" Library WriteTimeSeconds)
ww_expect_classes("the stamp" "${stamp}" WSecond WFirst)

# The stamp that is there is written again, for a module without classes, a build that names no
# configuration and no sanitizers, and another interface.
file(WRITE "${module_directory}/Classes.json" "{\"Classes\": []}\n")
file(WRITE "${module_directory}/Engine.wwinterface" "fedcba9876543210")
ww_write_stamp("-DWW_GAME_MODULE_CONFIGURATION=" "-DWW_GAME_MODULE_SANITIZERS=")
ww_read_built_file(stamp "${stamp_file}")
ww_expect_value("the second stamp" "${stamp}" "" Configuration)
ww_expect_value("the second stamp" "${stamp}" "" Sanitizers)
ww_expect_value("the second stamp" "${stamp}" "fedcba9876543210" EngineInterface)
ww_expect_classes("the second stamp" "${stamp}")
file(REMOVE "${stamp_file}")

# What the script refuses: each variable left out, each file that is not there, and files of other text.
foreach(name IN ITEMS
    STAMP LIBRARY CLASSES ENGINE_INTERFACE SOURCE_DIRECTORY COMPILER_ID COMPILER_VERSION CONFIGURATION SANITIZERS)
    list(FILTER stamp_arguments EXCLUDE REGEX "^-DWW_GAME_MODULE_${name}=")
    ww_write_stamp()
    ww_expect_refused("needs WW_GAME_MODULE_${name}.")
    set(stamp_arguments ${all_stamp_arguments})
endforeach()
ww_write_stamp("-DWW_GAME_MODULE_STAMP=WhiteWolfGame.wwmodule")
ww_expect_refused("the stamp needs a whole path: WhiteWolfGame.wwmodule")
if(EXISTS "${root}/WhiteWolfGame.wwmodule")
    list(APPEND problems "a stamp was written into the working directory")
endif()
foreach(name IN ITEMS LIBRARY CLASSES ENGINE_INTERFACE)
    ww_write_stamp("-DWW_GAME_MODULE_${name}=${root}/Missing")
    ww_expect_refused("there is no file ${root}/Missing")
endforeach()
foreach(text IN ITEMS "" "0123456789abcde" "0123456789abcdef0" "0123456789abcdeF" "0123456789abcde\n")
    file(WRITE "${root}/Text" "${text}")
    ww_write_stamp("-DWW_GAME_MODULE_ENGINE_INTERFACE=${root}/Text")
    ww_expect_refused("does not hold the hash of an interface")
endforeach()
foreach(text IN ITEMS "" "WFirst" "{}" "{\"Classes\": \"WFirst\"}")
    file(WRITE "${root}/Text" "${text}")
    ww_write_stamp("-DWW_GAME_MODULE_CLASSES=${root}/Text")
    ww_expect_refused("does not hold a list of classes")
endforeach()

# A text with the characters that JSON has a meaning for comes back as it was.
set(member "{\"First\": 1")
ww_append_json_string(member Text "C:\\Games\\\"New\"\\")
ww_expect_value("ww_append_json_string" "${member}}" "C:\\Games\\\"New\"\\" Text)
ww_expect_value("ww_append_json_string" "${member}}" "1" First)

# Runs CMake with the arguments given on a script or project that calls ww_add_game_module.
function(ww_run_cmake)
    execute_process(COMMAND "${CMAKE_COMMAND}" ${ARGN}
        WORKING_DIRECTORY "${root}"
        RESULT_VARIABLE result
        OUTPUT_VARIABLE output
        ERROR_VARIABLE output)
    set(result "${result}" PARENT_SCOPE)
    set(output "${output}" PARENT_SCOPE)
endfunction()
set(include_module "include([==[${source_directory}/CMake/WhiteWolfModule.cmake]==])\n")

# What ww_add_game_module refuses, each before it declares a target, which a script cannot do.
file(MAKE_DIRECTORY "${root}/Source")
set(source_argument "SOURCE_DIRECTORY [==[${root}/Source]==]")
set(output_argument "OUTPUT_DIRECTORY [==[${root}/Out]==]")
set(interface_argument "ENGINE_INTERFACE [==[${root}/Text]==]")
function(ww_expect_call_refused arguments words)
    file(WRITE "${root}/Call.cmake" "${include_module}ww_add_game_module(Module ${arguments})\n")
    ww_run_cmake(-P "${root}/Call.cmake")
    ww_expect_refused("ww_add_game_module(Module): ${words}")
    set(problems "${problems}" PARENT_SCOPE)
endfunction()
ww_expect_call_refused("${output_argument} ${interface_argument}" "SOURCE_DIRECTORY is missing")
ww_expect_call_refused("${source_argument} ${interface_argument}" "OUTPUT_DIRECTORY is missing")
ww_expect_call_refused("${source_argument} ${output_argument}" "ENGINE_INTERFACE is missing")
ww_expect_call_refused("${source_argument} ${output_argument} ${interface_argument} Another"
    "unknown arguments: Another")
ww_expect_call_refused("SOURCE_DIRECTORY Source ${output_argument} ${interface_argument}"
    "SOURCE_DIRECTORY must be a whole path: Source")
ww_expect_call_refused("${source_argument} OUTPUT_DIRECTORY Out ${interface_argument}"
    "OUTPUT_DIRECTORY must be a whole path: Out")
ww_expect_call_refused("${source_argument} ${output_argument} ENGINE_INTERFACE Text"
    "ENGINE_INTERFACE must be a whole path: Text")
foreach(name IN ITEMS Missing Text)
    ww_expect_call_refused("SOURCE_DIRECTORY [==[${root}/${name}]==] ${output_argument} ${interface_argument}"
        "there is no directory ${root}/${name}")
endforeach()
string(CONCAT path_words "CMake cannot build from a directory whose path has a semicolon or a square bracket "
    "without its other half")
foreach(name IN ITEMS "One [two" "One ]two" "One;two")
    file(MAKE_DIRECTORY "${root}/${name}")
    ww_expect_call_refused("SOURCE_DIRECTORY [==[${root}/${name}]==] ${output_argument} ${interface_argument}"
        "${path_words}: ${root}/${name}")
endforeach()

# The sources are the headers and source files of the directory and its folders and nothing else, also
# where the name of the directory is a pattern that another one matches. A script cannot look for them,
# so this is a project, in which add_library says what it is given and ends the configure.
file(WRITE "${root}/Game [old]/Door.cpp" "")
file(WRITE "${root}/Game [old]/Scripts/Door.h" "")
file(WRITE "${root}/Game [old]/Scripts/Door.txt" "")
file(WRITE "${root}/Game o/Window.cpp" "")
function(ww_configure_project output_directory)
    file(WRITE "${root}/Project/CMakeLists.txt"
        "cmake_minimum_required(VERSION 3.25)\n"
        "project(GameModuleBuildTests NONE)\n"
        "${include_module}"
        "function(add_library)\n"
        "    message(FATAL_ERROR \"\${ARGN}\")\n"
        "endfunction()\n"
        "ww_add_game_module(Module SOURCE_DIRECTORY [==[${root}/Game [old]]==]\n"
        "    OUTPUT_DIRECTORY [==[${output_directory}]==] ${interface_argument})\n")
    ww_run_cmake(-G "${GENERATOR}" "-DCMAKE_MAKE_PROGRAM=${MAKE_PROGRAM}"
        -S "${root}/Project" -B "${root}/ProjectBuild")
    string(REPLACE ";" " " output "${output}")
    set(result "${result}" PARENT_SCOPE)
    set(output "${output}" PARENT_SCOPE)
endfunction()
ww_configure_project("${root}/Out/$<CONFIG>")
ww_expect_refused("Module SHARED ${root}/Game [old]/Door.cpp ${root}/Game [old]/Scripts/Door.h Call Stack")
if(IS_MULTI_CONFIG)
    ww_configure_project("${root}/Out")
    ww_expect_refused("OUTPUT_DIRECTORY must have $<CONFIG> in it")
endif()

# What the project of a game's module (CMake/GameModule) refuses, before it looks for a compiler: a
# variable left out, a path that is not whole, a file that is not what the engine's build writes, and a
# file or a directory that it needs and that is not there.
file(WRITE "${root}/Build.json" "${build}")
set(all_module_arguments
    "-DWW_GAME_MODULE_BUILD=${root}/Build.json"
    "-DWW_GAME_SOURCE_DIRECTORY=${root}/Source"
    "-DWW_GAME_OUTPUT_DIRECTORY=${root}/Out")
function(ww_expect_module_refused words)
    file(REMOVE_RECURSE "${root}/ModuleBuild")
    ww_run_cmake(-G "${GENERATOR}" "-DCMAKE_MAKE_PROGRAM=${MAKE_PROGRAM}" ${module_arguments} ${ARGN}
        -S "${source_directory}/CMake/GameModule" -B "${root}/ModuleBuild")
    ww_expect_refused("${words}")
    if(EXISTS "${root}/Out")
        list(APPEND problems "something was built that should have been refused with \"${words}\"")
    endif()
    set(problems "${problems}" PARENT_SCOPE)
endfunction()
foreach(name IN ITEMS MODULE_BUILD SOURCE_DIRECTORY OUTPUT_DIRECTORY)
    set(module_arguments ${all_module_arguments})
    list(FILTER module_arguments EXCLUDE REGEX "^-DWW_GAME_${name}=")
    ww_expect_module_refused("needs WW_GAME_${name}.")
    ww_expect_module_refused("needs a whole path as WW_GAME_${name}: Some/Path" "-DWW_GAME_${name}=Some/Path")
endforeach()
set(module_arguments ${all_module_arguments})
ww_expect_module_refused("There is no file ${root}/Missing" "-DWW_GAME_MODULE_BUILD=${root}/Missing")
ww_expect_module_refused("There is no file ${root}/Source" "-DWW_GAME_MODULE_BUILD=${root}/Source")
foreach(text IN ITEMS "" "[]" "{\"Version\": 1}" "{\"Format\": \"WhiteWolfGameModule\", \"Version\": 1}")
    file(WRITE "${root}/Build.json" "${text}")
    ww_expect_module_refused("\"Format\" must be \"WhiteWolfGameModuleBuild\"")
endforeach()
foreach(version IN ITEMS "" ", \"Version\": 2")
    file(WRITE "${root}/Build.json" "{\"Format\": \"WhiteWolfGameModuleBuild\"${version}}")
    ww_expect_module_refused("The \"Version\" of ${root}/Build.json must be 1")
endforeach()
# What follows needs the values of GameModule.json, most of it to take one out or to change one. Where its
# text is no JSON object, CMake would end the script there in its own words, with nothing of the list. An
# object is equal to the empty one or has a first member.
string(JSON is_empty_object ERROR_VARIABLE json_error EQUAL "${build}" "{}")
if(NOT json_error AND NOT is_empty_object)
    string(JSON first_member ERROR_VARIABLE json_error MEMBER "${build}" 0)
endif()
if(json_error)
    list(APPEND problems "GameModule.json is no JSON object, so nothing after this that needs its values was tried")
    ww_report_problems()
endif()
foreach(key IN ITEMS Configuration Sanitizers EngineSourceDirectory EngineLibrary EngineImportLibrary HeaderTool
    GlmIncludeDirectory EngineInterface)
    string(JSON changed_build REMOVE "${build}" ${key})
    file(WRITE "${root}/Build.json" "${changed_build}")
    ww_expect_module_refused("${root}/Build.json has no \"${key}\"")
endforeach()
foreach(key IN ITEMS EngineLibrary EngineImportLibrary HeaderTool EngineInterface)
    string(JSON changed_build SET "${build}" ${key} "\"${root}/Missing\"")
    file(WRITE "${root}/Build.json" "${changed_build}")
    ww_expect_module_refused("The \"${key}\" of ${root}/Build.json, ${root}/Missing, is not there: build the engine.")
endforeach()
# The engine's headers are looked for in the directory that has them, and a file is no directory.
string(JSON changed_build SET "${build}" EngineSourceDirectory "\"${root}\"")
file(WRITE "${root}/Build.json" "${changed_build}")
ww_expect_module_refused("The directory ${root}/Engine/Public, which ${root}/Build.json needs, is not there")
string(JSON changed_build SET "${build}" GlmIncludeDirectory "\"${root}/Build.json\"")
file(WRITE "${root}/Build.json" "${changed_build}")
ww_expect_module_refused("The directory ${root}/Build.json, which ${root}/Build.json needs, is not there")
file(WRITE "${root}/Build.json" "${build}")
ww_expect_module_refused("There is no directory ${root}/Missing, which should have the scripts"
    "-DWW_GAME_SOURCE_DIRECTORY=${root}/Missing")

if(problems)
    ww_report_problems()
endif()
message(STATUS "The build of game modules left what it should, and WriteGameModuleStamp.cmake wrote what it should.")
file(REMOVE_RECURSE "${root}")
