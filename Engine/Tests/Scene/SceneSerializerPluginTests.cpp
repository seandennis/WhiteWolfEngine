#include "Scene/SceneSerializer.h"

#include "Json/JsonReader.h"
#include "Json/JsonValue.h"
#include "Object/Class.h"
#include "Object/ObjectGlobals.h"
#include "Plugins/PluginManager.h"
#include "Reflection/Property.h"
#include "Rendering/PointLightComponent.h"
#include "Scene/Component.h"
#include "Scene/Entity.h"
#include "Scene/MissingComponent.h"
#include "Scene/Scene.h"
#include "Scene/TestSceneObjects.h"
#include "TestSupport/ScopedLogCapture.h"
#include "TestSupport/ScopedTestPlugins.h"

#include <doctest/doctest.h>

#include <cstddef>
#include <format>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	constexpr std::string_view BaseName = "TestPluginBase";
	constexpr std::string_view DependentName = "TestPluginDependent";
	constexpr std::string_view ComponentClassName = "WTestPluginComponent";
	constexpr std::string_view DependentClassName = "WTestPluginDependentComponent";

	/**
	 * Returns the warning about a component of the entity 1 whose class is not available.
	 *
	 * @param ClassAndReason The name of the class and the words that say why it is not available.
	 */
	std::string MakeMissingClassWarning(int64 ComponentId, std::string_view ClassAndReason)
	{
		return std::format("component {} of entity 1: the class {}; its data is kept and will be saved again unchanged",
			ComponentId,
			ClassAndReason);
	}

	/** Activates plugins, and fails the test with the manager's reason if it cannot. */
	void ActivatePlugins(const std::vector<std::string>& Names)
	{
		std::string Error;
		REQUIRE_MESSAGE(FPluginManager::Activate(Names, Error), Error);
	}

	/** Returns a class that the test needs to be found. */
	WClass* FindRegisteredClass(std::string_view Name)
	{
		WClass* const Class = WClass::FindByName(Name);
		REQUIRE_MESSAGE(Class != nullptr, std::string(Name));
		return Class;
	}

	/** Returns the property Count of the classes of the test plugins, which the tests reach by reflection alone. */
	const FProperty& FindCountProperty(const WComponent& Component)
	{
		const FProperty* const Property = Component.GetClass()->FindProperty("Count");
		REQUIRE(Property != nullptr);
		return *Property;
	}

	void SetCount(WComponent& Component, int32 Count)
	{
		*static_cast<int32*>(FindCountProperty(Component).GetValuePtr(&Component)) = Count;
	}

	int32 GetCount(const WComponent& Component)
	{
		return *static_cast<const int32*>(FindCountProperty(Component).GetValuePtr(&Component));
	}

	FJsonValue Parse(std::string_view Text)
	{
		FJsonValue Json;
		std::string Error;
		const bool bParsed = FJsonReader::Parse(Text, Json, Error);
		INFO("Error: ", Error);
		REQUIRE(bParsed);
		return Json;
	}

	/**
	 * Returns a member of a JSON object that the test needs to be there, so that a member that is not there fails
	 * the test rather than ending the run.
	 */
	const FJsonValue& RequireMember(const FJsonValue& Object, std::string_view Key)
	{
		const FJsonValue* const Member = Object.FindMember(Key);
		REQUIRE_MESSAGE(Member != nullptr, std::string(Key));
		return *Member;
	}

	/** Returns what a scene file or a document of entities holds of the components of one of its entities. */
	const FJsonValue::FArray& FindComponents(const FJsonValue& Document, std::size_t EntityIndex)
	{
		const FJsonValue::FArray& Entities = RequireMember(Document, "Entities").GetElements();
		REQUIRE(EntityIndex < Entities.size());
		return RequireMember(Entities[EntityIndex], "Components").GetElements();
	}

	/** Returns what a scene file or a document of entities holds of the first component of its first entity. */
	const FJsonValue& FindFirstComponent(const FJsonValue& Document)
	{
		const FJsonValue::FArray& Components = FindComponents(Document, 0);
		REQUIRE_FALSE(Components.empty());
		return Components[0];
	}

	/** Returns the keys of a JSON object, in their order. */
	std::vector<std::string> ListKeys(const FJsonValue& Object)
	{
		std::vector<std::string> Keys;
		for (const FJsonValue::FMember& Member : Object.GetMembers())
		{
			Keys.push_back(Member.first);
		}
		return Keys;
	}

	/** A scene file of the entity 1, with the components whose records are given. */
	std::string SceneWithComponents(std::string_view Components)
	{
		return R"({"Format": "WhiteWolfScene", "Version": 1, "NextId": 10, "Entities": [)"
			   R"({"Id": 1, "Properties": {"Name": "Car"}, "Components": [)" +
			std::string(Components) + "]}]}";
	}

	/** Loads a scene that the test expects to be valid, and returns the warnings through OutWarnings. */
	WScene* LoadValid(std::string_view Text, std::vector<std::string>& OutWarnings)
	{
		std::string Error;
		WScene* const Scene = FSceneSerializer::LoadFromText(Text, Error, &OutWarnings);
		INFO("Error: ", Error);
		REQUIRE(Scene != nullptr);
		return Scene;
	}

	/** Returns the only component of the only entity of a scene. */
	WComponent* FindOnlyComponent(const WScene& Scene)
	{
		REQUIRE(Scene.GetRootEntities().size() == 1);
		const WEntity* const Entity = Scene.GetRootEntities()[0];
		REQUIRE(Entity->GetComponents().size() == 1);
		return Entity->GetComponents()[0];
	}
}

