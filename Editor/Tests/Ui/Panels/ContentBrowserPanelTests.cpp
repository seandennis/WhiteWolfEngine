#include "Assets/TestAssets.h"
#include "Commands/TestAssetCommands.h"
#include "Core/FileHelper.h"
#include "Editor.h"
#include "Input/Key.h"
#include "Json/JsonValue.h"
#include "Json/JsonWriter.h"
#include "Math/Color.h"
#include "Project/Project.h"
#include "Rendering/Image.h"
#include "Rendering/ImageFile.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "TestEditorObjects.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "Ui/EditorUi.h"
#include "Ui/Panels/TestContentBrowser.h"
#include "Ui/TestClipboard.h"
#include "Ui/TestEditorUi.h"
#include "Ui/UiRectangle.h"

#include <doctest/doctest.h>

#include <cstddef>
#include <filesystem>
#include <format>
#include <initializer_list>
#include <optional>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

// The Content Browser, used as a person uses it: with a mouse, through FEditorUi, on a project in a temporary
// directory, whose files a test writes as another program would, or has the editor write with its commands.

TEST_SUITE("FContentBrowserPanel")
{
	TEST_CASE("The Content Browser is below the viewport, in front of the Output Log, whose tab is beside it")
	{
		FEditorUiTest Test;

		CHECK(Test.RequireItem("ContentBrowser/Tiles").Top > Test.RequireItem("Viewport").Bottom);
		CHECK_FALSE(Test.HasItem("OutputLog/Verbosity"));
		CHECK(Test.RequireItem("Tab/Output Log").Right <= Test.RequireItem("Tab/Content Browser").Left);

		Test.Click("Tab/Output Log");
		CHECK(Test.HasItem("OutputLog/Verbosity"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tiles"));

		// The Window menu closes it, and the default layout has it in front again.
		Test.Click("Menu/Window");
		Test.Click("Menu/Window/Content Browser");
		CHECK_FALSE(Test.HasItem("Tab/Content Browser"));
		Test.Click("Menu/Window");
		Test.Click("Menu/Window/Load Default Layout");
		CHECK(Test.HasItem("ContentBrowser/Tiles"));
		CHECK_FALSE(Test.HasItem("OutputLog/Verbosity"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Without a project the browser says so, and shows the shapes that the engine has built in")
	{
		FEditorUiTest Test;

		CHECK(Test.HasItem("ContentBrowser/NoProject"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tree/Content"));

		Test.Click("ContentBrowser/Tree/Engine");
		Test.DoubleClick("ContentBrowser/Tile/Engine/Shapes");

		const float CubeLeft = Test.RequireItem("ContentBrowser/Tile/Engine/Shapes#Cube").Left;
		const float PlaneLeft = Test.RequireItem("ContentBrowser/Tile/Engine/Shapes#Plane").Left;
		CHECK(CubeLeft < PlaneLeft);
		CHECK(PlaneLeft < Test.RequireItem("ContentBrowser/Tile/Engine/Shapes#Sphere").Left);
		// The row of the file in the tree goes there too.
		Test.Click("ContentBrowser/Tree/Engine");
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tile/Engine/Shapes#Cube"));
		Test.Click("ContentBrowser/Tree/Engine/Shapes");
		CHECK(Test.HasItem("ContentBrowser/Tile/Engine/Shapes#Cube"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The tree lists the folders of the content, and a folder's tiles are its folders and then its files")
	{
		FContentBrowserTest Test;
		Test.WriteOneOfEach();
		Test.Refresh();

		CHECK(Test.RequireItem("ContentBrowser/Tree/Content/Models").Top <
			Test.RequireItem("ContentBrowser/Tree/Content/Textures").Top);
		// In the order of their names, which all fit on one row. A tile reaches as far as the next begins.
		const std::vector<std::string> Tiles = {"ContentBrowser/Folder/Models",
			"ContentBrowser/Folder/Textures",
			"ContentBrowser/Tile/Brick.wwmaterial",
			"ContentBrowser/Tile/Level.wwscene",
			"ContentBrowser/Tile/Sky.hdr"};
		for (std::size_t Index = 1; Index < Tiles.size(); ++Index)
		{
			CAPTURE(Tiles[Index]);
			CHECK(Test.RequireItem(Tiles[Index - 1]).Right <= Test.RequireItem(Tiles[Index]).Left);
		}
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tile/Notes.txt"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A double click on a folder goes into it, and the tree opens down to it")
	{
		FContentBrowserTest Test;
		Test.WriteOneOfEach();
		Test.Refresh();

		Test.DoubleClick("ContentBrowser/Folder/Models");

		CHECK(Test.HasItem("ContentBrowser/Folder/Models/Props"));
		CHECK(Test.HasItem("ContentBrowser/Tile/Models/Crate.gltf"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tile/Models/Square.bin"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Folder/Models"));
		CHECK(Test.HasItem("ContentBrowser/Tree/Content/Models/Props"));

		Test.DoubleClick("ContentBrowser/Folder/Models/Props");
		CHECK(Test.HasItem("ContentBrowser/Empty"));
		// A row of the tree goes to its place with one click.
		Test.Click("ContentBrowser/Tree/Content");
		CHECK(Test.HasItem("ContentBrowser/Folder/Models"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A double click on a model shows its assets, which is when the model is looked into, and only then")
	{
		FContentBrowserTest Test;
		Test.WriteOneOfEach();
		Test.Refresh();
		Test.DoubleClick("ContentBrowser/Folder/Models");
		const std::string Model = "ContentBrowser/Tile/Models/Crate.gltf";

		// The mouse resting on the model's tile shows what it is, and looks into nothing.
		Test.MoveMouse(Test.RequireItem(Model).GetCenter());
		Test.DrawFrames(TileRestingFrameCount);
		CHECK(Test.HasItem(Model + "/Tooltip"));
		CHECK(CountMessagesBeginningWith(Test.Capture, "LogAssets", "Loaded 'Models/") == 0);

		Test.DoubleClick(Model);

		CHECK(Test.HasItem(Model + "#Meshes/0/Primitives/0"));
		CHECK(Test.HasItem(Model + "#Materials/0"));
		Test.DrawFrames(3);
		CHECK(CountMessagesBeginningWith(Test.Capture, "LogAssets", "Loaded 'Models/Crate.gltf'") == 1);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A model that cannot be read says why where its assets would be, and is asked once")
	{
		FContentBrowserTest Test;
		Test.WriteText("Broken.gltf", "This is no glTF");
		Test.Refresh();

		Test.DoubleClick("ContentBrowser/Tile/Broken.gltf");
		Test.DrawFrames(3);

		CHECK(Test.HasItem("ContentBrowser/Error"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Empty"));
		CHECK(CountMessagesBeginningWith(Test.Capture, "LogEditor", "Command Asset.Describe failed") == 1);
	}

	TEST_CASE("A double click on a scene opens it in the next frame, with a history of its own")
	{
		FContentBrowserTest Test;
		RunCommand(Test, "Entity.Create", R"({"Name": "Hero"})");
		RunCommand(Test, "Scene.Save", R"({"Path": "Levels/One.wwscene"})");
		RunCommand(Test, "Scene.New");
		RunCommand(Test, "Entity.Create", R"({"Name": "Other"})");
		Test.DrawFrames(3);

		Test.DoubleClick("ContentBrowser/Folder/Levels");
		Test.DoubleClick("ContentBrowser/Tile/Levels/One.wwscene");

		CHECK(Test.Editor.GetScene().FindEntityByName("Hero") != nullptr);
		CHECK(Test.Editor.GetScene().FindEntityByName("Other") == nullptr);
		CHECK(Test.Editor.GetScenePath() == Test.Content / "Levels" / "One.wwscene");
		CHECK_FALSE(Test.Editor.GetHistory().CanUndo());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A scene that cannot be opened is asked for in the window for scenes, which says why")
	{
		FContentBrowserTest Test;
		Test.WriteText("Broken.wwscene", "This is no scene");
		Test.Refresh();

		Test.DoubleClick("ContentBrowser/Tile/Broken.wwscene");

		CHECK(Test.HasItem("OpenScene/Path"));
		CHECK(Test.Editor.GetScenePath().empty());
		CHECK(CountMessagesBeginningWith(Test.Capture, "LogEditor", "Command Scene.Open failed") == 1);
		Test.Click("OpenScene/Cancel");
	}

	TEST_CASE("During a game a double click on a scene opens nothing, and its tooltip says so")
	{
		FContentBrowserTest Test;
		RunCommand(Test, "Scene.Save", R"({"Path": "One.wwscene"})");
		Test.Editor.StartPlay();
		Test.DrawFrames(3);
		const std::string Scene = "ContentBrowser/Tile/One.wwscene";

		Test.DoubleClick(Scene);
		Test.MoveMouse(Test.RequireItem(Scene).GetCenter());
		Test.DrawFrames(TileRestingFrameCount);

		CHECK(Test.HasItem(Scene + "/Tooltip/Playing"));
		CHECK(Test.Editor.IsPlaying());
		CHECK_FALSE(Test.HasItem("OpenScene/Path"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
		Test.Editor.StopPlay();
	}

	TEST_CASE("What a command writes shows at once, and what another program writes once the window is back")
	{
		FContentBrowserTest Test;

		// Another program, while the editor has the keyboard: nothing reads the content.
		Test.WritePicture("Textures/Wood.png");
		Test.DrawFrames(3);
		CHECK_FALSE(Test.HasItem("ContentBrowser/Folder/Textures"));
		Test.ReturnFromAnotherProgram();
		CHECK(Test.HasItem("ContentBrowser/Folder/Textures"));

		Test.WritePicture("Stone.png");
		Test.DrawFrames(3);
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tile/Stone.png"));
		Test.Refresh();
		CHECK(Test.HasItem("ContentBrowser/Tile/Stone.png"));

		// The editor's commands say that they wrote files.
		RunCommand(Test, "Asset.CreateFolder", R"({"Path": "Made"})");
		Test.DrawFrame();
		CHECK(Test.HasItem("ContentBrowser/Folder/Made"));
		RunCommand(Test, "Asset.CreateMaterial", R"({"Path": "Red.wwmaterial"})");
		Test.DrawFrame();
		CHECK(Test.HasItem("ContentBrowser/Tile/Red.wwmaterial"));
		Test.PressKey(EKey::S, {EKey::LeftControl});
		Test.Type("Saved");
		Test.PressKey(EKey::Enter);
		CHECK(Test.HasItem("ContentBrowser/Tile/Saved.wwscene"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A folder that is gone puts the view at the nearest one above it")
	{
		FContentBrowserTest Test;
		Test.WritePicture("Textures/Grass.png");
		Test.WritePicture("Textures/Walls/Brick.png");
		Test.Refresh();
		Test.DoubleClick("ContentBrowser/Folder/Textures");
		Test.DoubleClick("ContentBrowser/Folder/Textures/Walls");
		REQUIRE(Test.HasItem("ContentBrowser/Tile/Textures/Walls/Brick.png"));

		std::filesystem::remove_all(Test.Content / "Textures" / "Walls");
		Test.Refresh();

		CHECK(Test.HasItem("ContentBrowser/Tile/Textures/Grass.png"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Folder/Textures/Walls"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Another project is shown from its top, also where it has the folder that was shown")
	{
		FContentBrowserTest Test;
		const std::filesystem::path FirstProject = Test.Content.parent_path();
		const FScopedTempDirectory Other;
		const std::filesystem::path OtherContent = CreateTestProject(Test.Editor, Other.GetPath());
		std::filesystem::create_directories(OtherContent / "Textures");
		Test.WritePicture("Textures/Grass.png");
		const auto OpenProject = [&Test](const std::filesystem::path& Directory)
		{
			RunCommand(Test,
				"Project.Open",
				std::format(R"({{"Path": {}}})", WriteTestJson(FJsonValue(FFileHelper::PathToUtf8(Directory)))));
			Test.DrawFrames(3);
		};
		OpenProject(FirstProject);
		Test.DoubleClick("ContentBrowser/Folder/Textures");
		REQUIRE(Test.HasItem("ContentBrowser/Tile/Textures/Grass.png"));

		OpenProject(OtherContent.parent_path());

		CHECK(Test.HasItem("ContentBrowser/Folder/Textures"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Empty"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A click selects a tile, and a click beside the tiles selects none")
	{
		FContentBrowserTest Test;
		Test.WritePicture("Wood.png");
		Test.Refresh();
		const std::string Tile = "ContentBrowser/Tile/Wood.png";
		// Below its picture, beside its name, a tile shows the accent while it is selected.
		const auto IsSelected = [&Test, &Tile]()
		{
			const FUiRectangle Rectangle = Test.RequireItem(Tile);
			const FColor Pixel = Test.ReadPicture().GetPixel(
				static_cast<int32>(Rectangle.Left + 2.0f), static_cast<int32>(Rectangle.Bottom - 2.0f));
			return Pixel.B > 150 && Pixel.R < 60;
		};
		Test.MoveMouseAway();
		CHECK_FALSE(IsSelected());

		Test.Click(Tile);
		Test.MoveMouseAway();
		CHECK(IsSelected());

		const FUiRectangle Tiles = Test.RequireItem("ContentBrowser/Tiles");
		Test.ClickAt(FVector2D(Tiles.Right - 20.0f, Tiles.Bottom - 20.0f));
		Test.MoveMouseAway();
		CHECK_FALSE(IsSelected());
	}

	TEST_CASE("While the keyboard is in the browser, Delete, F2 and Ctrl+D leave the selected entities alone")
	{
		FContentBrowserTest Test;
		Test.WritePicture("Wood.png");
		Test.WritePicture("Textures/Grass.png");
		Test.Refresh();
		const int64 PlayerId =
			RunCommand(Test, "Entity.Create", R"({"Name": "Player"})").FindMember("Id")->GetInteger();
		Test.Editor.SetSelection({PlayerId});
		Test.DrawFrames(3);
		SUBCASE("In its tiles")
		{
			Test.Click("ContentBrowser/Tile/Wood.png");
		}
		SUBCASE("In its tree, where no menu is open")
		{
			Test.Click("ContentBrowser/Tree/Content/Textures");
		}

		Test.PressKey(EKey::Delete);
		Test.PressKey(EKey::F2);
		Test.PressKey(EKey::D, {EKey::LeftControl});

		CHECK(Test.Editor.GetScene().FindEntityById(PlayerId) != nullptr);
		CHECK(Test.Editor.GetScene().GetRootEntities().size() == 1);
		CHECK_FALSE(Test.HasItem("Outliner/Rename"));
		// In the outliner the keys are the scene's again.
		Test.Click(std::format("Outliner/{}", PlayerId));
		Test.PressKey(EKey::Delete);
		CHECK(Test.Editor.GetScene().FindEntityById(PlayerId) == nullptr);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("While the keyboard is in the browser, Ctrl+C and Ctrl+V neither copy nor paste entities")
	{
		FTestClipboard Clipboard;
		FContentBrowserTest Test;
		Test.Ui->SetClipboard(&Clipboard);
		Test.WritePicture("Wood.png");
		Test.WritePicture("Textures/Grass.png");
		Test.Refresh();
		const int64 PlayerId =
			RunCommand(Test, "Entity.Create", R"({"Name": "Player"})").FindMember("Id")->GetInteger();
		Test.Editor.SetSelection({PlayerId});
		Test.DrawFrames(3);
		SUBCASE("In its tiles")
		{
			Test.Click("ContentBrowser/Tile/Wood.png");
		}
		SUBCASE("In its tree, where no menu is open")
		{
			Test.Click("ContentBrowser/Tree/Content/Textures");
		}

		Test.PressKey(EKey::C, {EKey::LeftControl});
		CHECK(Clipboard.WriteCount == 0);

		// Entities that wait on the clipboard are not pasted from here either.
		Clipboard.Text = FJsonWriter::Write(FSceneSerializer::SaveEntitiesToJson(Test.Editor.GetScene(), {PlayerId}));
		Test.PressKey(EKey::V, {EKey::LeftControl});
		CHECK(Test.Editor.GetScene().GetRootEntities().size() == 1);

		// In the outliner the keys are the scene's again.
		Test.Click(std::format("Outliner/{}", PlayerId));
		Test.PressKey(EKey::C, {EKey::LeftControl});
		CHECK(Clipboard.WriteCount == 1);
		Test.PressKey(EKey::V, {EKey::LeftControl});
		CHECK(Test.Editor.GetScene().GetRootEntities().size() == 2);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE(
		"Names are shown whole and told apart, whatever is in them, and a long one is cut, with its tooltip whole")
	{
		FContentBrowserTest Test;
		// For Dear ImGui, text after "##" only tells widgets apart, and "###" forgets what came before it.
		for (const char* const Folder : {"A##B/One", "A##C/Two", "a###b/Three", "c###b/Four"})
		{
			std::filesystem::create_directories(Test.Content / Folder);
		}
		Test.WritePicture("AVeryLongNameOfAPictureThatGoesOnAndOn.png");
		Test.Refresh();

		for (const auto& [Folder, Inner] : {std::pair<std::string, std::string>{"A##B", "One"},
				 std::pair<std::string, std::string>{"A##C", "Two"},
				 std::pair<std::string, std::string>{"a###b", "Three"},
				 std::pair<std::string, std::string>{"c###b", "Four"}})
		{
			CAPTURE(Folder);
			Test.DoubleClick("ContentBrowser/Folder/" + Folder);
			CHECK(Test.HasItem(std::format("ContentBrowser/Folder/{}/{}", Folder, Inner)));
			Test.Click("ContentBrowser/Tree/Content");
		}

		// Tiles that the library would know by one identifier would all show that the mouse is on one of them.
		const auto ReadGround = [&Test](const std::string& Tile)
		{
			const FUiRectangle Rectangle = Test.RequireItem(Tile);
			return Test.ReadPicture().GetPixel(
				static_cast<int32>(Rectangle.Left + 2.0f), static_cast<int32>(Rectangle.Bottom - 2.0f));
		};
		Test.MoveMouse(Test.RequireItem("ContentBrowser/Folder/a###b").GetCenter());
		Test.DrawFrames(3);
		CHECK(ReadGround("ContentBrowser/Folder/a###b") != ReadGround("ContentBrowser/Folder/A##B"));
		CHECK(ReadGround("ContentBrowser/Folder/c###b") == ReadGround("ContentBrowser/Folder/A##B"));

		const std::string Long = "ContentBrowser/Tile/AVeryLongNameOfAPictureThatGoesOnAndOn.png";
		Test.MoveMouse(Test.RequireItem(Long).GetCenter());
		Test.DrawFrames(TileRestingFrameCount);
		CHECK(Test.RequireItem(Long + "/Tooltip").GetWidth() > Test.RequireItem(Long).GetWidth() * 2.0f);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A material whose changes are not saved has a mark, which goes once it is saved")
	{
		FContentBrowserTest Test;
		RunCommand(Test, "Asset.CreateMaterial", R"({"Path": "Brick.wwmaterial"})");
		Test.DrawFrames(3);
		const std::string Mark = "ContentBrowser/Tile/Brick.wwmaterial/Unsaved";
		CHECK_FALSE(Test.HasItem(Mark));

		RunCommand(
			Test, "Asset.SetProperty", R"({"Asset": "Brick.wwmaterial", "Property": "Roughness", "Value": 0.25})");
		Test.DrawFrame();
		CHECK(Test.HasItem(Mark));

		RunCommand(Test, "Asset.Save", R"({"Asset": "Brick.wwmaterial"})");
		Test.DrawFrame();
		CHECK_FALSE(Test.HasItem(Mark));
	}

	TEST_CASE("Only the rows of tiles that are in sight are laid out, and the wheel reaches the last")
	{
		FContentBrowserTest Test;
		constexpr int32 FileCount = 300;
		for (int32 Index = 0; Index < FileCount; ++Index)
		{
			Test.WritePicture(std::format("Many/{:03}.png", Index));
		}
		Test.Refresh();
		Test.DoubleClick("ContentBrowser/Folder/Many");
		const std::string First = "ContentBrowser/Tile/Many/000.png";
		const std::string Last = "ContentBrowser/Tile/Many/299.png";
		CHECK(Test.HasItem(First));
		CHECK_FALSE(Test.HasItem(Last));
		// A frame lays out a few rows of the three hundred tiles, those in sight, and no more.
		const int64 Before = Test.Ui->GetStatistics().LaidOutTileCount;
		Test.DrawFrame();
		const int64 LaidOut = Test.Ui->GetStatistics().LaidOutTileCount - Before;
		CHECK(LaidOut > 0);
		CHECK(LaidOut < FileCount / 4);

		Test.MoveMouse(Test.RequireItem("ContentBrowser/Tiles").GetCenter());
		for (int32 Notch = 0; Notch < 100 && !Test.HasItem(Last); ++Notch)
		{
			Test.Input.HandleScroll(FVector2D(0.0, -1.0));
			Test.DrawFrame();
		}

		CHECK(Test.HasItem(Last));
		CHECK_FALSE(Test.HasItem(First));
	}

	TEST_CASE("Another place, and what a search finds, are shown from their first tile, wherever the tiles were")
	{
		FContentBrowserTest Test;
		constexpr int32 FileCount = 300;
		for (int32 Index = 0; Index < FileCount; ++Index)
		{
			Test.WritePicture(std::format("Many/{:03}.png", Index));
			Test.WritePicture(std::format("More/{:03}.png", Index));
		}
		Test.Refresh();
		Test.DoubleClick("ContentBrowser/Folder/Many");
		const std::string Last = "ContentBrowser/Tile/Many/299.png";
		Test.MoveMouse(Test.RequireItem("ContentBrowser/Tiles").GetCenter());
		for (int32 Notch = 0; Notch < 100 && !Test.HasItem(Last); ++Notch)
		{
			Test.Input.HandleScroll(FVector2D(0.0, -1.0));
			Test.DrawFrame();
		}
		REQUIRE(Test.HasItem(Last));

		SUBCASE("Another folder")
		{
			Test.Click("ContentBrowser/Tree/Content/More");
			CHECK(Test.HasItem("ContentBrowser/Tile/More/000.png"));
		}
		SUBCASE("A search, which finds far more files than are in sight")
		{
			Test.Click("ContentBrowser/Search");
			Test.Type("1");
			Test.DrawFrames(2);
			CHECK(Test.HasItem("ContentBrowser/Tile/Many/001.png"));
			CHECK_FALSE(Test.HasItem("ContentBrowser/Tile/Many/291.png"));
		}
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The tiles of another project are shown from their first, also where both are shown from their top")
	{
		FContentBrowserTest Test;
		constexpr int32 FileCount = 300;
		for (int32 Index = 0; Index < FileCount; ++Index)
		{
			Test.WritePicture(std::format("{:03}.png", Index));
		}
		Test.Refresh();
		const std::string Last = "ContentBrowser/Tile/299.png";
		Test.MoveMouse(Test.RequireItem("ContentBrowser/Tiles").GetCenter());
		for (int32 Notch = 0; Notch < 100 && !Test.HasItem(Last); ++Notch)
		{
			Test.Input.HandleScroll(FVector2D(0.0, -1.0));
			Test.DrawFrame();
		}
		REQUIRE(Test.HasItem(Last));

		// Another project, as many files at its top, which are there when it is first shown.
		const FScopedTempDirectory Other;
		std::string Error;
		const std::optional<FProject> Second = FProject::Create(Other.GetPath(), "Second", Error);
		REQUIRE(Second.has_value());
		for (int32 Index = 0; Index < FileCount; ++Index)
		{
			REQUIRE(FImageFile::SavePng(FImage(2, 2, FColor(0, 0, 255, 255)),
				Second->GetContentDirectory() / std::format("{:03}.png", Index),
				Error));
		}
		RunCommand(Test,
			"Project.Open",
			std::format(R"({{"Path": {}}})", WriteTestJson(FJsonValue(FFileHelper::PathToUtf8(Other.GetPath())))));
		Test.DrawFrames(3);

		CHECK(Test.HasItem("ContentBrowser/Tile/000.png"));
		CHECK_FALSE(Test.HasItem(Last));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The tiles are gathered again only when the content is read again, the place changes or the filter does")
	{
		FContentBrowserTest Test;
		Test.WriteOneOfEach();
		Test.Refresh();
		// A search over the whole content, which goes through every file of the project when the tiles are gathered.
		Test.Click("ContentBrowser/Search");
		Test.Type("r");
		const auto CountGatherings = [&Test]()
		{
			return Test.Ui->GetStatistics().TileGatheringCount;
		};

		int64 Before = CountGatherings();
		Test.DrawFrames(10);
		CHECK(CountGatherings() == Before);

		Test.Type("i");
		CHECK(CountGatherings() == Before + 1);
		Before = CountGatherings();
		Test.Click("ContentBrowser/Tree/Content/Models");
		CHECK(CountGatherings() == Before + 1);
		Before = CountGatherings();
		Test.Refresh();
		CHECK(CountGatherings() == Before + 1);
		Before = CountGatherings();
		Test.DrawFrames(10);
		CHECK(CountGatherings() == Before);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A model that is gone while it is opened puts the view at its folder")
	{
		FContentBrowserTest Test;
		Test.WriteSquare("Models/Crate.gltf");
		Test.WritePicture("Models/Wood.png");
		Test.Refresh();
		Test.DoubleClick("ContentBrowser/Folder/Models");
		Test.DoubleClick("ContentBrowser/Tile/Models/Crate.gltf");
		REQUIRE(Test.HasItem("ContentBrowser/Tile/Models/Crate.gltf#Materials/0"));

		// Taken away by another program, while the view holds what was read of it.
		std::filesystem::remove(Test.Content / "Models" / "Crate.gltf");
		Test.Refresh();

		CHECK(Test.HasItem("ContentBrowser/Tile/Models/Wood.png"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tile/Models/Crate.gltf#Materials/0"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Error"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A double click on a row of the tree goes to its folder and opens the row, and another closes it")
	{
		FContentBrowserTest Test;
		Test.WriteOneOfEach();
		Test.Refresh();
		const std::string Row = "ContentBrowser/Tree/Content/Models";
		REQUIRE_FALSE(Test.HasItem(Row + "/Props"));

		Test.DoubleClick(Row);

		CHECK(Test.HasItem("ContentBrowser/Folder/Models/Props"));
		CHECK(Test.HasItem(Row + "/Props"));
		Test.DoubleClick(Row);
		CHECK_FALSE(Test.HasItem(Row + "/Props"));
		CHECK(Test.HasItem("ContentBrowser/Folder/Models/Props"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The tooltip of an asset's tile names it by its whole key, which the end of its path does not")
	{
		FContentBrowserTest Test;
		Test.WriteSquare("Models/Crate.gltf");
		Test.Refresh();
		Test.DoubleClick("ContentBrowser/Folder/Models");
		const std::string Model = "ContentBrowser/Tile/Models/Crate.gltf";
		Test.DoubleClick(Model);
		const auto MeasureTooltip = [&Test](const std::string& Tile)
		{
			Test.MoveMouse(Test.RequireItem(Tile).GetCenter());
			Test.DrawFrames(TileRestingFrameCount);
			return Test.RequireItem(Tile + "/Tooltip").GetWidth();
		};

		// Both keys end in "0", as both paths do; the first is near twice as long as the second.
		const float Mesh = MeasureTooltip(Model + "#Meshes/0/Primitives/0");
		const float Material = MeasureTooltip(Model + "#Materials/0");

		CHECK(Mesh > 1.5f * Material);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The tile of a prefab says that it is a prefab, in a band of a colour of its own")
	{
		FContentBrowserTest Test;
		Test.WriteText("Crate.wwprefab", CratePrefabText);
		std::filesystem::create_directories(Test.Content / "Prefab");
		Test.Refresh();
		const std::string PrefabTile = "ContentBrowser/Tile/Crate.wwprefab";
		const std::string FolderTile = "ContentBrowser/Folder/Prefab";
		const auto MeasureTooltip = [&Test](const std::string& Tile, const char* Part)
		{
			Test.MoveMouse(Test.RequireItem(Tile).GetCenter());
			Test.DrawFrames(TileRestingFrameCount);
			return Test.RequireItem(Tile + Part).GetWidth();
		};

		// Its kind is the word "Prefab", as wide as the name of the folder that is called that.
		const float KindWidth = MeasureTooltip(PrefabTile, "/Tooltip/Kind");
		const float FolderNameWidth = MeasureTooltip(FolderTile, "/Tooltip");
		CHECK(KindWidth == doctest::Approx(FolderNameWidth));

		// The band along the bottom of the square of each tile, a quarter of the way across, beside the word in its
		// middle, where the mouse is not: the eight rows of pixels above the line a square's height below the top of
		// the tile's item, which reaches a little above its square. Of a tile in the folder's colour they would be the
		// same.
		Test.MoveMouseAway();
		const FImage Picture = Test.ReadPicture();
		const auto ReadBandRows = [&Test, &Picture](const std::string& Tile)
		{
			const FUiRectangle Rectangle = Test.RequireItem(Tile);
			const int32 Column = static_cast<int32>(Rectangle.Left + 0.25f * Rectangle.GetWidth());
			const int32 Bottom = static_cast<int32>(Rectangle.Top + Rectangle.GetWidth());
			std::vector<FColor> Rows;
			for (int32 Row = Bottom - 8; Row < Bottom; ++Row)
			{
				Rows.push_back(Picture.GetPixel(Column, Row));
			}
			return Rows;
		};
		CHECK_FALSE(ReadBandRows(PrefabTile) == ReadBandRows(FolderTile));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}
}
