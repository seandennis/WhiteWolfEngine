# Writes the built descriptor of a plugin, the file <name>.wwplugin that the engine reads beside the
# binaries (docs/DECISIONS.md, D-214): the plugin's own descriptor with one member added, "Classes", the
# names of the classes that the plugin's library registers. The build runs it as a script, by
# ww_add_plugin (WhiteWolfModule.cmake), once the header tool has written the classes:
#
#   cmake -DWW_PLUGIN_SOURCE_DESCRIPTOR=<file> -DWW_PLUGIN_CLASSES=<file> -DWW_PLUGIN_BUILT_DESCRIPTOR=<file>
#       -P WritePluginDescriptor.cmake
#
# The classes are the file that WhiteWolfHeaderTool writes for --classes. The built descriptor is left
# alone where its text would be the same. A variable that is not given, a file that is not there and one
# that does not hold what it should stop the script, which then writes nothing.
#
# The plugin's own text is kept, and the member is put in before its closing brace. The text is not
# written anew with string(JSON ... SET ...), which makes another text of it without a word: a byte that
# is not UTF-8 becomes a letter, and of a key that is given twice one is left. The engine refuses both,
# and would take what the build had made of them.
cmake_minimum_required(VERSION 3.25)

foreach(name IN ITEMS SOURCE_DESCRIPTOR CLASSES BUILT_DESCRIPTOR)
    if(NOT DEFINED WW_PLUGIN_${name})
        message(FATAL_ERROR "WritePluginDescriptor.cmake needs WW_PLUGIN_${name}.")
    endif()
endforeach()
if(NOT IS_ABSOLUTE "${WW_PLUGIN_BUILT_DESCRIPTOR}")
    message(FATAL_ERROR
        "WritePluginDescriptor.cmake: the built descriptor needs a whole path: ${WW_PLUGIN_BUILT_DESCRIPTOR}")
endif()
foreach(name IN ITEMS SOURCE_DESCRIPTOR CLASSES)
    if(NOT EXISTS "${WW_PLUGIN_${name}}")
        message(FATAL_ERROR "WritePluginDescriptor.cmake: there is no file ${WW_PLUGIN_${name}}")
    endif()
endforeach()

# The bytes are asked and not the text: on Windows a text ends for file(READ) at a byte 1A, and a pattern
# sees a text only up to a byte 00, so what follows either would be dropped without a word. A tab and the
# two characters of a line break are what JSON may have between its parts.
file(READ "${WW_PLUGIN_SOURCE_DESCRIPTOR}" text)
file(READ "${WW_PLUGIN_SOURCE_DESCRIPTOR}" hex HEX)
string(REGEX MATCHALL ".." bytes "${hex}")
if(bytes MATCHES "(^|;)(0[0-8bcef]|1[0-9a-f])(;|$)")
    message(FATAL_ERROR
        "WritePluginDescriptor.cmake: ${WW_PLUGIN_SOURCE_DESCRIPTOR} has a control character, which no JSON has "
        "outside an escape")
endif()

string(JSON root_type ERROR_VARIABLE json_error TYPE "${text}")
if(json_error OR NOT root_type STREQUAL "OBJECT")
    message(FATAL_ERROR "WritePluginDescriptor.cmake: ${WW_PLUGIN_SOURCE_DESCRIPTOR} is not a JSON object")
endif()
string(JSON own_classes_type ERROR_VARIABLE json_error TYPE "${text}" Classes)
if(NOT json_error)
    message(FATAL_ERROR
        "WritePluginDescriptor.cmake: ${WW_PLUGIN_SOURCE_DESCRIPTOR} has \"Classes\" already, which the build writes")
endif()

file(READ "${WW_PLUGIN_CLASSES}" classes_text)
string(JSON classes_type ERROR_VARIABLE json_error TYPE "${classes_text}" Classes)
if(json_error OR NOT classes_type STREQUAL "ARRAY")
    message(FATAL_ERROR "WritePluginDescriptor.cmake: ${WW_PLUGIN_CLASSES} does not hold a list of classes")
endif()

# The names are put into the text as they are, so nothing but the name of a class may get there. The type
# is asked because true reads as ON, and what the pattern matched is held against the whole name because a
# pattern sees a name only up to a character U+0000, which an escape can put into one.
set(quoted_classes "")
string(JSON class_count LENGTH "${classes_text}" Classes)
if(class_count GREATER 0)
    math(EXPR last_index "${class_count} - 1")
    foreach(index RANGE ${last_index})
        string(JSON class_type TYPE "${classes_text}" Classes ${index})
        string(JSON class GET "${classes_text}" Classes ${index})
        set(is_class_name ON)
        if(NOT class_type STREQUAL "STRING" OR NOT class MATCHES "^[A-Za-z_][A-Za-z0-9_]*$")
            set(is_class_name OFF)
        elseif(NOT CMAKE_MATCH_0 STREQUAL class)
            set(is_class_name OFF)
        endif()
        if(NOT is_class_name)
            message(FATAL_ERROR
                "WritePluginDescriptor.cmake: ${WW_PLUGIN_CLASSES} names a class \"${class}\", which no class can be "
                "called")
        endif()
        list(APPEND quoted_classes "\"${class}\"")
    endforeach()
endif()
list(JOIN quoted_classes ", " joined_classes)

if(NOT text MATCHES "}[ \t\r\n]*$")
    message(FATAL_ERROR
        "WritePluginDescriptor.cmake: something follows the closing brace of ${WW_PLUGIN_SOURCE_DESCRIPTOR}")
endif()
string(FIND "${text}" "}" closing_brace REVERSE)
string(SUBSTRING "${text}" 0 ${closing_brace} head)
string(REGEX REPLACE "[ \t\r\n]+$" "" head "${head}")
# Of several carriage returns before a line feed, file(READ) leaves some. The built file would then be read
# back as another text than was written, and be written again each time the script runs. A carriage return
# anywhere else stays: inside a string the engine refuses it, and without it the engine would take a
# descriptor that it refuses as the plugin has it.
string(REGEX REPLACE "\r+\n" "\n" head "${head}")
set(built_text "${head},\n  \"Classes\": [${joined_classes}]\n}\n")

# What was made is checked before it is written: the closing brace that was found may have been one of a
# comment, or of a second object.
string(JSON own_member_count LENGTH "${text}")
math(EXPR expected_member_count "${own_member_count} + 1")
string(JSON built_member_count ERROR_VARIABLE count_error LENGTH "${built_text}")
string(JSON built_class_count ERROR_VARIABLE class_error LENGTH "${built_text}" Classes)
if(count_error OR class_error OR NOT built_member_count EQUAL expected_member_count
    OR NOT built_class_count EQUAL class_count)
    message(FATAL_ERROR
        "WritePluginDescriptor.cmake: ${WW_PLUGIN_SOURCE_DESCRIPTOR} cannot be given its classes: with them it is not "
        "a JSON object of one member more, as where a comma or a comment stands before its closing brace")
endif()

if(EXISTS "${WW_PLUGIN_BUILT_DESCRIPTOR}")
    file(READ "${WW_PLUGIN_BUILT_DESCRIPTOR}" present_text)
    if(present_text STREQUAL built_text)
        return()
    endif()
endif()
get_filename_component(built_directory "${WW_PLUGIN_BUILT_DESCRIPTOR}" DIRECTORY)
file(MAKE_DIRECTORY "${built_directory}")
file(WRITE "${WW_PLUGIN_BUILT_DESCRIPTOR}" "${built_text}")
