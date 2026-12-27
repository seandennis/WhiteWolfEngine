#include "Commands/CommandDescription.h"
#include "Commands/CommandRegistry.h"
#include "Commands/CommandResult.h"
#include "Commands/TestAssetCommands.h"
#include "Core/FileHelper.h"
#include "Editor.h"
#include "Json/JsonValue.h"
#include "Object/Class.h"
#include "Object/ObjectGlobals.h"
#include "Object/WeakObjectPtr.h"
#include "Plugins/PluginManager.h"
#include "Project/Project.h"
#include "Scene/Component.h"
#include "Scene/Entity.h"
#include "Scene/MissingComponent.h"
#include "Scene/Scene.h"
#include "TestEditorObjects.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "TestSupport/ScopedTestPlugins.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <format>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	/**
	 * A scene of the project with a component of the class of each test plugin: 2 of WTestPluginComponent, of
	 * TestPluginBase, and 4 of WTestPluginDependentComponent, of TestPluginDependent.
	 */
	constexpr std::string_view PluginSceneText = R"({
		"Format": "WhiteWolfScene",
		"Version": 1,
		"NextId": 5,
		"Entities": [
			{
				"Id": 1,
				"Properties": { "Name": "Crate" },
				"Components": [
					{ "Id": 2, "Class": "WTestPluginComponent", "Plugin": "TestPluginBase", "Properties": { "Count": 7 } }
				]
			},
			{
				"Id": 3,
				"Properties": { "Name": "Cart" },
				"Components": [
					{
						"Id": 4,
						"Class": "WTestPluginDependentComponent",
						"Plugin": "TestPluginDependent",
						"Properties": { "Count": 3, "Factor": 0.5 }
					}
				]
			}
		]
	})";

	/** Writes the scene of PluginSceneText into the project's content as Level.wwscene, and opens it. */
	void OpenPluginScene(FAssetCommandTest& Test)
	{
		std::string Error;
		REQUIRE_MESSAGE(FFileHelper::SaveStringToFile(
							std::string(PluginSceneText), Test.GetContentDirectory() / "Level.wwscene", Error),
			Error);
		REQUIRE(Test.Execute("Scene.Open", R"({"Path": "Level.wwscene"})").HasSucceeded());
	}

	/** Returns the class of a component of the editor's scene, which a test expects to be there. */
	std::string GetComponentClass(const FEditor& Editor, int64 ComponentId)
	{
		const WComponent* const Component = Editor.GetScene().FindComponentById(ComponentId);
		REQUIRE(Component != nullptr);
		return Component->GetClass()->GetName();
	}

	/**
	 * Returns what a component of the editor's scene whose class is missing keeps: the class, the plugin and the saved
	 * properties. A component that is of its class is described as nothing.
	 */
	std::string DescribeMissingComponent(const FEditor& Editor, int64 ComponentId)
	{
		const WMissingComponent* const Missing =
			Cast<WMissingComponent>(Editor.GetScene().FindComponentById(ComponentId));
		if (Missing == nullptr)
		{
			return std::string();
		}
		return std::format("{} of {}: {}",
			Missing->GetMissingClassName(),
			Missing->GetMissingPluginName(),
			WriteTestJson(Missing->GetSavedProperties()));
	}

	/** Returns the value of a property of an object of the editor's scene, as JSON text. */
	std::string GetPropertyText(FAssetCommandTest& Test, int64 ObjectId, std::string_view Property)
	{
		const FCommandResult Result = Test.Execute(
			"Object.GetProperty", std::format(R"({{"Object": {}, "Property": "{}"}})", ObjectId, Property));
		REQUIRE_MESSAGE(Result.HasSucceeded(), Result.GetError());
		return WriteTestJson(Result.GetValue());
	}

	/** Returns the plugins that the project file says that the project enables, as the file is now. */
	std::vector<std::string> ReadProjectPlugins(const std::filesystem::path& File)
	{
		std::string Error;
		const std::optional<FProject> Project = FProject::Open(File, Error);
		REQUIRE_MESSAGE(Project.has_value(), Error);
		return Project->GetPlugins();
	}

	/** Returns the text of a file, which a test expects to be there. */
	std::string ReadFile(const std::filesystem::path& Path)
	{
		std::string Text;
		std::string Error;
		const bool bRead = FFileHelper::LoadFileToString(Path, Text, Error);
		INFO("Error: ", Error);
		REQUIRE(bRead);
		return Text;
	}

	/** Makes a project in a directory that enables the given plugins, and opens it in the editor with Project.Open. */
	void OpenProject(FEditor& Editor, const std::filesystem::path& Directory, const std::vector<std::string>& Plugins)
	{
		std::string Error;
		std::optional<FProject> Project = FProject::Create(Directory, "Game", Error);
		REQUIRE_MESSAGE(Project.has_value(), Error);
		Project->SetPlugins(Plugins);
		REQUIRE_MESSAGE(Project->Save(Error), Error);
		FJsonValue Arguments = FJsonValue::MakeObject();
		Arguments.SetMember("Path", FFileHelper::PathToUtf8(Project->GetFile()));
		REQUIRE(Editor.ExecuteCommand("Project.Open", Arguments).HasSucceeded());
	}

	/** Returns what Plugin.List says of the plugin of a name, which a test expects it to name. */
	FJsonValue FindListedPlugin(const FJsonValue& List, std::string_view Name)
	{
		const FJsonValue* const Plugins = List.FindMember("Plugins");
		REQUIRE(Plugins != nullptr);
		for (const FJsonValue& Plugin : Plugins->GetElements())
		{
			if (Plugin.FindMember("Name")->GetString() == Name)
			{
				return Plugin;
			}
		}
		const std::string Failure = std::format("Plugin.List does not name the plugin {}", Name);
		FAIL(Failure);
		return FJsonValue();
	}

	/** Returns the result of Plugin.List, which a test expects to succeed. */
	FJsonValue ListPlugins(FEditor& Editor)
	{
		const FCommandResult Result = Editor.ExecuteCommand("Plugin.List", FJsonValue());
		REQUIRE_MESSAGE(Result.HasSucceeded(), Result.GetError());
		return Result.GetValue();
	}
}

