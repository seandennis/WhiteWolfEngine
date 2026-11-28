#include "Commands/CommandResult.h"
#include "Commands/TestAssetCommands.h"
#include "Editor.h"
#include "Json/JsonValue.h"
#include "Scene/SceneSerializer.h"
#include "TestEditorObjects.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <ostream>
#include <string>
#include <vector>

namespace
{
	/** Gives Asset.ListFolders, which the test expects to succeed, and returns the folders it lists. */
	std::vector<std::string> ListFolders(FAssetCommandTest& Test)
	{
		const FCommandResult Result = Test.Execute("Asset.ListFolders");
		INFO("Error: ", Result.GetError());
		REQUIRE(Result.HasSucceeded());
		REQUIRE(Result.GetValue().IsArray());
		std::vector<std::string> Folders;
		for (const FJsonValue& Folder : Result.GetValue().GetElements())
		{
			REQUIRE(Folder.IsString());
			Folders.push_back(Folder.GetString());
		}
		return Folders;
	}
}

TEST_SUITE("Asset commands for folders")
{
	TEST_CASE("Asset.ListFolders lists no folder in a new project")
	{
		FAssetCommandTest Test;

		CHECK(ListFolders(Test).empty());
	}

	TEST_CASE("Asset.ListFolders lists the folders of the content, nested and empty, and no files")
	{
		FAssetCommandTest Test;
		std::filesystem::create_directories(Test.GetContentDirectory() / "Models" / "Props");
		std::filesystem::create_directories(Test.GetContentDirectory() / "Models2");
		REQUIRE(Test.Import(Test.WritePicture("Wood.png"), "Textures").HasSucceeded());

		CHECK(ListFolders(Test) == std::vector<std::string>{"Models", "Models/Props", "Models2", "Textures"});
	}

	TEST_CASE("A folder that Asset.Import makes is listed, with the folders above it")
	{
		FAssetCommandTest Test;

		REQUIRE(Test.Import(Test.WritePicture("Wood.png"), "Textures/Walls").HasSucceeded());

		CHECK(ListFolders(Test) == std::vector<std::string>{"Textures", "Textures/Walls"});
	}

	TEST_CASE("Asset.ListFolders says why it lists nothing without a project, or when the content cannot be read")
	{
		SUBCASE("Without a project")
		{
			const FScopedEditorTest EditorTest;
			FEditor Editor;

			const FCommandResult Result = Editor.ExecuteCommand("Asset.ListFolders", FJsonValue());

			REQUIRE_FALSE(Result.HasSucceeded());
			CHECK(Result.GetError() ==
				"No project is open, and it is the folders of a project's content that are listed. Create one with "
				"Project.New or open one with Project.Open.");
		}
		SUBCASE("A content directory that is gone")
		{
			FAssetCommandTest Test;
			std::filesystem::remove_all(Test.GetContentDirectory());

			const FCommandResult Result = Test.Execute("Asset.ListFolders");

			REQUIRE_FALSE(Result.HasSucceeded());
			CHECK(Result.GetError().starts_with("The folders of the project could not all be listed: "));
			CHECK(Result.GetError().ends_with("."));
		}
	}

	TEST_CASE("Asset.ListFolders is no step of the history, and can be given during a game")
	{
		FAssetCommandTest Test;
		std::filesystem::create_directories(Test.GetContentDirectory() / "Levels");
		REQUIRE(Test.Execute("Entity.Create", R"({"Name": "Player"})").HasSucceeded());
		const std::vector<std::string> UndoSteps = Test.Editor.GetHistory().GetUndoStepNames();
		const std::string SceneText = FSceneSerializer::SaveToText(Test.Editor.GetScene());

		CHECK(ListFolders(Test) == std::vector<std::string>{"Levels"});
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == UndoSteps);
		CHECK(FSceneSerializer::SaveToText(Test.Editor.GetScene()) == SceneText);

		Test.Editor.StartPlay();
		CHECK(ListFolders(Test) == std::vector<std::string>{"Levels"});
		CHECK(Test.Editor.IsPlaying());
		Test.Editor.StopPlay();
	}
}
