# ToolSupportLibrary: file operations shared by the build tools (WhiteWolfHeaderTool and
# WhiteWolfShaderCompiler). The tools run while the engine is being built, so they cannot link to
# it. Its behaviour is tested through the tools that use it. Beside it are what both programs have in
# common: Utf8CodePage.manifest, which each has among its sources, and the CTest entry that starts both.

file(GLOB_RECURSE tool_support_sources CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/Private/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/Private/*.h")

add_library(ToolSupportLibrary STATIC ${tool_support_sources})
ww_apply_compiler_settings(ToolSupportLibrary)
target_include_directories(ToolSupportLibrary PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Private")
set_target_properties(ToolSupportLibrary PROPERTIES FOLDER "Tools")
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${tool_support_sources})

if(WW_BUILD_TESTS)
    # Starts both build tools with paths of letters of other languages, which they have to take as they
    # were given: a game module is built below the path of its project, whatever its letters.
    add_test(NAME BuildTools.TakePathsOfAnyLetters
        COMMAND "${CMAKE_COMMAND}"
            "-DHEADER_TOOL=$<TARGET_FILE:WhiteWolfHeaderTool>"
            "-DSHADER_COMPILER=$<TARGET_FILE:WhiteWolfShaderCompiler>"
            "-DOUTPUT=${CMAKE_BINARY_DIR}/TestOutput"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/Tests/RunToolsOnAnyName.cmake")
endif()
