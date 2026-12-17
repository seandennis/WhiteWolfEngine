# Two plugins that exist only for the engine's tests (docs/DECISIONS.md, D-116), the smallest proof
# of the plugin system: TestPluginBase has a component class, and TestPluginDependent depends on it
# with a component class derived from that one. Each also has a physics backend, the second derived
# from the first, and TestPluginBase an abstract one besides, for the tests of how the engine finds
# a backend (D-122). Their descriptors go to TestPlugins/ beside the binaries, where the tests point
# the plugin manager, and they are no plugins of the product.

add_subdirectory(TestPluginBase)
add_subdirectory(TestPluginDependent)
