#include "Editor.h"

#include "Commands/CommandEffect.h"
#include "Commands/CommandResult.h"
#include "Commands/CommandWhilePlaying.h"
#include "Commands/TestAssetCommands.h"
#include "Core/FileHelper.h"
#include "Json/JsonValue.h"
#include "Logging/LogMessage.h"
#include "Logging/LogVerbosity.h"
#include "Object/ObjectGlobals.h"
#include "Object/WeakObjectPtr.h"
#include "Scene/Scene.h"
#include "TestEditorObjects.h"
#include "TestSupport/ScopedLogCapture.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "TestSupport/ScopedTestPlugins.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <ostream>
#include <string>
#include <vector>

TEST_SUITE("FEditor")
{
	TEST_CASE(
		"The content revision changes with another project and with every command that writes the project file or a "
		"file of its content")
	{
		// Before the editor, which is destroyed with the project open, and so leaves no plugin active, first.
		const FScopedTestPlugins Plugins;
		FAssetCommandTest Test;
		int64 Revision = Test.Editor.GetContentRevision();
		// Returns true if the revision changed since this was last asked.
		const auto HasChanged = [&Test, &Revision]()
		{
			const int64 Now = Test.Editor.GetContentRevision();
			const bool bHasChanged = Now != Revision;
			Revision = Now;
			return bHasChanged;
		};

		// What writes no file leaves it.
		REQUIRE(Test.Execute("Entity.Create", R"({"Name": "Player"})").HasSucceeded());
		REQUIRE(Test.Execute("Asset.List").HasSucceeded());
		CHECK_FALSE(HasChanged());

		REQUIRE(Test.Import(Test.WritePicture("Wood.png")).HasSucceeded());
		CHECK(HasChanged());
		REQUIRE(Test.Execute("Asset.CreateFolder", R"({"Path": "Made"})").HasSucceeded());
		CHECK(HasChanged());
		REQUIRE(Test.Execute("Asset.CreateMaterial", R"({"Path": "Red.wwmaterial"})").HasSucceeded());
		CHECK(HasChanged());
		REQUIRE(Test.Execute("Asset.CreatePrefab", R"({"Entity": 1, "Path": "Player.wwprefab"})").HasSucceeded());
		CHECK(HasChanged());
		// A change of a material is kept in memory until it is saved.
		REQUIRE(
			Test.Execute("Asset.SetProperty", R"({"Asset": "Red.wwmaterial", "Property": "Roughness", "Value": 0.25})")
				.HasSucceeded());
		CHECK_FALSE(HasChanged());
		REQUIRE(Test.Execute("Asset.Save", R"({"Asset": "Red.wwmaterial"})").HasSucceeded());
		CHECK(HasChanged());
		// A save that has nothing to write writes nothing.
		REQUIRE(Test.Execute("Asset.Save", R"({"Asset": "Red.wwmaterial"})").HasSucceeded());
		CHECK_FALSE(HasChanged());
		REQUIRE(Test.Execute("Scene.Save", R"({"Path": "Level.wwscene"})").HasSucceeded());
		CHECK(HasChanged());
		// A command that fails writes nothing.
		REQUIRE_FALSE(Test.Execute("Asset.CreateFolder", R"({"Path": "Made"})").HasSucceeded());
		CHECK_FALSE(HasChanged());
		// The files of the scripts are no content, and nothing that shows the content is to read it again for them.
		REQUIRE(Test.Execute("Script.Create", R"({"Name": "Mover"})").HasSucceeded());
		CHECK_FALSE(HasChanged());
		REQUIRE(Test.Execute("Script.Write", R"({"File": "Source/Door.h", "Text": ""})").HasSucceeded());
		CHECK_FALSE(HasChanged());
		REQUIRE(Test.Execute("Script.Delete", R"({"File": "Source/Door.h"})").HasSucceeded());
		CHECK_FALSE(HasChanged());
		// Enabling and disabling a plugin write the project file.
		REQUIRE(Test.Execute("Plugin.Enable", R"({"Name": "TestPluginBase"})").HasSucceeded());
		CHECK(HasChanged());
		REQUIRE(Test.Execute("Plugin.Disable", R"({"Name": "TestPluginBase"})").HasSucceeded());
		CHECK(HasChanged());
		// A plugin that is not enabled is not disabled, and one that is enabled already is not enabled again: neither
		// writes the file.
		REQUIRE_FALSE(Test.Execute("Plugin.Disable", R"({"Name": "TestPluginBase"})").HasSucceeded());
		CHECK_FALSE(HasChanged());
		REQUIRE(Test.Execute("Plugin.Enable", R"({"Name": "TestPluginDependent"})").HasSucceeded());
		CHECK(HasChanged());
		REQUIRE(Test.Execute("Plugin.Enable", R"({"Name": "TestPluginBase"})").HasSucceeded());
		CHECK_FALSE(HasChanged());

		const FScopedTempDirectory Other;
		FJsonValue Arguments = FJsonValue::MakeObject();
		Arguments.SetMember("Directory", FFileHelper::PathToUtf8(Other.GetPath() / "Other"));
		Arguments.SetMember("Name", "Other");
		REQUIRE(Test.Editor.ExecuteCommand("Project.New", Arguments).HasSucceeded());
		CHECK(HasChanged());
	}

	TEST_CASE("A new editor has an empty scene that is called Untitled and has no file")
	{
		const FScopedEditorTest EditorTest;
		const FEditor Editor;

		CHECK(Editor.GetScene().GetName() == "Untitled");
		CHECK(Editor.GetScene().GetRootEntities().empty());
		CHECK(Editor.GetScenePath().empty());
	}

	TEST_CASE("The editor keeps its scene alive")
	{
		const FScopedEditorTest EditorTest;
		const FEditor Editor;
		const TWeakObjectPtr<WScene> Scene = &Editor.GetScene();
		REQUIRE(Editor.GetScene().CreateEntity("Player") != nullptr);

		CollectGarbage();

		REQUIRE(Scene.IsValid());
		CHECK(&Editor.GetScene() == Scene.Get());
		CHECK(Editor.GetScene().GetAllEntities().size() == 1);
	}

	TEST_CASE("Destroying the editor destroys its scene")
	{
		const FScopedEditorTest EditorTest;
		TWeakObjectPtr<WScene> Scene;
		{
			const FEditor Editor;
			Scene = &Editor.GetScene();
			REQUIRE(Scene.IsValid());
		}

		CHECK_FALSE(Scene.IsValid());
	}

	TEST_CASE("The editor has the commands of the editor, the history, scenes, entities, components and properties")
	{
		const FScopedEditorTest EditorTest;
		const FEditor Editor;

		std::vector<std::string> Names;
		for (const FCommandDescription* const Description : Editor.GetCommands().GetCommands())
		{
			Names.push_back(Description->Name);
			// Every command says what it does, and so does every parameter: this is what an agent reads.
			CAPTURE(Description->Name);
			CHECK_FALSE(Description->Summary.empty());
			for (const FCommandParameter& Parameter : Description->Parameters)
			{
				CAPTURE(Parameter.Name);
				CHECK_FALSE(Parameter.Description.empty());
			}
		}

		const std::vector<std::string> ExpectedNames = {
			"Asset.Capture",
			"Asset.CreateFolder",
			"Asset.CreateMaterial",
			"Asset.CreatePrefab",
			"Asset.Describe",
			"Asset.GetProperties",
			"Asset.Import",
			"Asset.List",
			"Asset.ListFolders",
			"Asset.Place",
			"Asset.Save",
			"Asset.SetProperty",
			"Component.Add",
			"Component.ListClasses",
			"Component.Remove",
			"Edit.GetHistory",
			"Edit.Redo",
			"Edit.Undo",
			"Editor.ListCommands",
			"Entity.Copy",
			"Entity.Create",
			"Entity.Delete",
			"Entity.Duplicate",
			"Entity.Paste",
			"Entity.Rename",
			"Entity.SetParent",
			"Log.Clear",
			"Log.Read",
			"Object.GetProperties",
			"Object.GetProperty",
			"Object.SetProperty",
			"Play.GetState",
			"Play.MoveMouse",
			"Play.Pause",
			"Play.Resume",
			"Play.ScrollMouse",
			"Play.SetKey",
			"Play.SetMouseButton",
			"Play.Start",
			"Play.Step",
			"Play.Stop",
			"Plugin.Disable",
			"Plugin.Enable",
			"Plugin.List",
			"Project.Get",
			"Project.New",
			"Project.Open",
			"Scene.GetHierarchy",
			"Scene.GetWorldOrigin",
			"Scene.List",
			"Scene.New",
			"Scene.Open",
			"Scene.Save",
			"Scene.SetWorldOrigin",
			"Script.Build",
			"Script.Create",
			"Script.Delete",
			"Script.GetStatus",
			"Script.List",
			"Script.ListApi",
			"Script.Read",
			"Script.ReadEngineHeader",
			"Script.Write",
			"Selection.Get",
			"Selection.Set",
			"Viewport.Capture",
			"Viewport.Focus",
			"Viewport.GetCamera",
			"Viewport.GetHidden",
			"Viewport.GetViewMode",
			"Viewport.SetCamera",
			"Viewport.SetHidden",
			"Viewport.SetViewMode",
		};
		CHECK(Names == ExpectedNames);
	}

	TEST_CASE("The commands that only read, save, select or change the view say that they leave the scene as it is")
	{
		const FScopedEditorTest EditorTest;
		const FEditor Editor;

		std::vector<std::string> Names;
		for (const FCommandDescription* const Description : Editor.GetCommands().GetCommands())
		{
			if (Description->Effect == ECommandEffect::LeavesScene)
			{
				Names.push_back(Description->Name);
			}
		}

		const std::vector<std::string> ExpectedNames = {
			"Asset.Capture",
			"Asset.CreateFolder",
			"Asset.CreateMaterial",
			"Asset.CreatePrefab",
			"Asset.Describe",
			"Asset.GetProperties",
			"Asset.Import",
			"Asset.List",
			"Asset.ListFolders",
			"Asset.Save",
			"Component.ListClasses",
			"Edit.GetHistory",
			"Editor.ListCommands",
			"Entity.Copy",
			"Log.Clear",
			"Log.Read",
			"Object.GetProperties",
			"Object.GetProperty",
			"Play.GetState",
			"Play.MoveMouse",
			"Play.Pause",
			"Play.Resume",
			"Play.ScrollMouse",
			"Play.SetKey",
			"Play.SetMouseButton",
			"Play.Start",
			"Play.Step",
			"Play.Stop",
			"Plugin.Disable",
			"Plugin.Enable",
			"Plugin.List",
			"Project.Get",
			"Scene.GetHierarchy",
			"Scene.GetWorldOrigin",
			"Scene.List",
			"Scene.Save",
			"Script.Build",
			"Script.Create",
			"Script.Delete",
			"Script.GetStatus",
			"Script.List",
			"Script.ListApi",
			"Script.Read",
			"Script.ReadEngineHeader",
			"Script.Write",
			"Selection.Get",
			"Selection.Set",
			"Viewport.Capture",
			"Viewport.Focus",
			"Viewport.GetCamera",
			"Viewport.GetHidden",
			"Viewport.GetViewMode",
			"Viewport.SetCamera",
			"Viewport.SetHidden",
			"Viewport.SetViewMode",
		};
		CHECK(Names == ExpectedNames);
	}

	TEST_CASE("The commands that change assets and leave the scene as it is say so")
	{
		const FScopedEditorTest EditorTest;
		const FEditor Editor;

		std::vector<std::string> Names;
		for (const FCommandDescription* const Description : Editor.GetCommands().GetCommands())
		{
			if (Description->Effect == ECommandEffect::ChangesAssets)
			{
				Names.push_back(Description->Name);
			}
		}

		CHECK(Names == std::vector<std::string>{"Asset.SetProperty"});
	}

	TEST_CASE("The commands that act on what waits unchanged while a game plays are refused then")
	{
		const FScopedEditorTest EditorTest;
		const FEditor Editor;

		std::vector<std::string> Names;
		for (const FCommandDescription* const Description : Editor.GetCommands().GetCommands())
		{
			if (Description->WhilePlaying == ECommandWhilePlaying::Refused)
			{
				Names.push_back(Description->Name);
			}
		}

		const std::vector<std::string> ExpectedNames = {
			"Asset.CreatePrefab",
			"Asset.SetProperty",
			"Edit.Redo",
			"Edit.Undo",
			"Plugin.Disable",
			"Plugin.Enable",
			"Project.New",
			"Project.Open",
			"Scene.New",
			"Scene.Open",
			"Scene.Save",
			"Viewport.SetHidden",
		};
		CHECK(Names == ExpectedNames);
	}

	TEST_CASE("SetScene replaces the scene and destroys the one it replaces")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		const TWeakObjectPtr<WScene> OldScene = &Editor.GetScene();
		WEntity* const OldEntity = Editor.GetScene().CreateEntity("Old");
		REQUIRE(OldEntity != nullptr);
		const TWeakObjectPtr<WEntity> OldEntityReference = OldEntity;

		WScene* const NewScene = NewObject<WScene>();
		NewScene->SetName("Level 2");
		Editor.SetScene(*NewScene, std::filesystem::path("Levels") / "Level2.json");

		CHECK(&Editor.GetScene() == NewScene);
		CHECK(Editor.GetScenePath() == std::filesystem::path("Levels") / "Level2.json");
		CHECK_FALSE(OldScene.IsValid());
		CHECK_FALSE(OldEntityReference.IsValid());

		// The new scene is the editor's from now on: a collection leaves it alone.
		CollectGarbage();
		CHECK(IsValid(NewScene));
		CHECK(Editor.GetScene().GetName() == "Level 2");
	}

	TEST_CASE("SetScene with the scene the editor has already changes only its file")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		WScene& Scene = Editor.GetScene();

		Editor.SetScene(Scene, std::filesystem::path("Saved.json"));

		CHECK(&Editor.GetScene() == &Scene);
		CHECK(IsValid(&Scene));
		CHECK(Editor.GetScenePath() == std::filesystem::path("Saved.json"));
	}

	TEST_CASE("SetScenePath records the file of the scene")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;

		Editor.SetScenePath(std::filesystem::path("Saved.json"));

		CHECK(Editor.GetScenePath() == std::filesystem::path("Saved.json"));
	}

	TEST_CASE("Giving the editor a destroyed scene is a fatal error")
	{
		const FScopedEditorTest EditorTest;
		const FScopedLogCapture Capture;
		FEditor Editor;
		WScene* const Destroyed = NewObject<WScene>();
		Destroyed->Destroy();

		CHECK_THROWS_AS(Editor.SetScene(*Destroyed, std::filesystem::path()), FFatalErrorException);
		CHECK(Editor.GetScene().GetName() == "Untitled");
	}

	TEST_CASE("Destroying the editor's scene behind its back is a fatal error when the scene is next asked for")
	{
		const FScopedEditorTest EditorTest;
		const FScopedLogCapture Capture;
		const FEditor Editor;

		Editor.GetScene().Destroy();

		CHECK_THROWS_AS(Editor.GetScene(), FFatalErrorException);
	}

	TEST_CASE("ExecuteCommand carries out a command on the editor")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;

		const FCommandResult Result = Editor.ExecuteCommand("Entity.Create", ParseTestJson(R"({"Name": "Player"})"));

		REQUIRE(Result.HasSucceeded());
		CHECK(Editor.GetScene().FindEntityByName("Player") != nullptr);
	}

	TEST_CASE("A command that something else registered is carried out like the editor's own")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		Editor.GetCommands().Register({"Game.CountEntities", "Returns the number of entities in the scene.", {}},
			[](FEditor& CommandEditor, const FCommandArguments& /*Arguments*/)
			{ return FCommandResult::Success(static_cast<int64>(CommandEditor.GetScene().GetAllEntities().size())); });
		REQUIRE(Editor.GetScene().CreateEntity("One") != nullptr);
		REQUIRE(Editor.GetScene().CreateEntity("Two") != nullptr);

		const FCommandResult Result = Editor.ExecuteCommand("Game.CountEntities", FJsonValue());

		REQUIRE(Result.HasSucceeded());
		CHECK(Result.GetValue() == FJsonValue(2));
	}

	TEST_CASE("A command that fails is written to the log with its reason")
	{
		const FScopedEditorTest EditorTest;
		const FScopedLogCapture Capture;
		FEditor Editor;

		const FCommandResult Result = Editor.ExecuteCommand("Entity.Delete", ParseTestJson(R"({"Entity": 99})"));

		CHECK_FALSE(Result.HasSucceeded());
		const std::vector<FLogMessage> Messages = Capture.GetMessages();
		const bool bWasLogged = std::ranges::any_of(Messages,
			[](const FLogMessage& Message)
			{
				return Message.Category == "LogEditor" && Message.Verbosity == ELogVerbosity::Warning &&
					Message.Text == "Command Entity.Delete failed: There is no entity with the identifier 99.";
			});
		CHECK(bWasLogged);
	}
}