TEST_SUITE("FSceneSerializer plugins")
{
	TEST_CASE("A component of a class of a plugin is saved with the name of its plugin after its class")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestPlugins Plugins;
		ActivatePlugins({std::string(BaseName), std::string(DependentName)});
		const FScopedTestScene Scene;
		WEntity* const Car = Scene->CreateEntity("Car");
		WComponent* const Component = Car->AddComponent(FindRegisteredClass(ComponentClassName));
		REQUIRE(Component != nullptr);
		SetCount(*Component, 7);
		WEntity* const Trailer = Scene->CreateEntity("Trailer");
		REQUIRE(Trailer->AddComponent(FindRegisteredClass(DependentClassName)) != nullptr);

		const FJsonValue Saved = Parse(FSceneSerializer::SaveToText(*Scene.Get()));

		const FJsonValue& Record = FindFirstComponent(Saved);
		CHECK(ListKeys(Record) == std::vector<std::string>{"Id", "Class", "Plugin", "Properties"});
		CHECK(RequireMember(Record, "Class") == FJsonValue(ComponentClassName));
		CHECK(RequireMember(Record, "Plugin") == FJsonValue(BaseName));
		CHECK(RequireMember(Record, "Properties") == Parse(R"({"Count": 7})"));
		// A class derived from the class of another plugin is of its own plugin.
		const FJsonValue::FArray& DerivedComponents = FindComponents(Saved, 1);
		REQUIRE(DerivedComponents.size() == 1);
		CHECK(RequireMember(DerivedComponents[0], "Class") == FJsonValue(DependentClassName));
		CHECK(RequireMember(DerivedComponents[0], "Plugin") == FJsonValue(DependentName));
	}

	TEST_CASE("A component of a class of the engine or of another module is saved without a plugin")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WEntity* const Lamp = Scene->CreateEntity("Lamp");
		Lamp->AddComponent<WPointLightComponent>();
		Lamp->AddComponent<WTestComponent>();

		const FJsonValue Saved = Parse(FSceneSerializer::SaveToText(*Scene.Get()));

		const FJsonValue::FArray& Components = FindComponents(Saved, 0);
		REQUIRE(Components.size() == 2);
		for (const FJsonValue& Record : Components)
		{
			CHECK(ListKeys(Record) == std::vector<std::string>{"Id", "Class", "Properties"});
		}
	}

	TEST_CASE("A component whose plugin is not enabled is kept with the plugin's name, and the warning says so")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestPlugins Plugins;
		std::vector<std::string> Warnings;

		const WScene* const Scene =
			LoadValid(SceneWithComponents(R"({"Id": 2, "Class": "WTestPluginComponent", )"
										  R"("Plugin": "TestPluginBase", "Properties": {"Count": 5}})"),
				Warnings);

		const WMissingComponent* const Missing = Cast<WMissingComponent>(FindOnlyComponent(*Scene));
		REQUIRE(Missing != nullptr);
		CHECK(Missing->GetMissingClassName() == ComponentClassName);
		CHECK(Missing->GetMissingPluginName() == BaseName);
		CHECK(Missing->GetSavedProperties() == Parse(R"({"Count": 5})"));
		const std::vector<std::string> Expected = {MakeMissingClassWarning(
			2, "WTestPluginComponent is of the plugin TestPluginBase, which is not enabled in this project")};
		CHECK(Warnings == Expected);
	}

	TEST_CASE("A component whose plugin is not in this build is kept with the plugin's name, and the warning says so")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestPlugins Plugins;
		std::vector<std::string> Warnings;

		const WScene* const Scene = LoadValid(
			SceneWithComponents(R"({"Id": 2, "Class": "WWheelComponent", "Plugin": "ChronoVehicle"})"), Warnings);

		const WMissingComponent* const Missing = Cast<WMissingComponent>(FindOnlyComponent(*Scene));
		REQUIRE(Missing != nullptr);
		CHECK(Missing->GetMissingClassName() == "WWheelComponent");
		CHECK(Missing->GetMissingPluginName() == "ChronoVehicle");
		const std::vector<std::string> Expected = {
			MakeMissingClassWarning(2, "WWheelComponent is of the plugin ChronoVehicle, which is not in this build")};
		CHECK(Warnings == Expected);
	}

	TEST_CASE("A class that an enabled plugin does not have is kept, and the warning says that the plugin is enabled")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestPlugins Plugins;
		ActivatePlugins({std::string(BaseName)});
		std::vector<std::string> Warnings;

		const WScene* const Scene = LoadValid(
			SceneWithComponents(R"({"Id": 2, "Class": "WTestPluginWheelComponent", "Plugin": "TestPluginBase"})"),
			Warnings);

		const WMissingComponent* const Missing = Cast<WMissingComponent>(FindOnlyComponent(*Scene));
		REQUIRE(Missing != nullptr);
		CHECK(Missing->GetMissingPluginName() == BaseName);
		const std::vector<std::string> Expected = {MakeMissingClassWarning(2,
			"WTestPluginWheelComponent is not available in this build, though its plugin TestPluginBase is enabled")};
		CHECK(Warnings == Expected);
	}

	TEST_CASE("A component whose class is missing is saved again with its class, plugin and properties as they were")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestPlugins Plugins;
		const std::string_view Record = R"({"Id": 2, "Class": "WTestPluginDependentComponent", )"
										R"("Plugin": "TestPluginDependent", )"
										R"("Properties": {"Count": 5, "Factor": 0.5, "Notes": ["a", {"b": null}]}})";
		std::vector<std::string> Warnings;
		const WScene* const Scene = LoadValid(SceneWithComponents(Record), Warnings);
		CHECK(Warnings.size() == 1);

		const FJsonValue Saved = Parse(FSceneSerializer::SaveToText(*Scene));

		const FJsonValue& SavedRecord = FindFirstComponent(Saved);
		CHECK(SavedRecord == Parse(Record));
		CHECK(ListKeys(SavedRecord) == std::vector<std::string>{"Id", "Class", "Plugin", "Properties"});
	}

	TEST_CASE("Enabling the plugin and loading the scene that was saved without it makes the component it was")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestPlugins Plugins;
		std::vector<std::string> Warnings;
		const WScene* const WithoutPlugin =
			LoadValid(SceneWithComponents(R"({"Id": 2, "Class": "WTestPluginComponent", )"
										  R"("Plugin": "TestPluginBase", "Properties": {"Count": 5}})"),
				Warnings);
		REQUIRE(Cast<WMissingComponent>(FindOnlyComponent(*WithoutPlugin)) != nullptr);
		const std::string Text = FSceneSerializer::SaveToText(*WithoutPlugin);
		ActivatePlugins({std::string(BaseName)});
		std::vector<std::string> WarningsWithPlugin;

		const WScene* const WithPlugin = LoadValid(Text, WarningsWithPlugin);

		CHECK(WarningsWithPlugin.empty());
		WComponent* const Component = FindOnlyComponent(*WithPlugin);
		CHECK(Component->GetClass() == FindRegisteredClass(ComponentClassName));
		CHECK(GetCount(*Component) == 5);
		CHECK(Component->GetId() == 2);
	}

	TEST_CASE("A Plugin that cannot be read is warned about, and the component is found by its class alone")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestPlugins Plugins;
		std::vector<std::string> Warnings;

		const WScene* const Scene =
			LoadValid(SceneWithComponents(R"({"Id": 2, "Class": "WTestComponent", "Plugin": 3},)"
										  R"({"Id": 3, "Class": "WGoneComponent", "Plugin": "Chrono Vehicle"},)"
										  R"({"Id": 4, "Class": "WGoneComponent", "Plugin": ""},)"
										  R"({"Id": 5, "Class": "WGoneComponent", "Plugin": "WhiteWolfX"})"),
				Warnings);

		const std::vector<std::string> Expected = {
			"component 2 of entity 1: \"Plugin\" must be the name of a plugin, not a number; the value was ignored",
			"component 3 of entity 1: \"Plugin\" must be the name of a plugin, not \"Chrono Vehicle\"; the value was "
			"ignored",
			"component 4 of entity 1: \"Plugin\" must be the name of a plugin, not \"\"; the value was ignored",
			"component 5 of entity 1: \"Plugin\" must be the name of a plugin, not \"WhiteWolfX\"; the value was "
			"ignored",
			MakeMissingClassWarning(3, "WGoneComponent may be a class of the scripts, which are not loaded"),
			MakeMissingClassWarning(4, "WGoneComponent may be a class of the scripts, which are not loaded"),
			MakeMissingClassWarning(5, "WGoneComponent may be a class of the scripts, which are not loaded"),
		};
		CHECK(Warnings == Expected);
		REQUIRE(Scene->GetRootEntities().size() == 1);
		const WEntity* const Car = Scene->GetRootEntities()[0];
		REQUIRE(Car->GetComponents().size() == 4);
		CHECK(Cast<WTestComponent>(Car->GetComponents()[0].Get()) != nullptr);
		const WMissingComponent* const Missing = Cast<WMissingComponent>(Car->GetComponents()[1].Get());
		REQUIRE(Missing != nullptr);
		CHECK(Missing->GetMissingPluginName().empty());

		// What could not be read is not written again.
		const FJsonValue Saved = Parse(FSceneSerializer::SaveToText(*Scene));
		for (const FJsonValue& Record : FindComponents(Saved, 0))
		{
			CHECK(Record.FindMember("Plugin") == nullptr);
		}
	}

	TEST_CASE("A class is found by its name, whatever plugin the scene file names for it")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestPlugins Plugins;
		std::vector<std::string> Warnings;

		// A class that has moved from a plugin into a module of the engine is what its name names now.
		const WScene* const Scene = LoadValid(
			SceneWithComponents(
				R"({"Id": 2, "Class": "WTestComponent", "Plugin": "ChronoVehicle", "Properties": {"Health": 3}})"),
			Warnings);

		CHECK(Warnings.empty());
		const WTestComponent* const Component = Cast<WTestComponent>(FindOnlyComponent(*Scene));
		REQUIRE(Component != nullptr);
		CHECK(Component->Health == 3);
		// It is saved as of the module that has it now.
		CHECK(FindFirstComponent(Parse(FSceneSerializer::SaveToText(*Scene))).FindMember("Plugin") == nullptr);
	}

	TEST_CASE("A document of entities names the plugin of a component, and pasting it without the plugin keeps it")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestPlugins Plugins;
		ActivatePlugins({std::string(BaseName)});
		const FScopedTestScene Source;
		WEntity* const Car = Source->CreateEntity("Car");
		WComponent* const Component = Car->AddComponent(FindRegisteredClass(ComponentClassName));
		REQUIRE(Component != nullptr);
		SetCount(*Component, 9);
		const FJsonValue Document = FSceneSerializer::SaveEntitiesToJson(*Source.Get(), {Car->GetId()});
		CHECK(RequireMember(FindFirstComponent(Document), "Plugin") == FJsonValue(BaseName));
		ActivatePlugins({});
		const FScopedTestScene Target;
		std::vector<WEntity*> Entities;
		std::string Error;
		std::vector<std::string> Warnings;

		REQUIRE(FSceneSerializer::LoadEntitiesFromJson(Document, *Target.Get(), 0, Entities, Error, &Warnings));

		REQUIRE(Entities.size() == 1);
		const WMissingComponent* const Missing = Cast<WMissingComponent>(FindOnlyComponent(*Target.Get()));
		REQUIRE(Missing != nullptr);
		CHECK(Missing->GetMissingPluginName() == BaseName);
		const std::vector<std::string> Expected = {MakeMissingClassWarning(
			2, "WTestPluginComponent is of the plugin TestPluginBase, which is not enabled in this project")};
		CHECK(Warnings == Expected);
		const FJsonValue Again = FSceneSerializer::SaveEntitiesToJson(*Target.Get(), {Entities[0]->GetId()});
		const FJsonValue& Record = FindFirstComponent(Again);
		CHECK(RequireMember(Record, "Class") == FJsonValue(ComponentClassName));
		CHECK(RequireMember(Record, "Plugin") == FJsonValue(BaseName));
		CHECK(RequireMember(Record, "Properties") == Parse(R"({"Count": 9})"));
	}

	TEST_CASE("A copy of a component whose class is missing keeps the plugin that it names")
	{
		const FScopedSceneTest SceneTest;
		const FScopedLogCapture Capture;
		const FScopedTestPlugins Plugins;
		std::vector<std::string> Warnings;
		const WScene* const Scene = LoadValid(
			SceneWithComponents(R"({"Id": 2, "Class": "WWheelComponent", "Plugin": "ChronoVehicle"})"), Warnings);

		const WEntity* const Copy = FSceneSerializer::DuplicateEntity(*Scene->GetRootEntities()[0]);

		REQUIRE(Copy != nullptr);
		REQUIRE(Copy->GetComponents().size() == 1);
		const WMissingComponent* const Missing = Cast<WMissingComponent>(Copy->GetComponents()[0].Get());
		REQUIRE(Missing != nullptr);
		CHECK(Missing->GetMissingClassName() == "WWheelComponent");
		CHECK(Missing->GetMissingPluginName() == "ChronoVehicle");
	}
}
