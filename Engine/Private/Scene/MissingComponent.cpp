#include "Scene/MissingComponent.h"

#include "Plugins/PluginDescriptor.h"
#include "Plugins/PluginManager.h"
#include "Scripting/GameModule.h"

#include <algorithm>
#include <format>
#include <vector>

const std::string& WMissingComponent::GetMissingClassName() const
{
	return MissingClassName;
}

const std::string& WMissingComponent::GetMissingPluginName() const
{
	return MissingPluginName;
}

const FJsonValue& WMissingComponent::GetSavedProperties() const
{
	return SavedProperties;
}

std::string WMissingComponent::DescribeUnavailableClass(std::string_view PluginName)
{
	if (PluginName.empty())
	{
		return FGameModule::IsLoaded() ? "is not a class of the engine, of an enabled plugin or of the scripts"
									   : "may be a class of the scripts, which are not loaded";
	}

	const std::vector<FPluginDescriptor> Available = FPluginManager::GetAvailable();
	const bool bIsInBuild = std::ranges::any_of(
		Available, [PluginName](const FPluginDescriptor& Descriptor) { return Descriptor.Name == PluginName; });
	if (!bIsInBuild)
	{
		return std::format("is of the plugin {}, which is not in this build", PluginName);
	}
	if (!FPluginManager::IsActive(PluginName))
	{
		return std::format("is of the plugin {}, which is not enabled in this project", PluginName);
	}
	// The plugin is there and enabled, and the class was not found in it: the plugin has renamed the class or taken
	// it out.
	return std::format("is not available in this build, though its plugin {} is enabled", PluginName);
}
