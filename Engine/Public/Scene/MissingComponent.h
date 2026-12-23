#pragma once

#include "CoreMinimal.h"

#include "Json/JsonValue.h"
#include "Object/ObjectMacros.h"
#include "Scene/Component.h"

#include <string>
#include <string_view>

/**
 * Stands in for a component whose class is not registered, for example because the plugin that provides it is not
 * enabled, or because it is a class of the scripts and they are not loaded.
 *
 * When a scene is loaded and a component's class cannot be found, the component becomes one of these and keeps
 * the saved data untouched, with the plugin that the scene file says the class belongs to (D-117). Saving the scene
 * writes that data back under the original class name and plugin, so opening and saving a scene without one of its
 * plugins loses nothing.
 */
WCLASS()
class ENGINE_API WMissingComponent : public WComponent
{
	WW_DECLARE_CLASS(WMissingComponent, WComponent)

public:
	/** Returns the name of the class the component was saved as. */
	const std::string& GetMissingClassName() const;

	/**
	 * Returns the name of the plugin that the scene file says the class belongs to, or an empty string if the file
	 * names none, as it names none for a class of the engine or of another module, or names one that no plugin can
	 * be called (FPluginDescriptor::IsValidName).
	 */
	const std::string& GetMissingPluginName() const;

	/** Returns the component's saved properties, a JSON object, exactly as they were in the scene file. */
	const FJsonValue& GetSavedProperties() const;

	/**
	 * Returns why a class that is not found is not available, as the words that follow the class's name in a
	 * sentence, from the plugin that a scene file names for the class, from the plugins of this build and from whether
	 * a game module is loaded, as they are now: "is of the plugin ChronoVehicle, which is not enabled in this project"
	 * for a plugin that this build has and that is not active, "is of the plugin ChronoVehicle, which is not in this
	 * build" for one that this build does not have, "is not available in this build, though its plugin ChronoVehicle is
	 * enabled" for one that is active, and where the file names no plugin, "may be a class of the scripts, which are
	 * not loaded" while no game module is loaded, and "is not a class of the engine, of an enabled plugin or of the
	 * scripts" while one is.
	 *
	 * @param PluginName The plugin that the scene file names for the class, or an empty string for none.
	 */
	static std::string DescribeUnavailableClass(std::string_view PluginName);

private:
	friend class FSceneSerializer;

	std::string MissingClassName;
	std::string MissingPluginName;
	FJsonValue SavedProperties = FJsonValue::MakeObject();
};
