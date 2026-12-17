#pragma once

#include "CoreMinimal.h"

#include "Platform/NativeLibrary.h"
#include "Plugins/PluginManager.h"

#include <filesystem>
#include <string>
#include <vector>

/**
 * The plugins of a test: points the plugin manager at a directory with no plugin active, and puts back the directory
 * and the active plugins that were there before when it is destroyed.
 *
 * What it cannot put back is whether a library is loaded, because a library stays loaded until the process ends
 * (D-116). A test may run alone or after any other, so it activates the plugins it needs, checks only what follows
 * from that, and never assumes that a test plugin is not loaded yet.
 */
class FScopedTestPlugins
{
public:
	/** Points the manager at the plugins that are built for the tests, TestPlugins beside the engine's library. */
	FScopedTestPlugins()
		: FScopedTestPlugins(GetTestPluginDirectory())
	{
	}

	/** Points the manager at a directory, such as a temporary one with broken plugins in it. */
	explicit FScopedTestPlugins(const std::filesystem::path& Directory)
		: PreviousDirectory(FPluginManager::GetDirectory())
		, PreviousActive(FPluginManager::GetActive())
	{
		FPluginManager::SetDirectory(Directory);
	}

	~FScopedTestPlugins()
	{
		FPluginManager::SetDirectory(PreviousDirectory);
		std::string Error;
		const bool bIsRestored = FPluginManager::Activate(PreviousActive, Error);
		WW_CHECKF(bIsRestored, "The plugins that were active before a test cannot be active again: {}", Error);
	}

	FScopedTestPlugins(const FScopedTestPlugins&) = delete;
	FScopedTestPlugins& operator=(const FScopedTestPlugins&) = delete;

	/** Returns the directory of the descriptors of the plugins that are built for the tests. */
	static std::filesystem::path GetTestPluginDirectory()
	{
		return FNativeLibrary::GetEngineLibraryPath().parent_path() / "TestPlugins";
	}

private:
	std::filesystem::path PreviousDirectory;
	std::vector<std::string> PreviousActive;
};
