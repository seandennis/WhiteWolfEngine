# Builds Project Chrono's core library for one of Chrono's configurations, for the target BuildChronoCore of
# Chrono.cmake (D-124). Run as a script:
#
#   cmake -DWW_CHRONO_BUILD_DIR=<dir> -DWW_CHRONO_INSTALL_DIR=<dir> -DWW_CHRONO_CONFIGURE_KEY=<hash>
#         -DWW_CHRONO_GENERATOR=<generator> -DWW_CHRONO_CONFIG=<Debug|Release>
#         -DWW_CHRONO_RUNTIME_FILE=<name> -DWW_CHRONO_LINK_FILE=<name> [-DWW_BINARY_DIRECTORY=<dir>]
#         -P BuildChrono.cmake
#
# When the stamp in <install dir>/<config> says that the library there was built from the same configure and by this
# script as it is, nothing is built. Otherwise Chrono's target Chrono_core is built alone, so that nothing else of
# Chrono is, and the library that a program loads and the file that is linked are copied there. With
# WW_BINARY_DIRECTORY, which Windows needs, the library that a program loads is also copied there, beside the engine's
# libraries, and after a build so are its debugging symbols where Chrono's build made them; they are not kept in the
# install directory, which continuous integration keeps in its cache, because in Debug they are 689 MB.

foreach(variable WW_CHRONO_BUILD_DIR WW_CHRONO_INSTALL_DIR WW_CHRONO_CONFIGURE_KEY WW_CHRONO_GENERATOR
        WW_CHRONO_CONFIG WW_CHRONO_RUNTIME_FILE WW_CHRONO_LINK_FILE)
    if(NOT DEFINED ${variable} OR "${${variable}}" STREQUAL "")
        message(FATAL_ERROR "BuildChrono.cmake needs ${variable}.")
    endif()
endforeach()
if(NOT WW_CHRONO_CONFIG MATCHES "^(Debug|Release)$")
    message(FATAL_ERROR "BuildChrono.cmake builds Chrono's Debug or Release, not ${WW_CHRONO_CONFIG}.")
endif()

set(install_directory "${WW_CHRONO_INSTALL_DIR}/${WW_CHRONO_CONFIG}")
set(stamp_file "${install_directory}/WhiteWolfBuild.stamp")
set(log_file "${WW_CHRONO_BUILD_DIR}/WhiteWolfBuild-${WW_CHRONO_CONFIG}.log")
set(files "${WW_CHRONO_RUNTIME_FILE}" "${WW_CHRONO_LINK_FILE}")
list(REMOVE_DUPLICATES files)

file(SHA256 "${CMAKE_CURRENT_LIST_FILE}" this_file_hash)
string(CONCAT key_text
    "Configure: ${WW_CHRONO_CONFIGURE_KEY}\n"
    "BuildChrono.cmake: ${this_file_hash}\n"
    "Configuration: ${WW_CHRONO_CONFIG}\n")

set(is_built TRUE)
if(EXISTS "${stamp_file}")
    file(READ "${stamp_file}" old_key_text)
    if(NOT old_key_text STREQUAL key_text)
        set(is_built FALSE)
    endif()
else()
    set(is_built FALSE)
endif()
foreach(file IN LISTS files)
    if(NOT EXISTS "${install_directory}/${file}")
        set(is_built FALSE)
    endif()
endforeach()

if(NOT is_built)
    # The build may run beside the engine's own compiles, as Ninja and the Visual Studio IDE build several targets at
    # once, so it starts four compiles at most. Chrono compiles its sources with /MP, which starts one compile per
    # processor unless MSBuild's CL_MPCount says otherwise; --parallel alone does not limit it.
    set(command "${CMAKE_COMMAND}" --build "${WW_CHRONO_BUILD_DIR}" --config "${WW_CHRONO_CONFIG}"
        --target Chrono_core --parallel 4)
    if(WW_CHRONO_GENERATOR MATCHES "^Visual Studio")
        # No MSBuild process stays behind after the build, holding files open.
        list(APPEND command -- /p:CL_MPCount=4 /nodeReuse:false)
    endif()
    # What Chrono's build prints goes to its log only, as it prints it: the engine's build would count the warnings
    # that Chrono's own sources give as its own, and they are Chrono's to mend.
    message(STATUS "Building Project Chrono's core library (${WW_CHRONO_CONFIG}), which takes minutes; what the build "
        "prints is written to ${log_file}")
    execute_process(COMMAND ${command}
        RESULT_VARIABLE result
        OUTPUT_FILE "${log_file}"
        ERROR_FILE "${log_file}")
    if(NOT result EQUAL 0)
        # The end of what it printed says why, also where the log cannot be read, as on a build server.
        file(READ "${log_file}" output)
        string(LENGTH "${output}" output_length)
        set(tail_start 0)
        if(output_length GREATER 8000)
            math(EXPR tail_start "${output_length} - 8000")
        endif()
        string(SUBSTRING "${output}" ${tail_start} -1 output_tail)
        message(FATAL_ERROR "Building Project Chrono's core library (${WW_CHRONO_CONFIG}) failed. It ended with:\n"
            "${output_tail}\nAll that the build printed is in ${log_file} (D-124).")
    endif()

    # Chrono puts a library that a program loads into bin/<config> on Windows and every library into lib/<config>
    # elsewhere, and an import library into lib/<config> (its CMakeLists.txt, LIBRARY_OUTPUT_PATH and
    # CMAKE_RUNTIME_OUTPUT_DIRECTORY).
    file(REMOVE_RECURSE "${install_directory}")
    file(MAKE_DIRECTORY "${install_directory}")
    foreach(file IN LISTS files)
        set(found "")
        foreach(directory bin lib)
            if(NOT found AND EXISTS "${WW_CHRONO_BUILD_DIR}/${directory}/${WW_CHRONO_CONFIG}/${file}")
                set(found "${WW_CHRONO_BUILD_DIR}/${directory}/${WW_CHRONO_CONFIG}/${file}")
            endif()
        endforeach()
        if(NOT found)
            message(FATAL_ERROR "Project Chrono's build made no ${file} in ${WW_CHRONO_BUILD_DIR}/bin/"
                "${WW_CHRONO_CONFIG} or ${WW_CHRONO_BUILD_DIR}/lib/${WW_CHRONO_CONFIG} (D-124).")
        endif()
        file(COPY_FILE "${found}" "${install_directory}/${file}")
    endforeach()
    file(WRITE "${stamp_file}" "${key_text}")

    if(WW_BINARY_DIRECTORY)
        get_filename_component(runtime_name "${WW_CHRONO_RUNTIME_FILE}" NAME_WLE)
        set(symbols_file "${WW_CHRONO_BUILD_DIR}/bin/${WW_CHRONO_CONFIG}/${runtime_name}.pdb")
        if(EXISTS "${symbols_file}")
            file(MAKE_DIRECTORY "${WW_BINARY_DIRECTORY}")
            file(COPY_FILE "${symbols_file}" "${WW_BINARY_DIRECTORY}/${runtime_name}.pdb" ONLY_IF_DIFFERENT)
        endif()
    endif()
endif()

if(WW_BINARY_DIRECTORY)
    file(MAKE_DIRECTORY "${WW_BINARY_DIRECTORY}")
    file(COPY_FILE "${install_directory}/${WW_CHRONO_RUNTIME_FILE}" "${WW_BINARY_DIRECTORY}/${WW_CHRONO_RUNTIME_FILE}"
        ONLY_IF_DIFFERENT)
endif()
