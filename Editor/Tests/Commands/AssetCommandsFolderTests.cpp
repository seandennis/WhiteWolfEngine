#include "Commands/CommandResult.h"
#include "Commands/TestAssetCommands.h"
#include "Core/FileHelper.h"
#include "Editor.h"
#include "Json/JsonValue.h"
#include "Scene/SceneSerializer.h"
#include "TestEditorObjects.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <format>
#include <optional>
#include <ostream>
#include <string>
#include <system_error>
#include <vector>

namespace
{
	/** Returns everything in the content directory, folders and files, relative to it, in the order of the names. */
	std::vector<std::string> ListContent(const FAssetCommandTest& Test)
	{
		std::vector<std::string> Entries;
		for (const std::filesystem::directory_entry& Entry :
			std::filesystem::recursive_directory_iterator(Test.GetContentDirectory()))
		{
			const std::optional<std::string> Relative =
				FFileHelper::ConvertPathToUtf8(Entry.path().lexically_relative(Test.GetContentDirectory()));
			REQUIRE(Relative.has_value());
			Entries.push_back(*Relative);
		}
		std::ranges::sort(Entries);
		return Entries;
	}

	/** Gives Asset.CreateFolder for a path. */
	FCommandResult CreateFolder(FAssetCommandTest& Test, const std::string& Path)
	{
		FJsonValue Arguments = FJsonValue::MakeObject();
		Arguments.SetMember("Path", Path);
		return Test.Editor.ExecuteCommand("Asset.CreateFolder", Arguments);
	}

	/** Returns true if the file system of the content directory takes names that differ only in capitals as one. */
	bool IgnoresCapitals(const FAssetCommandTest& Test)
	{
		std::filesystem::create_directories(Test.Directory.GetPath() / "Probe");
		std::error_code ErrorCode;
		return std::filesystem::exists(Test.Directory.GetPath() / "PROBE", ErrorCode);
	}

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

	TEST_CASE("Asset.CreateFolder makes a folder with those above it, which is listed and can be imported into")
	{
		FAssetCommandTest Test;

		const FCommandResult Result = CreateFolder(Test, "Models/Props");

		INFO("Error: ", Result.GetError());
		REQUIRE(Result.HasSucceeded());
		CHECK(WriteTestJson(Result.GetValue()) == WriteTestJson(ParseTestJson(R"({"Folder": "Models/Props"})")));
		CHECK(ListFolders(Test) == std::vector<std::string>{"Models", "Models/Props"});
		CHECK(ListContent(Test) == std::vector<std::string>{"Models", "Models/Props"});
		CHECK(Test.Import(Test.WritePicture("Wood.png"), "Models/Props").HasSucceeded());
		// Below a folder that is there.
		CHECK(CreateFolder(Test, "Models/Props/Barrels").HasSucceeded());
		CHECK(std::filesystem::is_directory(Test.GetContentDirectory() / "Models" / "Props" / "Barrels"));
	}

	TEST_CASE("Asset.CreateFolder refuses with a sentence, and leaves the content as it was")
	{
		FAssetCommandTest Test;
		REQUIRE(Test.Import(Test.WritePicture("Wood.png"), "Textures").HasSucceeded());
		const std::vector<std::string> ContentBefore = ListContent(Test);
		std::string Path;
		std::string Expected;

		SUBCASE("No name")
		{
			Path = "";
			Expected = "The folder was not made: \"\" is not the path of an asset: it names no file.";
		}
		SUBCASE("A path out of the content directory")
		{
			Path = "../Outside";
			Expected = "The folder was not made: \"../Outside\" is not the path of an asset: it must not have the "
					   "part \"..\".";
		}
		SUBCASE("A path with a drive")
		{
			Path = "C:/Folder";
			Expected = "The folder was not made: \"C:/Folder\" is not the path of an asset: it must be relative to the "
					   "content directory, without a drive.";
		}
		SUBCASE("Backslashes")
		{
			Path = "Models\\Props";
			Expected = "The folder was not made: \"Models\\Props\" is not the path of an asset: its parts must be "
					   "separated by forward slashes.";
		}
		SUBCASE("A #")
		{
			Path = "Models#Props";
			Expected = "The folder was not made: \"Models#Props\" has a \"#\", which begins the key of an asset: "
					   "nothing in such a folder could be named by an asset path.";
		}
		SUBCASE("A name that ends in a period")
		{
			Path = "Models/Props.";
			Expected = "The folder was not made: the name \"Props.\" ends in a period, which Windows does not keep.";
		}
		SUBCASE("A name that ends in a space")
		{
			Path = "Models /Props";
			Expected = "The folder was not made: the name \"Models \" ends in a space, which Windows does not keep.";
		}
		SUBCASE("A name that Windows takes for a device, which it says is there in every folder")
		{
			Path = "NUL";
			Expected = "The folder was not made: the name \"NUL\" is the device NUL to Windows, which keeps no file or "
					   "folder under it.";
		}
		SUBCASE("A device's name with something after a period, below a folder that is not there")
		{
			Path = "Stuff/aux.props";
			Expected =
				"The folder was not made: the name \"aux.props\" is the device AUX to Windows, which keeps no file "
				"or folder under it.";
		}
		SUBCASE("A file where the folder would be")
		{
			Path = "Textures/Wood.png";
			Expected = "The folder was not made: the project has a file \"Textures/Wood.png\" where a folder would be.";
		}
		SUBCASE("A file where a folder above it would be")
		{
			Path = "Textures/Wood.png/Inner";
			Expected = "The folder was not made: the project has a file \"Textures/Wood.png\" where a folder would be.";
		}
		SUBCASE("A folder that is there")
		{
			Path = "Textures";
			Expected = "The folder was not made: the project already has a folder \"Textures\".";
		}
		CAPTURE(Path);

		const FCommandResult Result = CreateFolder(Test, Path);

		REQUIRE_FALSE(Result.HasSucceeded());
		CHECK(Result.GetError() == Expected);
		CHECK(ListContent(Test) == ContentBefore);
	}

