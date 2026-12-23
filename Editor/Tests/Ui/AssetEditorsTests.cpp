#include "Assets/Asset.h"
#include "Assets/AssetManager.h"
#include "Assets/EditedAssets.h"
#include "Assets/TestAssets.h"
#include "Assets/TestEditedAssets.h"
#include "Commands/TestAssetCommands.h"
#include "Core/FileHelper.h"
#include "Editor.h"
#include "Input/InputEvent.h"
#include "Input/Key.h"
#include "Input/MouseButton.h"
#include "Json/JsonValue.h"
#include "Math/Color.h"
#include "Math/Vector.h"
#include "Object/GarbageCollector.h"
#include "Object/ObjectGlobals.h"
#include "Object/WeakObjectPtr.h"
#include "Rendering/Image.h"
#include "Rendering/Material.h"
#include "Rendering/TestRendering.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "TestEditorObjects.h"
#include "Ui/EditorUi.h"
#include "Ui/Panels/TestContentBrowser.h"
#include "Ui/TestEditorUi.h"
#include "Ui/UiRectangle.h"
#include "Ui/UiStatistics.h"
#include "Ui/UiText.h"

#include <doctest/doctest.h>

#include <array>
#include <chrono>
#include <filesystem>
#include <format>
#include <initializer_list>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

// The editor of an asset in a tab of its own, as a person uses it: opened with a double click on a tile, looked at,
// changed with the mouse and the keyboard, saved with its button and closed with the button on its tab.

namespace
{
	constexpr std::string_view BrickPath = "Brick.wwmaterial";

	/** The text of a material file that gives its material a Metallic of one. */
	constexpr std::string_view MetalMaterialText =
		R"({"Format": "WhiteWolfMaterial", "Version": 1, "Properties": {"Metallic": 1.0}})";

	/** How many frames are longer than the time within which two presses on one widget are a double click. */
	constexpr int32 DoubleClickPauseFrameCount = 30;

	/** How long the sides of the square of an asset's picture are at most, in pixels, at a scale of one. */
	constexpr float LargestPictureSide = 512.0f;

	/** The tabs of the panels, whose places say where the panels are. */
	constexpr std::array<std::string_view, 5> PanelTabs = {
		"Tab/Viewport",
		"Tab/Outliner",
		"Tab/Details",
		"Tab/Content Browser",
		"Tab/Output Log",
	};

	/** Returns the name of the tab of an asset's editor. */
	std::string TabOf(std::string_view AssetPath)
	{
		return std::format("Tab/{}", AssetPath);
	}

	/** Returns the name of the button on the tab of an asset's editor that closes it. */
	std::string CloseOf(std::string_view AssetPath)
	{
		return std::format("Tab/{}/Close", AssetPath);
	}

	/** Returns the name of what the tab of an asset's editor shows, there while the tab is in front. */
	std::string EditorOf(std::string_view AssetPath)
	{
		return std::format("AssetEditor/{}", AssetPath);
	}

	/** Returns the name of a part of an asset's editor. */
	std::string PartOf(std::string_view AssetPath, std::string_view Part)
	{
		return std::format("AssetEditor/{}/{}", AssetPath, Part);
	}

	/** Returns the name of the widget of a value in an asset's editor, or of a part of it. */
	std::string RowOf(std::string_view AssetPath, std::string_view Property)
	{
		return std::format("AssetEditor/{}/Properties/{}", AssetPath, Property);
	}

	/**
	 * How many frames more than a double click draws a new tab of an asset needs to have its whole width. The tab is
	 * asked for in the frame in which the second press comes up and laid out in the next, and has its whole width only
	 * from the third frame after the one in which it was asked for: the library docks a new window and measures its
	 * tab over frames of their own.
	 */
	constexpr int32 NewTabFrameCount = 2;

	/**
	 * Opens the editor of an asset with a double click on its tile in the Content Browser, where the tile has to be,
	 * and draws the frames that the new tab needs to have its width.
	 */
	void OpenEditor(FEditorUiTest& Test, std::string_view AssetPath)
	{
		Test.DoubleClick(std::format("ContentBrowser/Tile/{}", AssetPath));
		Test.DrawFrames(NewTabFrameCount);
		REQUIRE(Test.HasItem(EditorOf(AssetPath)));
	}

	/**
	 * Moves the mouse into the middle of what the tab of an asset shows, off the tabs and the tiles, which look
	 * different under it.
	 */
	void MoveMouseIntoEditor(FEditorUiTest& Test, std::string_view AssetPath)
	{
		Test.MoveMouse(Test.RequireItem(EditorOf(AssetPath)).GetCenter());
	}

	/** Writes a file of a project's content again as another program would, later than it was written before. */
	void WriteAgain(const FContentBrowserTest& Test, const std::string& File, std::string_view Text)
	{
		const std::filesystem::path Path = Test.Content / FFileHelper::PathFromUtf8(File);
		const std::filesystem::file_time_type Before = std::filesystem::last_write_time(Path);
		Test.WriteText(File, Text);
		std::filesystem::last_write_time(Path, Before + std::chrono::seconds(2));
	}

	/** Draws frames until the editor of an asset shows the asset's picture, which the test expects it to. */
	void DrawUntilPictureIsDrawn(FEditorUiTest& Test, std::string_view AssetPath)
	{
		constexpr int32 MaxFrameCount = 200;
		const std::string Picture = PartOf(AssetPath, "Picture");
		for (int32 Frame = 0; Frame < MaxFrameCount && !Test.HasItem(Picture); ++Frame)
		{
			Test.DrawFrame();
		}
		REQUIRE(Test.HasItem(Picture));
	}

	/**
	 * Returns where the tabs of the panels are, as text: two layouts of the panels are the same where the texts are.
	 */
	std::string DescribePanels(const FEditorUiTest& Test)
	{
		std::string Description;
		for (const std::string_view Name : PanelTabs)
		{
			const std::optional<FUiRectangle> Place = Test.Ui->FindItem(Name);
			Description += Place.has_value()
				? std::format("{}: {} {} {} {}\n", Name, Place->Left, Place->Top, Place->Right, Place->Bottom)
				: std::format("{}: not in sight\n", Name);
		}
		return Description;
	}

	/** Types a number into a field that is otherwise dragged: a click with Ctrl held makes a text field of it. */
	void TypeNumber(FEditorUiTest& Test, const std::string& ItemName, std::string_view Text)
	{
		Test.SetKeyDown(EKey::LeftControl, true);
		Test.Click(ItemName);
		Test.SetKeyDown(EKey::LeftControl, false);
		Test.Type(Text);
		Test.PressKey(EKey::Enter);
	}

	/** Returns what the steps of the history that can be undone are called, the last one first. */
	std::vector<std::string> GetSteps(const FEditorUiTest& Test)
	{
		return Test.Editor.GetHistory().GetUndoStepNames();
	}

	/** Returns the text of a file of the content, which a test expects to be there. */
	std::string ReadContent(const FContentBrowserTest& Test, const std::string& File)
	{
		std::string Text;
		std::string Error;
		const bool bIsRead = FFileHelper::LoadFileToString(Test.Content / FFileHelper::PathFromUtf8(File), Text, Error);
		INFO("Error: ", Error);
		REQUIRE(bIsRead);
		return Text;
	}

	/** Returns a number that a material file of the content saves, or nothing if the file saves no such number. */
	std::optional<double> ReadSavedNumber(
		const FContentBrowserTest& Test, std::string_view File, std::string_view Property)
	{
		const FJsonValue Saved = ParseTestJson(ReadContent(Test, std::string(File)));
		const FJsonValue* const Properties = Saved.FindMember("Properties");
		const FJsonValue* const Number = Properties != nullptr ? Properties->FindMember(Property) : nullptr;
		if (Number == nullptr || !Number->IsNumber())
		{
			return std::nullopt;
		}
		return Number->GetNumber();
	}

	/** Returns how many times the file of the brick material has been read. */
	int32 CountBrickLoads(const FEditorUiTest& Test)
	{
		return CountMessagesBeginningWith(Test.Capture, "LogAssets", "Loaded 'Brick.wwmaterial'");
	}

	/** Returns how many pixels of an item are of a colour that a test of pixels says. */
	template <typename PixelTestType>
	int32 CountPixels(const FEditorUiTest& Test, const std::string& ItemName, PixelTestType IsWanted)
	{
		const FUiRectangle Rectangle = Test.RequireItem(ItemName);
		const FImage Picture = Test.ReadPicture();
		int32 Count = 0;
		for (int32 Y = static_cast<int32>(Rectangle.Top); Y < static_cast<int32>(Rectangle.Bottom); ++Y)
		{
			for (int32 X = static_cast<int32>(Rectangle.Left); X < static_cast<int32>(Rectangle.Right); ++X)
			{
				Count += IsWanted(Picture.GetPixel(X, Y)) ? 1 : 0;
			}
		}
		return Count;
	}

	// The colours that errors and warnings are written in: a red, and a yellow.

	bool IsRed(FColor Pixel)
	{
		return Pixel.R > 200 && Pixel.G < 130 && Pixel.B < 130;
	}

	bool IsYellow(FColor Pixel)
	{
		return Pixel.R > 200 && Pixel.G > 160 && Pixel.B < 110;
	}

	/** Returns true if a colour is mostly red, as a red ball is on the stage of the pictures of assets. */
	bool IsReddish(FColor Pixel)
	{
		return Pixel.R > 2 * Pixel.G && Pixel.R > 2 * Pixel.B;
	}

