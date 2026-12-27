# Starts the editor with a path in letters of other languages on its command line, and checks that
# the editor took the path as it was given: it draws its window into a picture at that path.
#
#   cmake -DEDITOR=<WhiteWolfEditor executable> -DOUTPUT=<whole path of the directory to write in>
#       -P RunScreenshotOfAnyName.cmake
#
# Windows keeps a command line in UTF-16. A program that reads it in the code page of the system,
# as main does, gets a path of other letters wrong, and writes the picture under another name.

cmake_minimum_required(VERSION 3.25)

if(NOT EDITOR OR NOT OUTPUT)
    message(FATAL_ERROR "Pass -DEDITOR=<executable> and -DOUTPUT=<directory>.")
endif()
if(NOT IS_ABSOLUTE "${OUTPUT}")
    message(FATAL_ERROR "OUTPUT must be a whole path: ${OUTPUT}")
endif()

# Letters of two, three and four bytes in UTF-8, beside those of the ASCII range.
set(picture "${OUTPUT}/Übung 勇者 🐺.png")
file(MAKE_DIRECTORY "${OUTPUT}")
file(REMOVE "${picture}")

execute_process(
    COMMAND "${EDITOR}" --screenshot "${picture}"
    OUTPUT_VARIABLE output
    ERROR_VARIABLE errors
    RESULT_VARIABLE result
    TIMEOUT 120)

# Shown in the test log, and searched by CTest for a report of leaked memory.
message(STATUS "Standard output of the editor:\n${output}")
message(STATUS "Standard error of the editor:\n${errors}")

if(NOT result EQUAL 0)
    message(FATAL_ERROR "The editor ended with '${result}' instead of 0.")
endif()
if(NOT EXISTS "${picture}")
    message(FATAL_ERROR "The editor wrote no picture at ${picture}.")
endif()
file(REMOVE "${picture}")
message(STATUS "The editor took the path as it was given.")