	TEST_CASE("Asset.CreateFolder takes away the folders it made when the file system refuses one below them")
	{
		FAssetCommandTest Test;

		// No file system takes a name of 300 letters: "Made" can be made, and the folder below it cannot.
		const std::string TooLong(300, 'a');
		const FCommandResult Result = CreateFolder(Test, "Made/" + TooLong);

		REQUIRE_FALSE(Result.HasSucceeded());
		CHECK(Result.GetError().starts_with(
			std::format("The folder was not made: the file system could not make \"Made/{}\": ", TooLong)));
		CHECK(ListContent(Test).empty());
	}

	TEST_CASE("A folder spelt otherwise than the project spells it is refused, where the file system takes them as one")
	{
		FAssetCommandTest Test;
		REQUIRE(CreateFolder(Test, "Models/Textures").HasSucceeded());
		const std::vector<std::string> ContentBefore = ListContent(Test);
		const bool bIgnoresCapitals = IgnoresCapitals(Test);
		CAPTURE(bIgnoresCapitals);

		const FCommandResult Made = CreateFolder(Test, "MODELS/Props");
		const FCommandResult Imported = Test.Import(Test.WritePicture("Wood.png"), "models");

		if (bIgnoresCapitals)
		{
			CHECK(Made.GetError() ==
				"The folder was not made: the content directory has no folder \"MODELS\", only "
				"one whose name is spelt differently.");
			CHECK(Imported.GetError() ==
				"The file was not imported: the content directory has no folder \"models\", "
				"only one whose name is spelt differently.");
			CHECK(ListContent(Test) == ContentBefore);
		}
		else
		{
			// Elsewhere these are other folders.
			CHECK(Made.HasSucceeded());
			CHECK(Imported.HasSucceeded());
		}
		// A model that keeps a picture in "Textures/Paint.png" beside it goes where the project has "Models/Textures",
		// spelt as the model spells it.
		CHECK(Test.Import(Test.WriteSquareWithExternalFiles("Square.gltf"), "Models").HasSucceeded());
	}

	TEST_CASE("Asset.Import refuses a model whose data would go into a folder that the project spells otherwise")
	{
		FAssetCommandTest Test;
		REQUIRE(CreateFolder(Test, "Models/textures").HasSucceeded());
		const std::vector<std::string> ContentBefore = ListContent(Test);
		if (!IgnoresCapitals(Test))
		{
			MESSAGE("This file system tells capitals apart, so the model's \"Textures\" is another folder");
			return;
		}

		// The model keeps a picture in "Textures/Paint.png" beside it.
		const FCommandResult Result = Test.Import(Test.WriteSquareWithExternalFiles("Square.gltf"), "Models");

		CHECK(Result.GetError() ==
			"The file was not imported: the content directory has no folder "
			"\"Models/Textures\", only one whose name is spelt differently.");
		CHECK(ListContent(Test) == ContentBefore);
	}

	TEST_CASE("Asset.Import refuses a folder whose name Windows takes for a device, and makes nothing")
	{
		FAssetCommandTest Test;
		const std::filesystem::path Picture = Test.WritePicture("Wood.png");

		const FCommandResult AtTheTop = Test.Import(Picture, "AUX");
		const FCommandResult Below = Test.Import(Picture, "Textures/lpt1");

		CHECK(AtTheTop.GetError() ==
			"The file was not imported: the name \"AUX\" is the device AUX to Windows, which keeps no file or folder "
			"under it.");
		CHECK(Below.GetError() ==
			"The file was not imported: the name \"lpt1\" is the device LPT1 to Windows, which keeps no file or folder "
			"under it.");
		CHECK(ListContent(Test).empty());
	}

	TEST_CASE("Asset.CreateFolder needs a project, is no step of the history, and can be given during a game")
	{
		SUBCASE("Without a project")
		{
			const FScopedEditorTest EditorTest;
			FEditor Editor;

			const FCommandResult Result =
				Editor.ExecuteCommand("Asset.CreateFolder", ParseTestJson(R"({"Path": "Models"})"));

			REQUIRE_FALSE(Result.HasSucceeded());
			CHECK(Result.GetError() ==
				"No project is open, and assets belong to a project. Create one with Project.New or open one with "
				"Project.Open.");
		}
		SUBCASE("During a game, with a project")
		{
			FAssetCommandTest Test;
			REQUIRE(Test.Execute("Entity.Create", R"({"Name": "Player"})").HasSucceeded());
			const std::vector<std::string> UndoSteps = Test.Editor.GetHistory().GetUndoStepNames();
			Test.Editor.StartPlay();
			const std::string CopyText = FSceneSerializer::SaveToText(Test.Editor.GetScene());

			CHECK(CreateFolder(Test, "Models").HasSucceeded());

			CHECK(Test.Editor.IsPlaying());
			CHECK(FSceneSerializer::SaveToText(Test.Editor.GetScene()) == CopyText);
			Test.Editor.StopPlay();
			CHECK(Test.Editor.GetHistory().GetUndoStepNames() == UndoSteps);
			CHECK(ListFolders(Test) == std::vector<std::string>{"Models"});
		}
	}
}
