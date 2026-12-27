#pragma once

#include "CoreMinimal.h"

#include "Plugins/PluginDescriptor.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

/** Log category of the plugin manager. */
extern ENGINE_API FLogCategory LogPlugins;

/**
 * The plugins there are, which of them are active, and their libraries (D-116).
 *
 * A plugin is a library of classes with a descriptor (FPluginDescriptor). The descriptors are in one directory, by
 * default Plugins beside the engine's library, and each plugin's library is in the directory above it. A plugin is
 * available if its descriptor can be read, its library is there and every plugin it depends on is available.
 *
 * Activating plugins loads their libraries, whose classes register themselves as the system loads them. A library is
 * never unloaded before the process ends: a plugin that is no longer active only has its classes hidden, so that
 * WClass::FindByName does not find them and WClass::GetAllClasses does not list them. Objects of them that exist go
 * on working; whoever deactivates a plugin destroys those it should not keep. A plugin's library that the system
 * loads without the manager, as one that another library links, registers its classes too: they are given their
 * plugin, and hidden while it is not active, before WClass next finds or lists classes.
 *
 * The manager belongs to the process, and is used from the main thread only.
 */
class FPluginManager
{
public:
	/** Returns the directory of the descriptors unless SetDirectory names another: Plugins beside the engine. */
	ENGINE_API static std::filesystem::path GetDefaultDirectory();

	/** Returns the directory whose descriptors name the plugins that are available. */
	ENGINE_API static std::filesystem::path GetDirectory();

	/**
	 * Reads the descriptors of a directory, which then name the plugins that are available, and makes no plugin
	 * active. A relative path is taken from the working directory, and a separator at the end is left off, as the
	 * libraries are in the directory above. A directory that does not exist has no plugins, and is no reason for a
	 * warning. A plugin that cannot be made available is left out with a warning to LogPlugins that names its file or
	 * itself and says why, and so is every plugin that depends on it. Libraries that are loaded stay loaded, and their
	 * classes keep the plugin they were given and are hidden.
	 */
	ENGINE_API static void SetDirectory(const std::filesystem::path& Directory);

	/** Returns the descriptors of the plugins that are available, in the order of their names. */
	ENGINE_API static std::vector<FPluginDescriptor> GetAvailable();

	/** Returns the names of the plugins that are active, in order. */
	ENGINE_API static std::vector<std::string> GetActive();

	/** Returns true if the plugin with this name is active. */
	ENGINE_API static bool IsActive(std::string_view Name);

	/**
	 * Returns true if the library of an available plugin is loaded into the process, also from another path of the
	 * same file, as through a link, whether or not the plugin is active now. False for a name that no available plugin
	 * has.
	 */
	ENGINE_API static bool IsLoaded(std::string_view Name);

	/** Returns the name of a plugin's library file: <Name>.dll on Windows, lib<Name>.so elsewhere. */
	ENGINE_API static std::string GetLibraryFileName(std::string_view Name);

	/**
	 * Makes exactly the named plugins active: loads the libraries of those that are not loaded yet, each after the
	 * libraries of its dependencies, and hides the classes of every other plugin.
	 *
	 * @param Names The plugins to make active. Every plugin that one of them depends on must be among them.
	 * @param OutError Set to what is wrong if a name is not that of an available plugin, a plugin's dependency is
	 *		  not among the names, a plugin's library has the name of a library that is loaded from another file,
	 *		  as the same plugin of another build, whose classes would have the names of the loaded ones, a class
	 *		  that the descriptor of a plugin which is not loaded names has the name of a registered class, also of
	 *		  a hidden one, or of a class of another such plugin among the names, or the system cannot load a
	 *		  library, with its reason. Then the active plugins stay as they were; nothing is loaded for all but
	 *		  the last, for which libraries that were loaded before the one that failed stay loaded, their classes
	 *		  hidden.
	 * @return True if the named plugins are the active ones.
	 */
	ENGINE_API static bool Activate(const std::vector<std::string>& Names, std::string& OutError);

	/**
	 * Gives plugins together with every plugin they depend on, directly or through others, each after the plugins
	 * it depends on, and otherwise in the order of their names.
	 *
	 * @param Names The plugins, which must be available.
	 * @param OutNames Receives the plugins with their dependencies; left as it was if a name is not available.
	 * @param OutError Set to what is wrong if a name is not that of an available plugin.
	 * @return True if every name is that of an available plugin.
	 */
	ENGINE_API static bool CollectWithDependencies(
		const std::vector<std::string>& Names, std::vector<std::string>& OutNames, std::string& OutError);

	/**
	 * Returns, in the order of their names, the plugins of a list that depend on a plugin, directly or through
	 * other plugins. Names that no available plugin has depend on nothing.
	 */
	ENGINE_API static std::vector<std::string> FindDependents(
		std::string_view Name, const std::vector<std::string>& Among);

private:
	friend class WClass;

	/**
	 * Gives the classes that were registered since the classes were last given their plugins theirs, and hides those
	 * of plugins that are not active: the classes of a library that the system loaded without the manager, as one
	 * that another library links. Reads the default directory if no directory has been read. WClass calls it before
	 * it finds or lists classes.
	 */
	static void UpdateNewClasses();
};