TEST_SUITE("Plugin commands")
{
	TEST_CASE("Plugin.List names every plugin with its version, description, dependencies, state and classes")
	{
		const FScopedTestPlugins Plugins;
		FAssetCommandTest Test;
		REQUIRE(Test.Execute("Plugin.Enable", R"({"Name": "TestPluginBase"})").HasSucceeded());

		const FJsonValue List = ListPlugins(Test.Editor);

		const FJsonValue::FArray& Listed = List.FindMember("Plugins")->GetElements();
		REQUIRE(Listed.size() == 2);
		CHECK(WriteTestJson(Listed[0]) ==
			R"({"Name":"TestPluginBase","Version":"1.2.3","Description":"A component class and physics backends, for the )"
			R"(tests of the plugin system and of physics.","Dependencies":[],"Enabled":true,"Active":true,"Loaded":true,)"
			R"("Classes":["WTestPluginAbstractBackend","WTestPluginComponent","WTestPluginStillBackend"]})");
		// Whether the other one is loaded is up to the tests that ran before: a library stays loaded.
		const bool bIsDependentLoaded = FPluginManager::IsLoaded("TestPluginDependent");
		const std::string DependentClasses =
			bIsDependentLoaded ? R"(["WTestPluginDependentBackend","WTestPluginDependentComponent"])" : "[]";
		CHECK(WriteTestJson(Listed[1]) ==
			std::format(
				R"({{"Name":"TestPluginDependent","Version":"0.4.0","Description":"A component class and a )"
				R"(physics backend derived from those of TestPluginBase, for the tests of the plugin system and )"
				R"(of physics.","Dependencies":["TestPluginBase"],"Enabled":false,"Active":false,"Loaded":{},)"
				R"("Classes":{}}})",
				bIsDependentLoaded ? "true" : "false",
				DependentClasses));
		CHECK(WriteTestJson(*List.FindMember("NotInBuild")) == "[]");
	}

	TEST_CASE("Plugin.List names the classes of a plugin that is loaded and not active")
	{
		const FScopedTestPlugins Plugins;
		FAssetCommandTest Test;
		REQUIRE(Test.Execute("Plugin.Enable", R"({"Name": "TestPluginDependent"})").HasSucceeded());
		REQUIRE(Test.Execute("Plugin.Disable", R"({"Name": "TestPluginDependent"})").HasSucceeded());

		const FJsonValue Dependent = FindListedPlugin(ListPlugins(Test.Editor), "TestPluginDependent");

		CHECK(*Dependent.FindMember("Enabled") == FJsonValue(false));
		CHECK(*Dependent.FindMember("Active") == FJsonValue(false));
		CHECK(*Dependent.FindMember("Loaded") == FJsonValue(true));
		CHECK(WriteTestJson(*Dependent.FindMember("Classes")) ==
			R"(["WTestPluginDependentBackend","WTestPluginDependentComponent"])");
		CHECK(WClass::FindByName("WTestPluginDependentComponent") == nullptr);
	}

	TEST_CASE("Plugin.List names a plugin whose library cannot be loaded, after an Enable of it failed, as not loaded")
	{
		const FScopedTempDirectory PluginRoot;
		const std::filesystem::path PluginDirectory = PluginRoot.GetPath() / "Plugins";
		WriteUnloadablePlugin(PluginDirectory, "Unloadable");
		const FScopedTestPlugins Plugins(PluginDirectory);
		FAssetCommandTest Test;
		REQUIRE_FALSE(Test.Execute("Plugin.Enable", R"({"Name": "Unloadable"})").HasSucceeded());

		const FJsonValue List = ListPlugins(Test.Editor);

		CHECK(WriteTestJson(List) ==
			R"({"Plugins":[{"Name":"Unloadable","Version":"1.0.0","Description":"","Dependencies":[],"Enabled":false,)"
			R"("Active":false,"Loaded":false,"Classes":[]}],"NotInBuild":[]})");
	}

	TEST_CASE("Plugin.List without a project says that nothing is enabled, and what is active")
	{
		const FScopedEditorTest EditorTest;
		const FScopedTestPlugins Plugins;
		std::string Error;
		REQUIRE_MESSAGE(FPluginManager::Activate({"TestPluginBase"}, Error), Error);
		FEditor Editor;

		const FJsonValue List = ListPlugins(Editor);

		const FJsonValue Base = FindListedPlugin(List, "TestPluginBase");
		CHECK(*Base.FindMember("Enabled") == FJsonValue(false));
		CHECK(*Base.FindMember("Active") == FJsonValue(true));
		CHECK(*FindListedPlugin(List, "TestPluginDependent").FindMember("Enabled") == FJsonValue(false));
		CHECK(WriteTestJson(*List.FindMember("NotInBuild")) == "[]");
	}

	TEST_CASE("Plugin.List names the plugins that the project enables and this build lacks")
	{
		const FScopedEditorTest EditorTest;
		const FScopedTestPlugins Plugins;
		const FScopedTempDirectory Directory;
		FEditor Editor;
		OpenProject(Editor, Directory.GetPath(), {"ChronoVehicle", "TestPluginBase", "Wheels"});

		const FJsonValue List = ListPlugins(Editor);

		CHECK(WriteTestJson(*List.FindMember("NotInBuild")) == R"(["ChronoVehicle","Wheels"])");
		CHECK(*FindListedPlugin(List, "TestPluginBase").FindMember("Enabled") == FJsonValue(true));
		CHECK(*FindListedPlugin(List, "TestPluginBase").FindMember("Active") == FJsonValue(true));
	}

	TEST_CASE("Plugin.Enable enables a plugin with its dependencies, writes them and makes their components real")
	{
		const FScopedTestPlugins Plugins;
		FAssetCommandTest Test;
		OpenPluginScene(Test);
		REQUIRE(DescribeMissingComponent(Test.Editor, 2) == R"(WTestPluginComponent of TestPluginBase: {"Count":7})");
		REQUIRE(DescribeMissingComponent(Test.Editor, 4) ==
			R"(WTestPluginDependentComponent of TestPluginDependent: {"Count":3,"Factor":0.5})");
		const std::filesystem::path ProjectFile = Test.Editor.GetProject()->GetFile();
		const int64 Revision = Test.Editor.GetContentRevision();

		const FCommandResult Result = Test.Execute("Plugin.Enable", R"({"Name": "TestPluginDependent"})");

		REQUIRE_MESSAGE(Result.HasSucceeded(), Result.GetError());
		CHECK(WriteTestJson(Result.GetValue()) == R"({"Plugins":["TestPluginBase","TestPluginDependent"]})");
		const std::vector<std::string> Expected = {"TestPluginBase", "TestPluginDependent"};
		CHECK(Test.Editor.GetProject()->GetPlugins() == Expected);
		CHECK(ReadProjectPlugins(ProjectFile) == Expected);
		CHECK(FPluginManager::GetActive() == Expected);
		CHECK(Test.Editor.GetContentRevision() != Revision);
		// The components are of their classes now, with what the scene had of them.
		CHECK(GetComponentClass(Test.Editor, 2) == "WTestPluginComponent");
		CHECK(GetPropertyText(Test, 2, "Count") == "7");
		CHECK(GetComponentClass(Test.Editor, 4) == "WTestPluginDependentComponent");
		CHECK(GetPropertyText(Test, 4, "Count") == "3");
		CHECK(GetPropertyText(Test, 4, "Factor") == "0.5");
	}

	TEST_CASE("Plugin.Enable of a plugin that is enabled already succeeds and changes nothing")
	{
		const FScopedTestPlugins Plugins;
		FAssetCommandTest Test;
		REQUIRE(Test.Execute("Plugin.Enable", R"({"Name": "TestPluginDependent"})").HasSucceeded());
		const std::filesystem::path ProjectFile = Test.Editor.GetProject()->GetFile();
		const std::string Text = ReadFile(ProjectFile);
		const int64 Revision = Test.Editor.GetContentRevision();
		const TWeakObjectPtr<WScene> Scene = &Test.Editor.GetScene();

		const FCommandResult Result = Test.Execute("Plugin.Enable", R"({"Name": "TestPluginBase"})");

		REQUIRE_MESSAGE(Result.HasSucceeded(), Result.GetError());
		CHECK(WriteTestJson(Result.GetValue()) == R"({"Plugins":["TestPluginBase","TestPluginDependent"]})");
		CHECK(ReadFile(ProjectFile) == Text);
		CHECK(Test.Editor.GetContentRevision() == Revision);
		// Not even loaded again.
		CHECK(Scene.Get() == &Test.Editor.GetScene());
	}

	TEST_CASE("Plugin.Enable of a name that no plugin has fails with a sentence that says so and changes nothing")
	{
		const FScopedTestPlugins Plugins;
		FAssetCommandTest Test;
		const std::filesystem::path ProjectFile = Test.Editor.GetProject()->GetFile();
		const std::string Text = ReadFile(ProjectFile);
		const int64 Revision = Test.Editor.GetContentRevision();

		const FCommandResult Result = Test.Execute("Plugin.Enable", R"({"Name": "testpluginbase"})");

		CHECK_FALSE(Result.HasSucceeded());
		CHECK(Result.GetError() ==
			"There is no plugin named \"testpluginbase\" in this build. Plugin.List names the plugins that there are.");
		CHECK(ReadFile(ProjectFile) == Text);
		CHECK(Test.Editor.GetContentRevision() == Revision);
		CHECK(Test.Editor.GetProject()->GetPlugins().empty());
		CHECK(FPluginManager::GetActive().empty());
	}

	TEST_CASE("Plugin.Enable and Plugin.Disable without a project fail with the sentence of the commands that need one")
	{
		const FScopedEditorTest EditorTest;
		const FScopedTestPlugins Plugins;
		FEditor Editor;
		FJsonValue Arguments = FJsonValue::MakeObject();
		Arguments.SetMember("Name", "TestPluginBase");

		const FCommandResult Enabled = Editor.ExecuteCommand("Plugin.Enable", Arguments);
		const FCommandResult Disabled = Editor.ExecuteCommand("Plugin.Disable", Arguments);

		const std::string Expected = "No project is open, and plugins are enabled for a project. Create one with "
									 "Project.New or open one with Project.Open.";
		CHECK_FALSE(Enabled.HasSucceeded());
		CHECK(Enabled.GetError() == Expected);
		CHECK_FALSE(Disabled.HasSucceeded());
		CHECK(Disabled.GetError() == Expected);
		CHECK(FPluginManager::GetActive().empty());
	}

	TEST_CASE("Plugin.Enable of a plugin whose library cannot be loaded fails with the reason and changes nothing")
	{
		const FScopedTempDirectory PluginRoot;
		const std::filesystem::path PluginDirectory = PluginRoot.GetPath() / "Plugins";
		WriteUnloadablePlugin(PluginDirectory, "Unloadable");
		const FScopedTestPlugins Plugins(PluginDirectory);
		FAssetCommandTest Test;
		const std::filesystem::path ProjectFile = Test.Editor.GetProject()->GetFile();
		const std::string Text = ReadFile(ProjectFile);
		const int64 Revision = Test.Editor.GetContentRevision();

		const FCommandResult Result = Test.Execute("Plugin.Enable", R"({"Name": "Unloadable"})");

		CHECK_FALSE(Result.HasSucceeded());
		// What the system says is the system's: only the beginning of the sentence is the editor's and the manager's.
		const std::string Beginning = std::format(
			"The plugins of the project were not changed: the plugin Unloadable cannot be activated: cannot load the "
			"library '{}': ",
			FFileHelper::PathToUtf8(
				PluginRoot.GetPath() / FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName("Unloadable"))));
		CHECK(Result.GetError().starts_with(Beginning));
		CHECK(Result.GetError().size() > Beginning.size() + 1);
		CHECK(Result.GetError().ends_with("."));
		CHECK(ReadFile(ProjectFile) == Text);
		CHECK(Test.Editor.GetProject()->GetPlugins().empty());
		CHECK(Test.Editor.GetContentRevision() == Revision);
		CHECK(FPluginManager::GetActive().empty());
		CHECK_FALSE(FPluginManager::IsLoaded("Unloadable"));
	}

	TEST_CASE("Plugin.Enable of a plugin with a class whose name is taken fails with the reason and changes nothing")
	{
		const FScopedTempDirectory PluginRoot;
		const std::filesystem::path PluginDirectory = PluginRoot.GetPath() / "Plugins";
		WriteUnloadablePlugin(PluginDirectory, "Taken", "[]", R"(["WComponent"])");
		const FScopedTestPlugins Plugins(PluginDirectory);
		FAssetCommandTest Test;
		const std::filesystem::path ProjectFile = Test.Editor.GetProject()->GetFile();
		const std::string Text = ReadFile(ProjectFile);
		const int64 Revision = Test.Editor.GetContentRevision();

		const FCommandResult Result = Test.Execute("Plugin.Enable", R"({"Name": "Taken"})");

		CHECK_FALSE(Result.HasSucceeded());
		CHECK(Result.GetError() ==
			std::format("The plugins of the project were not changed: the plugin Taken cannot be activated: it has a "
						"class WComponent, and there is a class of that name in {} already.",
				FPluginManager::GetLibraryFileName("WhiteWolfEngine")));
		CHECK(ReadFile(ProjectFile) == Text);
		CHECK(Test.Editor.GetProject()->GetPlugins().empty());
		CHECK(Test.Editor.GetContentRevision() == Revision);
		CHECK(FPluginManager::GetActive().empty());
		CHECK_FALSE(FPluginManager::IsLoaded("Taken"));
	}

	TEST_CASE("Plugin.Enable fails with the reason where a folder is in place of the project file, and changes nothing")
	{
		const FScopedTestPlugins Plugins;
		FAssetCommandTest Test;
		REQUIRE(Test.Execute("Plugin.Enable", R"({"Name": "TestPluginBase"})").HasSucceeded());
		OpenPluginScene(Test);
		REQUIRE(GetComponentClass(Test.Editor, 2) == "WTestPluginComponent");
		const std::filesystem::path ProjectFile = Test.Editor.GetProject()->GetFile();
		// A file cannot take the place of a folder with something in it, on any system.
		std::filesystem::remove(ProjectFile);
		std::filesystem::create_directories(ProjectFile);
		std::string Error;
		REQUIRE_MESSAGE(FFileHelper::SaveStringToFile("Kept", ProjectFile / "Notes.txt", Error), Error);
		const int64 Revision = Test.Editor.GetContentRevision();

		const FCommandResult Result = Test.Execute("Plugin.Enable", R"({"Name": "TestPluginDependent"})");

		CHECK_FALSE(Result.HasSucceeded());
		CHECK(Result.GetError().starts_with(
			std::format("The plugins of the project were not changed: cannot replace '{}': ",
				FFileHelper::PathToUtf8(ProjectFile))));
		CHECK(ReadFile(ProjectFile / "Notes.txt") == "Kept");
		CHECK(Test.Editor.GetProject()->GetPlugins() == std::vector<std::string>{"TestPluginBase"});
		CHECK(Test.Editor.GetContentRevision() == Revision);
		// The plugin that was activated for the file is not active any more, and nothing in the scene changed.
		CHECK(FPluginManager::GetActive() == std::vector<std::string>{"TestPluginBase"});
		CHECK(WClass::FindByName("WTestPluginDependentComponent") == nullptr);
		CHECK(GetComponentClass(Test.Editor, 2) == "WTestPluginComponent");
		CHECK(DescribeMissingComponent(Test.Editor, 4) ==
			R"(WTestPluginDependentComponent of TestPluginDependent: {"Count":3,"Factor":0.5})");
	}

	TEST_CASE("Plugin.Disable disables a plugin, writes the project file and makes its components missing with data")
	{
		const FScopedTestPlugins Plugins;
		FAssetCommandTest Test;
		REQUIRE(Test.Execute("Plugin.Enable", R"({"Name": "TestPluginDependent"})").HasSucceeded());
		OpenPluginScene(Test);
		// A value that only the scene in memory has.
		REQUIRE(
			Test.Execute("Object.SetProperty", R"({"Object": 4, "Property": "Factor", "Value": 1.5})").HasSucceeded());
		const std::filesystem::path ProjectFile = Test.Editor.GetProject()->GetFile();
		const int64 Revision = Test.Editor.GetContentRevision();

		const FCommandResult Result = Test.Execute("Plugin.Disable", R"({"Name": "TestPluginDependent"})");

		REQUIRE_MESSAGE(Result.HasSucceeded(), Result.GetError());
		CHECK(WriteTestJson(Result.GetValue()) == R"({"Plugins":["TestPluginBase"]})");
		const std::vector<std::string> Expected = {"TestPluginBase"};
		CHECK(Test.Editor.GetProject()->GetPlugins() == Expected);
		CHECK(ReadProjectPlugins(ProjectFile) == Expected);
		CHECK(FPluginManager::GetActive() == Expected);
		CHECK(Test.Editor.GetContentRevision() != Revision);
		CHECK(DescribeMissingComponent(Test.Editor, 4) ==
			R"(WTestPluginDependentComponent of TestPluginDependent: {"Count":3,"Factor":1.5})");
		// The plugin it depended on stays enabled, with its components.
		CHECK(GetComponentClass(Test.Editor, 2) == "WTestPluginComponent");

		REQUIRE(Test.Execute("Plugin.Disable", R"({"Name": "TestPluginBase"})").HasSucceeded());

		CHECK(ReadProjectPlugins(ProjectFile).empty());
		CHECK(FPluginManager::GetActive().empty());
		CHECK(DescribeMissingComponent(Test.Editor, 2) == R"(WTestPluginComponent of TestPluginBase: {"Count":7})");
		CHECK(DescribeMissingComponent(Test.Editor, 4) ==
			R"(WTestPluginDependentComponent of TestPluginDependent: {"Count":3,"Factor":1.5})");
	}

	TEST_CASE("Plugin.Disable takes a plugin that this build lacks out of the project")
	{
		const FScopedEditorTest EditorTest;
		const FScopedTestPlugins Plugins;
		const FScopedTempDirectory Directory;
		FEditor Editor;
		OpenProject(Editor, Directory.GetPath(), {"ChronoVehicle", "TestPluginBase"});
		FJsonValue Arguments = FJsonValue::MakeObject();
		Arguments.SetMember("Name", "ChronoVehicle");

		const FCommandResult Result = Editor.ExecuteCommand("Plugin.Disable", Arguments);

		REQUIRE_MESSAGE(Result.HasSucceeded(), Result.GetError());
		CHECK(WriteTestJson(Result.GetValue()) == R"({"Plugins":["TestPluginBase"]})");
		CHECK(ReadProjectPlugins(Editor.GetProject()->GetFile()) == std::vector<std::string>{"TestPluginBase"});
		CHECK(FPluginManager::GetActive() == std::vector<std::string>{"TestPluginBase"});
	}

	TEST_CASE(
		"Plugin.Disable of a plugin that an enabled plugin depends on fails, naming that one, and changes nothing")
	{
		const FScopedTestPlugins Plugins;
		FAssetCommandTest Test;
		REQUIRE(Test.Execute("Plugin.Enable", R"({"Name": "TestPluginDependent"})").HasSucceeded());
		const std::filesystem::path ProjectFile = Test.Editor.GetProject()->GetFile();
		const std::string Text = ReadFile(ProjectFile);
		const int64 Revision = Test.Editor.GetContentRevision();

		const FCommandResult Result = Test.Execute("Plugin.Disable", R"({"Name": "TestPluginBase"})");

		CHECK_FALSE(Result.HasSucceeded());
		CHECK(Result.GetError() ==
			"TestPluginBase cannot be disabled while TestPluginDependent, which depends on it, is enabled. Disable it "
			"first.");
		CHECK(ReadFile(ProjectFile) == Text);
		CHECK(Test.Editor.GetContentRevision() == Revision);
		const std::vector<std::string> Expected = {"TestPluginBase", "TestPluginDependent"};
		CHECK(Test.Editor.GetProject()->GetPlugins() == Expected);
		CHECK(FPluginManager::GetActive() == Expected);
	}

	TEST_CASE("Plugin.Disable of a plugin that several enabled plugins depend on names them all")
	{
		const FScopedTempDirectory PluginRoot;
		const std::filesystem::path PluginDirectory = PluginRoot.GetPath() / "Plugins";
		// Only the descriptors are read for it: that none of the libraries can be loaded does not matter.
		WriteUnloadablePlugin(PluginDirectory, "Alpha");
		WriteUnloadablePlugin(PluginDirectory, "Bravo", R"(["Alpha"])");
		WriteUnloadablePlugin(PluginDirectory, "Charlie", R"(["Bravo"])");
		WriteUnloadablePlugin(PluginDirectory, "Delta", R"(["Alpha"])");
		const FScopedTestPlugins Plugins(PluginDirectory);
		const FScopedEditorTest EditorTest;
		const FScopedTempDirectory Directory;
		FEditor Editor;
		OpenProject(Editor, Directory.GetPath(), {"Alpha", "Bravo", "Charlie", "Delta"});
		FJsonValue Arguments = FJsonValue::MakeObject();
		Arguments.SetMember("Name", "Alpha");

		const FCommandResult Result = Editor.ExecuteCommand("Plugin.Disable", Arguments);

		CHECK_FALSE(Result.HasSucceeded());
		CHECK(Result.GetError() ==
			"Alpha cannot be disabled while Bravo, Charlie and Delta, which depend on it, are enabled. Disable them "
			"first.");
		CHECK(Editor.GetProject()->GetPlugins() == std::vector<std::string>{"Alpha", "Bravo", "Charlie", "Delta"});
	}

	TEST_CASE("Plugin.Disable of a plugin that is not enabled fails with a sentence that says so")
	{
		const FScopedTestPlugins Plugins;
		FAssetCommandTest Test;
		REQUIRE(Test.Execute("Plugin.Enable", R"({"Name": "TestPluginBase"})").HasSucceeded());
		const std::string Text = ReadFile(Test.Editor.GetProject()->GetFile());

		const FCommandResult Result = Test.Execute("Plugin.Disable", R"({"Name": "TestPluginDependent"})");

		CHECK_FALSE(Result.HasSucceeded());
		CHECK(Result.GetError() ==
			"The project does not enable a plugin named \"TestPluginDependent\". Plugin.List "
			"says which plugins it enables.");
		CHECK(ReadFile(Test.Editor.GetProject()->GetFile()) == Text);
		CHECK(FPluginManager::GetActive() == std::vector<std::string>{"TestPluginBase"});
	}

	TEST_CASE(
		"Plugin.Disable fails with the reason where a plugin that stays enabled cannot be loaded, and changes nothing")
	{
		const FScopedTempDirectory PluginRoot;
		const std::filesystem::path PluginDirectory = PluginRoot.GetPath() / "Plugins";
		WriteUnloadablePlugin(PluginDirectory, "Alpha");
		WriteUnloadablePlugin(PluginDirectory, "Bravo");
		const FScopedTestPlugins Plugins(PluginDirectory);
		const FScopedEditorTest EditorTest;
		const FScopedTempDirectory Directory;
		FEditor Editor;
		// The project enables both and neither is active, as neither could be loaded when the project was opened.
		OpenProject(Editor, Directory.GetPath(), {"Alpha", "Bravo"});
		REQUIRE(FPluginManager::GetActive().empty());
		const std::filesystem::path ProjectFile = Editor.GetProject()->GetFile();
		const std::string Text = ReadFile(ProjectFile);
		const int64 Revision = Editor.GetContentRevision();
		FJsonValue Arguments = FJsonValue::MakeObject();
		Arguments.SetMember("Name", "Alpha");

		const FCommandResult Result = Editor.ExecuteCommand("Plugin.Disable", Arguments);

		CHECK_FALSE(Result.HasSucceeded());
		// Bravo, which stays enabled, is activated before the file is written. What the system says is the system's:
		// only the beginning of the sentence is the editor's and the manager's.
		const std::string Beginning = std::format(
			"The plugins of the project were not changed: the plugin Bravo cannot be activated: cannot load the "
			"library '{}': ",
			FFileHelper::PathToUtf8(
				PluginRoot.GetPath() / FFileHelper::PathFromUtf8(FPluginManager::GetLibraryFileName("Bravo"))));
		CHECK(Result.GetError().starts_with(Beginning));
		CHECK(Result.GetError().size() > Beginning.size() + 1);
		CHECK(Result.GetError().ends_with("."));
		CHECK(ReadFile(ProjectFile) == Text);
		CHECK(Editor.GetProject()->GetPlugins() == std::vector<std::string>{"Alpha", "Bravo"});
		CHECK(Editor.GetContentRevision() == Revision);
		CHECK(FPluginManager::GetActive().empty());
	}

	TEST_CASE(
		"Enabling and disabling keep what is selected, hidden and unsaved, and the undo and redo, and make no step")
	{
		const FScopedTestPlugins Plugins;
		FAssetCommandTest Test;
		// A change of a material, which is not saved.
		REQUIRE(Test.Execute("Asset.CreateMaterial", R"({"Path": "Red.wwmaterial"})").HasSucceeded());
		REQUIRE(
			Test.Execute("Asset.SetProperty", R"({"Asset": "Red.wwmaterial", "Property": "Roughness", "Value": 0.25})")
				.HasSucceeded());
		// Entities, of which the last is undone, so that there is something to redo.
		std::vector<int64> Ids;
		for (const std::string_view Name : {"Crate", "Lamp", "Ghost"})
		{
			const FCommandResult Created = Test.Execute("Entity.Create", std::format(R"({{"Name": "{}"}})", Name));
			REQUIRE(Created.HasSucceeded());
			Ids.push_back(Created.GetValue().FindMember("Id")->GetInteger());
		}
		REQUIRE(Test.Editor.Undo().has_value());
		Test.Editor.SetSelection({Ids[0]});
		Test.Editor.SetHiddenEntities({Ids[1]});
		// An entity that was copied, whose copy finds what its original found where it is pasted unchanged.
		const FCommandResult Copied = Test.Execute("Entity.Copy", std::format(R"({{"Entities": [{}]}})", Ids[0]));
		REQUIRE(Copied.HasSucceeded());
		const int64 SharedIdLimit = Test.Editor.FindSharedIdLimit(Copied.GetValue());
		REQUIRE(SharedIdLimit > Ids[1]);
		const std::vector<std::string> UndoSteps = Test.Editor.GetHistory().GetUndoStepNames();
		const std::vector<std::string> RedoSteps = Test.Editor.GetHistory().GetRedoStepNames();
		REQUIRE(RedoSteps == std::vector<std::string>{"Entity.Create"});

		const std::vector<std::string> Commands = {"Plugin.Enable", "Plugin.Disable"};
		for (const std::string& Command : Commands)
		{
			CAPTURE(Command);
			const TWeakObjectPtr<WScene> Scene = &Test.Editor.GetScene();

			REQUIRE(Test.Execute(Command, R"({"Name": "TestPluginBase"})").HasSucceeded());

			// The scene was loaded again, and is as it was.
			CHECK_FALSE(Scene.IsValid());
			CHECK(Test.Editor.GetScene().GetAllEntities().size() == 2);
			CHECK(Test.Editor.GetSelection() == std::vector<int64>{Ids[0]});
			CHECK(Test.Editor.GetHiddenEntities() == std::vector<int64>{Ids[1]});
			CHECK(Test.Editor.FindSharedIdLimit(Copied.GetValue()) == SharedIdLimit);
			CHECK(Test.Editor.GetEditedAssets().HasUnsavedChanges("Red.wwmaterial"));
			const FCommandResult Material = Test.Execute("Asset.GetProperties", R"({"Asset": "Red.wwmaterial"})");
			REQUIRE(Material.HasSucceeded());
			CHECK(*Material.GetValue().FindMember("Properties")->FindMember("Roughness") == FJsonValue(0.25));
			CHECK(Test.Editor.GetHistory().GetUndoStepNames() == UndoSteps);
			CHECK(Test.Editor.GetHistory().GetRedoStepNames() == RedoSteps);
		}

		CHECK(Test.Editor.Redo() == "Entity.Create");
		CHECK(Test.Editor.GetScene().FindEntityById(Ids[2]) != nullptr);
		CHECK(Test.Editor.Undo() == "Entity.Create");
		CHECK(Test.Editor.Undo() == "Entity.Create");
		CHECK(Test.Editor.GetScene().FindEntityById(Ids[1]) == nullptr);
	}

	TEST_CASE("Enabling and disabling end a step that is open, and keep a change made without a command as a step")
	{
		const FScopedTestPlugins Plugins;
		FAssetCommandTest Test;
		Test.Editor.BeginStep("Build");
		const FCommandResult Created = Test.Execute("Entity.Create", R"({"Name": "Crate"})");
		REQUIRE(Created.HasSucceeded());
		const int64 CrateId = Created.GetValue().FindMember("Id")->GetInteger();

		REQUIRE(Test.Execute("Plugin.Enable", R"({"Name": "TestPluginBase"})").HasSucceeded());

		CHECK_FALSE(Test.Editor.IsStepOpen());
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == std::vector<std::string>{"Build"});
		CHECK(Test.Editor.GetScene().FindEntityById(CrateId) != nullptr);

		// A change that no command made, which the scene that is loaded again has all the same.
		WEntity* const Lamp = Test.Editor.GetScene().CreateEntity("Lamp");
		REQUIRE(Lamp != nullptr);
		const int64 LampId = Lamp->GetId();

		REQUIRE(Test.Execute("Plugin.Disable", R"({"Name": "TestPluginBase"})").HasSucceeded());

		CHECK(Test.Editor.GetScene().FindEntityById(LampId) != nullptr);
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() ==
			std::vector<std::string>{std::string(FEditor::DirectChangeStepName), "Build"});
		CHECK(Test.Editor.Undo() == std::optional<std::string>(FEditor::DirectChangeStepName));
		CHECK(Test.Editor.GetScene().FindEntityById(LampId) == nullptr);
		CHECK(Test.Editor.GetScene().FindEntityById(CrateId) != nullptr);
	}

	TEST_CASE("Plugin.Enable and Plugin.Disable are refused while a game plays, with the sentence of the editor")
	{
		const FScopedTestPlugins Plugins;
		FAssetCommandTest Test;
		REQUIRE(Test.Execute("Plugin.Enable", R"({"Name": "TestPluginBase"})").HasSucceeded());
		const std::string Text = ReadFile(Test.Editor.GetProject()->GetFile());
		Test.Editor.StartPlay();

		const FCommandResult Enabled = Test.Execute("Plugin.Enable", R"({"Name": "TestPluginDependent"})");
		const FCommandResult Disabled = Test.Execute("Plugin.Disable", R"({"Name": "TestPluginBase"})");
		const FCommandResult Listed = Test.Execute("Plugin.List");

		for (const FCommandResult* const Result : {&Enabled, &Disabled})
		{
			CHECK_FALSE(Result->HasSucceeded());
		}
		CHECK(Enabled.GetError() ==
			"Plugin.Enable cannot be given while a game plays, because it would act on what waits unchanged until the "
			"game stops: the scene being edited, its file, its history, the project, a material or a prefab. Play.Stop "
			"stops the game.");
		CHECK(Disabled.GetError() ==
			"Plugin.Disable cannot be given while a game plays, because it would act on what waits unchanged until the "
			"game stops: the scene being edited, its file, its history, the project, a material or a prefab. Play.Stop "
			"stops the game.");
		CHECK(Listed.HasSucceeded());
		CHECK(ReadFile(Test.Editor.GetProject()->GetFile()) == Text);
		CHECK(FPluginManager::GetActive() == std::vector<std::string>{"TestPluginBase"});
		CHECK(Test.Editor.IsPlaying());
	}

	TEST_CASE("Plugin.Enable and Plugin.Disable say each way in which they fail and change nothing")
	{
		const FScopedEditorTest EditorTest;
		const FEditor Editor;
		const FCommandDescription* const Enable = Editor.GetCommands().Find("Plugin.Enable");
		const FCommandDescription* const Disable = Editor.GetCommands().Find("Plugin.Disable");
		REQUIRE(Enable != nullptr);
		REQUIRE(Disable != nullptr);

		// The descriptions are all that an agent knows of a command: they say what is refused before a refusal does,
		// which the editor would log as a warning for the user to see.
		INFO("Plugin.Enable: ", Enable->Summary);
		CHECK(Enable->Summary.find("Fails, and changes nothing, if this build has no plugin of that name, letter "
								   "for letter, if a class of a plugin has a name that is taken, if a library cannot "
								   "be loaded or if the project file cannot be written.") != std::string::npos);
		INFO("Plugin.Disable: ", Disable->Summary);
		CHECK(Disable->Summary.find("Fails, and changes nothing, if the project enables no plugin of that name, "
									"letter for letter, if another plugin that the project enables depends on it, if "
									"a class of a plugin that stays enabled has a name that is taken, if the library "
									"of a plugin that stays enabled cannot be loaded or if the project file cannot be "
									"written.") != std::string::npos);
	}
}
