#include "Assets/TestAssets.h"
#include "Core/FileHelper.h"
#include "Editor.h"
#include "Input/Key.h"
#include "Json/JsonValue.h"
#include "Math/Color.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "TestEditorObjects.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "Ui/Panels/TestContentBrowser.h"
#include "Ui/TestEditorUi.h"
#include "Ui/UiRectangle.h"

#include <doctest/doctest.h>

#include <cstddef>
#include <filesystem>
#include <format>
#include <initializer_list>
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
		Test.Refresh();
		const int64 PlayerId =
			RunCommand(Test, "Entity.Create", R"({"Name": "Player"})").FindMember("Id")->GetInteger();
		Test.Editor.SetSelection({PlayerId});
		Test.DrawFrames(3);
		Test.Click("ContentBrowser/Tile/Wood.png");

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
			Test.WriteText(std::format("Many/{:03}.png", Index), "A picture is not read to be shown");
		}
		Test.Refresh();
		Test.DoubleClick("ContentBrowser/Folder/Many");
		const std::string First = "ContentBrowser/Tile/Many/000.png";
		const std::string Last = "ContentBrowser/Tile/Many/299.png";
		CHECK(Test.HasItem(First));
		CHECK_FALSE(Test.HasItem(Last));

		Test.MoveMouse(Test.RequireItem("ContentBrowser/Tiles").GetCenter());
		for (int32 Notch = 0; Notch < 100 && !Test.HasItem(Last); ++Notch)
		{
			Test.Input.HandleScroll(FVector2D(0.0, -1.0));
			Test.DrawFrame();
		}

		CHECK(Test.HasItem(Last));
		CHECK_FALSE(Test.HasItem(First));
	}
}
