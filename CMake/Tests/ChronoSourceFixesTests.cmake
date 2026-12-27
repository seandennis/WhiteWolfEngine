# Tests ww_fix_pinned_source (Plugins/ChronoPhysics/CMake/ChronoSourceFixes.cmake, D-124). CTest runs it as
# CMake.FixesPinnedSources, also where every plugin is off, as nothing is downloaded for it:
#
#   cmake -DOUTPUT=<directory> -P ChronoSourceFixesTests.cmake
#
# <directory> is a whole path. It empties <directory>/ChronoSourceFixes, writes small files there, has the function fix
# them and fails with a message that names every case that did not come out as it should.
cmake_minimum_required(VERSION 3.25)

if(NOT IS_ABSOLUTE "${OUTPUT}")
    message(FATAL_ERROR
        "ChronoSourceFixesTests.cmake needs OUTPUT, the whole path of the directory to write into, not \"${OUTPUT}\".")
endif()

include("${CMAKE_CURRENT_LIST_DIR}/../../Plugins/ChronoPhysics/CMake/ChronoSourceFixes.cmake")

set(root "${OUTPUT}/ChronoSourceFixes")
file(REMOVE_RECURSE "${root}")

set(problems "")

# Has the function fix <file>, and adds a problem for each thing that is not as it should be:
#
#   CHANGED <TRUE|FALSE>   what the function has to say of whether it wrote the file. Where that is FALSE, the file has
#                          to be the same to the last byte, and not there if it was not there.
#   ERROR <part>...        what the sentence of the error has to hold. Without it there has to be no error.
function(ww_check_fix case file pinned_sha256 fixed_sha256 old_text new_text)
    cmake_parse_arguments(PARSE_ARGV 6 expected "" "CHANGED" "ERROR")
    set(bytes_before "none")
    if(EXISTS "${file}")
        file(SHA256 "${file}" bytes_before)
    endif()

    ww_fix_pinned_source(
        "${file}" "${pinned_sha256}" "${fixed_sha256}" "${old_text}" "${new_text}" is_changed error)

    if(NOT is_changed STREQUAL expected_CHANGED)
        list(APPEND problems "${case}: the function says ${is_changed} of whether it changed the file")
    endif()
    set(bytes_after "none")
    if(EXISTS "${file}")
        file(SHA256 "${file}" bytes_after)
    endif()
    if(NOT expected_CHANGED AND NOT bytes_after STREQUAL bytes_before)
        list(APPEND problems "${case}: the file is not as it was")
    endif()
    if(error AND NOT expected_ERROR)
        list(APPEND problems "${case}: there is an error: ${error}")
    endif()
    foreach(part IN LISTS expected_ERROR)
        string(FIND "${error}" "${part}" place)
        if(place EQUAL -1)
            list(APPEND problems "${case}: the error does not say \"${part}\": \"${error}\"")
        endif()
    endforeach()
    set(problems "${problems}" PARENT_SCOPE)
endfunction()

# Adds a problem unless the text of <file>, without its carriage returns, is <text>.
function(ww_check_text case file text)
    file(READ "${file}" found)
    string(REPLACE "\r" "" found "${found}")
    if(NOT "${found}" STREQUAL "${text}")
        list(APPEND problems "${case}: the file does not hold the text that it should")
        set(problems "${problems}" PARENT_SCOPE)
    endif()
endfunction()

