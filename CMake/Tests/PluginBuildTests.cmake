# Tests what ww_add_plugin refuses and what it makes of a plugin that keeps every rule (docs/DECISIONS.md,
# D-116). CTest runs it as CMake.BuildsPlugins:
#
#   cmake -DOUTPUT=<directory> -DGENERATOR=<generator> -D<value of the build>=... -P PluginBuildTests.cmake
#
# The top-level CMakeLists.txt gives the values of the build. ww_add_plugin is called from scripts, for what
# it refuses before it asks for a target, and from projects of no language that are configured as the build
# is, for what needs targets. The test lays both out in <OUTPUT>/PluginBuild. Everything that is not as it
# should be is named in one message. Nothing is compiled.
cmake_minimum_required(VERSION 3.25)

# Everything that the entry gives is asked for before anything is written. What a build can be without has to
# be given all the same, and may be empty.
foreach(name IN ITEMS OUTPUT GENERATOR MAKE_PROGRAM)
    if(NOT ${name})
        message(FATAL_ERROR "PluginBuildTests.cmake needs ${name}; see the top-level CMakeLists.txt.")
    endif()
endforeach()
foreach(name IN ITEMS GENERATOR_PLATFORM GENERATOR_TOOLSET GENERATOR_INSTANCE)
    if(NOT DEFINED ${name})
        message(FATAL_ERROR "PluginBuildTests.cmake needs ${name}; see the top-level CMakeLists.txt.")
    endif()
endforeach()

if(NOT IS_ABSOLUTE "${OUTPUT}")
    message(FATAL_ERROR "PluginBuildTests.cmake writes below OUTPUT, which must be a whole path: ${OUTPUT}")
endif()

