# Project Chrono for the ChronoPhysics plugin (D-124).
#
# Chrono 10.0.0 cannot be added to this build as a subproject: its CMake uses CMAKE_SOURCE_DIR and CMAKE_BINARY_DIR
# throughout and sets properties on Eigen's target. So it is only downloaded here, its source is put right where
# upstream has since fixed it (ChronoSourceFixes.cmake beside this file), it is configured as a project of its own while
# the engine is configured, and its core library is built for one configuration at a time while the engine is built, by
# the target BuildChronoCore, which runs BuildChrono.cmake beside this file.
#
# What decides how Chrono is built is this file, ChronoSourceFixes.cmake, BuildChrono.cmake, the generator and the
# compiler, and nothing else. Chrono's configure keeps a stamp of all but BuildChrono.cmake (WhiteWolfConfigure.stamp in
# its build tree), and continuous integration keeps Chrono's build in a cache whose key is a hash of that stamp and of
# BuildChrono.cmake.
#
# Sets:
#   WW_CHRONO_SOURCE_DIR    Chrono's sources
#   WW_CHRONO_BUILD_DIR     Chrono's build tree, which holds chrono/ChConfig.h and chrono/ChVersion.h
#   WW_EIGEN_SOURCE_DIR     Eigen's sources, which are its headers
#   WW_CHRONO_INSTALL_DIR   where BuildChronoCore puts the files of Chrono's core library, in a directory for each of
#                           Chrono's configurations, Debug and Release
#   WW_CHRONO_RUNTIME_FILE_<CONFIG>, WW_CHRONO_LINK_FILE_<CONFIG>
#                           the names of the library that a program loads and of the file that is linked, for
#                           <CONFIG> DEBUG and RELEASE: the same file except on Windows, which links an import library
# and declares the target BuildChronoCore.

include(FetchContent)
include("${CMAKE_CURRENT_LIST_DIR}/ChronoSourceFixes.cmake")

