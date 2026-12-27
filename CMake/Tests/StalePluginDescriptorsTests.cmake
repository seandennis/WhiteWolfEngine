# Tests ww_remove_stale_plugin_descriptors (CMake/WhiteWolfModule.cmake, D-116). CTest runs it as
# CMake.RemovesStalePluginDescriptors:
#
#   cmake -DOUTPUT=<directory> -P StalePluginDescriptorsTests.cmake
#
# <directory> is a whole path. It empties <directory>/StalePluginDescriptors, lays out directories of
# binaries in it as builds leave them, removes the descriptors of the plugins that a build does not
# have and fails with a message that names every file that is not as it should be.
cmake_minimum_required(VERSION 3.25)

if(NOT OUTPUT)
    message(FATAL_ERROR "StalePluginDescriptorsTests.cmake needs OUTPUT, the directory to write into.")
endif()
if(NOT IS_ABSOLUTE "${OUTPUT}")
    message(FATAL_ERROR
        "StalePluginDescriptorsTests.cmake writes below OUTPUT, which must be a whole path: ${OUTPUT}")
endif()

include("${CMAKE_CURRENT_LIST_DIR}/../WhiteWolfModule.cmake")

set(root "${OUTPUT}/StalePluginDescriptors")
file(REMOVE_RECURSE "${root}")

# Writes an empty file at each of the paths, below <directory>.
function(ww_write_test_files directory)
    foreach(path IN LISTS ARGN)
        file(WRITE "${directory}/${path}" "")
    endforeach()
endfunction()

set(problems "")

# Adds a problem for each of the paths, below <directory>, that is not there.
macro(ww_expect_kept directory)
    foreach(path IN ITEMS ${ARGN})
        if(NOT EXISTS "${directory}/${path}")
            list(APPEND problems "${path} was removed, and should have been kept")
        endif()
    endforeach()
endmacro()

# Adds a problem for each of the paths, below <directory>, that is still there.
macro(ww_expect_removed directory)
    foreach(path IN ITEMS ${ARGN})
        if(EXISTS "${directory}/${path}")
            list(APPEND problems "${path} was kept, and should have been removed")
        endif()
    endforeach()
endmacro()

# The descriptors of a build of several configurations and of one of a single configuration, a
# descriptor whose name is the plugin's in other capitals, a library, a file that is no descriptor,
# a directory whose name is that of a descriptor and the descriptor of a test plugin.
set(binaries "${root}/Binaries")
ww_write_test_files("${binaries}"
    Debug/Plugins/Kept.wwplugin
    Debug/Plugins/Stale.wwplugin
    Debug/Plugins/Notes.txt
    Debug/Plugins/Folder.wwplugin/Notes.txt
    Debug/Stale.dll
    Debug/TestPlugins/Stale.wwplugin
    Release/Plugins/Stale.wwplugin
    Release/Plugins/kept.wwplugin
    RelWithDebInfo/Plugins/Other.wwplugin
    Plugins/Stale.wwplugin
    Plugins/Kept.wwplugin)
ww_remove_stale_plugin_descriptors("${binaries}" Kept Missing)
ww_expect_kept("${binaries}"
    Debug/Plugins/Kept.wwplugin
    Debug/Plugins/Notes.txt
    Debug/Plugins/Folder.wwplugin/Notes.txt
    Debug/Stale.dll
    Debug/TestPlugins/Stale.wwplugin
    Plugins/Kept.wwplugin)
ww_expect_removed("${binaries}"
    Debug/Plugins/Stale.wwplugin
    Release/Plugins/Stale.wwplugin
    Release/Plugins/kept.wwplugin
    RelWithDebInfo/Plugins/Other.wwplugin
    Plugins/Stale.wwplugin)

# A build that has no plugins of the product keeps no descriptor.
set(no_plugins_binaries "${root}/NoPlugins")
ww_write_test_files("${no_plugins_binaries}" Debug/Plugins/Kept.wwplugin Plugins/Kept.wwplugin)
ww_remove_stale_plugin_descriptors("${no_plugins_binaries}")
ww_expect_removed("${no_plugins_binaries}" Debug/Plugins/Kept.wwplugin Plugins/Kept.wwplugin)

# A directory of binaries that nothing has built into yet is no error, and stays as it was.
ww_remove_stale_plugin_descriptors("${root}/NotBuilt" Kept)
if(EXISTS "${root}/NotBuilt")
    list(APPEND problems "NotBuilt was made, and should not have been")
endif()

if(problems)
    list(JOIN problems "\n  " problem_lines)
    message(FATAL_ERROR "ww_remove_stale_plugin_descriptors left these files as they should not be:\n  ${problem_lines}")
endif()
message(STATUS "ww_remove_stale_plugin_descriptors removed the descriptors of the plugins not built, and only those.")
file(REMOVE_RECURSE "${root}")