get_filename_component(source_directory "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)

set(root "${OUTPUT}/PluginBuild")
file(REMOVE_RECURSE "${root}")
file(MAKE_DIRECTORY "${root}")

set(problems "")

# Runs CMake in a directory with the arguments given, and sets <result> and <output> to how it ended and what
# it said.
function(ww_run_cmake working_directory)
    execute_process(COMMAND "${CMAKE_COMMAND}" ${ARGN}
        WORKING_DIRECTORY "${working_directory}"
        RESULT_VARIABLE result
        OUTPUT_VARIABLE output
        ERROR_VARIABLE output)
    set(result "${result}" PARENT_SCOPE)
    set(output "${output}" PARENT_SCOPE)
endfunction()

# Adds a problem unless what ran last failed with a message that has <words> in it. A run that warned of anything
# was not refused as it should be: the words can be the warning's, and something else have ended it.
function(ww_expect_refused what words)
    # CMake breaks the lines of a message where it likes.
    string(REGEX REPLACE "[ \n]+" " " output "${output}")
    string(FIND "${output}" "${words}" position)
    string(FIND "${output}" "CMake Warning" warning_position)
    if(result EQUAL 0 OR position EQUAL -1 OR NOT warning_position EQUAL -1)
        list(APPEND problems "${what}: nothing was refused with \"${words}\": the run ended with ${result}: ${output}")
    endif()
    set(problems "${problems}" PARENT_SCOPE)
endfunction()

# Adds a problem unless what ran last succeeded and said each of the words given.
function(ww_expect_configured what)
    string(REGEX REPLACE "[ \n]+" " " output "${output}")
    if(NOT result EQUAL 0)
        list(APPEND problems "${what}: the configure ended with ${result}: ${output}")
    endif()
    foreach(words IN LISTS ARGN)
        string(FIND "${output}" "${words}" position)
        if(position EQUAL -1)
            list(APPEND problems "${what}: the configure did not say \"${words}\": ${output}")
        endif()
    endforeach()
    set(problems "${problems}" PARENT_SCOPE)
endfunction()

# The descriptor that the cases change. A script has no targets, so there ww_add_plugin refuses it for Base,
# after every other check of its members has taken it: that refusal shows that something is taken.
set(wheels_descriptor [=[{
  "Format": "WhiteWolfPlugin",
  "Version": 1,
  "Name": "Wheels",
  "PluginVersion": "1.0.0",
  "Description": "A plugin of the test.",
  "Dependencies": ["Base"]
}
]=])
string(CONCAT needs_base "Wheels depends on Base, which is not a plugin of this build: build Base too, and declare it "
    "before Wheels")

# A script that sets no version has no IN_LIST before CMake 4, which ww_add_plugin uses.
set(include_module
    "cmake_minimum_required(VERSION 3.25)\ninclude([==[${source_directory}/CMake/WhiteWolfModule.cmake]==])\n")

# Calls ww_add_plugin(<name> <argument>...) from a script in the directory <root>/Calls/<case>, beside
# <name>.wwplugin with the text <descriptor>, or beside no descriptor where that is empty. Adds a problem
# unless the call is refused with <words>.
function(ww_expect_call_refused case name descriptor words)
    set(directory "${root}/Calls/${case}")
    list(JOIN ARGN " " arguments)
    file(WRITE "${directory}/Call.cmake" "${include_module}ww_add_plugin(\"${name}\" ${arguments})\n")
    if(NOT descriptor STREQUAL "")
        file(WRITE "${directory}/${name}.wwplugin" "${descriptor}")
    endif()
    ww_run_cmake("${directory}" -P Call.cmake)
    ww_expect_refused("${case}" "ww_add_plugin(${name}): ${words}")
    set(problems "${problems}" PARENT_SCOPE)
endfunction()

# The arguments and the name, each refused before the descriptor is looked for.
ww_expect_call_refused(UnknownArgument Wheels "" "unknown arguments: SOMETHING" SOMETHING)
set(letters_words "a plugin's name is made of ASCII letters and digits, and begins with a letter")
ww_expect_call_refused(NameBeginsWithDigit 2Wheels "" "${letters_words}")
ww_expect_call_refused(NameWithHyphen Wh-eels "" "${letters_words}")
ww_expect_call_refused(NameEmpty "" "" "${letters_words}")
# Only the words are asked for here: the console may write the letter in another encoding.
string(ASCII 195 164 letter)
file(WRITE "${root}/Calls/NameOfAnotherLanguage/Call.cmake" "${include_module}ww_add_plugin(\"R${letter}der\")\n")
ww_run_cmake("${root}/Calls/NameOfAnotherLanguage" -P Call.cmake)
ww_expect_refused(NameOfAnotherLanguage "${letters_words}")
ww_expect_call_refused(NameOfEngine whitewolfWheels ""
    "a plugin's name cannot begin with WhiteWolf, as the names of the engine's own libraries do")
foreach(device IN ITEMS Aux Com1 Lpt9)
    ww_expect_call_refused("NameOfDevice${device}" "${device}" ""
        "${device} is the name of a device to Windows, which keeps no file under it")
endforeach()

# Calls ww_add_plugin(Wheels) as ww_expect_call_refused does. The word DESCRIPTOR in <words> stands for the
# whole path of the descriptor.
function(ww_expect_descriptor_refused case descriptor words)
    string(REPLACE DESCRIPTOR "${root}/Calls/${case}/Wheels.wwplugin" words "${words}")
    ww_expect_call_refused("${case}" Wheels "${descriptor}" "${words}")
    set(problems "${problems}" PARENT_SCOPE)
endfunction()

# The same for the descriptor with one member set to a value, or without it where the value is empty.
function(ww_expect_member_refused case key value words)
    if(value STREQUAL "")
        string(JSON descriptor REMOVE "${wheels_descriptor}" "${key}")
    else()
        string(JSON descriptor SET "${wheels_descriptor}" "${key}" "${value}")
    endif()
    ww_expect_descriptor_refused("${case}" "${descriptor}" "${words}")
    set(problems "${problems}" PARENT_SCOPE)
endfunction()

ww_expect_descriptor_refused(NoDescriptor "" "the plugin's descriptor DESCRIPTOR is missing")

set(format_words "DESCRIPTOR is not a plugin's descriptor: \"Format\" must be \"WhiteWolfPlugin\"")
ww_expect_descriptor_refused(NoJson "Wheels" "${format_words}")
ww_expect_descriptor_refused(NoObject "[1, 2]" "${format_words}")
ww_expect_member_refused(FormatLeftOut Format "" "${format_words}")
ww_expect_member_refused(FormatOfAnother Format "\"Other\"" "${format_words}")

set(version_words "the \"Version\" of DESCRIPTOR must be 1")
ww_expect_member_refused(VersionLeftOut Version "" "${version_words}")
ww_expect_member_refused(VersionOfAnother Version "2" "${version_words}")
ww_expect_member_refused(VersionNotWhole Version "1.5" "${version_words}")
ww_expect_member_refused(VersionAsText Version "\"1\"" "${version_words}")

set(name_words "the \"Name\" of DESCRIPTOR must be \"Wheels\"")
ww_expect_member_refused(NameLeftOut Name "" "${name_words}")
ww_expect_member_refused(NameOfAnother Name "\"Axles\"" "${name_words}")
# CMake reads true as ON, so only a plugin of that name shows that the type is asked.
string(JSON descriptor SET "${wheels_descriptor}" Name "true")
ww_expect_call_refused(NameAsBoolean ON "${descriptor}"
    "the \"Name\" of ${root}/Calls/NameAsBoolean/ON.wwplugin must be \"ON\"")

set(plugin_version_words "the \"PluginVersion\" of DESCRIPTOR must be a version such as \"1.0.0\"")
ww_expect_member_refused(PluginVersionLeftOut PluginVersion "" "${plugin_version_words}")
ww_expect_member_refused(PluginVersionOfTwoParts PluginVersion "\"1.0\"" "${plugin_version_words}")
ww_expect_member_refused(PluginVersionWithZeroBefore PluginVersion "\"01.0.0\"" "${plugin_version_words}")
ww_expect_member_refused(PluginVersionWithSuffix PluginVersion "\"1.0.0-beta\"" "${plugin_version_words}")
ww_expect_member_refused(PluginVersionTooLarge PluginVersion "\"2147483648.0.0\"" "${plugin_version_words}")
ww_expect_member_refused(PluginVersionOfElevenDigits PluginVersion "\"1.0.10000000000\"" "${plugin_version_words}")
# The escape of U+0000, of which a pattern sees only what stands before it.
ww_expect_member_refused(PluginVersionWithNull PluginVersion [=["1.0.0\u0000x"]=] "${plugin_version_words}")
ww_expect_member_refused(PluginVersionLargest PluginVersion "\"2147483647.0.0\"" "${needs_base}")

ww_expect_member_refused(DescriptionAsNumber Description "5" "the \"Description\" of DESCRIPTOR must be a string")
ww_expect_member_refused(DescriptionLeftOut Description "" "${needs_base}")

ww_expect_member_refused(UnknownKey Author "\"Somebody\"" "DESCRIPTOR has the unknown key \"Author\"")

set(dependencies_words "the \"Dependencies\" of DESCRIPTOR must be an array")
ww_expect_member_refused(DependenciesLeftOut Dependencies "" "${dependencies_words}")
ww_expect_member_refused(DependenciesAsText Dependencies "\"Base\"" "${dependencies_words}")
ww_expect_member_refused(DependencyAsNumber Dependencies "[5]"
    "each of the \"Dependencies\" of DESCRIPTOR must be the name of a plugin")
ww_expect_member_refused(DependsOnItself Dependencies "[\"Wheels\"]" "Wheels depends on itself")
ww_expect_descriptor_refused(DependencyNotBuilt "${wheels_descriptor}" "${needs_base}")

# What the project of a case is made of, in three parts. The path of the repository stands between the first and
# the second, and the directories of the case between the second and the third.
set(project_beginning [=[
project(PluginBuildTests NONE)

# Below the project's own build directory, so that what is generated names no place outside the test's.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/Binaries")
]=])
set(project_functions [=[

# These two take the place of the real ones, which need a compiler. Each says what it was given.
function(ww_add_module name)
    list(JOIN ARGN " " arguments)
    message(STATUS "ww_add_module(${name} ${arguments})")
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "" "PUBLIC_DEPENDENCIES;PRIVATE_DEPENDENCIES")
    list(REMOVE_ITEM arg_PUBLIC_DEPENDENCIES Engine)
    add_library(${name} INTERFACE)
    target_link_libraries(${name} INTERFACE ${arg_PUBLIC_DEPENDENCIES})
    # The property that a link of the real function fills: target_link_libraries takes no PRIVATE for a library
    # without sources.
    if(arg_PRIVATE_DEPENDENCIES)
        set_property(TARGET ${name} APPEND PROPERTY LINK_LIBRARIES ${arg_PRIVATE_DEPENDENCIES})
    endif()
endfunction()
function(ww_add_module_tests module)
    message(STATUS "ww_add_module_tests(${module})")
endfunction()

]=])
set(project_end [=[
    add_subdirectory(${directory})
endforeach()

get_property(product_plugins GLOBAL PROPERTY WW_PRODUCT_PLUGINS)
list(JOIN product_plugins " " product_plugins)
message(STATUS "WW_PRODUCT_PLUGINS (${product_plugins})")
]=])

