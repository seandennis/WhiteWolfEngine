# Starts the build tools with paths in letters of other languages on their command lines, and checks
# that each took the paths as they were given: it reads what is there and writes what it makes there.
#
#   cmake -DHEADER_TOOL=<WhiteWolfHeaderTool executable> -DSHADER_COMPILER=<WhiteWolfShaderCompiler executable>
#       -DOUTPUT=<directory to write in> -P RunToolsOnAnyName.cmake
#
# Windows keeps a command line in UTF-16. A program that reads it in the code page of the system, as
# main does without a manifest that says otherwise, gets a path of other letters wrong.

cmake_minimum_required(VERSION 3.25)

if(NOT HEADER_TOOL OR NOT SHADER_COMPILER OR NOT OUTPUT)
    message(FATAL_ERROR "Pass -DHEADER_TOOL=<executable>, -DSHADER_COMPILER=<executable> and -DOUTPUT=<directory>.")
endif()
if(NOT IS_ABSOLUTE "${OUTPUT}")
    message(FATAL_ERROR "OUTPUT must be a whole path: ${OUTPUT}")
endif()

# Letters of two, three and four bytes in UTF-8, beside those of the ASCII range.
set(directory "${OUTPUT}/BuildTools/Übung 勇者 🐺")
file(REMOVE_RECURSE "${OUTPUT}/BuildTools")
file(WRITE "${directory}/Source/Door.h"
    "WCLASS()\nclass WDoor : public WObject\n{\n\tWW_DECLARE_CLASS(WDoor, WObject)\n};\n")
file(WRITE "${directory}/Source/Door.vert"
    "#version 460\nvoid main()\n{\n\tgl_Position = vec4(0.0);\n}\n")

# Runs a tool, which has to end with 0 and to have written each file of FILES.
function(ww_run_tool)
    cmake_parse_arguments(PARSE_ARGV 0 arg "" "" "COMMAND;FILES")
    execute_process(COMMAND ${arg_COMMAND}
        WORKING_DIRECTORY "${OUTPUT}/BuildTools"
        RESULT_VARIABLE result
        OUTPUT_VARIABLE output
        ERROR_VARIABLE output
        TIMEOUT 120)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "${arg_COMMAND} ended with '${result}' instead of 0:\n${output}")
    endif()
    foreach(file IN LISTS arg_FILES)
        if(NOT EXISTS "${file}")
            message(FATAL_ERROR "${arg_COMMAND} wrote no file ${file}.")
        endif()
    endforeach()
endfunction()

ww_run_tool(
    COMMAND "${HEADER_TOOL}" --output "${directory}/Door.generated.cpp" --classes "${directory}/Door.classes.json"
        --root "${directory}/Source"
    FILES "${directory}/Door.generated.cpp" "${directory}/Door.classes.json")
ww_run_tool(
    COMMAND "${HEADER_TOOL}" --interface-hash "${directory}/Door.wwinterface" --root "${directory}/Source"
    FILES "${directory}/Door.wwinterface")
ww_run_tool(
    COMMAND "${SHADER_COMPILER}" --output "${directory}/Door.shaders.cpp" --root "${directory}/Source"
    FILES "${directory}/Door.shaders.cpp")

file(REMOVE_RECURSE "${OUTPUT}/BuildTools")
message(STATUS "The build tools took the paths as they were given.")
