# Runs one test case that leaves the library of scripts loaded until its process ends, with a
# temporary directory of its own, and removes that directory once the process has ended.
#
#   cmake -DTESTS=<EditorTests executable> -DTEST_CASE=<name of the case> -DOUTPUT=<directory to write in>
#       -P RunTestThatLeavesScripts.cmake
#
# Windows removes no library that is loaded, so what the test puts into its temporary directory
# would stay in that of whoever runs the tests. The directory is made anew below OUTPUT, whose path
# is best short: the directory of a project and that of its loaded scripts come after it.

cmake_minimum_required(VERSION 3.25)

if(NOT TESTS OR NOT TEST_CASE OR NOT OUTPUT)
    message(FATAL_ERROR "Pass -DTESTS=<executable>, -DTEST_CASE=<name> and -DOUTPUT=<directory>.")
endif()
if(NOT IS_ABSOLUTE "${OUTPUT}")
    message(FATAL_ERROR "OUTPUT must be a whole path: ${OUTPUT}")
endif()

set(directory "${OUTPUT}/Left")
file(REMOVE_RECURSE "${directory}")
file(MAKE_DIRECTORY "${directory}")
file(TO_NATIVE_PATH "${directory}" temporary_directory)

# Windows reads TMP and TEMP, Linux TMPDIR. What the program writes goes to the output of this script,
# in which CTest looks for a leak and for a case that was not found.
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env
        "TMP=${temporary_directory}" "TEMP=${temporary_directory}" "TMPDIR=${temporary_directory}"
        "${TESTS}" "--test-case=${TEST_CASE}" --no-skip
    RESULT_VARIABLE result
    TIMEOUT 600)

file(REMOVE_RECURSE "${directory}")
if(NOT result EQUAL 0)
    message(FATAL_ERROR "The test ended with '${result}' instead of 0.")
endif()
