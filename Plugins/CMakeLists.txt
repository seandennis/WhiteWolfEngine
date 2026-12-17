# The plugins of the product (docs/DECISIONS.md, D-116): optional modules, each built when its option
# is on. A plugin that is off adds nothing to the build and downloads nothing of what only it needs.

option(WW_PLUGIN_CHRONO_PHYSICS
    "Build ChronoPhysics, on Project Chrono, which the first configure downloads and the first build builds (D-124)"
    ON)
if(WW_PLUGIN_CHRONO_PHYSICS)
    add_subdirectory(ChronoPhysics)
endif()

get_property(product_plugins GLOBAL PROPERTY WW_PRODUCT_PLUGINS)
# The editor offers the plugins whose descriptors lie beside it, so whoever builds or starts only the
# editor, from Visual Studio too, has every plugin of the build, built with it.
if(product_plugins)
    add_dependencies(WhiteWolfEditor ${product_plugins})
endif()
# A plugin that this build no longer has, as after its option was turned off, leaves its descriptor
# beside the binaries of every configuration that built it, which the editor would offer.
ww_remove_stale_plugin_descriptors("${CMAKE_RUNTIME_OUTPUT_DIRECTORY}" ${product_plugins})
