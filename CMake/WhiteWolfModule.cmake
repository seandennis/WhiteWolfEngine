# Helpers for declaring engine modules and their unit tests.
#
# A module is a DLL with this layout:
#   <Module>/Public/    headers other modules may include
#   <Module>/Private/   sources and module-internal headers
#   <Module>/Tests/     unit tests (see ww_add_module_tests)
#
# Symbols are exported with a per-module macro named <MODULE>_API (ENGINE_API for the Engine
# module). The macro expands to DLLEXPORT while the module itself is being compiled and to
# DLLIMPORT for every target that links to it.

# ww_generate_reflection(<target> ROOTS <dir>... [HEADER_TOOL <target or path>] [CLASSES <file>])
#
# Runs WhiteWolfHeaderTool over every header below the given directories and compiles the source
# file it writes into <target>. That file registers the classes marked with WCLASS(), with their
# WPROPERTY() members and WFUNCTION() functions. HEADER_TOOL is the tool where it is not a target of
# this build called WhiteWolfHeaderTool: another target, or the whole path of the program. CLASSES is a
# file that the tool writes the names of those classes to, as JSON.
#
# The tool runs on every build, so a header that was added, changed or deleted is always picked
# up. It leaves the generated file untouched when its content would not change, so nothing is
# compiled again unless the reflected declarations really changed.
function(ww_generate_reflection target)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "HEADER_TOOL;CLASSES" "ROOTS")
    if(arg_UNPARSED_ARGUMENTS OR NOT arg_ROOTS)
        message(FATAL_ERROR
            "ww_generate_reflection(${target}): expected ROOTS <dir>... [HEADER_TOOL <target or path>] "
            "[CLASSES <file>]")
    endif()
    set(header_tool WhiteWolfHeaderTool)
    if(arg_HEADER_TOOL)
        set(header_tool "${arg_HEADER_TOOL}")
    endif()

    set(generated_source "${CMAKE_CURRENT_BINARY_DIR}/Generated/${target}.generated.cpp")
    set(root_arguments "")
    foreach(root IN LISTS arg_ROOTS)
        list(APPEND root_arguments --root "${root}")
    endforeach()
    set(classes_arguments "")
    if(arg_CLASSES)
        set(classes_arguments --classes "${arg_CLASSES}")
    endif()

    add_custom_target(${target}Reflection
        COMMAND "${header_tool}" --output "${generated_source}" ${classes_arguments} ${root_arguments}
        BYPRODUCTS "${generated_source}" ${arg_CLASSES}
        COMMENT "Generating reflection code for ${target}"
        VERBATIM)
    set_target_properties(${target}Reflection PROPERTIES FOLDER "Generated")

    target_sources(${target} PRIVATE "${generated_source}")
    add_dependencies(${target} ${target}Reflection)
    source_group("Generated" FILES "${generated_source}")
endfunction()

# ww_add_shaders(<target> ROOT <dir>)
#
# Runs WhiteWolfShaderCompiler over the GLSL shaders (*.vert, *.frag) below the given directory
# and compiles the source file it writes into <target>. That file holds the compiled SPIR-V of
# every shader, so the shaders are part of the module and no shader file is needed at run time.
#
# The tool runs on every build, so a shader, or a file a shader includes, that was added, changed
# or deleted is always picked up, and a shader that does not compile fails the build. It leaves
# the generated file untouched when its content would not change.
function(ww_add_shaders target)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "ROOT" "")
    if(arg_UNPARSED_ARGUMENTS OR NOT arg_ROOT)
        message(FATAL_ERROR "ww_add_shaders(${target}): expected ROOT <dir>")
    endif()

    set(generated_source "${CMAKE_CURRENT_BINARY_DIR}/Generated/${target}.shaders.cpp")
    # Listed as the sources of the custom target only so that an IDE shows them.
    file(GLOB_RECURSE shader_files CONFIGURE_DEPENDS "${arg_ROOT}/*")

    add_custom_target(${target}Shaders
        COMMAND WhiteWolfShaderCompiler --output "${generated_source}" --root "${arg_ROOT}"
        BYPRODUCTS "${generated_source}"
        COMMENT "Compiling shaders for ${target}"
        VERBATIM
        SOURCES ${shader_files})
    set_target_properties(${target}Shaders PROPERTIES FOLDER "Generated")
    source_group(TREE "${arg_ROOT}" FILES ${shader_files})

    target_sources(${target} PRIVATE "${generated_source}")
    add_dependencies(${target} ${target}Shaders)
    source_group("Generated" FILES "${generated_source}")
