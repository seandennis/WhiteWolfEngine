# A program that exists only for the tests of FProcess and of the builds of scripts, for which it stands
# in for CMake: it does what its arguments tell it and says what it was started with. It links nothing
# of the engine and includes only Core/CoreTypes.h. It is built into TestPrograms/ beside the binaries,
# apart from the programs of the product.

ww_get_binary_directory(binary_directory)

add_executable(ProcessTestProgram ProcessTestProgram.cpp)
ww_apply_compiler_settings(ProcessTestProgram)
target_include_directories(ProcessTestProgram PRIVATE "${PROJECT_SOURCE_DIR}/Engine/Public")
set_target_properties(ProcessTestProgram PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${binary_directory}/TestPrograms"
    FOLDER "Tests/TestPrograms")
