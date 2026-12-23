# What the build puts right in the source of Project Chrono that it downloaded, for Chrono.cmake (D-124).
#
# A fix is a mistake of the pinned version that upstream has put right in a later one. It is kept here as the text that
# is replaced, the text that replaces it and the SHA-256 of the file's text before and after, so that the repository
# holds no file of Chrono's, and a source that is not the pinned one is never changed.
#
# Including this file defines two functions and does nothing else, so that a script can include it: CTest runs
# CMake/Tests/ChronoSourceFixesTests.cmake as CMake.FixesPinnedSources. Chrono is configured and built anew when this
# file changes, as when Chrono.cmake does.

# Replaces <old_text> with <new_text> in <file>, a file of a pinned source, where the file's text is the pinned one.
#
# The text is what file(READ) gives without its carriage returns, and the hashes are of that, so that they are the same
# on every system: on Windows, file(READ) and file(WRITE) change line endings, and the fixed file has carriage returns
# there. Nothing but <file> is written, and that only once the text to write is known to be the fixed one. A mistake is
# told in <out_error> and stops nothing, so that a test can call this.
#
#   file            the file, by its whole path
#   pinned_sha256   the SHA-256 of the pinned text, in small letters
#   fixed_sha256    the SHA-256 of the fixed text, in small letters
#   old_text        what is replaced, which the pinned text holds exactly once
#   new_text        what replaces it
#   out_changed     set to TRUE where the file was written, and to FALSE where it was left as it was: where it holds the
#                   fixed text already, so that no build sees a newer file, and where there is an error
#   out_error       set to a sentence that says why the file cannot be fixed, or to nothing where there is no error
function(ww_fix_pinned_source file pinned_sha256 fixed_sha256 old_text new_text out_changed out_error)
    set(${out_changed} FALSE PARENT_SCOPE)
    set(${out_error} "" PARENT_SCOPE)

    if(NOT IS_ABSOLUTE "${file}")
        set(${out_error} "\"${file}\" is not the whole path of a file." PARENT_SCOPE)
        return()
    endif()
    if(NOT EXISTS "${file}" OR IS_DIRECTORY "${file}")
        string(CONCAT error
            "There is no file ${file}, whose text would have the SHA-256 ${pinned_sha256}, or ${fixed_sha256} once it "
            "is fixed.")
        set(${out_error} "${error}" PARENT_SCOPE)
        return()
    endif()

    # The text of a source holds semicolons and square brackets, which CMake's lists are made of: it is quoted wherever
    # it is given, and given to no command of lists.
    file(READ "${file}" text)
    string(REPLACE "\r" "" text "${text}")
    string(SHA256 text_sha256 "${text}")
    if(text_sha256 STREQUAL fixed_sha256)
        return()
    endif()
    if(NOT text_sha256 STREQUAL pinned_sha256)
        string(CONCAT error
            "The text of ${file} has the SHA-256 ${text_sha256}, and neither that of the pinned source, "
            "${pinned_sha256}, nor that of the fixed one, ${fixed_sha256}.")
        set(${out_error} "${error}" PARENT_SCOPE)
        return()
    endif()

    string(FIND "${text}" "${old_text}" first_place)
    string(FIND "${text}" "${old_text}" last_place REVERSE)
    if(first_place EQUAL -1 OR NOT first_place EQUAL last_place)
        set(${out_error}
            "The fix of ${file} is wrong: the pinned source does not hold the text that it replaces exactly once."
            PARENT_SCOPE)
        return()
    endif()
    string(REPLACE "${old_text}" "${new_text}" fixed_text "${text}")
    string(SHA256 result_sha256 "${fixed_text}")
    if(NOT result_sha256 STREQUAL fixed_sha256)
        string(CONCAT error
            "The fix of ${file} is wrong: it makes a text with the SHA-256 ${result_sha256}, not ${fixed_sha256}.")
        set(${out_error} "${error}" PARENT_SCOPE)
        return()
    endif()

    file(WRITE "${file}" "${fixed_text}")
    set(${out_changed} TRUE PARENT_SCOPE)
endfunction()

# Puts right what is wrong in the pinned Project Chrono, whose sources are in <source_directory>, by its whole path, and
# says which files it changed. Stops the configure where a file is neither the pinned one nor the fixed one.
function(ww_apply_chrono_source_fixes source_directory)
    # Chrono 10.0.0, ChLinkRevoluteSpherical: the joint by which the Pitman arm steering of Chrono's vehicle module
    # holds its steering link to the chassis. The joint keeps dir1 . d12 = 0, where dir1 is the axis on body 1 and d12
    # the arm from the point pos1 on body 1 to the point on body 2. The derivative of that by the rotation of body 1 is
    # dir1 x (pos1 + d12), in the frame of body 1. The pinned line has -u12 x pos1, where u12 is the direction of the
    # arm, in the place of dir1 x d12, so that the joint opens while body 1 turns.
    # Upstream's commit abb4a2a24fb1ec41db2d1840b3dc280631bd165d of 2026-12-21, "Fix the Jacobian of
    # ChLinkRevoluteSpherical for a rotating revolute body.", whose line of code this is.
    set(file "${source_directory}/src/chrono/physics/ChLinkRevoluteSpherical.cpp")
    ww_fix_pinned_source("${file}"
        8e543ba2f06aa39999030cbbb6f01ce886280205d8da851af3443416a0c45782
        75758942ffb0433476587a3681857cff42195dc01118f6c23e74bd0bf642a714
        "ChVector3d Phi_pi1 = Vcross(m_dir1, m_pos1) - Vcross(u12_loc1, m_pos1);"
        "ChVector3d Phi_pi1 = Vcross(m_dir1, m_pos1 + m_cur_dist * u12_loc1);"
        is_changed
        error)

    if(error)
        get_filename_component(download_directory "${source_directory}" DIRECTORY)
        message(FATAL_ERROR
            "Project Chrono's source cannot be fixed. ${error}\n"
            "Where the pin of Chrono has moved to a version that has the fix, take the fix out of "
            "Plugins/ChronoPhysics/CMake/ChronoSourceFixes.cmake; where it has moved to one that has not, make the fix "
            "anew for that version. Where the downloaded source was changed or damaged, remove ${source_directory} and "
            "${download_directory}/chrono-subbuild, and the next configure downloads it again (D-124).")
    endif()
    if(is_changed)
        message(STATUS "Fixed Project Chrono's source: ${file}")
    endif()
endfunction()