	/** Returns the colour in the middle of an item. */
	FColor ReadMiddleOf(const FEditorUiTest& Test, const std::string& ItemName)
	{
		const FVector2D Middle = Test.RequireItem(ItemName).GetCenter();
		return Test.ReadPicture().GetPixel(static_cast<int32>(Middle.x), static_cast<int32>(Middle.y));
	}

	/**
	 * Returns how bright an item is drawn as a whole, the channels of all its pixels added up, with the mouse in the
	 * middle of what the tab of an asset shows: two looks of a button are the same where the numbers are.
	 */
	int64 MeasureBrightness(FEditorUiTest& Test, std::string_view AssetPath, const std::string& ItemName)
	{
		MoveMouseIntoEditor(Test, AssetPath);
		const FUiRectangle Rectangle = Test.RequireItem(ItemName);
		const FImage Picture = Test.ReadPicture();
		int64 Brightness = 0;
		for (int32 Y = static_cast<int32>(Rectangle.Top); Y < static_cast<int32>(Rectangle.Bottom); ++Y)
		{
			for (int32 X = static_cast<int32>(Rectangle.Left); X < static_cast<int32>(Rectangle.Right); ++X)
			{
				const FColor Pixel = Picture.GetPixel(X, Y);
				Brightness += Pixel.R + Pixel.G + Pixel.B;
			}
		}
		return Brightness;
	}

	/** Returns how many times the file of the shapes that the engine has built in has been made. */
	int32 CountShapeLoads(const FEditorUiTest& Test)
	{
		return CountMessagesBeginningWith(Test.Capture, "LogAssets", "Loaded 'Engine/Shapes'");
	}

	/** A project with a material file, Brick, which nothing uses, and the Content Browser showing its tile. */
	struct FBrickTest : FContentBrowserTest
	{
		FBrickTest()
		{
			WriteText(std::string(BrickPath), EmptyMaterialText);
			Refresh();
		}

		/** Returns the material, loading its file if nothing has. */
		WMaterial& GetBrick() const
		{
			return LoadTestMaterial(BrickPath);
		}
	};
}