# A source with all that CMake could take for something else: semicolons, square brackets that do not pair, backslashes,
# a dollar sign before a brace, quotation marks, an at sign and an empty line, and no line feed at its end.
set(old_text [==[Row[0] = "${Sign}" - Cross(U, P\\Q); // [old;]==])
set(new_text [==[Row[0] = "${Sign}" + Cross(D, P\;Q); // ]new;]==])
set(pinned_text [==[const char* Text = "a;b;;c\n\\";

int Row[2]; @OUTPUT@ $ENV{PATH} [[
	Row[0] = "${Sign}" - Cross(U, P\\Q); // [old; \
}; // the end; \]==])
set(fixed_text [==[const char* Text = "a;b;;c\n\\";

int Row[2]; @OUTPUT@ $ENV{PATH} [[
	Row[0] = "${Sign}" + Cross(D, P\;Q); // ]new; \
}; // the end; \]==])
string(SHA256 pinned_sha256 "${pinned_text}")
string(SHA256 fixed_sha256 "${fixed_text}")

set(file "${root}/Pinned.cpp")
file(WRITE "${file}" "${pinned_text}")
ww_check_fix("The pinned text" "${file}" ${pinned_sha256} ${fixed_sha256} "${old_text}" "${new_text}" CHANGED TRUE)
ww_check_text("The pinned text" "${file}" "${fixed_text}")
ww_check_fix("The same call again" "${file}" ${pinned_sha256} ${fixed_sha256} "${old_text}" "${new_text}"
    CHANGED FALSE)

# Carriage returns before the line feeds. file(WRITE) puts one more before each on Windows, and file(READ) takes one or
# two away, so that only of two does one reach the function.
foreach(returns "\r" "\r\r")
    string(LENGTH "${returns}" return_count)
    string(REPLACE "\n" "${returns}\n" pinned_text_with_returns "${pinned_text}")
    set(file "${root}/PinnedWithReturns${return_count}.cpp")
    file(WRITE "${file}" "${pinned_text_with_returns}")
    ww_check_fix("The pinned text with ${return_count} carriage returns before a line feed" "${file}"
        ${pinned_sha256} ${fixed_sha256} "${old_text}" "${new_text}" CHANGED TRUE)
    ww_check_text("The pinned text with ${return_count} carriage returns before a line feed" "${file}" "${fixed_text}")
endforeach()

# Written again, the file would lose them: it is seen to be left alone, not to be written as it was.
string(REPLACE "\n" "\r\n" fixed_text_with_returns "${fixed_text}")
set(file "${root}/FixedWithReturns.cpp")
file(WRITE "${file}" "${fixed_text_with_returns}")
ww_check_fix("The fixed text with carriage returns" "${file}" ${pinned_sha256} ${fixed_sha256}
    "${old_text}" "${new_text}" CHANGED FALSE)

set(other_text "${pinned_text} ")
string(SHA256 other_sha256 "${other_text}")
set(file "${root}/Other.cpp")
file(WRITE "${file}" "${other_text}")
ww_check_fix("Another text" "${file}" ${pinned_sha256} ${fixed_sha256} "${old_text}" "${new_text}"
    CHANGED FALSE ERROR "${file}" ${pinned_sha256} ${fixed_sha256} ${other_sha256})

set(file "${root}/Missing.cpp")
ww_check_fix("A file that is not there" "${file}" ${pinned_sha256} ${fixed_sha256} "${old_text}" "${new_text}"
    CHANGED FALSE ERROR "There is no file ${file}" ${pinned_sha256} ${fixed_sha256})
set(file "${root}/Folder.cpp")
file(MAKE_DIRECTORY "${file}")
ww_fix_pinned_source("${file}" ${pinned_sha256} ${fixed_sha256} "${old_text}" "${new_text}" is_changed error)
if(is_changed OR NOT error MATCHES "^There is no file ")
    list(APPEND problems "A folder: it is not taken for a file that is not there")
endif()

ww_check_fix("A path that is not whole" "Pinned.cpp" ${pinned_sha256} ${fixed_sha256} "${old_text}" "${new_text}"
    CHANGED FALSE ERROR "\"Pinned.cpp\" is not the whole path of a file")

# The mistakes that a fix itself can have. The hash of the result is right in the first, so that
# nothing but the count of the old text can refuse it.
set(twice_text "${pinned_text}\n${old_text}\n")
string(SHA256 twice_sha256 "${twice_text}")
string(REPLACE "${old_text}" "${new_text}" twice_fixed_text "${twice_text}")
string(SHA256 twice_fixed_sha256 "${twice_fixed_text}")
set(file "${root}/Twice.cpp")
file(WRITE "${file}" "${twice_text}")
ww_check_fix("A pinned text that holds the old text twice" "${file}" ${twice_sha256} ${twice_fixed_sha256}
    "${old_text}" "${new_text}" CHANGED FALSE ERROR "${file}" "does not hold the text that it replaces exactly once")

set(file "${root}/Without.cpp")
file(WRITE "${file}" "${pinned_text}")
ww_check_fix("A pinned text that does not hold the old text" "${file}" ${pinned_sha256} ${fixed_sha256}
    "not in the text" "${new_text}" CHANGED FALSE
    ERROR "${file}" "does not hold the text that it replaces exactly once")

string(REPLACE "${old_text}" "another text" result_text "${pinned_text}")
string(SHA256 result_sha256 "${result_text}")
set(file "${root}/WrongResult.cpp")
file(WRITE "${file}" "${pinned_text}")
ww_check_fix("A new text that does not make the fixed text" "${file}" ${pinned_sha256} ${fixed_sha256}
    "${old_text}" "another text" CHANGED FALSE ERROR "${file}" "makes a text with" ${result_sha256} ${fixed_sha256})

if(problems)
    list(JOIN problems "\n  " problem_lines)
    message(FATAL_ERROR "ww_fix_pinned_source did not do as it should:\n  ${problem_lines}")
endif()
message(STATUS "ww_fix_pinned_source fixed the pinned text, and left every other file as it was.")
file(REMOVE_RECURSE "${root}")