endfunction()

# ww_add_module(<name>
#     [OUTPUT_NAME <file name>]
#     [CLASSES <file>]
#     [PUBLIC_DEPENDENCIES <target>...]
#     [PRIVATE_DEPENDENCIES <target>...])
#
# Declares the module DLL from every source file under Public/ and Private/. Files are found
# by globbing, so adding or removing a file needs no CMake change. Reflection code is generated
# for the headers in both directories. CLASSES is a file that the names of the module's reflected
# classes are written to (see ww_generate_reflection).
function(ww_add_module name)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "OUTPUT_NAME;CLASSES" "PUBLIC_DEPENDENCIES;PRIVATE_DEPENDENCIES")
    if(arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "ww_add_module(${name}): unknown arguments: ${arg_UNPARSED_ARGUMENTS}")
    endif()

    file(GLOB_RECURSE public_headers CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/Public/*.h")
    file(GLOB_RECURSE private_sources CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/Private/*.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/Private/*.h")

    add_library(${name} SHARED ${public_headers} ${private_sources})
    ww_apply_compiler_settings(${name})

    string(TOUPPER "${name}" upper_name)
    target_compile_definitions(${name}
        PRIVATE "${upper_name}_API=DLLEXPORT"
        INTERFACE "${upper_name}_API=DLLIMPORT")
    target_include_directories(${name}
        PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Public"
        PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Private")
    target_link_libraries(${name}
        PUBLIC ${arg_PUBLIC_DEPENDENCIES}
        PRIVATE ${arg_PRIVATE_DEPENDENCIES})

    if(arg_OUTPUT_NAME)
        set_target_properties(${name} PROPERTIES OUTPUT_NAME "${arg_OUTPUT_NAME}")
    endif()

    source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${public_headers} ${private_sources})

    set(classes_arguments "")
    if(arg_CLASSES)
        set(classes_arguments CLASSES "${arg_CLASSES}")
    endif()
    ww_generate_reflection(${name}
        ROOTS "${CMAKE_CURRENT_SOURCE_DIR}/Public" "${CMAKE_CURRENT_SOURCE_DIR}/Private"
        ${classes_arguments})
endfunction()

# ww_get_binary_directory(<variable>)
#
# Sets <variable> to the directory that executables and libraries are built into, which
# WhiteWolfGlobalSettings.cmake makes one for all of them: Binaries/<Config>/ with a generator of several
# configurations, where the value is a generator expression, and Binaries/ otherwise. It names the
# directory without naming a target, so that a target that a library depends on can write there.
function(ww_get_binary_directory variable)
    get_property(is_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
    if(is_multi_config)
        set(${variable} "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/$<CONFIG>" PARENT_SCOPE)
    else()
        set(${variable} "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}" PARENT_SCOPE)
    endif()
endfunction()

# ww_append_json_string(<variable> <name> <text>)
#
# Adds the member <name>, whose value is <text> as a string, to the text of a JSON object that
# <variable> holds, which has a member already and is not closed yet. The text is a path or another
# value of a build: backslashes and quotes in it are escaped, and it has no control characters.
function(ww_append_json_string variable name text)
    string(REPLACE "\\" "\\\\" text "${text}")
    string(REPLACE "\"" "\\\"" text "${text}")
    set(${variable} "${${variable}},\n  \"${name}\": \"${text}\"" PARENT_SCOPE)
endfunction()

# ww_add_game_module(<target>
#     SOURCE_DIRECTORY <dir>
#     OUTPUT_DIRECTORY <dir>
#     ENGINE_INTERFACE <file>
#     [HEADER_TOOL <target or path>]
#     [WARNINGS_AS_ERRORS])
#
# Declares a game module (docs/DECISIONS.md, D-136): the library WhiteWolfGame, with the scripts of a
# game, which the engine loads and unloads while it runs. It is built from every .h and .cpp file in
# SOURCE_DIRECTORY and the folders below it. The directories and ENGINE_INTERFACE are given by their
# whole paths. A header is included by its path below SOURCE_DIRECTORY, and the reflection code is
# generated with HEADER_TOOL (see ww_generate_reflection). The module links the target Engine and
# nothing else. WHITEWOLFGAME_API exports a symbol of it.
#
# Everything that is built goes into OUTPUT_DIRECTORY, which no other module may have, as all of them
# have the same file names, and so do the configurations of one: with a generator of several
# configurations the directory has to have the generator expression $<CONFIG> in it. Beside the
# library, <target>Stamp writes WhiteWolfGame.wwmodule there, the stamp by which a module is checked
# before it is loaded (WriteGameModuleStamp.cmake). It is written again when the library or
# ENGINE_INTERFACE, the file of the engine's interface, is newer than it: a module that did not have to
# be built again for new headers of the engine fits them. Whoever needs the module to be built depends
# on <target>Stamp, which is part of the whole build.
#
# Warnings are those of the engine's own modules. They are errors only with WARNINGS_AS_ERRORS, which
# the engine gives its test modules: a game's code is its writer's.
function(ww_add_game_module target)
    cmake_parse_arguments(PARSE_ARGV 1 arg "WARNINGS_AS_ERRORS"
        "SOURCE_DIRECTORY;OUTPUT_DIRECTORY;ENGINE_INTERFACE;HEADER_TOOL" "")
    if(arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "ww_add_game_module(${target}): unknown arguments: ${arg_UNPARSED_ARGUMENTS}")
    endif()
    foreach(name IN ITEMS SOURCE_DIRECTORY OUTPUT_DIRECTORY ENGINE_INTERFACE)
        if(NOT arg_${name})
            message(FATAL_ERROR "ww_add_game_module(${target}): ${name} is missing")
        endif()
    endforeach()
    foreach(name IN ITEMS SOURCE_DIRECTORY OUTPUT_DIRECTORY ENGINE_INTERFACE)
        if(NOT IS_ABSOLUTE "${arg_${name}}")
            message(FATAL_ERROR "ww_add_game_module(${target}): ${name} must be a whole path: ${arg_${name}}")
        endif()
    endforeach()
    get_property(is_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
    if(is_multi_config AND NOT arg_OUTPUT_DIRECTORY MATCHES "[$]<CONFIG>")
        message(FATAL_ERROR
            "ww_add_game_module(${target}): OUTPUT_DIRECTORY must have $<CONFIG> in it, as the generator has several "
            "configurations: ${arg_OUTPUT_DIRECTORY}")
    endif()
    if(NOT IS_DIRECTORY "${arg_SOURCE_DIRECTORY}")
        message(FATAL_ERROR "ww_add_game_module(${target}): there is no directory ${arg_SOURCE_DIRECTORY}")
    endif()
    # The sources are a list, which a semicolon would divide in the wrong place, and a square bracket
    # without its other half would keep together.
    set(probe_list "${arg_SOURCE_DIRECTORY};${arg_SOURCE_DIRECTORY}")
    list(LENGTH probe_list probe_length)
    if(NOT probe_length EQUAL 2)
        message(FATAL_ERROR
            "ww_add_game_module(${target}): CMake cannot build from a directory whose path has a semicolon or a "
            "square bracket without its other half: ${arg_SOURCE_DIRECTORY}")
    endif()

    # What is a pattern to file(GLOB) in the name of a directory is made to stand for itself.
    string(REGEX REPLACE "([[*?])" "[\\1]" source_pattern "${arg_SOURCE_DIRECTORY}")
    file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${source_pattern}/*.h" "${source_pattern}/*.cpp")
    add_library(${target} SHARED ${sources})
    ww_apply_compiler_settings(${target})
    if(NOT arg_WARNINGS_AS_ERRORS)
        set_target_properties(${target} PROPERTIES COMPILE_WARNING_AS_ERROR OFF)
    endif()
    target_compile_definitions(${target} PRIVATE "WHITEWOLFGAME_API=DLLEXPORT")
    target_include_directories(${target} PRIVATE "${arg_SOURCE_DIRECTORY}")
    target_link_libraries(${target} PRIVATE Engine)
    if(MSVC)
        # The library names its program database by its file name alone, so that a debugger takes the one
        # beside the library also where both were copied.
        target_link_options(${target} PRIVATE "/PDBALTPATH:WhiteWolfGame.pdb")
    elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        # GCC marks the statics of templates and of inline functions as unique to the process, and the
        # system never unloads a library that has such a symbol. Clang makes none.
        target_compile_options(${target} PRIVATE -fno-gnu-unique)
    endif()

    set_target_properties(${target} PROPERTIES
        OUTPUT_NAME WhiteWolfGame
        RUNTIME_OUTPUT_DIRECTORY "${arg_OUTPUT_DIRECTORY}"
        LIBRARY_OUTPUT_DIRECTORY "${arg_OUTPUT_DIRECTORY}"
        ARCHIVE_OUTPUT_DIRECTORY "${arg_OUTPUT_DIRECTORY}"
        PDB_OUTPUT_DIRECTORY "${arg_OUTPUT_DIRECTORY}")
    source_group(TREE "${arg_SOURCE_DIRECTORY}" FILES ${sources})

    set(classes_file "${CMAKE_CURRENT_BINARY_DIR}/Generated/${target}.classes.json")
    set(header_tool_arguments "")
    if(arg_HEADER_TOOL)
        set(header_tool_arguments HEADER_TOOL "${arg_HEADER_TOOL}")
    endif()
    ww_generate_reflection(${target}
        ROOTS "${arg_SOURCE_DIRECTORY}"
        CLASSES "${classes_file}"
        ${header_tool_arguments})

    # A target of its own, because the stamp also has to follow the engine's interface, whose change need
    # not link the library again.
    set(stamp_script "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/WriteGameModuleStamp.cmake")
    set(stamp_file "${arg_OUTPUT_DIRECTORY}/WhiteWolfGame.wwmodule")
    add_custom_command(OUTPUT "${stamp_file}"
        COMMAND "${CMAKE_COMMAND}"
            "-DWW_GAME_MODULE_STAMP=${stamp_file}"
            "-DWW_GAME_MODULE_LIBRARY=$<TARGET_FILE:${target}>"
            "-DWW_GAME_MODULE_CLASSES=${classes_file}"
            "-DWW_GAME_MODULE_ENGINE_INTERFACE=${arg_ENGINE_INTERFACE}"
            "-DWW_GAME_MODULE_SOURCE_DIRECTORY=${arg_SOURCE_DIRECTORY}"
            "-DWW_GAME_MODULE_COMPILER_ID=${CMAKE_CXX_COMPILER_ID}"
            "-DWW_GAME_MODULE_COMPILER_VERSION=${CMAKE_CXX_COMPILER_VERSION}"
            "-DWW_GAME_MODULE_CONFIGURATION=$<CONFIG>"
            "-DWW_GAME_MODULE_SANITIZERS=${WW_SANITIZERS}"
            -P "${stamp_script}"
        DEPENDS ${target} "${classes_file}" "${arg_ENGINE_INTERFACE}" "${stamp_script}"
        COMMENT "Writing the stamp of the game module ${target}"
        VERBATIM)
    add_custom_target(${target}Stamp ALL DEPENDS "${stamp_file}")
    set_target_properties(${target}Stamp PROPERTIES FOLDER "Generated")
endfunction()

# ww_add_plugin(<name>
#     [TEST]
#     [PUBLIC_DEPENDENCIES <target>...]
#     [PRIVATE_DEPENDENCIES <target>...])
#
# Declares a plugin (docs/DECISIONS.md, D-116): a module (see ww_add_module) built from the
# directory that calls this function, which holds the plugin's descriptor, <name>.wwplugin, beside
# Public/ and Private/. The descriptor is read here, and each of its members is checked as the engine
# checks it (FPluginDescriptor), with its type, so that a plugin of the build is not left out for one of
# them when it is loaded. CMake's reader of JSON takes some texts that the engine's refuses, as those
# that D-116 names. The descriptor must not have "Classes", which only the build writes. Its "Name" must
# be <name>, and every plugin that it names among its "Dependencies" must be a plugin of this build,
# declared before it. The plugin is linked to each of them, and the configuration fails at its end if the
# plugin links to any other plugin (ww_check_plugin_links), so that the plugins it declares and those it
# links are the same. Editing the descriptor configures the build again.
# The build writes the descriptor, with the names of the plugin's classes added ("Classes"), into
# Plugins/ beside the binaries, where FPluginManager looks for it (WritePluginDescriptor.cmake, D-214),
# and the plugin's library is built beside the binaries, where the system finds what it needs. The
# plugin's own tests, <name>Tests, are built from its Tests/ directory. The plugin is added to the global
# property WW_PRODUCT_PLUGINS, the plugins of the product that this build has.
#
# TEST declares a plugin that exists only for the engine's tests: its descriptor goes to
# TestPlugins/ instead, and it has no tests of its own and is not a plugin of the product. A
# plugin of either kind depends only on plugins of its own kind, whose descriptors are in the same
# directory.
function(ww_add_plugin name)
    cmake_parse_arguments(PARSE_ARGV 1 arg "TEST" "" "PUBLIC_DEPENDENCIES;PRIVATE_DEPENDENCIES")
    if(arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "ww_add_plugin(${name}): unknown arguments: ${arg_UNPARSED_ARGUMENTS}")
    endif()

    # The name is that of the library and the descriptor (FPluginDescriptor::IsValidName).
    if(NOT name MATCHES "^[A-Za-z][A-Za-z0-9]*$")
        message(FATAL_ERROR
            "ww_add_plugin(${name}): a plugin's name is made of ASCII letters and digits, and begins with a letter")
    endif()
    string(TOUPPER "${name}" capital_name)
    if(capital_name MATCHES "^WHITEWOLF")
        message(FATAL_ERROR
            "ww_add_plugin(${name}): a plugin's name cannot begin with WhiteWolf, as the names of the engine's own "
            "libraries do")
    endif()
    if(capital_name MATCHES "^(CON|PRN|AUX|NUL|COM[0-9]|LPT[0-9])$")
        message(FATAL_ERROR
            "ww_add_plugin(${name}): ${name} is the name of a device to Windows, which keeps no file under it")
    endif()

    set(descriptor "${CMAKE_CURRENT_SOURCE_DIR}/${name}.wwplugin")
    if(NOT EXISTS "${descriptor}")
        message(FATAL_ERROR "ww_add_plugin(${name}): the plugin's descriptor ${descriptor} is missing")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${descriptor}")
    file(READ "${descriptor}" descriptor_text)

    string(JSON format ERROR_VARIABLE json_error GET "${descriptor_text}" Format)
    if(json_error OR NOT format STREQUAL "WhiteWolfPlugin")
        message(FATAL_ERROR
            "ww_add_plugin(${name}): ${descriptor} is not a plugin's descriptor: \"Format\" must be \"WhiteWolfPlugin\"")
    endif()
    # The format version that this build reads, FPluginDescriptor::FormatVersion. The types of this member and
    # of the name are asked too, as the engine asks them: GET gives a text and a number the same, and a
    # boolean as ON or OFF.
    string(JSON format_version ERROR_VARIABLE json_error GET "${descriptor_text}" Version)
    string(JSON version_type ERROR_VARIABLE type_error TYPE "${descriptor_text}" Version)
    if(json_error OR type_error OR NOT version_type STREQUAL "NUMBER" OR NOT format_version STREQUAL "1")
        message(FATAL_ERROR "ww_add_plugin(${name}): the \"Version\" of ${descriptor} must be 1")
    endif()
    string(JSON descriptor_name ERROR_VARIABLE json_error GET "${descriptor_text}" Name)
    string(JSON name_type ERROR_VARIABLE type_error TYPE "${descriptor_text}" Name)
    if(json_error OR type_error OR NOT name_type STREQUAL "STRING" OR NOT descriptor_name STREQUAL name)
        message(FATAL_ERROR "ww_add_plugin(${name}): the \"Name\" of ${descriptor} must be \"${name}\"")
    endif()

    # Three whole numbers without signs or leading zeros, each of which fits 32 bits with a sign
    # (FVersion::Parse). Their digits are compared as text, which is right for numbers of as many. A pattern
    # sees a text only up to a character U+0000, which an escape can put into one, so what it matched is held
    # against the whole text.
    string(JSON plugin_version ERROR_VARIABLE json_error GET "${descriptor_text}" PluginVersion)
    set(version_problem OFF)
    if(json_error OR NOT plugin_version MATCHES "^(0|[1-9][0-9]*)[.](0|[1-9][0-9]*)[.](0|[1-9][0-9]*)$")
        set(version_problem ON)
    elseif(NOT CMAKE_MATCH_0 STREQUAL plugin_version)
        set(version_problem ON)
    else()
        string(REPLACE "." ";" version_parts "${plugin_version}")
        foreach(version_part IN LISTS version_parts)
            string(LENGTH "${version_part}" part_length)
            if(part_length GREATER 10 OR (part_length EQUAL 10 AND version_part STRGREATER "2147483647"))
                set(version_problem ON)
            endif()
        endforeach()
    endif()
    if(version_problem)
        message(FATAL_ERROR
            "ww_add_plugin(${name}): the \"PluginVersion\" of ${descriptor} must be a version such as \"1.0.0\"")
    endif()

    string(JSON description_type ERROR_VARIABLE json_error TYPE "${descriptor_text}" Description)
    if(NOT json_error AND NOT description_type STREQUAL "STRING")
        message(FATAL_ERROR "ww_add_plugin(${name}): the \"Description\" of ${descriptor} must be a string")
    endif()

    # The build writes this member into the descriptor that it puts beside the binaries.
    string(JSON classes_type ERROR_VARIABLE json_error TYPE "${descriptor_text}" Classes)
    if(NOT json_error)
        message(FATAL_ERROR
            "ww_add_plugin(${name}): ${descriptor} must not have \"Classes\", which the build writes from the "
            "plugin's headers")
    endif()

    # The engine reads a descriptor with a key that it does not know, with a warning at every start.
    set(known_keys Format Version Name PluginVersion Description Dependencies)
    string(JSON key_count LENGTH "${descriptor_text}")
    math(EXPR last_key_index "${key_count} - 1")
    foreach(key_index RANGE ${last_key_index})
        string(JSON key MEMBER "${descriptor_text}" ${key_index})
        if(NOT key IN_LIST known_keys)
            message(FATAL_ERROR "ww_add_plugin(${name}): ${descriptor} has the unknown key \"${key}\"")
        endif()
    endforeach()

    string(JSON dependencies_type ERROR_VARIABLE json_error TYPE "${descriptor_text}" Dependencies)
    if(json_error OR NOT dependencies_type STREQUAL "ARRAY")
        message(FATAL_ERROR "ww_add_plugin(${name}): the \"Dependencies\" of ${descriptor} must be an array")
    endif()

    set(plugin_dependencies "")
    string(JSON dependency_count LENGTH "${descriptor_text}" Dependencies)
    if(dependency_count GREATER 0)
        math(EXPR last_index "${dependency_count} - 1")
        foreach(index RANGE ${last_index})
            string(JSON dependency_type TYPE "${descriptor_text}" Dependencies ${index})
            string(JSON dependency GET "${descriptor_text}" Dependencies ${index})
            if(NOT dependency_type STREQUAL "STRING")
                message(FATAL_ERROR
                    "ww_add_plugin(${name}): each of the \"Dependencies\" of ${descriptor} must be the name of a plugin")
            endif()
            if(dependency STREQUAL name)
                message(FATAL_ERROR "ww_add_plugin(${name}): ${name} depends on itself")
            endif()
            if(dependency IN_LIST plugin_dependencies)
                message(FATAL_ERROR "ww_add_plugin(${name}): ${descriptor} names the dependency ${dependency} twice")
            endif()
            set(dependency_descriptor "")
            set(dependency_is_test "")
            if(TARGET "${dependency}")
                get_target_property(dependency_descriptor "${dependency}" WW_PLUGIN_DESCRIPTOR)
                get_target_property(dependency_is_test "${dependency}" WW_PLUGIN_IS_TEST)
            endif()
            if(NOT TARGET "${dependency}" OR NOT dependency_descriptor)
                message(FATAL_ERROR
                    "ww_add_plugin(${name}): ${name} depends on ${dependency}, which is not a plugin of this build: "
                    "build ${dependency} too, and declare it before ${name}")
            endif()
            if(NOT dependency_is_test STREQUAL "${arg_TEST}")
                message(FATAL_ERROR
                    "ww_add_plugin(${name}): ${name} depends on ${dependency}, and only one of them is a plugin for the "
                    "tests: their descriptors would be in different directories")
            endif()
            list(APPEND plugin_dependencies "${dependency}")
        endforeach()
    endif()

    set(classes_file "${CMAKE_CURRENT_BINARY_DIR}/Generated/${name}.classes.json")
    ww_add_module(${name}
        PUBLIC_DEPENDENCIES Engine ${plugin_dependencies} ${arg_PUBLIC_DEPENDENCIES}
        PRIVATE_DEPENDENCIES ${arg_PRIVATE_DEPENDENCIES}
        CLASSES "${classes_file}")
    if(arg_TEST)
        set(descriptor_directory_name "TestPlugins")
        set(folder "Tests/TestPlugins")
    else()
        set(descriptor_directory_name "Plugins")
        set(folder "Plugins")
    endif()
    set_target_properties(${name} PROPERTIES
        WW_PLUGIN_DESCRIPTOR "${descriptor}"
        WW_PLUGIN_IS_TEST "${arg_TEST}"
        WW_PLUGIN_DEPENDENCIES "${plugin_dependencies}"
        FOLDER "${folder}")
    # What the plugin links is known only once every directory has been read, as its own
    # CMakeLists.txt may link more after this call. A deferred call reads its arguments when it is
    # made, so the name is written into the call now.
    cmake_language(EVAL CODE
        "cmake_language(DEFER DIRECTORY [==[${CMAKE_SOURCE_DIR}]==] CALL ww_check_plugin_links ${name})")

    # A target of its own writes the descriptor in every build, after the header tool has written the
    # classes, and changes the file only where its text is another. It cannot follow the library's link,
    # which a changed descriptor does not cause.
    ww_get_binary_directory(binary_directory)
    set(built_descriptor "${binary_directory}/${descriptor_directory_name}/${name}.wwplugin")
    add_custom_target(${name}Descriptor
        COMMAND "${CMAKE_COMMAND}"
            "-DWW_PLUGIN_SOURCE_DESCRIPTOR=${descriptor}"
            "-DWW_PLUGIN_CLASSES=${classes_file}"
            "-DWW_PLUGIN_BUILT_DESCRIPTOR=${built_descriptor}"
            -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/WritePluginDescriptor.cmake"
        COMMENT "Writing the descriptor of the plugin ${name}"
        VERBATIM
        SOURCES "${descriptor}")
    set_target_properties(${name}Descriptor PROPERTIES FOLDER "${folder}")
    add_dependencies(${name}Descriptor ${name}Reflection)
    add_dependencies(${name} ${name}Descriptor)

    if(NOT arg_TEST)
        set_property(GLOBAL APPEND PROPERTY WW_PRODUCT_PLUGINS ${name})
        ww_add_module_tests(${name})
    endif()
endfunction()

# ww_remove_stale_plugin_descriptors(<binaries directory> [<plugin>...])
#
# Removes the descriptors of the plugins of the product that are not among the plugins given,
# the plugins that this build has, from Plugins/ in the binaries directory and from Plugins/ in
# each of its directories, which are the directories of the configurations (D-116). A descriptor
# that a build of another configure left there, as before a plugin's option was turned off, would
# make the editor offer a plugin whose library is of an older build. The plugin's library is left:
# nothing loads it without its descriptor. Each descriptor that is removed is named in a message.
# The directories of the test plugins, TestPlugins/, are not looked into.
function(ww_remove_stale_plugin_descriptors binaries_directory)
    set(plugins ${ARGN})
    file(GLOB descriptors LIST_DIRECTORIES false
        "${binaries_directory}/Plugins/*.wwplugin"
        "${binaries_directory}/*/Plugins/*.wwplugin")
    foreach(descriptor IN LISTS descriptors)
        # The engine reads a descriptor only from a file called after its plugin, letter for letter.
        get_filename_component(file_name "${descriptor}" NAME)
        string(REGEX REPLACE "[.]wwplugin$" "" plugin "${file_name}")
        if(NOT plugin IN_LIST plugins)
            file(REMOVE "${descriptor}")
            message(STATUS "Removed the descriptor of the plugin ${plugin}, which this build does not have: ${descriptor}")
        endif()
    endforeach()
endfunction()

# ww_check_plugin_links(<name>)
#
# Fails the configuration if the plugin <name> links directly to a plugin that its descriptor
# does not name among its "Dependencies". The plugin manager activates a plugin together with the
# plugins that its descriptor names, and the system would load the library of any other that it
# links, whose classes would then be those of a plugin that is not active (D-116). ww_add_plugin
# calls it at the end of the configuration.
function(ww_check_plugin_links name)
    get_target_property(declared ${name} WW_PLUGIN_DEPENDENCIES)
    get_target_property(descriptor ${name} WW_PLUGIN_DESCRIPTOR)
    set(linked "")
    foreach(property IN ITEMS LINK_LIBRARIES INTERFACE_LINK_LIBRARIES)
        get_target_property(libraries ${name} ${property})
        if(libraries)
            list(APPEND linked ${libraries})
        endif()
    endforeach()
    foreach(library IN LISTS linked)
        if(NOT TARGET "${library}")
            continue()
        endif()
        get_target_property(library_descriptor "${library}" WW_PLUGIN_DESCRIPTOR)
        if(library_descriptor AND NOT library IN_LIST declared)
            message(FATAL_ERROR
                "ww_add_plugin(${name}): ${name} links to the plugin ${library}, which ${descriptor} does not name "
                "among its \"Dependencies\": name it there, or do not link to it")
        endif()
    endforeach()
endfunction()

# ww_add_test_executable(<target> [DEPENDENCIES <target>...])
#
# Declares <target>, a doctest executable built from every source file under Tests/, and
# registers it with CTest. Does nothing when WW_BUILD_TESTS is off.
function(ww_add_test_executable target)
    if(NOT WW_BUILD_TESTS)
        return()
    endif()

    cmake_parse_arguments(PARSE_ARGV 1 arg "" "" "DEPENDENCIES")
    if(arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "ww_add_test_executable(${target}): unknown arguments: ${arg_UNPARSED_ARGUMENTS}")
    endif()

    file(GLOB_RECURSE test_sources CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/*.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/*.h")

    add_executable(${target} ${test_sources})
    ww_apply_compiler_settings(${target})
    target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Tests")
    target_link_libraries(${target} PRIVATE doctest::doctest ${arg_DEPENDENCIES})
    # doctest keeps per-thread state in thread_local containers, and a thread_local is created in
    # every thread that starts, including the worker threads of a graphics driver. Those threads
    # are still running when the process exits, so their copies are never destroyed and show up
    # as leaks. Tests assert on the main thread only, so doctest needs no per-thread state.
    target_compile_definitions(${target} PRIVATE DOCTEST_CONFIG_NO_MULTITHREADING)
    set_target_properties(${target} PROPERTIES FOLDER "Tests")

    source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${test_sources})

    add_test(NAME ${target} COMMAND ${target})
    # The test executable switches on the memory leak report of the debug C runtime (see
    # FProcessDiagnostics). The report is written while the process exits, too late to change
    # the exit code, so the test is failed on its first line instead.
    set_tests_properties(${target} PROPERTIES FAIL_REGULAR_EXPRESSION "Detected memory leaks!")
endfunction()

# ww_add_module_tests(<module> [DEPENDENCIES <target>...])
#
# Declares <module>Tests, the unit tests of a module: a test executable (see
# ww_add_test_executable) that links to the module and has reflection code generated for the
# classes its test headers declare. Does nothing when WW_BUILD_TESTS is off.
function(ww_add_module_tests module)
    if(NOT WW_BUILD_TESTS)
        return()
    endif()

    cmake_parse_arguments(PARSE_ARGV 1 arg "" "" "DEPENDENCIES")
    if(arg_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "ww_add_module_tests(${module}): unknown arguments: ${arg_UNPARSED_ARGUMENTS}")
    endif()

    ww_add_test_executable(${module}Tests DEPENDENCIES ${module} ${arg_DEPENDENCIES})
    ww_generate_reflection(${module}Tests ROOTS "${CMAKE_CURRENT_SOURCE_DIR}/Tests")
endfunction()