TEST_SUITE("FAssetEditors")
{
	TEST_CASE("A double click on the tile of an asset opens its editor in a tab beside the viewport's, in front")
	{
		FBrickTest Test;
		const std::string Panels = DescribePanels(Test);
		REQUIRE(Test.HasItem("Viewport"));
		REQUIRE_FALSE(Test.HasItem(TabOf(BrickPath)));

		Test.DoubleClick("ContentBrowser/Tile/Brick.wwmaterial");

		// In the row of the viewport's tab, after it, and shown in its place.
		const FUiRectangle Tab = Test.RequireItem(TabOf(BrickPath));
		const FUiRectangle ViewportTab = Test.RequireItem("Tab/Viewport");
		CHECK(Tab.Top == ViewportTab.Top);
		CHECK(Tab.Left >= ViewportTab.Right);
		CHECK(Test.HasItem(EditorOf(BrickPath)));
		CHECK_FALSE(Test.HasItem("Viewport"));
		// What the tab shows begins at the row of tabs, and every panel is where it was.
		CHECK(Test.RequireItem(EditorOf(BrickPath)).Top == ViewportTab.Top);
		CHECK(DescribePanels(Test) == Panels);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A single click on the tile of an asset opens nothing")
	{
		FBrickTest Test;

		Test.Click("ContentBrowser/Tile/Brick.wwmaterial");
		Test.DrawFrames(DoubleClickPauseFrameCount);

		CHECK_FALSE(Test.HasItem(TabOf(BrickPath)));
		CHECK(Test.HasItem("Viewport"));
	}

	TEST_CASE("A tile pressed again soon after a click and dragged to the viewport is placed there, and opens no tab")
	{
		FContentBrowserTest Test;
		ShowShapes(Test);
		const std::string CubePath = "Engine/Shapes#Cube";
		Test.DrawFrames(DoubleClickPauseFrameCount);
		const FVector2D Tile = Test.RequireItem(std::format("ContentBrowser/Tile/{}", CubePath)).GetCenter();
		const FVector2D Viewport = Test.RequireItem("Viewport").GetCenter();

		// The second press comes where the first did and within the time of a double click, and drags the tile on to
		// the viewport, as a hand does that clicked a tile to look at it and then moves it.
		Test.ClickAt(Tile);
		Test.HoldDragBetween(Tile, Viewport);
		Test.ReleaseMouseButton();

		CHECK(GetSteps(Test) == std::vector<std::string>{"Place Cube"});
		CHECK_FALSE(Test.HasItem(TabOf(CubePath)));
		CHECK(Test.HasItem("Viewport"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The second press of a double click on a tile that Escape gives up before it comes up opens nothing")
	{
		FBrickTest Test;
		Test.DrawFrames(DoubleClickPauseFrameCount);
		const FVector2D Tile = Test.RequireItem("ContentBrowser/Tile/Brick.wwmaterial").GetCenter();
		Test.ClickAt(Tile);
		Test.MoveMouse(Tile);
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		Test.DrawFrame();

		// Escape lets go of the tile that the press holds, and the button comes up after that.
		Test.PressKey(EKey::Escape);
		Test.ReleaseMouseButton();
		Test.DrawFrames(3);

		CHECK_FALSE(Test.HasItem(TabOf(BrickPath)));
		CHECK(Test.HasItem("Viewport"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A double click on the tile of a scene opens the scene, and no tab")
	{
		FBrickTest Test;
		RunCommand(Test, "Scene.Save", R"({"Path": "Level.wwscene"})");
		RunCommand(Test, "Scene.New");
		Test.Refresh();

		Test.DoubleClick("ContentBrowser/Tile/Level.wwscene");
		Test.DrawFrames(3);

		CHECK(Test.Editor.GetScenePath().filename() == "Level.wwscene");
		CHECK_FALSE(Test.HasItem(TabOf("Level.wwscene")));
		CHECK(Test.HasItem("Viewport"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A double click on the tile of a prefab opens its editor, with its picture and nothing to change or save")
	{
		FBrickTest Test;
		Test.WriteText("Prefabs/Crate.wwprefab", CratePrefabText);
		// A folder called as the class's label is, whose name the tooltip of its tile shows in the same letters.
		std::filesystem::create_directories(Test.Content / "Prefab");
		Test.Refresh();
		const std::filesystem::path ScenePath = Test.Editor.GetScenePath();
		const std::string CratePath = "Prefabs/Crate.wwprefab";
		Test.DoubleClick("ContentBrowser/Folder/Prefabs");

		OpenEditor(Test, CratePath);
		DrawUntilPictureIsDrawn(Test, CratePath);

		// It says what the asset is, a Prefab, and its path, and shows the copy of its tree, which is not the colour of
		// the tab around it; a prefab has no values, and nothing to save.
		const FUiRectangle Kind = Test.RequireItem(PartOf(CratePath, "Class"));
		CHECK(Test.HasItem(PartOf(CratePath, "Path")));
		const FUiRectangle Square = Test.RequireItem(PartOf(CratePath, "Picture"));
		CHECK(Square.Top > Kind.Bottom);
		CHECK(Square.GetWidth() == doctest::Approx(LargestPictureSide));
		const FImage Picture = Test.ReadPicture();
		CHECK(Picture.GetPixel(static_cast<int32>(Square.GetCenter().x), static_cast<int32>(Square.GetCenter().y)) !=
			Picture.GetPixel(static_cast<int32>(Square.Left) - 3, static_cast<int32>(Square.GetCenter().y)));
		CHECK_FALSE(Test.HasItem(RowOf(CratePath, "Dependencies")));
		CHECK_FALSE(Test.HasItem(PartOf(CratePath, "Save")));
		CHECK_FALSE(Test.HasItem(PartOf(CratePath, "ReadOnly")));
		CHECK_FALSE(Test.HasItem(PartOf(CratePath, "Error")));
		// Opening it opens no scene.
		CHECK(Test.Editor.GetScenePath() == ScenePath);

		// The kind is the label of WPrefab, as wide as the name of the folder that is called that.
		Test.Click("ContentBrowser/Tree/Content");
		const std::string FolderTile = "ContentBrowser/Folder/Prefab";
		Test.MoveMouse(Test.RequireItem(FolderTile).GetCenter());
		Test.DrawFrames(TileRestingFrameCount);
		CHECK(FUiText::MakeClassLabel("WPrefab") == "Prefab");
		CHECK(Kind.GetWidth() == doctest::Approx(Test.RequireItem(FolderTile + "/Tooltip").GetWidth()));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The editor of a prefab that shows nothing says so where its picture would be, and is no error")
	{
		FBrickTest Test;
		Test.WriteText("Lamp.wwprefab", R"({"Format": "WhiteWolfPrefab", "Version": 2, "Entities": [
			{"Id": 1, "Properties": {"Name": "Lamp"}, "Components": [{"Id": 2, "Class": "WPointLightComponent"}]}]})");
		Test.Refresh();
		const std::string LampPath = "Lamp.wwprefab";

		OpenEditor(Test, LampPath);
		const std::string NothingToShow = PartOf(LampPath, "NothingToShow");
		constexpr int32 MaxFrameCount = 200;
		for (int32 Frame = 0; Frame < MaxFrameCount && !Test.HasItem(NothingToShow); ++Frame)
		{
			Test.DrawFrame();
		}

		CHECK(Test.HasItem(NothingToShow));
		CHECK_FALSE(Test.HasItem(PartOf(LampPath, "Unreadable")));
		CHECK_FALSE(Test.HasItem(PartOf(LampPath, "Picture")));
		CHECK_FALSE(Test.HasItem(PartOf(LampPath, "Error")));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The editor of a prefab that shows nothing says so in the colour of what is disabled")
	{
		FBrickTest Test;
		Test.WriteText("Lamp.wwprefab", R"({"Format": "WhiteWolfPrefab", "Version": 2, "Entities": [
			{"Id": 1, "Properties": {"Name": "Lamp"}, "Components": [{"Id": 2, "Class": "WPointLightComponent"}]}]})");
		Test.Refresh();
		const std::string LampPath = "Lamp.wwprefab";
		OpenEditor(Test, LampPath);
		// Off the tile, whose tooltip would come up over the tab.
		MoveMouseIntoEditor(Test, LampPath);
		const std::string NothingToShow = PartOf(LampPath, "NothingToShow");
		constexpr int32 MaxFrameCount = 200;
		for (int32 Frame = 0; Frame < MaxFrameCount && !Test.HasItem(NothingToShow); ++Frame)
		{
			Test.DrawFrame();
		}
		REQUIRE(Test.HasItem(NothingToShow));

		// The path of the asset is written in the colour of what is disabled, and what the asset is in that of text.
		const FColor DisabledColor = ReadTextColor(Test, PartOf(LampPath, "Path"));
		REQUIRE_FALSE(IsWithinOne(DisabledColor, ReadTextColor(Test, PartOf(LampPath, "Class"))));
		CHECK(IsWithinOne(ReadTextColor(Test, NothingToShow), DisabledColor));
	}

	TEST_CASE("An asset has one tab, which comes in front when the asset is opened again")
	{
		FBrickTest Test;
		OpenEditor(Test, BrickPath);
		const FUiRectangle Tab = Test.RequireItem(TabOf(BrickPath));
		const FUiRectangle Heading = Test.RequireItem(PartOf(BrickPath, "Class"));
		Test.Click("Tab/Viewport");
		REQUIRE(Test.HasItem("Viewport"));
		REQUIRE_FALSE(Test.HasItem(EditorOf(BrickPath)));
		REQUIRE(Test.HasItem(TabOf(BrickPath)));

		Test.DoubleClick("ContentBrowser/Tile/Brick.wwmaterial");

		// The same tab, with what it shows laid out once.
		CHECK(Test.HasItem(EditorOf(BrickPath)));
		CHECK_FALSE(Test.HasItem("Viewport"));
		CHECK(Test.RequireItem(TabOf(BrickPath)) == Tab);
		CHECK(Test.RequireItem(PartOf(BrickPath, "Class")) == Heading);

		// It came in front once, and the user puts another tab in front of it as before.
		Test.Click("Tab/Viewport");
		CHECK(Test.HasItem("Viewport"));
		CHECK_FALSE(Test.HasItem(EditorOf(BrickPath)));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Each asset that is opened has a tab of its own, and the one opened last is in front")
	{
		FBrickTest Test;
		Test.WritePicture("Wood.png");
		Test.Refresh();
		OpenEditor(Test, BrickPath);

		OpenEditor(Test, "Wood.png");

		const FUiRectangle BrickTab = Test.RequireItem(TabOf(BrickPath));
		const FUiRectangle WoodTab = Test.RequireItem(TabOf("Wood.png"));
		CHECK(WoodTab.Top == BrickTab.Top);
		CHECK(WoodTab.Left >= BrickTab.Right);
		CHECK_FALSE(Test.HasItem(EditorOf(BrickPath)));

		// A click on a tab shows what it is the tab of.
		Test.Click(TabOf(BrickPath));
		CHECK(Test.HasItem(EditorOf(BrickPath)));
		CHECK_FALSE(Test.HasItem(EditorOf("Wood.png")));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The editor of a picture shows the picture enlarged to a square below its heading, and no values")
	{
		FBrickTest Test;
		Test.WritePicture("Wood.png");
		Test.Refresh();

		OpenEditor(Test, "Wood.png");
		DrawUntilPictureIsDrawn(Test, "Wood.png");

		// Red all over: the picture of two by two pixels is enlarged to its square.
		const FUiRectangle Editor = Test.RequireItem(EditorOf("Wood.png"));
		const FUiRectangle Square = Test.RequireItem(PartOf("Wood.png", "Picture"));
		const FImage Picture = Test.ReadPicture();
		const FColor Red(255, 0, 0, 255);
		const int32 Middle = static_cast<int32>(Square.GetCenter().y);
		CHECK(Picture.GetPixel(static_cast<int32>(Square.GetCenter().x), Middle) == Red);
		CHECK(Picture.GetPixel(static_cast<int32>(Square.Left) + 2, Middle) == Red);
		CHECK(Picture.GetPixel(static_cast<int32>(Square.Right) - 3, Middle) == Red);
		// Below the heading, and as large as a picture is shown at most, which the tab has the room for on this
		// surface.
		CHECK(Square.GetWidth() == doctest::Approx(LargestPictureSide));
		CHECK(Square.GetHeight() == doctest::Approx(LargestPictureSide));
		const FUiRectangle Kind = Test.RequireItem(PartOf("Wood.png", "Class"));
		CHECK(Square.Top > Kind.Bottom);
		CHECK(Square.Bottom <= Editor.Bottom);
		// The heading says what the asset is, and after that its path.
		const FUiRectangle Path = Test.RequireItem(PartOf("Wood.png", "Path"));
		CHECK(Path.Left > Kind.Right);
		CHECK(Path.Top == Kind.Top);

		// A picture has nothing that is saved with it, and nothing to save.
		CHECK_FALSE(Test.HasItem(PartOf("Wood.png", "Save")));
		CHECK_FALSE(Test.HasItem(PartOf("Wood.png", "ReadOnly")));
		CHECK_FALSE(Test.HasItem(PartOf("Wood.png", "Error")));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("An environment and a shape that the engine has built in have editors with their pictures")
	{
		FBrickTest Test;
		Test.WriteEnvironment("Sky.hdr");
		Test.Refresh();

		OpenEditor(Test, "Sky.hdr");
		DrawUntilPictureIsDrawn(Test, "Sky.hdr");
		CHECK_FALSE(Test.HasItem(PartOf("Sky.hdr", "Save")));
		// The environment is twice as wide as it is high and lies across the middle of its square, which is filled
		// above and below it in a colour of its own, not in that of the tab around it.
		const FUiRectangle Square = Test.RequireItem(PartOf("Sky.hdr", "Picture"));
		const FImage Picture = Test.ReadPicture();
		const int32 NearTop = static_cast<int32>(Square.Top) + 2;
		CHECK(Picture.GetPixel(static_cast<int32>(Square.GetCenter().x), NearTop) !=
			Picture.GetPixel(static_cast<int32>(Square.Left) - 3, NearTop));
		CHECK(Picture.GetPixel(static_cast<int32>(Square.GetCenter().x), NearTop) !=
			Picture.GetPixel(static_cast<int32>(Square.GetCenter().x), static_cast<int32>(Square.GetCenter().y)));

		ShowShapes(Test);
		OpenEditor(Test, "Engine/Shapes#Cube");
		DrawUntilPictureIsDrawn(Test, "Engine/Shapes#Cube");
		CHECK_FALSE(Test.HasItem(PartOf("Engine/Shapes#Cube", "Save")));
		CHECK_FALSE(Test.HasItem(PartOf("Engine/Shapes#Cube", "ReadOnly")));
		// The tab of an asset of a file of several is named by the asset's path too.
		CHECK(Test.HasItem(TabOf("Engine/Shapes#Cube")));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A double click on a sound's tile opens its editor, with its waveform and nothing to change or save")
	{
		FBrickTest Test;
		Test.WriteLoudSound("Loud.wav");
		Test.Refresh();

		OpenEditor(Test, "Loud.wav");
		DrawUntilPictureIsDrawn(Test, "Loud.wav");

		// The loud sound fills its waveform, which is twice as wide as it is high and lies across the middle of its
		// square, filled above and below it in a colour of its own.
		const FUiRectangle Square = Test.RequireItem(PartOf("Loud.wav", "Picture"));
		const FImage Picture = Test.ReadPicture();
		const int32 CenterX = static_cast<int32>(Square.GetCenter().x);
		const FColor Wave = Picture.GetPixel(CenterX, static_cast<int32>(Square.GetCenter().y));
		CHECK(Wave.R + Wave.G + Wave.B > 600);
		CHECK(Picture.GetPixel(static_cast<int32>(Square.Left) + 2, static_cast<int32>(Square.GetCenter().y)) == Wave);
		CHECK(Picture.GetPixel(CenterX, static_cast<int32>(Square.Top) + 2) != Wave);
		CHECK(Picture.GetPixel(CenterX, static_cast<int32>(Square.Bottom) - 3) != Wave);
		// A sound has nothing that is saved with it, and nothing to save.
		CHECK_FALSE(Test.HasItem(PartOf("Loud.wav", "Save")));
		CHECK_FALSE(Test.HasItem(PartOf("Loud.wav", "ReadOnly")));
		CHECK_FALSE(Test.HasItem(PartOf("Loud.wav", "Error")));
		CHECK(Test.HasItem(PartOf("Loud.wav", "Class")));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Without a project, a built-in shape has its editor, with a picture as large as the tab has room for")
	{
		FEditorUiTest Test;
		ShowShapes(Test);

		OpenEditor(Test, "Engine/Shapes#Sphere");
		DrawUntilPictureIsDrawn(Test, "Engine/Shapes#Sphere");

		// On this surface the tab is lower than the largest that a picture is shown: the square ends where the tab
		// does.
		const FUiRectangle Editor = Test.RequireItem(EditorOf("Engine/Shapes#Sphere"));
		const FUiRectangle Square = Test.RequireItem(PartOf("Engine/Shapes#Sphere", "Picture"));
		CHECK(Square.GetWidth() == doctest::Approx(Square.GetHeight()));
		CHECK(Square.GetHeight() < LargestPictureSide);
		CHECK(Square.GetHeight() > 100.0f);
		CHECK(Square.Bottom <= Editor.Bottom);
		CHECK(Square.Bottom > Editor.Bottom - 20.0f);
		CHECK_FALSE(Test.HasItem(PartOf("Engine/Shapes#Sphere", "Error")));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A material file has its values beside its picture, and a number that is dragged is one step")
	{
		FBrickTest Test;
		OpenEditor(Test, BrickPath);
		DrawUntilPictureIsDrawn(Test, BrickPath);
		for (const std::string_view Property : {"BaseColor",
				 "Metallic",
				 "Roughness",
				 "EmissiveColor",
				 "BaseColorTexture/Choose",
				 "MetallicRoughnessTexture/Choose",
				 "NormalTexture/Choose",
				 "NormalScale",
				 "EmissiveTexture/Choose",
				 "OcclusionTexture/Choose",
				 "OcclusionStrength"})
		{
			CAPTURE(std::string(Property));
			CHECK(Test.HasItem(RowOf(BrickPath, Property)));
		}
		// The tab is wider than it is high: the values are to the right of the picture, which has half of the tab's
		// width at most, though the tab is high enough for a larger one.
		const FUiRectangle Square = Test.RequireItem(PartOf(BrickPath, "Picture"));
		const FUiRectangle Editor = Test.RequireItem(EditorOf(BrickPath));
		CHECK(Test.RequireItem(RowOf(BrickPath, "Metallic")).Left > Square.Right);
		CHECK(Test.RequireItem(RowOf(BrickPath, "Metallic")).Top < Square.Bottom);
		CHECK(Square.GetWidth() <= Editor.GetWidth() * 0.5f);
		CHECK(Editor.Bottom - Square.Top > Editor.GetWidth() * 0.5f);
		CHECK_FALSE(Test.HasItem(PartOf(BrickPath, "Unsaved")));
		CHECK_FALSE(Test.HasItem(PartOf(BrickPath, "ReadOnly")));
		const std::string FileText = ReadContent(Test, std::string(BrickPath));

		Test.DragBy(RowOf(BrickPath, "Roughness"), FVector2D(60.0, 0.0));

		const float Dragged = Test.GetBrick().Roughness;
		CHECK(Dragged > 0.5f);
		CHECK_FALSE(Test.Editor.IsStepOpen());
		CHECK(GetSteps(Test) == std::vector<std::string>{"Set Roughness"});
		CHECK(Test.HasItem(PartOf(BrickPath, "Unsaved")));
		CHECK(ReadContent(Test, std::string(BrickPath)) == FileText);

		// Undone, the material is what its file says, and nothing says otherwise.
		Test.PressKey(EKey::Z, {EKey::LeftControl});
		CHECK(Test.GetBrick().Roughness == 0.5f);
		CHECK_FALSE(Test.HasItem(PartOf(BrickPath, "Unsaved")));
		Test.PressKey(EKey::Y, {EKey::LeftControl});
		CHECK(Test.GetBrick().Roughness == Dragged);
		CHECK(Test.HasItem(PartOf(BrickPath, "Unsaved")));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("In a tab that is higher than it is wide, the values of a material are below its picture")
	{
		FBrickTest Test;
		OpenEditor(Test, BrickPath);
		// The edge between the tab and the panels on its right, dragged far to the left.
		const FUiRectangle Wide = Test.RequireItem(EditorOf(BrickPath));
		const FVector2D Edge(Wide.Right + 1.0, Wide.GetCenter().y);
		Test.DragBetween(Edge, Edge - FVector2D(Wide.GetWidth() - 300.0, 0.0));
		const FUiRectangle Narrow = Test.RequireItem(EditorOf(BrickPath));
		REQUIRE(Narrow.GetWidth() < Narrow.GetHeight());
		REQUIRE(Narrow.GetWidth() < LargestPictureSide);

		DrawUntilPictureIsDrawn(Test, BrickPath);

		// The picture is as wide as the tab has room for, and the values begin below it.
		const FUiRectangle Square = Test.RequireItem(PartOf(BrickPath, "Picture"));
		CHECK(Test.RequireItem(RowOf(BrickPath, "Metallic")).Top >= Square.Bottom);
		CHECK(Square.GetWidth() == doctest::Approx(Square.GetHeight()));
		CHECK(Square.Right <= Narrow.Right);
		CHECK(Square.Right > Narrow.Right - 30.0f);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A number typed into a value of a material's editor is given to the material")
	{
		FBrickTest Test;
		OpenEditor(Test, BrickPath);

		TypeNumber(Test, RowOf(BrickPath, "Metallic"), "1");

		CHECK(Test.GetBrick().Metallic == 1.0f);
		CHECK(GetSteps(Test) == std::vector<std::string>{"Set Metallic"});
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The arrow beside a changed value of a material's editor puts back what a new material has")
	{
		FBrickTest Test;
		RunCommand(Test, "Asset.SetProperty", R"({"Asset": "Brick.wwmaterial", "Property": "Metallic", "Value": 1})");
		OpenEditor(Test, BrickPath);
		// A value that is what a new material has shows no arrow.
		REQUIRE_FALSE(Test.HasItem(RowOf(BrickPath, "Roughness/Reset")));

		Test.Click(RowOf(BrickPath, "Metallic/Reset"));

		CHECK(Test.GetBrick().Metallic == 0.0f);
		CHECK(GetSteps(Test).front() == "Reset Metallic");
		CHECK_FALSE(Test.HasItem(RowOf(BrickPath, "Metallic/Reset")));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The Save of a material's editor writes its file and nothing else, and only what is not saved")
	{
		FBrickTest Test;
		RunCommand(Test, "Entity.Create", R"({"Name": "Dragon"})");
		OpenEditor(Test, BrickPath);
		const std::string FileText = ReadContent(Test, std::string(BrickPath));
		const std::filesystem::path File = Test.Content / "Brick.wwmaterial";
		const std::filesystem::file_time_type WrittenBefore = std::filesystem::last_write_time(File);

		// With nothing to save, the button writes nothing.
		const std::string Save = PartOf(BrickPath, "Save");
		Test.Click(Save);
		CHECK(std::filesystem::last_write_time(File) == WrittenBefore);
		CHECK(ReadContent(Test, std::string(BrickPath)) == FileText);
		CHECK(Test.Editor.GetEditedAssets().GetUnsaved().empty());

		TypeNumber(Test, RowOf(BrickPath, "Metallic"), "1");
		REQUIRE(Test.HasItem(PartOf(BrickPath, "Unsaved")));
		const std::vector<std::string> Steps = GetSteps(Test);
		Test.Click(Save);

		CHECK(ReadSavedNumber(Test, BrickPath, "Metallic") == 1.0);
		CHECK_FALSE(Test.HasItem(PartOf(BrickPath, "Unsaved")));
		CHECK(Test.Editor.GetEditedAssets().GetUnsaved().empty());
		// Saving is no step of the history, and the scene, which has no file, is not asked about.
		CHECK(GetSteps(Test) == Steps);
		CHECK_FALSE(Test.HasItem("SaveScene/Path"));
		CHECK_FALSE(Test.HasItem("NotSaved/Close"));
		CHECK(Test.Editor.GetScenePath().empty());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A click on Save while a first number of a material is typed gives the number, and saves it")
	{
		FBrickTest Test;
		OpenEditor(Test, BrickPath);
		Test.SetKeyDown(EKey::LeftControl, true);
		Test.Click(RowOf(BrickPath, "Metallic"));
		Test.SetKeyDown(EKey::LeftControl, false);
		Test.Type("1");
		// What is typed is given once the field is left: nothing is changed yet, and nothing waits to be saved.
		REQUIRE(Test.GetBrick().Metallic == 0.0f);
		REQUIRE(Test.Editor.GetEditedAssets().GetUnsaved().empty());

		// The press on the button ends the typing, and the rows below it give the number in the frame of the press.
		Test.Click(PartOf(BrickPath, "Save"));

		CHECK(Test.GetBrick().Metallic == 1.0f);
		CHECK(GetSteps(Test) == std::vector<std::string>{"Set Metallic"});
		CHECK(ReadSavedNumber(Test, BrickPath, "Metallic") == 1.0);
		CHECK(Test.Editor.GetEditedAssets().GetUnsaved().empty());
		CHECK_FALSE(Test.HasItem(PartOf(BrickPath, "Unsaved")));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A material whose file cannot be written says why in a window, and closing the window saves nothing")
	{
		FBrickTest Test;
		RunCommand(Test, "Entity.Create", R"({"Name": "Dragon"})");
		OpenEditor(Test, BrickPath);
		TypeNumber(Test, RowOf(BrickPath, "Metallic"), "1");
		// A folder with something in it has taken the place of the file.
		const std::filesystem::path File = Test.Content / "Brick.wwmaterial";
		std::filesystem::remove(File);
		std::filesystem::create_directories(File / "Inside");

		Test.Click(PartOf(BrickPath, "Save"));

		REQUIRE(Test.HasItem("NotSaved/Close"));
		CHECK(Test.Editor.GetEditedAssets().GetUnsaved() == std::vector<std::string>{std::string(BrickPath)});
		// The command that failed is in the log, once.
		CHECK(CountLoggedProblems(Test.Capture) == 1);

		// Ctrl+S goes on to the scene once this window is closed. The tab's button saves its material alone.
		Test.Click("NotSaved/Close");
		Test.DrawFrames(3);
		CHECK_FALSE(Test.HasItem("NotSaved/Close"));
		CHECK_FALSE(Test.HasItem("SaveScene/Path"));
		CHECK(Test.HasItem(PartOf(BrickPath, "Unsaved")));
		CHECK(Test.GetBrick().Metallic == 1.0f);
		CHECK(CountLoggedProblems(Test.Capture) == 1);
	}

	TEST_CASE("The window of a failed Save goes on to the scene after Ctrl+S, and to nothing after the tab's Save")
	{
		FBrickTest Test;
		RunCommand(Test, "Entity.Create", R"({"Name": "Dragon"})");
		OpenEditor(Test, BrickPath);
		TypeNumber(Test, RowOf(BrickPath, "Metallic"), "1");
		const std::filesystem::path File = Test.Content / "Brick.wwmaterial";
		std::filesystem::remove(File);
		std::filesystem::create_directories(File / "Inside");
		Test.Click(PartOf(BrickPath, "Save"));
		REQUIRE(Test.HasItem("NotSaved/Close"));
		Test.Click("NotSaved/Close");
		REQUIRE_FALSE(Test.HasItem("SaveScene/Path"));

		Test.PressKey(EKey::S, {EKey::LeftControl});
		REQUIRE(Test.HasItem("NotSaved/Close"));
		Test.Click("NotSaved/Close");
		Test.DrawFrame();

		// The scene has no file yet, so the user is asked for one.
		CHECK(Test.HasItem("SaveScene/Path"));

		// The tab's Save after that still saves its material alone.
		Test.Click("SaveScene/Cancel");
		REQUIRE_FALSE(Test.HasItem("SaveScene/Path"));
		Test.Click(PartOf(BrickPath, "Save"));
		REQUIRE(Test.HasItem("NotSaved/Close"));
		Test.Click("NotSaved/Close");
		Test.DrawFrames(3);
		CHECK_FALSE(Test.HasItem("NotSaved/Close"));
		CHECK_FALSE(Test.HasItem("SaveScene/Path"));
		// The three Saves that failed, each once.
		CHECK(CountLoggedProblems(Test.Capture) == 3);
	}

	TEST_CASE("A material of a model shows its values in its editor, which cannot be changed there, and says so")
	{
		FBrickTest Test;
		Test.WriteSquare("Models/Crate.gltf");
		Test.Refresh();
		Test.DoubleClick("ContentBrowser/Folder/Models");
		Test.DoubleClick("ContentBrowser/Tile/Models/Crate.gltf");
		const std::string Path = "Models/Crate.gltf#Materials/0";

		OpenEditor(Test, Path);

		CHECK(Test.HasItem(PartOf(Path, "ReadOnly")));
		CHECK_FALSE(Test.HasItem(PartOf(Path, "Save")));
		REQUIRE(Test.HasItem(RowOf(Path, "Roughness")));
		CHECK_FALSE(Test.HasItem(RowOf(Path, "Roughness/Reset")));
		const WMaterial& Material = LoadTestMaterial(Path);
		const float Roughness = Material.Roughness;

		Test.DragBy(RowOf(Path, "Roughness"), FVector2D(60.0, 0.0));

		CHECK(Material.Roughness == Roughness);
		CHECK(GetSteps(Test).empty());
		CHECK(Test.Editor.GetEditedAssets().GetUnsaved().empty());

		// While a game plays, the editor says what it said before, and not that the values wait for the game to stop:
		// they are not changed after it either.
		RunCommand(Test, "Play.Start");
		Test.DrawFrames(3);
		CHECK(Test.HasItem(PartOf(Path, "ReadOnly")));
		CHECK_FALSE(Test.HasItem(PartOf(Path, "Playing")));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("While a game plays, a material's editor changes nothing, saves nothing, logs nothing, and says why")
	{
		FBrickTest Test;
		OpenEditor(Test, BrickPath);
		const std::string Save = PartOf(BrickPath, "Save");
		RunCommand(Test, "Asset.SetProperty", R"({"Asset": "Brick.wwmaterial", "Property": "Metallic", "Value": 1})");
		const int64 LookBeforeGame = MeasureBrightness(Test, BrickPath, Save);
		const std::string FileText = ReadContent(Test, std::string(BrickPath));
		RunCommand(Test, "Play.Start");
		Test.DrawFrames(3);
		REQUIRE(Test.HasItem(PartOf(BrickPath, "Playing")));
		CHECK(Test.HasItem(PartOf(BrickPath, "Unsaved")));
		// The change is not saved, and the button cannot be pressed, and looks it.
		CHECK(MeasureBrightness(Test, BrickPath, Save) != LookBeforeGame);

		Test.DragBy(RowOf(BrickPath, "Roughness"), FVector2D(60.0, 0.0));
		Test.Click(Save);

		CHECK(Test.GetBrick().Roughness == 0.5f);
		CHECK(ReadContent(Test, std::string(BrickPath)) == FileText);
		CHECK(Test.Editor.IsPlaying());
		CHECK(CountLoggedProblems(Test.Capture) == 0);

		// Once the game has stopped, the editor changes and saves as before.
		RunCommand(Test, "Play.Stop");
		Test.DrawFrames(DoubleClickPauseFrameCount);
		CHECK_FALSE(Test.HasItem(PartOf(BrickPath, "Playing")));
		CHECK(MeasureBrightness(Test, BrickPath, Save) == LookBeforeGame);
		Test.DragBy(RowOf(BrickPath, "Roughness"), FVector2D(60.0, 0.0));
		CHECK(Test.GetBrick().Roughness > 0.5f);
		Test.Click(Save);
		CHECK(ReadContent(Test, std::string(BrickPath)) != FileText);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The Save of a material's editor that is pressed in the frame before a game begins saves nothing")
	{
		FBrickTest Test;
		OpenEditor(Test, BrickPath);
		TypeNumber(Test, RowOf(BrickPath, "Metallic"), "1");
		const std::string FileText = ReadContent(Test, std::string(BrickPath));

		// The button is let go of in one frame, which asks the menu bar to save, and an agent begins a game before the
		// next frame, in which the menu bar would.
		Test.MoveMouse(Test.RequireItem(PartOf(BrickPath, "Save")).GetCenter());
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
		Test.DrawFrame();
		RunCommand(Test, "Play.Start");
		Test.DrawFrames(3);

		CHECK(ReadContent(Test, std::string(BrickPath)) == FileText);
		CHECK(Test.Editor.GetEditedAssets().HasUnsavedChanges(BrickPath));
		CHECK_FALSE(Test.HasItem("NotSaved/Close"));

		// What was asked is not done once the game has stopped either.
		RunCommand(Test, "Play.Stop");
		Test.DrawFrames(3);
		CHECK(ReadContent(Test, std::string(BrickPath)) == FileText);
		CHECK(Test.Editor.GetEditedAssets().HasUnsavedChanges(BrickPath));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The button on the tab closes an asset's editor, and what was changed there stays changed")
	{
		FBrickTest Test;
		OpenEditor(Test, BrickPath);
		TypeNumber(Test, RowOf(BrickPath, "Metallic"), "1");
		REQUIRE(Test.HasItem(PartOf(BrickPath, "Unsaved")));

		Test.Click(CloseOf(BrickPath));

		// The viewport is shown in its place again, and nothing asked whether to save.
		CHECK_FALSE(Test.HasItem(TabOf(BrickPath)));
		CHECK_FALSE(Test.HasItem(CloseOf(BrickPath)));
		CHECK_FALSE(Test.HasItem(EditorOf(BrickPath)));
		CHECK(Test.HasItem("Viewport"));
		CHECK_FALSE(Test.HasItem("NotSaved/Close"));
		CHECK(Test.Editor.GetEditedAssets().GetUnsaved() == std::vector<std::string>{std::string(BrickPath)});
		CHECK(Test.GetBrick().Metallic == 1.0f);

		// A click of the middle button on the tab closes it too, as it closes a panel, also while the mark of what is
		// not saved is on it in the place of the button: the mouse on the tab shows the button instead.
		OpenEditor(Test, BrickPath);
		Test.Click(TabOf(BrickPath), EMouseButton::Middle);
		CHECK_FALSE(Test.HasItem(TabOf(BrickPath)));
		CHECK_FALSE(Test.HasItem(EditorOf(BrickPath)));
		CHECK(Test.HasItem("Viewport"));
		CHECK_FALSE(Test.HasItem("NotSaved/Close"));
		CHECK(Test.Editor.GetEditedAssets().HasUnsavedChanges(BrickPath));

		// Opened again, the editor shows the material as it was left, to be saved there.
		OpenEditor(Test, BrickPath);
		CHECK(Test.HasItem(PartOf(BrickPath, "Unsaved")));
		Test.Click(PartOf(BrickPath, "Save"));
		CHECK(Test.Editor.GetEditedAssets().GetUnsaved().empty());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The file of an asset is read once for its editor, kept while the tab is open, and let go of after")
	{
		FBrickTest Test;
		// The picture on the tile has read the file, and nothing keeps what was read.
		Test.DrawFrames(DoubleClickPauseFrameCount);
		CollectGarbage();
		REQUIRE(FAssetManager::FindLoaded(BrickPath) == nullptr);
		const int32 LoadsBefore = CountBrickLoads(Test);

		OpenEditor(Test, BrickPath);
		DrawUntilPictureIsDrawn(Test, BrickPath);
		Test.DrawFrames(10);

		CHECK(CountBrickLoads(Test) == LoadsBefore + 1);
		CollectGarbage();
		CHECK(FAssetManager::FindLoaded(BrickPath) != nullptr);
		// Behind another tab, too.
		Test.Click("Tab/Viewport");
		Test.DrawFrames(3);
		CollectGarbage();
		CHECK(FAssetManager::FindLoaded(BrickPath) != nullptr);
		CHECK(CountBrickLoads(Test) == LoadsBefore + 1);

		// Closed, it asks for the collection that takes what it kept.
		Test.Click(CloseOf(BrickPath));
		Test.DrawFrames(3);
		RunRequestedCollection();
		CHECK(FAssetManager::FindLoaded(BrickPath) == nullptr);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("An asset that cannot be loaded has a tab that says why, and its editor once its file is mended")
	{
		FContentBrowserTest Test;
		Test.WriteText(std::string(BrickPath), "This is no material");
		Test.Refresh();

		Test.DoubleClick("ContentBrowser/Tile/Brick.wwmaterial");

		REQUIRE(Test.HasItem(EditorOf(BrickPath)));
		REQUIRE(Test.HasItem(PartOf(BrickPath, "Error")));
		// Said in the colour of errors.
		CHECK(CountPixels(Test, PartOf(BrickPath, "Error"), IsRed) > 20);
		CHECK_FALSE(Test.HasItem(PartOf(BrickPath, "Class")));
		CHECK_FALSE(Test.HasItem(PartOf(BrickPath, "Picture")));
		CHECK_FALSE(Test.HasItem(RowOf(BrickPath, "Metallic")));
		const int32 Problems = CountLoggedProblems(Test.Capture);

		// Mended by another program, the file is not read until the content is: it is not tried again in every frame.
		WriteAgain(Test, std::string(BrickPath), MetalMaterialText);
		Test.DrawFrames(30);
		CHECK(Test.HasItem(PartOf(BrickPath, "Error")));
		CHECK(CountLoggedProblems(Test.Capture) == Problems);

		Test.Refresh();
		Test.DrawFrames(3);
		CHECK_FALSE(Test.HasItem(PartOf(BrickPath, "Error")));
		CHECK(Test.HasItem(RowOf(BrickPath, "Metallic")));
		CHECK(LoadTestMaterial(BrickPath).Metallic == 1.0f);
		CHECK(CountLoggedProblems(Test.Capture) == Problems);
	}

	TEST_CASE("A material that another program writes again is read again for its editor once the content is")
	{
		FBrickTest Test;
		OpenEditor(Test, BrickPath);
		REQUIRE(Test.GetBrick().Metallic == 0.0f);
		const int32 LoadsBefore = CountBrickLoads(Test);

		WriteAgain(Test, std::string(BrickPath), MetalMaterialText);
		Test.Refresh();
		// What was read before is let go of, and the collection that was asked for takes it.
		RunRequestedCollection();
		Test.DrawFrames(3);

		CHECK(CountBrickLoads(Test) == LoadsBefore + 1);
		CHECK(Test.HasItem(RowOf(BrickPath, "Metallic")));
		const WAsset* const Loaded = FAssetManager::FindLoaded(BrickPath);
		REQUIRE(Loaded != nullptr);
		CHECK(Test.GetBrick().Metallic == 1.0f);
		// The tab keeps what was read now.
		CollectGarbage();
		CHECK(FAssetManager::FindLoaded(BrickPath) == Loaded);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Saving a material from its editor and closing the tab has no view gather its tiles anew")
	{
		FBrickTest Test;
		OpenEditor(Test, BrickPath);
		TypeNumber(Test, RowOf(BrickPath, "Metallic"), "1");
		Test.Click(PartOf(BrickPath, "Save"));
		REQUIRE(Test.Editor.GetEditedAssets().GetUnsaved().empty());
		// The file that was written is another, which the views show once: nothing more is gathered after.
		Test.DrawFrames(5);
		const int64 Gathered = Test.Ui->GetStatistics().TileGatheringCount;

		Test.Click(CloseOf(BrickPath));
		Test.DrawFrames(5);

		REQUIRE_FALSE(Test.HasItem(TabOf(BrickPath)));
		CHECK(Test.Ui->GetStatistics().TileGatheringCount == Gathered);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A material saved from its tab is held as it was written from the frame of the save on")
	{
		FBrickTest Test;
		OpenEditor(Test, BrickPath);
		TypeNumber(Test, RowOf(BrickPath, "Metallic"), "1");
		const TWeakObjectPtr<WAsset> Kept(FAssetManager::FindLoaded(BrickPath));
		REQUIRE(Kept.IsValid());
		const int32 Loads = CountBrickLoads(Test);

		// The button is let go of in one frame, and the menu bar saves at the start of the next, before the content is
		// read again. Before a further frame an agent makes a new scene, after which the editor no longer keeps the
		// material, which its file now says, and a collection comes.
		Test.MoveMouse(Test.RequireItem(PartOf(BrickPath, "Save")).GetCenter());
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
		Test.DrawFrame();
		Test.DrawFrame();
		REQUIRE(Test.Editor.GetEditedAssets().GetUnsaved().empty());
		RunCommand(Test, "Scene.New");
		CollectGarbage();
		Test.DrawFrames(3);

		// What the file was written from is the file as it is, which the tab holds: nothing is read again.
		CHECK(Kept.IsValid());
		CHECK(FAssetManager::FindLoaded(BrickPath) == Kept.Get());
		CHECK(CountBrickLoads(Test) == Loads);
		CHECK(ReadSavedNumber(Test, BrickPath, "Metallic") == 1.0);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The tabs of assets are closed for another project")
	{
		FBrickTest Test;
		OpenEditor(Test, BrickPath);

		CreateTestProject(Test.Editor, Test.Directory.GetPath(), "Other");
		Test.DrawFrames(3);

		CHECK_FALSE(Test.HasItem(TabOf(BrickPath)));
		CHECK_FALSE(Test.HasItem(EditorOf(BrickPath)));
		CHECK(Test.HasItem("Viewport"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("An asset that was asked for is not opened in the project that is opened before its tab is")
	{
		FBrickTest Test;
		// The second press of a double click comes up, which asks for the editor, which the next frame would open.
		Test.DrawFrames(DoubleClickPauseFrameCount);
		const FVector2D Tile = Test.RequireItem("ContentBrowser/Tile/Brick.wwmaterial").GetCenter();
		Test.ClickAt(Tile);
		Test.MoveMouse(Tile);
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
		Test.DrawFrame();

		CreateTestProject(Test.Editor, Test.Directory.GetPath(), "Other");
		Test.DrawFrames(3);

		CHECK_FALSE(Test.HasItem(TabOf(BrickPath)));
		CHECK(Test.HasItem("Viewport"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Load Default Layout closes the tabs of assets")
	{
		FBrickTest Test;
		const std::string Panels = DescribePanels(Test);
		OpenEditor(Test, BrickPath);

		Test.Click("Menu/Window");
		Test.Click("Menu/Window/Load Default Layout");
		Test.DrawFrames(3);

		// Closed, not undocked: no window of the asset floats over the panels either.
		CHECK_FALSE(Test.HasItem(TabOf(BrickPath)));
		CHECK_FALSE(Test.HasItem(EditorOf(BrickPath)));
		CHECK(Test.HasItem("Viewport"));
		CHECK(DescribePanels(Test) == Panels);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A double click on a tile of the Content Drawer opens the asset's editor, and the drawer closes")
	{
		FBrickTest Test;
		Test.PressKey(EKey::Space, {EKey::LeftControl});
		REQUIRE(Test.HasItem("ContentDrawer"));

		Test.DoubleClick("ContentDrawer/Tile/Brick.wwmaterial");

		CHECK(Test.HasItem(EditorOf(BrickPath)));
		CHECK_FALSE(Test.HasItem("ContentDrawer"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("While the keyboard is in an asset's editor, the keys that act on entities do nothing")
	{
		FBrickTest Test;
		const FJsonValue Created = RunCommand(Test, "Entity.Create", R"({"Name": "Dragon"})");
		const int64 Dragon = Created.FindMember("Id")->GetInteger();
		Test.Editor.SetSelection({Dragon});
		Test.DrawFrames(2);
		const std::vector<std::string> Steps = GetSteps(Test);
		// Delete, F2, Ctrl+D, Ctrl+C and Ctrl+V, each of which would act on the selected entity, or paste what was
		// copied; none of them changes the scene or begins a renaming.
		const auto PressSceneKeys = [&Test, Dragon, &Steps]()
		{
			Test.PressKey(EKey::Delete);
			Test.PressKey(EKey::F2);
			Test.PressKey(EKey::D, {EKey::LeftControl});
			Test.PressKey(EKey::C, {EKey::LeftControl});
			Test.PressKey(EKey::V, {EKey::LeftControl});
			CHECK(Test.Editor.GetScene().FindEntityById(Dragon) != nullptr);
			CHECK(Test.Editor.GetScene().GetRootEntities().size() == 1);
			CHECK(GetSteps(Test) == Steps);
			CHECK_FALSE(Test.HasItem("Outliner/Rename"));
		};

		// As the tab opens, the keyboard goes to it from the tiles of the Content Browser, which keep these keys as
		// well: they stay kept on the way. That the tab takes the keyboard is shown by the case of the Content Drawer,
		// which closes when it does.
		OpenEditor(Test, BrickPath);
		PressSceneKeys();

		// After a click in it, too, on what takes no keys of its own.
		Test.Click(PartOf(BrickPath, "Class"));
		PressSceneKeys();

		// And after a click among the values, which are a window of their own inside the tab's.
		Test.Click(RowOf(BrickPath, "Metallic/Label"));
		PressSceneKeys();

		// With the keyboard in the viewport, Delete deletes.
		Test.Click("Tab/Viewport");
		Test.PressKey(EKey::Delete);
		CHECK(Test.Editor.GetScene().FindEntityById(Dragon) == nullptr);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The tab of an asset whose changes are not saved has a mark in the place of its button")
	{
		FBrickTest Test;
		OpenEditor(Test, BrickPath);
		// The mark is a dot in the colour of warnings, in the middle of where the button is, which is a grey cross. The
		// mouse is away from the tab, on which the button takes the place of the mark.
		const auto ReadMiddleOfButton = [&Test]()
		{
			MoveMouseIntoEditor(Test, BrickPath);
			const FVector2D Middle = Test.RequireItem(CloseOf(BrickPath)).GetCenter();
			return Test.ReadPicture().GetPixel(static_cast<int32>(Middle.x), static_cast<int32>(Middle.y));
		};
		CHECK_FALSE(IsYellow(ReadMiddleOfButton()));

		RunCommand(Test, "Asset.SetProperty", R"({"Asset": "Brick.wwmaterial", "Property": "Metallic", "Value": 1})");
		Test.DrawFrames(2);
		CHECK(IsYellow(ReadMiddleOfButton()));

		// Undone, the material is what its file says, and the mark is gone.
		Test.PressKey(EKey::Z, {EKey::LeftControl});
		CHECK_FALSE(IsYellow(ReadMiddleOfButton()));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The files and pictures that the tabs of assets keep go with the user interface")
	{
		FBrickTest Test;
		Test.DrawFrames(10);
		Test.Ui.reset();
		CollectGarbage();
		const int32 ObjectCount = FGarbageCollector::GetObjectCount();
		std::string Error;
		Test.Ui = FEditorUi::Create(Test.Editor, *Test.Device, Error);
		REQUIRE(Test.Ui != nullptr);
		Test.DrawFrames(3);

		OpenEditor(Test, BrickPath);
		DrawUntilPictureIsDrawn(Test, BrickPath);
		Test.Ui.reset();
		CollectGarbage();

		CHECK(FGarbageCollector::GetObjectCount() == ObjectCount);
		CHECK(FAssetManager::FindLoaded(BrickPath) == nullptr);
	}

	TEST_CASE("A scene that is made or opened leaves the tabs of assets open")
	{
		FBrickTest Test;
		RunCommand(Test, "Scene.Save", R"({"Path": "Level.wwscene"})");
		OpenEditor(Test, BrickPath);
		TypeNumber(Test, RowOf(BrickPath, "Metallic"), "1");
		// The materials of one project are of every scene of it, and what is changed of them stays changed.
		const auto CheckTabIsOpen = [&Test]()
		{
			CHECK(Test.HasItem(TabOf(BrickPath)));
			CHECK(Test.HasItem(EditorOf(BrickPath)));
			CHECK(Test.HasItem(PartOf(BrickPath, "Unsaved")));
			CHECK(Test.GetBrick().Metallic == 1.0f);
		};

		RunCommand(Test, "Scene.New");
		Test.DrawFrames(3);
		CheckTabIsOpen();

		RunCommand(Test, "Scene.Open", R"({"Path": "Level.wwscene"})");
		Test.DrawFrames(3);
		CheckTabIsOpen();
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Escape while a number of a material's editor is typed into gives the typing up, and the tab stays open")
	{
		FBrickTest Test;
		OpenEditor(Test, BrickPath);
		const std::vector<std::string> Steps = GetSteps(Test);
		Test.SetKeyDown(EKey::LeftControl, true);
		Test.Click(RowOf(BrickPath, "Roughness"));
		Test.SetKeyDown(EKey::LeftControl, false);
		Test.Type("0.9");

		Test.PressKey(EKey::Escape);

		CHECK(Test.GetBrick().Roughness == 0.5f);
		CHECK(GetSteps(Test) == Steps);
		CHECK_FALSE(Test.HasItem(PartOf(BrickPath, "Unsaved")));
		CHECK(Test.HasItem(EditorOf(BrickPath)));

		// With nothing typed, Escape has nothing to do in the tab, which stays open.
		Test.PressKey(EKey::Escape);
		CHECK(Test.HasItem(EditorOf(BrickPath)));
		CHECK(Test.GetBrick().Roughness == 0.5f);
		CHECK(GetSteps(Test) == Steps);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Ctrl+Z in the frame after a click with Ctrl on a value of a material's editor undoes nothing")
	{
		FBrickTest Test;
		RunCommand(Test, "Entity.Create", R"({"Name": "Dragon"})");
		OpenEditor(Test, BrickPath);
		const std::vector<std::string> Steps = GetSteps(Test);
		REQUIRE(Steps.size() == 1);

		// The click with Ctrl held makes a text field of the number in the frame of the press, and Z comes in the frame
		// after it, with the button still down: in that frame the library still gives the field's keys to the menu bar.
		Test.SetKeyDown(EKey::LeftControl, true);
		Test.MoveMouse(Test.RequireItem(RowOf(BrickPath, "Roughness")).GetCenter());
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleKeyEvent(EKey::Z, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleKeyEvent(EKey::Z, EInputEvent::Released);
		Test.DrawFrame();
		Test.SetKeyDown(EKey::LeftControl, false);
		Test.ReleaseMouseButton();

		// The dragon is not taken away by an undo, and the field still has the keyboard for what is typed next.
		CHECK(GetSteps(Test) == Steps);
		CHECK(Test.Editor.GetScene().GetRootEntities().size() == 1);
		Test.Type("0.9");
		Test.PressKey(EKey::Enter);
		CHECK(Test.GetBrick().Roughness == 0.9f);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The picture in a material's editor is drawn again after its colour changes, and after an undo")
	{
		FBrickTest Test;
		OpenEditor(Test, BrickPath);
		DrawUntilPictureIsDrawn(Test, BrickPath);
		const std::string Picture = PartOf(BrickPath, "Picture");
		REQUIRE_FALSE(IsReddish(ReadMiddleOf(Test, Picture)));
		constexpr int32 MaxFrameCount = 30;

		RunCommand(Test,
			"Asset.SetProperty",
			R"({"Asset": "Brick.wwmaterial", "Property": "BaseColor", "Value": [1.0, 0.0, 0.0, 1.0]})");
		for (int32 Frame = 0; Frame < MaxFrameCount && !IsReddish(ReadMiddleOf(Test, Picture)); ++Frame)
		{
			Test.DrawFrame();
		}
		// A ball of the new colour, lit by the stage.
		CHECK(IsReddish(ReadMiddleOf(Test, Picture)));

		Test.PressKey(EKey::Z, {EKey::LeftControl});
		for (int32 Frame = 0; Frame < MaxFrameCount && IsReddish(ReadMiddleOf(Test, Picture)); ++Frame)
		{
			Test.DrawFrame();
		}
		CHECK_FALSE(IsReddish(ReadMiddleOf(Test, Picture)));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A material that another program writes while a change of it is kept shows and saves the change")
	{
		FBrickTest Test;
		OpenEditor(Test, BrickPath);
		TypeNumber(Test, RowOf(BrickPath, "Roughness"), "0.25");
		const TWeakObjectPtr<WAsset> Kept(FAssetManager::FindLoaded(BrickPath));
		REQUIRE(Kept.IsValid());
		const int32 Loads = CountBrickLoads(Test);

		WriteAgain(Test, std::string(BrickPath), MetalMaterialText);
		Test.ReturnFromAnotherProgram();
		RunRequestedCollection();
		Test.DrawFrames(3);

		// The editor shows the material that it keeps, as changed, and has not read the file again for it (D-097).
		CHECK(Kept.IsValid());
		CHECK(FAssetManager::FindLoaded(BrickPath) == Kept.Get());
		CHECK(Test.GetBrick().Roughness == 0.25f);
		CHECK(Test.GetBrick().Metallic == 0.0f);
		CHECK(Test.HasItem(PartOf(BrickPath, "Unsaved")));
		CHECK(CountBrickLoads(Test) == Loads);

		// Saved, the file is the material as the editor has it; the content is read again for the file that was
		// written, and closing the tab after that has no view gather its tiles anew.
		Test.Click(PartOf(BrickPath, "Save"));
		Test.DrawFrames(5);
		const int64 Gathered = Test.Ui->GetStatistics().TileGatheringCount;
		Test.Click(CloseOf(BrickPath));
		Test.DrawFrames(5);

		CHECK(ReadSavedNumber(Test, BrickPath, "Roughness") == 0.25);
		CHECK(ReadSavedNumber(Test, BrickPath, "Metallic") == 0.0);
		CHECK(Test.Editor.GetEditedAssets().GetUnsaved().empty());
		CHECK(Test.Ui->GetStatistics().TileGatheringCount == Gathered);
		CHECK(CountBrickLoads(Test) == Loads);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A material whose file is gone has its tab say why, once what was read of it is collected")
	{
		FBrickTest Test;
		OpenEditor(Test, BrickPath);
		DrawUntilPictureIsDrawn(Test, BrickPath);
		// No picture of the material waits to be drawn.
		Test.DrawFrames(3);

		std::filesystem::remove(Test.Content / "Brick.wwmaterial");
		Test.ReturnFromAnotherProgram();
		RunRequestedCollection();
		Test.DrawFrames(3);

		CHECK(Test.HasItem(TabOf(BrickPath)));
		REQUIRE(Test.HasItem(PartOf(BrickPath, "Error")));
		CHECK(CountPixels(Test, PartOf(BrickPath, "Error"), IsRed) > 20);
		CHECK_FALSE(Test.HasItem(PartOf(BrickPath, "Class")));
		CHECK_FALSE(Test.HasItem(PartOf(BrickPath, "Picture")));
		CHECK_FALSE(Test.HasItem(RowOf(BrickPath, "Metallic")));
		CHECK(FAssetManager::FindLoaded(BrickPath) == nullptr);
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tile/Brick.wwmaterial"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);

		// Written again, the material is back in its tab once the content is read again.
		Test.WriteText(std::string(BrickPath), EmptyMaterialText);
		Test.Refresh();
		Test.DrawFrames(3);
		CHECK_FALSE(Test.HasItem(PartOf(BrickPath, "Error")));
		CHECK(Test.HasItem(RowOf(BrickPath, "Metallic")));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A material whose file is gone while a change of it is kept is shown, and its Save writes the file")
	{
		FBrickTest Test;
		OpenEditor(Test, BrickPath);
		TypeNumber(Test, RowOf(BrickPath, "Roughness"), "0.25");
		const std::filesystem::path File = Test.Content / "Brick.wwmaterial";

		std::filesystem::remove(File);
		Test.ReturnFromAnotherProgram();
		RunRequestedCollection();
		Test.DrawFrames(3);

		// The editor keeps the material, which is what the tab shows.
		CHECK_FALSE(Test.HasItem(PartOf(BrickPath, "Error")));
		CHECK(Test.HasItem(RowOf(BrickPath, "Roughness")));
		CHECK(Test.HasItem(PartOf(BrickPath, "Unsaved")));
		CHECK(Test.GetBrick().Roughness == 0.25f);
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tile/Brick.wwmaterial"));

		Test.Click(PartOf(BrickPath, "Save"));
		Test.DrawFrames(3);

		REQUIRE(std::filesystem::exists(File));
		CHECK(ReadSavedNumber(Test, BrickPath, "Roughness") == 0.25);
		CHECK(Test.Editor.GetEditedAssets().GetUnsaved().empty());
		CHECK_FALSE(Test.HasItem(PartOf(BrickPath, "Unsaved")));
		// Writing the file has the content read again, which has the file again.
		CHECK(Test.HasItem("ContentBrowser/Tile/Brick.wwmaterial"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The Save of a material's tab writes a saved material again once another program has taken its file")
	{
		FBrickTest Test;
		OpenEditor(Test, BrickPath);
		TypeNumber(Test, RowOf(BrickPath, "Roughness"), "0.25");
		Test.Click(PartOf(BrickPath, "Save"));
		REQUIRE(Test.Editor.GetEditedAssets().GetUnsaved().empty());
		const std::filesystem::path File = Test.Content / "Brick.wwmaterial";

		std::filesystem::remove(File);
		Test.ReturnFromAnotherProgram();
		RunRequestedCollection();
		Test.DrawFrames(3);

		// The editor keeps the material, whose change can still be undone, and the tab shows it with nothing to save.
		REQUIRE(Test.HasItem(RowOf(BrickPath, "Roughness")));
		CHECK_FALSE(Test.HasItem(PartOf(BrickPath, "Unsaved")));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tile/Brick.wwmaterial"));

		Test.Click(PartOf(BrickPath, "Save"));
		Test.DrawFrames(3);

		REQUIRE(std::filesystem::exists(File));
		CHECK(ReadSavedNumber(Test, BrickPath, "Roughness") == 0.25);
		CHECK(Test.HasItem("ContentBrowser/Tile/Brick.wwmaterial"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The tab of an asset is called by the name of its file, and of its key in a file of several")
	{
		FBrickTest Test;
		Test.WritePicture("Wood.png");
		Test.WritePicture("Textures/Wood.png");
		Test.WriteSquare("Models/Crate.gltf");
		Test.Refresh();
		const std::string MaterialOfModel = "Models/Crate.gltf#Materials/0";

		OpenEditor(Test, "Wood.png");
		Test.DoubleClick("ContentBrowser/Folder/Textures");
		OpenEditor(Test, "Textures/Wood.png");
		Test.Click("ContentBrowser/Tree/Content/Models");
		Test.DoubleClick("ContentBrowser/Tile/Models/Crate.gltf");
		OpenEditor(Test, MaterialOfModel);

		// The two pictures of one name have tabs of one width: the folder is not part of the name. That of the model's
		// material, "Crate.gltf#Materials/0", is wider: the key is written whole after the name of the file.
		const FUiRectangle Wood = Test.RequireItem(TabOf("Wood.png"));
		CHECK(Test.RequireItem(TabOf("Textures/Wood.png")).GetWidth() == Wood.GetWidth());
		CHECK(Test.RequireItem(TabOf(MaterialOfModel)).GetWidth() > Wood.GetWidth() + 40.0f);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("What is typed into a value of one material's editor never reaches another's")
	{
		FBrickTest Test;
		Test.WriteText("Stone.wwmaterial", EmptyMaterialText);
		Test.Refresh();
		OpenEditor(Test, "Stone.wwmaterial");
		OpenEditor(Test, BrickPath);

		// A number is typed for the brick, and the stone's tab is brought in front before it is given.
		Test.SetKeyDown(EKey::LeftControl, true);
		Test.Click(RowOf(BrickPath, "Roughness"));
		Test.SetKeyDown(EKey::LeftControl, false);
		Test.Type("0.9");
		Test.Click(TabOf("Stone.wwmaterial"));
		REQUIRE(Test.HasItem(EditorOf("Stone.wwmaterial")));
		Test.PressKey(EKey::Enter);

		// The stone's rows have the same labels, in a tab of their own: the click on its tab ends the typing, which
		// gives the brick what was typed for it, and the Enter after that reaches nothing.
		CHECK(LoadTestMaterial("Stone.wwmaterial").Roughness == 0.5f);
		CHECK(Test.GetBrick().Roughness == 0.9f);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The tab of a built-in shape holds it, also beside a file of the project of the same name")
	{
		FBrickTest Test;
		// A file of the project's at the path of the file of shapes, which is no file of the content and none that the
		// shapes are read from.
		Test.WriteText("Engine/Shapes", "Not a shape");
		Test.Refresh();
		ShowShapes(Test);
		OpenEditor(Test, "Engine/Shapes#Cube");
		DrawUntilPictureIsDrawn(Test, "Engine/Shapes#Cube");
		const int32 Loads = CountShapeLoads(Test);

		// Kept through collections while the tab is open, and not made again.
		CollectGarbage();
		CHECK(FAssetManager::FindLoaded("Engine/Shapes#Cube") != nullptr);
		Test.DrawFrames(3);
		CollectGarbage();
		CHECK(FAssetManager::FindLoaded("Engine/Shapes#Cube") != nullptr);
		CHECK(CountShapeLoads(Test) == Loads);

		// Closed, it leaves the views of the content as they are.
		const int64 Gathered = Test.Ui->GetStatistics().TileGatheringCount;
		Test.Click(CloseOf("Engine/Shapes#Cube"));
		Test.DrawFrames(3);
		CHECK(Test.Ui->GetStatistics().TileGatheringCount == Gathered);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The picture in an asset's tab is drawn before the pictures of tiles that wait")
	{
		FBrickTest Test;
		OpenEditor(Test, BrickPath);
		DrawUntilPictureIsDrawn(Test, BrickPath);
		// Pictures that another program wrote, whose tiles wait for their pictures once the content is read again.
		constexpr int32 PictureCount = 12;
		for (int32 Index = 0; Index < PictureCount; ++Index)
		{
			Test.WritePicture(std::format("Wood{}.png", Index));
		}
		Test.Refresh();
		REQUIRE(Test.HasItem("StatusBar/Tasks/Pictures"));

		// The material's tile waits too once it is red, after the pictures that wait before it, and the tab's does not.
		RunCommand(Test,
			"Asset.SetProperty",
			R"({"Asset": "Brick.wwmaterial", "Property": "BaseColor", "Value": [1.0, 0.0, 0.0, 1.0]})");
		Test.DrawFrames(2);

		CHECK(IsReddish(ReadMiddleOf(Test, PartOf(BrickPath, "Picture"))));
		CHECK(Test.HasItem("StatusBar/Tasks/Pictures"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The picture of an asset's tab that waits to be drawn is not counted by the status bar")
	{
		FBrickTest Test;
		OpenEditor(Test, BrickPath);
		DrawUntilPictureIsDrawn(Test, BrickPath);
		// The Content Browser shows the root Engine, where no tile has a picture to wait for.
		Test.Click("ContentBrowser/Tree/Engine");
		Test.DrawFrames(3);
		REQUIRE_FALSE(Test.HasItem("ContentBrowser/Tile/Brick.wwmaterial"));
		REQUIRE_FALSE(Test.HasItem("StatusBar/Tasks/Pictures"));
		const std::string Picture = PartOf(BrickPath, "Picture");
		REQUIRE_FALSE(IsReddish(ReadMiddleOf(Test, Picture)));

		// The material is made red while a button of the mouse is held, which keeps every picture from being drawn: the
		// tab's picture waits.
		Test.MoveMouse(Test.RequireItem(PartOf(BrickPath, "Class")).GetCenter());
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		Test.DrawFrame();
		RunCommand(Test,
			"Asset.SetProperty",
			R"({"Asset": "Brick.wwmaterial", "Property": "BaseColor", "Value": [1.0, 0.0, 0.0, 1.0]})");
		Test.DrawFrames(3);
		CHECK_FALSE(IsReddish(ReadMiddleOf(Test, Picture)));
		CHECK_FALSE(Test.HasItem("StatusBar/Tasks/Pictures"));

		// Drawn once the button is let go of.
		Test.ReleaseMouseButton();
		constexpr int32 MaxFrameCount = 30;
		for (int32 Frame = 0; Frame < MaxFrameCount && !IsReddish(ReadMiddleOf(Test, Picture)); ++Frame)
		{
			Test.DrawFrame();
		}
		CHECK(IsReddish(ReadMiddleOf(Test, Picture)));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}
}
