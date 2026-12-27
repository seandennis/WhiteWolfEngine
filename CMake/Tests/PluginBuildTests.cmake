# Tests what ww_add_plugin refuses and what it makes of a plugin that keeps every rule (docs/DECISIONS.md,
# D-116), and what WritePluginDescriptor.cmake writes and refuses (D-214). CTest runs it as
# CMake.BuildsPlugins:
#
#   cmake -DOUTPUT=<directory> -DGENERATOR=<generator> -D<value of the build>=... -P PluginBuildTests.cmake
#
# The top-level CMakeLists.txt gives the values of the build. ww_add_plugin is called from scripts, for what
# it refuses before it asks for a target, and from projects of no language that are configured as the build
# is, for what needs targets. WritePluginDescriptor.cmake is run as the build runs it, on files that the test
# writes. The test lays all of it out in <OUTPUT>/PluginBuild. Everything that is not as it should be is named
# in one message. Nothing is compiled.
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

# Ends the script with every problem that was found, in one message.
macro(ww_report_problems)
    list(JOIN problems "\n  " problem_lines)
    message(FATAL_ERROR
        "These are not as ww_add_plugin and WritePluginDescriptor.cmake should have them:\n  ${problem_lines}")
endmacro()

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

# Only the build writes "Classes". CMake gives the keys in the order of their names, so that a look at each key
# would name "Author" first.
set(classes_words "DESCRIPTOR must not have \"Classes\", which the build writes from the plugin's headers")
ww_expect_member_refused(ClassesGiven Classes "[\"WFirst\"]" "${classes_words}")
string(JSON descriptor SET "${wheels_descriptor}" Classes "[\"WFirst\"]")
string(JSON descriptor SET "${descriptor}" Author "\"Somebody\"")
ww_expect_descriptor_refused(ClassesGivenBesideUnknownKey "${descriptor}" "${classes_words}")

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
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "CLASSES" "PUBLIC_DEPENDENCIES;PRIVATE_DEPENDENCIES")
    list(REMOVE_ITEM arg_PUBLIC_DEPENDENCIES Engine)
    add_library(${name} INTERFACE)
    # The run of the header tool, which the plugin's descriptor is written after.
    add_custom_target(${name}Reflection)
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
string(CONCAT module_words "ww_add_module(Wheels PUBLIC_DEPENDENCIES Engine Base PRIVATE_DEPENDENCIES CLASSES "
    "${root}/ProjectBuilds/ProductPlugins/Wheels/Generated/Wheels.classes.json)")
