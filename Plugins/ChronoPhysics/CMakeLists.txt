# The ChronoPhysics plugin: physics on Project Chrono (docs/DECISIONS.md, D-124). It links Chrono's
# core library, which CMake/Chrono.cmake downloads, configures and builds as a project of its own.

include("${CMAKE_CURRENT_LIST_DIR}/CMake/Chrono.cmake")

# Chrono's core library, as the plugin and its tests link it: written here rather than taken from what
# Chrono exports, which would put Chrono's /W4, /wd4100 and a dozen other options that switch warnings
# off, or -Wno-unused-parameter and others on Linux, on the plugin's own sources (D-124). So it has no
# compile options and no link options. Its include directories are external to the compiler, which
# does not warn about what Chrono's headers do: those that Chrono gives its users, of its sources and
# of its build tree, which holds chrono/ChConfig.h, and Eigen's.
set(chrono_include_directories
    "${WW_CHRONO_SOURCE_DIR}/src"
    "${WW_CHRONO_SOURCE_DIR}/src/chrono/collision/bullet"
    "${WW_CHRONO_SOURCE_DIR}/src/chrono/collision/gimpact"
    "${WW_CHRONO_SOURCE_DIR}/src/chrono_thirdparty/HACD"
    "${WW_CHRONO_SOURCE_DIR}/src/chrono_thirdparty/HACDv2"
    "${WW_CHRONO_BUILD_DIR}"
    "${WW_EIGEN_SOURCE_DIR}")
add_library(ChronoCore SHARED IMPORTED)
set_target_properties(ChronoCore PROPERTIES
    IMPORTED_CONFIGURATIONS "DEBUG;RELEASE"
    IMPORTED_LOCATION_DEBUG "${WW_CHRONO_INSTALL_DIR}/Debug/${WW_CHRONO_RUNTIME_FILE_DEBUG}"
    IMPORTED_LOCATION_RELEASE "${WW_CHRONO_INSTALL_DIR}/Release/${WW_CHRONO_RUNTIME_FILE_RELEASE}"
    # Chrono is built in its Debug and Release only. The engine's other configurations use the release
    # C runtime, as Chrono's Release does.
    MAP_IMPORTED_CONFIG_RELWITHDEBINFO RELEASE
    MAP_IMPORTED_CONFIG_MINSIZEREL RELEASE
    INTERFACE_INCLUDE_DIRECTORIES "${chrono_include_directories}"
    # Chrono puts these on Eigen, and they decide how its objects are laid out.
    INTERFACE_COMPILE_DEFINITIONS "_ENABLE_EXTENDED_ALIGNED_STORAGE;EIGEN_DONT_PARALLELIZE")
if(WIN32)
    set_target_properties(ChronoCore PROPERTIES
        IMPORTED_IMPLIB_DEBUG "${WW_CHRONO_INSTALL_DIR}/Debug/${WW_CHRONO_LINK_FILE_DEBUG}"
        IMPORTED_IMPLIB_RELEASE "${WW_CHRONO_INSTALL_DIR}/Release/${WW_CHRONO_LINK_FILE_RELEASE}")
endif()

# Public, because the plugin gives Chrono's system to whoever uses it (FChronoSystem::GetSystem): its
# tests, and the plugins that depend on it, reach Chrono through it.
ww_add_plugin(ChronoPhysics PUBLIC_DEPENDENCIES ChronoCore)
add_dependencies(ChronoPhysics BuildChronoCore)
# Bullet's headers lay its types out by this definition, with which Chrono builds Bullet
# (CH_USE_BULLET_DOUBLE) and which Chrono defines for itself only. The plugin's own sources include a
# header of Chrono's Bullet collision system (FBulletCollisionSystem, D-124), so they need it too;
# nothing that only uses the plugin does.
target_compile_definitions(ChronoPhysics PRIVATE BT_USE_DOUBLE_PRECISION)

if(TARGET ChronoPhysicsTests)
    # The tests include Chrono's Bullet collision system to see that the system has it.
    target_compile_definitions(ChronoPhysicsTests PRIVATE BT_USE_DOUBLE_PRECISION)
    # The engine's test support (TestSupport/), whose headers have no dependencies.
    target_include_directories(ChronoPhysicsTests PRIVATE "${PROJECT_SOURCE_DIR}/Engine/Tests")
    # The editor, whose commands enable the plugin in a project and play a game with it, as a person and an agent
    # do (D-127). The editor's own tests use only the plugins of the tests.
    target_link_libraries(ChronoPhysicsTests PRIVATE Editor)

    # Proves that the plugin manager, first asked without being told a directory, reads Plugins beside the
    # engine's library, where it finds this plugin (D-116). The test needs a process in which nothing has asked the
    # manager yet, so it is skipped in the run of all tests and runs here by itself. A run in which no test case
    # matched the name fails, as does a leak.
    add_test(NAME ChronoPhysicsTests.ReadsTheDefaultPluginDirectory
        COMMAND ChronoPhysicsTests
            "--test-case=The manager reads Plugins beside the engine's library when it is first asked without being told a directory"
            --no-skip)
    set_tests_properties(ChronoPhysicsTests.ReadsTheDefaultPluginDirectory PROPERTIES
        FAIL_REGULAR_EXPRESSION "Detected memory leaks!;test cases: *0 [|]")
endif()
