#include "Scene/MissingComponent.h"

#include "Plugins/PluginManager.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "Scene/TestSceneObjects.h"
#include "Scripting/GameModule.h"
#include "Scripting/TestGameModules.h"
#include "TestSupport/ScopedLogCapture.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "TestSupport/ScopedTestPlugins.h"

#include <doctest/doctest.h>

#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	/** A scene with a component of a class that no plugin is named for, and three of classes of plugins. */
	constexpr std::string_view SceneText = R"({"Format": "WhiteWolfScene", "Version": 1, "NextId": 6, "Entities": [
		{"Id": 1, "Properties": {"Name": "Car"}, "Components": [
			{"Id": 2, "Class": "WTestGameNowhere", "Properties": {"Speed": 2.5}},
			{"Id": 3, "Class": "WWheelComponent", "Plugin": "ChronoVehicle"},
			{"Id": 4, "Class": "WTestPluginDependentComponent", "Plugin": "TestPluginDependent"},
			{"Id": 5, "Class": "WTestPluginWheelComponent", "Plugin": "TestPluginBase"}]}]})";

	/** Loads the scene and returns what it warns of. All four classes have to be missing. */
	std::vector<std::string> FindLoadWarnings()
	{
		std::string Error;
		std::vector<std::string> Warnings;
		const WScene* const Scene = FSceneSerializer::LoadFromText(SceneText, Error, &Warnings);
		REQUIRE_MESSAGE(Scene != nullptr, Error);
		CHECK(Scene->GetComponents<WMissingComponent>().size() == 4);
		return Warnings;
	}

	/** Returns the warnings of the scene, given the words for the class that no plugin is named for. */
	std::vector<std::string> MakeWarnings(const std::string& ReasonWithoutPlugin)
	{
		const std::string Kept = "; its data is kept and will be saved again unchanged";
		return {
			"component 2 of entity 1: the class WTestGameNowhere " + ReasonWithoutPlugin + Kept,
			"component 3 of entity 1: the class WWheelComponent is of the plugin ChronoVehicle, which is not in this "
			"build" +
				Kept,
			"component 4 of entity 1: the class WTestPluginDependentComponent is of the plugin TestPluginDependent, "
			"which is not enabled in this project" +
				Kept,
			"component 5 of entity 1: the class WTestPluginWheelComponent is not available in this build, though its "
			"plugin TestPluginBase is enabled" +
				Kept,
		};
	}
}

TEST_SUITE("WMissingComponent")
{
	TEST_CASE("A class that is not found and has no plugin may be one of the scripts only while they are not loaded")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestPlugins Plugins;
		std::string Error;
		REQUIRE_MESSAGE(FPluginManager::Activate({"TestPluginBase"}, Error), Error);
		const FScopedTempDirectory Directory;
		const std::vector<std::string> WarningsWithoutScripts =
			MakeWarnings("may be a class of the scripts, which are not loaded");
		CHECK_FALSE(FGameModule::IsLoaded());
		CHECK(FindLoadWarnings() == WarningsWithoutScripts);
		{
			FScopedGameModule Module(FTestGameModules::GetBuiltDirectory("First"), Directory.GetPath());
			CHECK(FGameModule::IsLoaded());

			// What is said of a plugin is the same with the scripts and without them.
			CHECK(FindLoadWarnings() ==
				MakeWarnings("is not a class of the engine, of an enabled plugin or of the scripts"));

			Module.Unload();
			CHECK_FALSE(FGameModule::IsLoaded());
		}
		CHECK(FindLoadWarnings() == WarningsWithoutScripts);
	}

	TEST_CASE("A component of a class of the scripts is missing until they are loaded and is then loaded as itself")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTempDirectory Directory;
		const std::string Text = R"({"Format": "WhiteWolfScene", "Version": 1, "NextId": 3, "Entities": [)"
								 R"({"Id": 1, "Properties": {"Name": "Lift"}, "Components": [)"
								 R"({"Id": 2, "Class": "WTestGameMover", "Properties": {"StepLength": 4.0}}]}]})";
		std::string Error;
		std::vector<std::string> Warnings;
		const WScene* const WithoutScripts = FSceneSerializer::LoadFromText(Text, Error, &Warnings);
		REQUIRE_MESSAGE(WithoutScripts != nullptr, Error);
		CHECK(Warnings ==
			std::vector<std::string>{"component 2 of entity 1: the class WTestGameMover may be a class of the scripts, "
									 "which are not loaded; its data is kept and will be saved again unchanged"});
		const std::string Saved = FSceneSerializer::SaveToText(*WithoutScripts);
		const FScopedGameModule Module(FTestGameModules::GetBuiltDirectory("First"), Directory.GetPath());
		Warnings.clear();

		const WScene* const WithScripts = FSceneSerializer::LoadFromText(Saved, Error, &Warnings);

		REQUIRE_MESSAGE(WithScripts != nullptr, Error);
		CHECK(Warnings.empty());
		CHECK(WithScripts->GetComponents<WMissingComponent>().empty());
		CHECK(FSceneSerializer::SaveToText(*WithScripts) == Saved);
	}
}