ww_expect_configured(ProductPlugins
    "${module_words}"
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

# What WritePluginDescriptor.cmake makes of a plugin's own descriptor and a file of classes, in a directory of
# letters of another language, below which the directory of the built descriptor is not there yet.
set(script_directory "${root}/Script/Моя игра")
set(own_descriptor "${script_directory}/Wheels.wwplugin")
set(classes_file "${script_directory}/Wheels.classes.json")
set(built_directory "${script_directory}/Plugins")
set(built_descriptor "${built_directory}/Wheels.wwplugin")
set(all_script_arguments
    "-DWW_PLUGIN_SOURCE_DESCRIPTOR=${own_descriptor}"
    "-DWW_PLUGIN_CLASSES=${classes_file}"
    "-DWW_PLUGIN_BUILT_DESCRIPTOR=${built_descriptor}")
set(script_arguments ${all_script_arguments})

# Runs the script with <script_arguments> and then the arguments given, which win over those before them, and
# sets <result> and <output>.
function(ww_run_script)
    ww_run_cmake("${root}/Script" ${script_arguments} ${ARGN}
        -P "${source_directory}/CMake/WritePluginDescriptor.cmake")
    set(result "${result}" PARENT_SCOPE)
    set(output "${output}" PARENT_SCOPE)
endfunction()

# Adds a problem unless the script, run last, succeeded, and sets <built_text> to the text of the built
# descriptor, or to nothing where there is none.
function(ww_expect_written what)
    set(built_text "")
    if(EXISTS "${built_descriptor}")
        file(READ "${built_descriptor}" built_text)
    endif()
    if(NOT result EQUAL 0 OR built_text STREQUAL "")
        list(APPEND problems "${what}: no descriptor was built: the run ended with ${result}: ${output}")
    endif()
    set(built_text "${built_text}" PARENT_SCOPE)
    set(problems "${problems}" PARENT_SCOPE)
endfunction()

# Adds a problem unless the script, run last, was refused with <words> and built nothing.
function(ww_expect_script_refused what words)
    ww_expect_refused("${what}" "${words}")
    if(EXISTS "${built_descriptor}")
        list(APPEND problems "${what}: a descriptor was built, and should have been refused with \"${words}\"")
        file(REMOVE "${built_descriptor}")
    endif()
    set(problems "${problems}" PARENT_SCOPE)
endfunction()

# Adds a problem unless string(JSON <mode> ...) gives <expected> for the member <key> of the text <built_text>.
function(ww_expect_built_member what mode key expected)
    string(JSON value ERROR_VARIABLE json_error ${mode} "${built_text}" "${key}")
    if(json_error)
        list(APPEND problems "${what}: ${json_error}")
    elseif(NOT value STREQUAL expected)
        list(APPEND problems "${what}: the ${mode} of ${key} is \"${value}\", and should be \"${expected}\"")
    endif()
    set(problems "${problems}" PARENT_SCOPE)
endfunction()

# Adds a problem unless the list "Classes" of the text <built_text> is the classes given, in their order.
function(ww_expect_classes what)
    string(JSON count ERROR_VARIABLE json_error LENGTH "${built_text}" Classes)
    set(classes "")
    if(NOT json_error AND count GREATER 0)
        math(EXPR last_index "${count} - 1")
        foreach(index RANGE ${last_index})
            string(JSON class ERROR_VARIABLE class_error GET "${built_text}" Classes ${index})
            if(class_error)
                set(json_error "${class_error}")
            endif()
            list(APPEND classes "${class}")
        endforeach()
    endif()
    list(JOIN classes " " class_names)
    list(JOIN ARGN " " expected_names)
    if(json_error)
        list(APPEND problems "${what}: ${json_error}")
    elseif(NOT class_names STREQUAL expected_names)
        list(APPEND problems "${what}: the classes are \"${class_names}\", and should be \"${expected_names}\"")
    endif()
    set(problems "${problems}" PARENT_SCOPE)
endfunction()

# The text is the plugin's own up to its closing brace, whatever its strings hold, and then the member.
set(head [=[{
  "Format": "WhiteWolfPlugin",
  "Version": 1,
  "Name": "Wheels",
  "PluginVersion": "1.0.0",
  "Description": "Колёса; a \"wheel\", a \\, one [ and one } beside \"Classes\": [1]",
  "Dependencies": ["Base", "Axles"]]=])
file(WRITE "${own_descriptor}" "${head}\n}\n")
file(WRITE "${classes_file}" "{\"Classes\": [\"WSecond\", \"WFirst\"]}\n")
ww_run_script()
ww_expect_written(BuiltText)
if(NOT built_text STREQUAL "${head},\n  \"Classes\": [\"WSecond\", \"WFirst\"]\n}\n")
    # A square bracket without its other half would keep the list of the problems from being divided.
    string(REPLACE "[" "(" shown_text "${built_text}")
    string(CONCAT text_problem "BuiltText: the text is another than was expected (each [ shown as a round one): "
        "${shown_text}")
    list(APPEND problems "${text_problem}")
endif()
ww_expect_built_member(BuiltText TYPE Version NUMBER)
ww_expect_classes(BuiltText WSecond WFirst)

# A file that comes out of an archive has the time that the archive was given, here 981173106 seconds after
# the beginning of 1970: that time is still there after a run that writes nothing.
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E tar cf "${root}/Script/Built.tar" --format=paxr "--mtime=2001-02-03 04:05:06 UTC"
        Wheels.wwplugin
    WORKING_DIRECTORY "${built_directory}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE output)
if(NOT result EQUAL 0)
    # Without the archive, file(ARCHIVE_EXTRACT) would end the script in CMake's own words, with nothing of
    # what was found.
    list(APPEND problems "the archive of the built descriptor was not made, and nothing after it was tried: ${output}")
    ww_report_problems()
endif()
file(ARCHIVE_EXTRACT INPUT "${root}/Script/Built.tar" DESTINATION "${built_directory}")
ww_run_script()
ww_expect_written(SecondRun)
file(TIMESTAMP "${built_descriptor}" write_time "%s" UTC)
if(NOT write_time EQUAL 981173106)
    list(APPEND problems "SecondRun: the descriptor was written again, though its text is the same")
endif()

# The script takes a name that does not begin with W, though the header tool writes none.
file(WRITE "${classes_file}" "{\"Classes\": [\"WFirst\", \"_hub\"]}\n")
ww_run_script()
ww_expect_written(OtherClasses)
ww_expect_classes(OtherClasses WFirst _hub)
ww_expect_built_member(OtherClasses GET Name Wheels)
file(TIMESTAMP "${built_descriptor}" write_time "%s" UTC)
if(write_time EQUAL 981173106)
    list(APPEND problems "OtherClasses: the descriptor was not written again")
endif()

# A text of the same length is another text.
file(WRITE "${classes_file}" "{\"Classes\": [\"_hub\", \"WFirst\"]}\n")
ww_run_script()
ww_expect_written(ClassesTheOtherWayAround)
ww_expect_classes(ClassesTheOtherWayAround _hub WFirst)

file(WRITE "${classes_file}" "{\"Classes\": []}\n")
ww_run_script()
ww_expect_written(NoClasses)
ww_expect_built_member(NoClasses TYPE Classes ARRAY)
ww_expect_classes(NoClasses)
if(NOT built_text MATCHES "\"Classes\": \\[\\]\n}\n$")
    list(APPEND problems "NoClasses: the text does not end with the empty list")
endif()

# Builds the descriptor with the text <descriptor>, and adds a problem unless its bytes are those of
# <expected_head> and then those of the member. What is expected is written into a file too, so that both
# have the line breaks of the system.
file(WRITE "${classes_file}" "{\"Classes\": [\"WFirst\"]}\n")
function(ww_expect_bytes what descriptor expected_head)
    file(REMOVE "${built_descriptor}")
    file(WRITE "${own_descriptor}" "${descriptor}")
    ww_run_script()
    ww_expect_written("${what}")
    set(expected_file "${root}/Script/Expected.wwplugin")
    file(WRITE "${expected_file}" "${expected_head},\n  \"Classes\": [\"WFirst\"]\n}\n")
    file(READ "${expected_file}" expected_bytes HEX)
    set(built_bytes "")
    if(EXISTS "${built_descriptor}")
        file(READ "${built_descriptor}" built_bytes HEX)
    endif()
    if(NOT built_bytes STREQUAL expected_bytes)
        list(APPEND problems "${what}: the bytes are ${built_bytes}, and should be ${expected_bytes}")
    endif()
    set(problems "${problems}" PARENT_SCOPE)
endfunction()

# What the engine judges is left to it: a byte order mark, a key given twice and a byte that is not UTF-8. The
# tabs around the closing brace go, and those before the members stay.
string(ASCII 239 187 191 byte_order_mark)
string(ASCII 228 lone_byte)
set(tab_head "${byte_order_mark}{\n\t\"Name\": \"Wheels\",\n\t\"Dependencies\": []")
ww_expect_bytes(ByteOrderMarkAndTabs "${tab_head}\n\t}\t\n" "${tab_head}")
set(twice_head "{\n  \"Name\": \"Wheels\",\n  \"Description\": \"One.\",\n  \"Description\": \"Two.\"")
ww_expect_bytes(KeyGivenTwice "${twice_head}\n}\n" "${twice_head}")
set(byte_head "{\n  \"Name\": \"Wheels\",\n  \"Description\": \"R${lone_byte}der\"")
ww_expect_bytes(ByteThatIsNotUtf8 "${byte_head}\n}\n" "${byte_head}")
# Of three carriage returns before a line feed the script reads some, on any system.
string(REPLACE "\n" "\r\r\r\n" returns_descriptor "${head}\n}\n")
ww_expect_bytes(ReturnsBeforeLineFeeds "${returns_descriptor}" "${head}")
# One in the middle of a line stays, also inside a string, where the engine refuses it.
set(lone_return_head "{\n  \"Name\": \"Wheels\",\r \"Description\": \"A\rB\"")
ww_expect_bytes(ReturnsInsideALine "${lone_return_head}\n}\n" "${lone_return_head}")

# What the script refuses, with nothing built. No words of these have the path of the descriptor, whose letters
# the console may write in another encoding.
file(REMOVE "${built_descriptor}")
file(WRITE "${own_descriptor}" "${wheels_descriptor}")
foreach(name IN ITEMS SOURCE_DESCRIPTOR CLASSES BUILT_DESCRIPTOR)
    list(FILTER script_arguments EXCLUDE REGEX "^-DWW_PLUGIN_${name}=")
    ww_run_script()
    ww_expect_script_refused("Without_${name}" "WritePluginDescriptor.cmake needs WW_PLUGIN_${name}.")
    set(script_arguments ${all_script_arguments})
endforeach()
ww_run_script("-DWW_PLUGIN_BUILT_DESCRIPTOR=Wheels.wwplugin")
ww_expect_script_refused(BuiltPathNotWhole "the built descriptor needs a whole path: Wheels.wwplugin")
if(EXISTS "${root}/Script/Wheels.wwplugin")
    list(APPEND problems "BuiltPathNotWhole: a descriptor was written into the working directory")
endif()
foreach(name IN ITEMS SOURCE_DESCRIPTOR CLASSES)
    ww_run_script("-DWW_PLUGIN_${name}=${root}/Missing")
    ww_expect_script_refused("Missing_${name}" "there is no file ${root}/Missing")
endforeach()

# Runs the script on the descriptor with the text <descriptor>, and adds a problem unless it is refused.
function(ww_expect_text_refused what descriptor words)
    file(WRITE "${own_descriptor}" "${descriptor}")
    ww_run_script()
    ww_expect_script_refused("${what}" "${words}")
    set(problems "${problems}" PARENT_SCOPE)
endfunction()

# CMake takes both texts for an object. On Windows it reads the first only up to the character.
string(ASCII 26 end_of_text)
string(ASCII 1 control_character)
set(control_words "has a control character, which no JSON has outside an escape")
ww_expect_text_refused(EndOfTextCharacter "${wheels_descriptor}${end_of_text}garbage" "${control_words}")
string(REPLACE "A plugin" "A${control_character}plugin" descriptor "${wheels_descriptor}")
ww_expect_text_refused(ControlCharacterInString "${descriptor}" "${control_words}")

foreach(text IN ITEMS "" "Wheels" "[1, 2]" "\"Wheels\"")
    ww_expect_text_refused("NoObject ${text}" "${text}" "is not a JSON object")
endforeach()

string(REGEX REPLACE "\n}\n$" "" wheels_head "${wheels_descriptor}")
foreach(value IN ITEMS "[]" "null")
    ww_expect_text_refused("OwnClasses ${value}" "${wheels_head},\n  \"Classes\": ${value}\n}\n"
        "has \"Classes\" already, which the build writes")
endforeach()

ww_expect_text_refused(TextAfterBrace "${wheels_head}\n} x\n" "something follows the closing brace of")

# With the member, the first three are no JSON, and the others an object without the member.
set(unfit_words "cannot be given its classes: with them it is not a JSON object of one member more")
ww_expect_text_refused(NoMembers "{}" "${unfit_words}")
ww_expect_text_refused(CommaBeforeBrace "${wheels_head},\n}\n" "${unfit_words}")
ww_expect_text_refused(CommentBeforeBrace "${wheels_head} // The end.\n}\n" "${unfit_words}")
ww_expect_text_refused(SecondObject "${wheels_head}\n} {\"Name\": \"Axles\"}\n" "${unfit_words}")
ww_expect_text_refused(BraceInComment "${wheels_head}\n} // }\n" "${unfit_words}")

# The same for the file of classes with the text <classes>.
file(WRITE "${own_descriptor}" "${wheels_descriptor}")
function(ww_expect_class_file_refused what classes words)
    file(WRITE "${classes_file}" "${classes}")
    ww_run_script()
    ww_expect_script_refused("${what}" "${words}")
    set(problems "${problems}" PARENT_SCOPE)
endfunction()

foreach(text IN ITEMS "" "WFirst" "{}" "{\"Classes\": \"WFirst\"}")
    ww_expect_class_file_refused("NoListOfClasses ${text}" "${text}" "does not hold a list of classes")
endforeach()
ww_expect_class_file_refused(ClassAsNumber "{\"Classes\": [5]}" "names a class \"5\", which no class can be called")
# CMake reads true as ON, which could be the name of a class.
ww_expect_class_file_refused(ClassAsBoolean "{\"Classes\": [true]}"
    "names a class \"ON\", which no class can be called")
ww_expect_class_file_refused(ClassWithHyphen "{\"Classes\": [\"W-First\"]}"
    "names a class \"W-First\", which no class can be called")
# The escape of U+0000, of which a pattern sees only what stands before it. Whatever the message makes of the
# character follows the words that are asked for.
ww_expect_class_file_refused(ClassWithNull [=[{"Classes": ["WFirst\u0000x"]}]=] "names a class \"WFirst")

if(problems)
    ww_report_problems()
endif()
message(STATUS
    "ww_add_plugin and WritePluginDescriptor.cmake refused what they should, and took what keeps every rule.")
file(REMOVE_RECURSE "${root}")