# Writes a plugin into the directory of its name in the project of a case: its descriptor, with
# <dependencies> as the text of its "Dependencies", and a CMakeLists.txt that calls
# ww_add_plugin(<name> <argument>...).
function(ww_write_plugin case name dependencies)
    string(JSON descriptor SET "${wheels_descriptor}" Name "\"${name}\"")
    string(JSON descriptor SET "${descriptor}" Dependencies "${dependencies}")
    set(directory "${root}/Projects/${case}/${name}")
    list(JOIN ARGN " " arguments)
    file(WRITE "${directory}/${name}.wwplugin" "${descriptor}")
    file(WRITE "${directory}/CMakeLists.txt" "ww_add_plugin(${name} ${arguments})\n")
endfunction()

# The project of a case is configured as this build is.
set(generator_arguments -G "${GENERATOR}")
if(NOT GENERATOR_PLATFORM STREQUAL "")
    list(APPEND generator_arguments -A "${GENERATOR_PLATFORM}")
endif()
if(NOT GENERATOR_TOOLSET STREQUAL "")
    list(APPEND generator_arguments -T "${GENERATOR_TOOLSET}")
endif()
if(NOT GENERATOR_INSTANCE STREQUAL "")
    list(APPEND generator_arguments "-DCMAKE_GENERATOR_INSTANCE=${GENERATOR_INSTANCE}")