# Chrono is built in its Debug or its Release for each configuration of the engine, in one build tree, which takes a
# generator of several configurations. Asked before anything is downloaded.
get_property(is_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(NOT is_multi_config)
    message(FATAL_ERROR
        "The ChronoPhysics plugin builds Project Chrono with a generator of several configurations only, as Visual "
        "Studio's and Ninja Multi-Config are and as every preset has, and ${CMAKE_GENERATOR} has one: configure with a "
        "preset, or with WW_PLUGIN_CHRONO_PHYSICS off (D-124).")
endif()

# Project Chrono: rigid body dynamics and collision for the ChronoPhysics plugin (BSD-3-Clause). Release 10.0.0.
# Downloaded only: Chrono cannot be a subproject (D-124), so it is configured and built as a project of its own. The
# archive of the pinned commit is checked by its hash (D-005), and 10.0.0 is built with the fixes of
# ChronoSourceFixes.cmake, which are made in the downloaded source.
FetchContent_Declare(chrono
    URL https://github.com/projectchrono/chrono/archive/9faf13dd8f1128dd75ed233a9627027b0422c3f7.tar.gz
    URL_HASH SHA256=20f35ae6b56830cecfdccabada6a751a79a1ddb5fe3e3a5a009d1762d8beb376
    SOURCE_SUBDIR WhiteWolfDownloadOnly)
# Eigen: the linear algebra Chrono is written on (MPL-2.0). Release 5.0.1. Downloaded only: Chrono's configure is
# given its headers.
FetchContent_Declare(eigen
    GIT_REPOSITORY https://gitlab.com/libeigen/eigen.git
    GIT_TAG bc3b39870ecb690a623a3f49149a358b95c5781d
    SOURCE_SUBDIR WhiteWolfDownloadOnly)
if(NOT EXISTS "${FETCHCONTENT_BASE_DIR}/chrono-src/CMakeLists.txt")
    message(STATUS "Downloading Project Chrono 10.0.0 (568 MiB) and Eigen 5.0.1, once for this build directory")
endif()
# A SOURCE_SUBDIR without a CMakeLists.txt makes FetchContent_MakeAvailable download without adding a project.
FetchContent_MakeAvailable(chrono eigen)

set(WW_CHRONO_SOURCE_DIR "${chrono_SOURCE_DIR}")
set(WW_CHRONO_BUILD_DIR "${chrono_BINARY_DIR}")
set(WW_EIGEN_SOURCE_DIR "${eigen_SOURCE_DIR}")
set(WW_CHRONO_INSTALL_DIR "${FETCHCONTENT_BASE_DIR}/chrono-install")

ww_apply_chrono_source_fixes("${WW_CHRONO_SOURCE_DIR}")

# Chrono names its Debug library with the postfix _d, on every system (DEBUG_POSTFIX in its src/chrono/CMakeLists.txt).
foreach(config DEBUG RELEASE)
    if(config STREQUAL "DEBUG")
        set(file_name "${CMAKE_SHARED_LIBRARY_PREFIX}Chrono_core_d")
    else()
        set(file_name "${CMAKE_SHARED_LIBRARY_PREFIX}Chrono_core")
    endif()
    set(WW_CHRONO_RUNTIME_FILE_${config} "${file_name}${CMAKE_SHARED_LIBRARY_SUFFIX}")
    if(WIN32)
        set(WW_CHRONO_LINK_FILE_${config} "${file_name}${CMAKE_IMPORT_LIBRARY_SUFFIX}")
    else()
        set(WW_CHRONO_LINK_FILE_${config} "${WW_CHRONO_RUNTIME_FILE_${config}}")
    endif()
endforeach()

# What Chrono's Debug is compiled with, C and C++ alike: optimized, with debugging symbols. As CMake compiles Debug, the
# plugin's tests ran about seven times as long. It stays a Debug library, with the C runtime and the assertions of one,
# and goes without MSVC's run-time checks (/RTC1), which the compiler refuses together with optimization (D-124).
if(MSVC)
    set(chrono_debug_flags "/Zi /O2 /Ob2")
else()
    set(chrono_debug_flags "-g -O2")
endif()

# Writes the settings of Chrono's configure as a script of set() commands for its first configure (cmake -C), into
# <out_var>: Chrono's options as Chrono 10.0.0 names them, the engine's compilers and the sanitizers' flags.
function(ww_describe_chrono_configure out_var)
    set(modules CASCADE CSHARP DEM FMI FSI FSI_SPH FSI_TDPF IRRLICHT MATLAB MODAL MULTICORE MUMPS PARDISO_MKL PARSERS
        PERIDYNAMICS POSTPROCESS PYTHON ROS SENSOR SYNCHRONO VEHICLE VSG)

    # A shared library, so that every plugin that uses Chrono uses one Chrono, with one set of its statics.
    set(text "set(BUILD_SHARED_LIBS ON CACHE BOOL \"\")\n")
    # Without SIMD, which would put flags for the processor of the machine that builds on Chrono's users, and without
    # OpenMP, so that one thread steps a system and the build is the same on every machine.
    string(APPEND text "set(CH_USE_SIMD OFF CACHE BOOL \"\")\n")
    string(APPEND text "set(CH_ENABLE_OPENMP OFF CACHE BOOL \"\")\n")
    # Bullet's collision detection in double precision, like the rest of Chrono and the engine's world positions.
    string(APPEND text "set(CH_USE_BULLET_DOUBLE ON CACHE BOOL \"\")\n")
    string(APPEND text "set(CH_ENABLE_HDF5 OFF CACHE BOOL \"\")\n")
    # The C runtime as a DLL, as the engine has it.
    string(APPEND text "set(CH_USE_MSVC_STATIC_RUNTIME OFF CACHE BOOL \"\")\n")
    string(APPEND text "set(CH_WHOLE_PROG_OPT OFF CACHE BOOL \"\")\n")
    string(APPEND text "set(BUILD_DEMOS OFF CACHE BOOL \"\")\n")
    string(APPEND text "set(BUILD_TESTING OFF CACHE BOOL \"\")\n")
    string(APPEND text "set(BUILD_BENCHMARKING OFF CACHE BOOL \"\")\n")
    foreach(module IN LISTS modules)
        string(APPEND text "set(CH_ENABLE_MODULE_${module} OFF CACHE BOOL \"\")\n")
    endforeach()
    # What a machine has installed must not change Chrono's core: no OpenMP, MPI or Thrust, and no CUDA, whose
    # compiler Chrono looks for only while this variable is not defined. The check of ChConfig.h below stops the
    # configure if any of them came in all the same.
    foreach(package OpenMP MPI Thrust)
        string(APPEND text "set(CMAKE_DISABLE_FIND_PACKAGE_${package} TRUE CACHE BOOL \"\")\n")
    endforeach()
    string(APPEND text "set(CMAKE_CUDA_COMPILER NOTFOUND CACHE FILEPATH \"\")\n")
    string(APPEND text "set(EIGEN3_INCLUDE_DIR \"${WW_EIGEN_SOURCE_DIR}\" CACHE PATH \"\")\n")
    # Chrono's configurations; the engine's RelWithDebInfo and MinSizeRel use its Release.
    string(APPEND text "set(CMAKE_CONFIGURATION_TYPES \"Debug;Release\" CACHE STRING \"\")\n")
    # An optimized Debug, for the reason above. ww_check_chrono_debug_flags sees that Chrono's configure kept it.
    string(APPEND text "set(CMAKE_C_FLAGS_DEBUG \"${chrono_debug_flags}\" CACHE STRING \"\")\n")
    string(APPEND text "set(CMAKE_CXX_FLAGS_DEBUG \"${chrono_debug_flags}\" CACHE STRING \"\")\n")

    # A Visual Studio generator takes its compiler from the generator, its platform and its toolset. Any other is given
    # the engine's C++ compiler and the C compiler of the same family, because the engine enables no C and Chrono
    # compiles one C file, which whatever cc is would otherwise compile.
    if(NOT CMAKE_GENERATOR MATCHES "^Visual Studio")
        if(MSVC)
            # cl and clang-cl compile C as well as C++.
            set(c_compiler "${CMAKE_CXX_COMPILER}")
        else()
            get_filename_component(compiler_directory "${CMAKE_CXX_COMPILER}" DIRECTORY)
            get_filename_component(compiler_name "${CMAKE_CXX_COMPILER}" NAME)
            if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
                string(REGEX REPLACE "g\\+\\+" "gcc" c_compiler_name "${compiler_name}")
            else()
                # Clang, the only other compiler that the engine builds with.
                string(REGEX REPLACE "clang\\+\\+" "clang" c_compiler_name "${compiler_name}")
            endif()
            set(c_compiler "${compiler_directory}/${c_compiler_name}")
            if(c_compiler_name STREQUAL compiler_name OR NOT EXISTS "${c_compiler}")
                message(FATAL_ERROR
                    "The ChronoPhysics plugin found no C compiler beside ${CMAKE_CXX_COMPILER} to build Project Chrono "
                    "with: it looked for ${c_compiler} (D-124).")
            endif()
        endif()
        string(APPEND text "set(CMAKE_CXX_COMPILER \"${CMAKE_CXX_COMPILER}\" CACHE FILEPATH \"\")\n")
        string(APPEND text "set(CMAKE_C_COMPILER \"${c_compiler}\" CACHE FILEPATH \"\")\n")
        string(APPEND text "set(CMAKE_MAKE_PROGRAM \"${CMAKE_MAKE_PROGRAM}\" CACHE FILEPATH \"\")\n")
    endif()

    # The sanitizers of the engine's build reach Chrono too, as they reach every library that the engine builds.
    if(WW_SANITIZERS)
        list(JOIN WW_SANITIZERS "," sanitizer_list)
        set(compile_flags "-fsanitize=${sanitizer_list} -fno-omit-frame-pointer -fno-sanitize-recover=all")
        foreach(language C CXX)
            string(APPEND text "set(CMAKE_${language}_FLAGS \"${compile_flags}\" CACHE STRING \"\")\n")
        endforeach()
        foreach(kind EXE SHARED MODULE)
            string(APPEND text "set(CMAKE_${kind}_LINKER_FLAGS \"-fsanitize=${sanitizer_list}\" CACHE STRING \"\")\n")
        endforeach()
    endif()

    set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

# Stops the configure unless the chrono/ChConfig.h that Chrono's configure wrote leaves CUDA, Thrust, OpenMP and SIMD
# out, so that a machine that has any of them installed builds the same core as every other.
function(ww_check_chrono_config log_file)
    set(config_header "${WW_CHRONO_BUILD_DIR}/chrono/ChConfig.h")
    if(NOT EXISTS "${config_header}")
        message(FATAL_ERROR
            "Project Chrono's configure wrote no ${config_header}, which it leaves out when it finds no Eigen. What "
            "it printed is in ${log_file} (D-124).")
    endif()
    foreach(name CHRONO_HAS_CUDA CHRONO_HAS_THRUST CHRONO_OPENMP_ENABLED CHRONO_SIMD_ENABLED)
        file(STRINGS "${config_header}" lines REGEX "^[ \t]*#[ \t]*(define|undef)[ \t]+${name}([ \t\r].*)?$")
        list(LENGTH lines line_count)
        if(NOT line_count EQUAL 1 OR NOT lines MATCHES "^[ \t]*#[ \t]*undef[ \t]")
            message(FATAL_ERROR
                "Project Chrono's configure did not leave ${name} undefined in ${config_header}: it found something "
                "on this machine that it builds its core with, which the ChronoPhysics plugin keeps out so that "
                "Chrono's core is the same on every machine. What the configure printed is in ${log_file} (D-124).")
        endif()
    endforeach()
endfunction()

# Stops the configure unless the cache that Chrono's configure wrote holds the flags of Debug that it was given, so that
# an update of Chrono whose CMake puts others there cannot make its Debug slow again unseen.
function(ww_check_chrono_debug_flags log_file)
    set(cache_file "${WW_CHRONO_BUILD_DIR}/CMakeCache.txt")
    foreach(name CMAKE_C_FLAGS_DEBUG CMAKE_CXX_FLAGS_DEBUG)
        file(STRINGS "${cache_file}" lines REGEX "^${name}:STRING=")
        list(LENGTH lines line_count)
        if(line_count EQUAL 1)
            string(REGEX REPLACE "^${name}:STRING=" "" value "${lines}")
            set(found "it holds \"${value}\"")
        else()
            set(value "")
            set(found "it has no such entry")
        endif()
        if(NOT value STREQUAL chrono_debug_flags)
            message(FATAL_ERROR
                "Project Chrono's configure did not keep ${name} as \"${chrono_debug_flags}\" in ${cache_file}: "
                "${found}. The ChronoPhysics plugin builds Chrono's Debug with optimization, without which its tests "
                "take many times as long. What the configure printed is in ${log_file} (D-124).")
        endif()
    endforeach()
endfunction()

# Configures Chrono into WW_CHRONO_BUILD_DIR, unless the stamp there says that it was configured with the same
# settings, and sets WW_CHRONO_CONFIGURE_KEY to a hash of them, which BuildChrono.cmake keeps with what it builds.
function(ww_configure_chrono)
    ww_describe_chrono_configure(initial_cache)

    # What decides Chrono's build: this file, with the pinned versions and the options, the fixes of Chrono's source,
    # the settings above, and the generator and compiler of the engine. The compiler's major version is enough: a newer
    # compiler of the same major version builds what links with the same library.
    file(SHA256 "${CMAKE_CURRENT_FUNCTION_LIST_FILE}" this_file_hash)
    file(SHA256 "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/ChronoSourceFixes.cmake" source_fixes_hash)
    string(REGEX MATCH "^[0-9]+" compiler_major_version "${CMAKE_CXX_COMPILER_VERSION}")
    string(CONCAT key_text
        "Chrono.cmake: ${this_file_hash}\n"
        "ChronoSourceFixes.cmake: ${source_fixes_hash}\n"
        "Generator: ${CMAKE_GENERATOR}\n"
        "Generator platform: ${CMAKE_GENERATOR_PLATFORM}\n"
        "Generator toolset: ${CMAKE_GENERATOR_TOOLSET}\n"
        "Generator instance: ${CMAKE_GENERATOR_INSTANCE}\n"
        "Compiler: ${CMAKE_CXX_COMPILER_ID} ${compiler_major_version}\n"
        "${initial_cache}")

    set(stamp_file "${WW_CHRONO_BUILD_DIR}/WhiteWolfConfigure.stamp")
    set(log_file "${WW_CHRONO_BUILD_DIR}/WhiteWolfConfigure.log")
    set(old_key_text "")
    if(EXISTS "${stamp_file}")
        file(READ "${stamp_file}" old_key_text)
    endif()

    if(NOT old_key_text STREQUAL key_text OR NOT EXISTS "${WW_CHRONO_BUILD_DIR}/CMakeCache.txt")
        message(STATUS "Configuring Project Chrono in ${WW_CHRONO_BUILD_DIR}")
        # Settings that changed are taken afresh: a build tree keeps a generator and a compiler for good.
        file(REMOVE_RECURSE "${WW_CHRONO_BUILD_DIR}")
        file(MAKE_DIRECTORY "${WW_CHRONO_BUILD_DIR}")
        set(initial_cache_file "${WW_CHRONO_BUILD_DIR}/WhiteWolfInitialCache.cmake")
        file(WRITE "${initial_cache_file}" "${initial_cache}")

        set(command "${CMAKE_COMMAND}" -S "${WW_CHRONO_SOURCE_DIR}" -B "${WW_CHRONO_BUILD_DIR}" -G "${CMAKE_GENERATOR}")
        if(CMAKE_GENERATOR_PLATFORM)
            list(APPEND command -A "${CMAKE_GENERATOR_PLATFORM}")
        endif()
        if(CMAKE_GENERATOR_TOOLSET)
            list(APPEND command -T "${CMAKE_GENERATOR_TOOLSET}")
        endif()
        if(CMAKE_GENERATOR_INSTANCE)
            list(APPEND command "-DCMAKE_GENERATOR_INSTANCE=${CMAKE_GENERATOR_INSTANCE}")
        endif()
        list(APPEND command -C "${initial_cache_file}")

        execute_process(COMMAND ${command}
            RESULT_VARIABLE result
            OUTPUT_VARIABLE output
            ERROR_VARIABLE output)
        file(WRITE "${log_file}" "${output}")
        if(NOT result EQUAL 0)
            # The end of what it printed says why, also where the log cannot be read, as on a build server.
            string(LENGTH "${output}" output_length)
            set(tail_start 0)
            if(output_length GREATER 8000)
                math(EXPR tail_start "${output_length} - 8000")
            endif()
            string(SUBSTRING "${output}" ${tail_start} -1 output_tail)
            message(FATAL_ERROR
                "Project Chrono's configure failed. It ended with:\n${output_tail}\n"
                "All that it printed is in ${log_file} (D-124).")
        endif()
    endif()

    # A configure whose check fails is done again from the start the next time, whatever made the check fail.
    file(REMOVE "${stamp_file}")
    ww_check_chrono_config("${log_file}")
    ww_check_chrono_debug_flags("${log_file}")
    file(WRITE "${stamp_file}" "${key_text}")

    string(SHA256 key "${key_text}")
    set(WW_CHRONO_CONFIGURE_KEY "${key}" PARENT_SCOPE)
endfunction()

ww_configure_chrono()

# Builds Chrono's core library for the configuration that is being built, unless it was built with the same settings
# already, and puts it into WW_CHRONO_INSTALL_DIR. The engine's RelWithDebInfo and MinSizeRel use Chrono's Release.
set(chrono_config "$<IF:$<CONFIG:Debug>,Debug,Release>")
set(runtime_file "$<IF:$<CONFIG:Debug>,${WW_CHRONO_RUNTIME_FILE_DEBUG},${WW_CHRONO_RUNTIME_FILE_RELEASE}>")
set(link_file "$<IF:$<CONFIG:Debug>,${WW_CHRONO_LINK_FILE_DEBUG},${WW_CHRONO_LINK_FILE_RELEASE}>")
set(byproducts "${WW_CHRONO_INSTALL_DIR}/${chrono_config}/${runtime_file}")
set(binary_directory_argument "")
if(WIN32)
    list(APPEND byproducts "${WW_CHRONO_INSTALL_DIR}/${chrono_config}/${link_file}")
    # Windows finds the libraries that a program needs beside it, so Chrono's goes beside the engine's.
    ww_get_binary_directory(binary_directory)
    set(binary_directory_argument "-DWW_BINARY_DIRECTORY=${binary_directory}")
    list(APPEND byproducts "${binary_directory}/${runtime_file}")
endif()
add_custom_target(BuildChronoCore
    COMMAND "${CMAKE_COMMAND}"
        "-DWW_CHRONO_BUILD_DIR=${WW_CHRONO_BUILD_DIR}"
        "-DWW_CHRONO_INSTALL_DIR=${WW_CHRONO_INSTALL_DIR}"
        "-DWW_CHRONO_CONFIGURE_KEY=${WW_CHRONO_CONFIGURE_KEY}"
        "-DWW_CHRONO_GENERATOR=${CMAKE_GENERATOR}"
        "-DWW_CHRONO_CONFIG=${chrono_config}"
        "-DWW_CHRONO_RUNTIME_FILE=${runtime_file}"
        "-DWW_CHRONO_LINK_FILE=${link_file}"
        ${binary_directory_argument}
        -P "${CMAKE_CURRENT_LIST_DIR}/BuildChrono.cmake"
    BYPRODUCTS ${byproducts}
    COMMENT "Building Project Chrono's core library"
    USES_TERMINAL
    VERBATIM)
set_target_properties(BuildChronoCore PROPERTIES FOLDER "ThirdParty")