endif()

# Configures the project of a case, which adds the directories given in their order, and sets <result> and
# <output>.
function(ww_configure_project case)
    list(JOIN ARGN " " directories)
    file(WRITE "${root}/Projects/${case}/CMakeLists.txt"
        "cmake_minimum_required(VERSION 3.25)\n"
        "${project_beginning}"
        "include([==[${source_directory}/CMake/WhiteWolfModule.cmake]==])\n"
        "${project_functions}"
        "foreach(directory IN ITEMS ${directories})\n"
        "${project_end}")
    ww_run_cmake("${root}" ${generator_arguments} "-DCMAKE_MAKE_PROGRAM=${MAKE_PROGRAM}"
        -S "${root}/Projects/${case}" -B "${root}/ProjectBuilds/${case}")
    string(REPLACE ";" " " output "${output}")
    set(result "${result}" PARENT_SCOPE)
    set(output "${output}" PARENT_SCOPE)
endfunction()

# Two plugins that keep every rule. The lines of the tests are asked for so that their absence in the next
# case says something.
ww_write_plugin(ProductPlugins Base "[]")
ww_write_plugin(ProductPlugins Wheels "[\"Base\"]")
ww_configure_project(ProductPlugins Base Wheels)
ww_expect_configured(ProductPlugins
    "ww_add_module(Wheels PUBLIC_DEPENDENCIES Engine Base PRIVATE_DEPENDENCIES)"
    "ww_add_module_tests(Base)"
    "ww_add_module_tests(Wheels)"
    "WW_PRODUCT_PLUGINS (Base Wheels)")

# The same two for the tests: they have no tests of their own and are not plugins of the product.
ww_write_plugin(TestPlugins Base "[]" TEST)
ww_write_plugin(TestPlugins Wheels "[\"Base\"]" TEST)
ww_configure_project(TestPlugins Base Wheels)
ww_expect_configured(TestPlugins "WW_PRODUCT_PLUGINS ()")
string(FIND "${output}" "ww_add_module_tests(" position)
if(NOT position EQUAL -1)
    list(APPEND problems "TestPlugins: a plugin for the tests was given tests of its own: ${output}")
endif()

# The first of the two has to be taken, which needs a target.
ww_write_plugin(DependencyTwice Base "[]")
ww_write_plugin(DependencyTwice Wheels "[\"Base\", \"Base\"]")
ww_configure_project(DependencyTwice Base Wheels)
ww_expect_refused(DependencyTwice
    "ww_add_plugin(Wheels): ${root}/Projects/DependencyTwice/Wheels/Wheels.wwplugin names the dependency Base twice")

string(CONCAT kinds_words "ww_add_plugin(Wheels): Wheels depends on Base, and only one of them is a plugin for the "
    "tests: their descriptors would be in different directories")
ww_write_plugin(DependsOnTestPlugin Base "[]" TEST)
ww_write_plugin(DependsOnTestPlugin Wheels "[\"Base\"]")
ww_configure_project(DependsOnTestPlugin Base Wheels)
ww_expect_refused(DependsOnTestPlugin "${kinds_words}")
ww_write_plugin(TestPluginDependsOnProduct Base "[]")
ww_write_plugin(TestPluginDependsOnProduct Wheels "[\"Base\"]" TEST)
ww_configure_project(TestPluginDependsOnProduct Base Wheels)
ww_expect_refused(TestPluginDependsOnProduct "${kinds_words}")

file(WRITE "${root}/Projects/DependencyNoPlugin/Plain/CMakeLists.txt" "add_library(Plain INTERFACE)\n")
ww_write_plugin(DependencyNoPlugin Wheels "[\"Plain\"]")
ww_configure_project(DependencyNoPlugin Plain Wheels)
ww_expect_refused(DependencyNoPlugin
    "ww_add_plugin(Wheels): Wheels depends on Plain, which is not a plugin of this build")

# The link is made after the call, so this also holds that the links are looked at when the configure ends.
ww_write_plugin(LinkNotNamed Other "[]")
ww_write_plugin(LinkNotNamed Wheels "[]")
file(APPEND "${root}/Projects/LinkNotNamed/Wheels/CMakeLists.txt"
    "target_link_libraries(Wheels INTERFACE Other)\n")
ww_configure_project(LinkNotNamed Other Wheels)
string(CONCAT link_words "ww_add_plugin(Wheels): Wheels links to the plugin Other, which "
    "${root}/Projects/LinkNotNamed/Wheels/Wheels.wwplugin does not name among its \"Dependencies\"")
ww_expect_refused(LinkNotNamed "${link_words}")

# A link of the plugin's own, which whoever links the plugin does not have.
ww_write_plugin(OwnLinkNotNamed Other "[]")
ww_write_plugin(OwnLinkNotNamed Wheels "[]" PRIVATE_DEPENDENCIES Other)
ww_configure_project(OwnLinkNotNamed Other Wheels)
string(CONCAT own_link_words "ww_add_plugin(Wheels): Wheels links to the plugin Other, which "
    "${root}/Projects/OwnLinkNotNamed/Wheels/Wheels.wwplugin does not name among its \"Dependencies\"")
ww_expect_refused(OwnLinkNotNamed "${own_link_words}")

if(problems)
    list(JOIN problems "\n  " problem_lines)
    message(FATAL_ERROR "These are not as ww_add_plugin should have them:\n  ${problem_lines}")
endif()
message(STATUS "ww_add_plugin refused what it should, and took the plugins that keep every rule.")
file(REMOVE_RECURSE "${root}")
