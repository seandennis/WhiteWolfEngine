#include "Assets/TestAssets.h"
#include "Core/FileHelper.h"
#include "Editor.h"
#include "History/UndoHistory.h"
#include "Input/InputEvent.h"
#include "Input/Key.h"
#include "Input/MouseButton.h"
#include "Json/JsonValue.h"
#include "Math/Vector.h"
#include "Rendering/Image.h"
#include "Rendering/TestRendering.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Ui/Panels/TestContentBrowser.h"
#include "Ui/Panels/TestViewport.h"
#include "Ui/TestEditorUi.h"
#include "Ui/UiRectangle.h"
#include "Viewport/GizmoMode.h"
#include "Viewport/GizmoSettings.h"
#include "Viewport/TestViewportCamera.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <format>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

// The Content Drawer, used as a person uses it: opened with its key or from the Window menu, typed into, clicked in,
// dragged out of, and closed by going elsewhere. The view of the content that it shows is the Content Browser's, which
// is tested with the panel; these tests are about what the drawer adds: when it is there, where, whose the keyboard is
// while it is, and that its view is its own.

namespace
{
	const std::string CubeTile = "ContentDrawer/Tile/Engine/Shapes#Cube";

	/** Returns true if the drawer is open: it was laid out in the last frame. */
	bool IsDrawerOpen(const FEditorUiTest& Test)
	{
		return Test.HasItem("ContentDrawer");
	}

	/** Presses Ctrl+Space, which opens the drawer, or closes it. */
	void PressDrawerKey(FEditorUiTest& Test)
	{
		Test.PressKey(EKey::Space, {EKey::LeftControl});
	}

	/** Opens the drawer, which is closed, with its key. */
	void OpenDrawer(FEditorUiTest& Test)
	{
		REQUIRE_FALSE(IsDrawerOpen(Test));
		PressDrawerKey(Test);
		REQUIRE(IsDrawerOpen(Test));
	}

	/** Has the drawer show the shapes that the engine has built in as its tiles. */
	void ShowShapesInDrawer(FEditorUiTest& Test)
	{
		Test.Click("ContentDrawer/Tree/Engine");
		Test.DoubleClick("ContentDrawer/Tile/Engine/Shapes");
	}

	/** Creates an entity through a command, so that it is a step of the history, and returns its identifier. */
	int64 CreateEntity(FEditorUiTest& Test, std::string_view Name)
	{
		return RunCommand(Test, "Entity.Create", std::format(R"({{"Name": "{}"}})", Name))
			.FindMember("Id")
			->GetInteger();
	}

	/**
	 * Opens the drawer with its key and presses a button of the mouse, where the mouse is, in the frame after: the one
	 * in which the library would give the drawer's field the keyboard. The button comes up in the frame after that, as
	 * for a hand that rolls from the keys onto the mouse.
	 */
	void PressMouseInFrameAfterOpening(FEditorUiTest& Test, EMouseButton Button)
	{
		Test.SetKeyDown(EKey::LeftControl, true);
		Test.Input.HandleKeyEvent(EKey::Space, EInputEvent::Pressed);
		Test.DrawFrame();
		REQUIRE(IsDrawerOpen(Test));
		Test.Input.HandleMouseButtonEvent(Button, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleMouseButtonEvent(Button, EInputEvent::Released);
		Test.DrawFrame();
		Test.Input.HandleKeyEvent(EKey::Space, EInputEvent::Released);
		Test.DrawFrame();
		Test.SetKeyDown(EKey::LeftControl, false);
		Test.DrawFrames(3);
	}

	/** Imports a file through the window that asks for one, which is open: types its path and confirms. */
	void AnswerImportWindow(FEditorUiTest& Test, const std::filesystem::path& Source)
	{
		REQUIRE(Test.HasItem("Import/Source"));
		Test.Type(FFileHelper::PathToUtf8(Source));
		Test.PressKey(EKey::Enter);
	}

	/** Returns how many pixels of an area of the surface are not the same in two pictures of it. */
	int32 CountChangedPixels(const FImage& Before, const FImage& After, const FUiRectangle& Area)
	{
		int32 Count = 0;
		for (int32 Y = static_cast<int32>(Area.Top); Y < static_cast<int32>(Area.Bottom); ++Y)
		{
			for (int32 X = static_cast<int32>(Area.Left); X < static_cast<int32>(Area.Right); ++X)
			{
				Count += Before.GetPixel(X, Y) == After.GetPixel(X, Y) ? 0 : 1;
			}
		}
		return Count;
	}
}

TEST_SUITE("FContentDrawer")
{
	TEST_CASE("Ctrl+Space opens the drawer across the bottom of the window, above the status bar, and closes it again")
	{
		FContentBrowserTest Test;
		REQUIRE_FALSE(IsDrawerOpen(Test));

		PressDrawerKey(Test);

		REQUIRE(IsDrawerOpen(Test));
		const FUiRectangle Drawer = Test.RequireItem("ContentDrawer");
		CHECK(Drawer.Left == 0.0f);
		CHECK(Drawer.Right == static_cast<float>(FContentBrowserTest::SurfaceWidth));
		CHECK(Drawer.Bottom == Test.RequireItem("StatusBar").Top);
		// Two fifths of the height of the window.
		CHECK(Drawer.GetHeight() == 400.0f);

		PressDrawerKey(Test);

		CHECK_FALSE(IsDrawerOpen(Test));
		// The key is not Space by itself, which has the gizmo do the next of its three things.
		CHECK(Test.Editor.GetGizmoSettings().Mode == EGizmoMode::Translate);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE(
		"The drawer opens with the keyboard in its search field: what is typed narrows its tiles, not the panel's")
	{
		FContentBrowserTest Test;
		Test.WriteOneOfEach();
		Test.Refresh();

		OpenDrawer(Test);
		REQUIRE(Test.HasItem("ContentDrawer/Folder/Models"));
		REQUIRE(Test.HasItem("ContentDrawer/Tile/Brick.wwmaterial"));
		Test.Type("sky");

		CHECK(Test.HasItem("ContentDrawer/Tile/Sky.hdr"));
		CHECK_FALSE(Test.HasItem("ContentDrawer/Folder/Models"));
		CHECK_FALSE(Test.HasItem("ContentDrawer/Tile/Brick.wwmaterial"));
		CHECK(Test.HasItem("ContentBrowser/Folder/Models"));
		CHECK(Test.HasItem("ContentBrowser/Tile/Brick.wwmaterial"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Opened again, the drawer has kept what it was narrowed to, selected, so that typing takes its place")
	{
		FContentBrowserTest Test;
		Test.WriteOneOfEach();
		Test.Refresh();
		OpenDrawer(Test);
		Test.Type("sky");
		PressDrawerKey(Test);
		REQUIRE_FALSE(IsDrawerOpen(Test));

		OpenDrawer(Test);
		CHECK(Test.HasItem("ContentDrawer/Tile/Sky.hdr"));
		CHECK_FALSE(Test.HasItem("ContentDrawer/Tile/Brick.wwmaterial"));
		Test.Type("brick");

		CHECK(Test.HasItem("ContentDrawer/Tile/Brick.wwmaterial"));
		CHECK_FALSE(Test.HasItem("ContentDrawer/Tile/Sky.hdr"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The space that the system types for Ctrl+Space is not typed into the search field")
	{
		FContentBrowserTest Test;
		Test.WriteOneOfEach();
		Test.Refresh();

		// The key comes with the character that it types, and the character again for as long as the keys are held.
		Test.SetKeyDown(EKey::LeftControl, true);
		Test.Input.HandleKeyEvent(EKey::Space, EInputEvent::Pressed);
		Test.Input.HandleTypedCharacter(U' ');
		Test.DrawFrame();
		constexpr int32 RepeatCount = 5;
		for (int32 Repeat = 0; Repeat < RepeatCount; ++Repeat)
		{
			Test.Input.HandleTypedCharacter(U' ');
			Test.DrawFrame();
		}
		Test.Input.HandleKeyEvent(EKey::Space, EInputEvent::Released);
		Test.DrawFrame();
		Test.SetKeyDown(EKey::LeftControl, false);
		Test.DrawFrames(3);

		// The field holds nothing: everything is shown, and what is typed is all that is searched for.
		REQUIRE(IsDrawerOpen(Test));
		CHECK(Test.HasItem("ContentDrawer/Folder/Models"));
		CHECK(Test.HasItem("ContentDrawer/Tile/Brick.wwmaterial"));
		Test.Type("sky");
		CHECK(Test.HasItem("ContentDrawer/Tile/Sky.hdr"));
		CHECK_FALSE(Test.HasItem("ContentDrawer/Tile/Brick.wwmaterial"));

		// A space that is typed by itself is text like any other, which no name here has.
		Test.Type(" ");
		CHECK(Test.HasItem("ContentDrawer/NothingFound"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Ctrl+Space closes the drawer also while the keyboard is in its tiles or in its tree")
	{
		FContentBrowserTest Test;
		Test.WriteOneOfEach();
		Test.Refresh();

		OpenDrawer(Test);
		Test.Click("ContentDrawer/Tile/Sky.hdr");
		REQUIRE(IsDrawerOpen(Test));
		PressDrawerKey(Test);
		CHECK_FALSE(IsDrawerOpen(Test));

		OpenDrawer(Test);
		Test.Click("ContentDrawer/Tree/Content/Models");
		REQUIRE(IsDrawerOpen(Test));
		PressDrawerKey(Test);
		CHECK_FALSE(IsDrawerOpen(Test));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Escape first ends the typing in the search field, which takes back what was typed, and then closes the "
			  "drawer")
	{
		FContentBrowserTest Test;
		Test.WriteOneOfEach();
		Test.Refresh();
		OpenDrawer(Test);
		Test.Type("sky");
		REQUIRE_FALSE(Test.HasItem("ContentDrawer/Tile/Brick.wwmaterial"));

		Test.PressKey(EKey::Escape);
		CHECK(IsDrawerOpen(Test));
		CHECK(Test.HasItem("ContentDrawer/Tile/Brick.wwmaterial"));

		Test.PressKey(EKey::Escape);
		CHECK_FALSE(IsDrawerOpen(Test));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Escape closes the drawer at once while the keyboard is in its tiles or in its tree")
	{
		FContentBrowserTest Test;
		Test.WriteOneOfEach();
		Test.Refresh();

		OpenDrawer(Test);
		Test.Click("ContentDrawer/Tile/Sky.hdr");
		Test.PressKey(EKey::Escape);
		CHECK_FALSE(IsDrawerOpen(Test));

		OpenDrawer(Test);
		Test.Click("ContentDrawer/Tree/Content/Models");
		Test.PressKey(EKey::Escape);
		CHECK_FALSE(IsDrawerOpen(Test));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Escape closes a list or a menu of the drawer and leaves the drawer open, and the next Escape closes it")
	{
		FContentBrowserTest Test;
		std::filesystem::create_directories(Test.Content / "Models");
		Test.Refresh();
		OpenDrawer(Test);

		SUBCASE("The list of kinds")
		{
			Test.Click("ContentDrawer/Filters");
			REQUIRE(Test.HasItem("ContentDrawer/Filters/Pictures"));
			CHECK(IsDrawerOpen(Test));
			Test.PressKey(EKey::Escape);
			CHECK_FALSE(Test.HasItem("ContentDrawer/Filters/Pictures"));
		}
		SUBCASE("The menu of a folder")
		{
			Test.Click("ContentDrawer/Folder/Models", EMouseButton::Right);
			REQUIRE(Test.HasItem("ContentDrawer/Menu/Import..."));
			CHECK(IsDrawerOpen(Test));
			Test.PressKey(EKey::Escape);
			CHECK_FALSE(Test.HasItem("ContentDrawer/Menu/Import..."));
		}
		CHECK(IsDrawerOpen(Test));

		Test.PressKey(EKey::Escape);
		CHECK_FALSE(IsDrawerOpen(Test));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A click on a panel closes the drawer, and does what it does without the drawer")
	{
		FContentBrowserTest Test;
		const int64 PlayerId = CreateEntity(Test, "Player");
		Test.DrawFrames(3);
		OpenDrawer(Test);

		Test.Click(std::format("Outliner/{}", PlayerId));

		CHECK_FALSE(IsDrawerOpen(Test));
		CHECK(Test.Editor.GetSelection() == std::vector<int64>{PlayerId});
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A click on a bar of the main window closes the drawer")
	{
		FContentBrowserTest Test;
		OpenDrawer(Test);

		SUBCASE("The toolbar, whose Add button opens its list as it does without the drawer")
		{
			Test.Click("Toolbar/Add");
			CHECK(Test.HasItem("Toolbar/Add/Cube"));
			CHECK_FALSE(IsDrawerOpen(Test));
			Test.PressKey(EKey::Escape);
		}
		SUBCASE("The status bar, where it shows nothing")
		{
			Test.ClickAt(Test.RequireItem("StatusBar").GetCenter());
			CHECK_FALSE(IsDrawerOpen(Test));
		}
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A click where the drawer lies over a panel is the drawer's")
	{
		FContentBrowserTest Test;
		// The panels below the viewport are under the drawer, the Output Log behind the Content Browser.
		const FUiRectangle LogTab = Test.RequireItem("Tab/Output Log");
		REQUIRE_FALSE(Test.HasItem("OutputLog/Verbosity"));
		OpenDrawer(Test);
		const FUiRectangle Drawer = Test.RequireItem("ContentDrawer");
		REQUIRE(LogTab.Top > Drawer.Top);

		Test.ClickAt(LogTab.GetCenter());

		CHECK(IsDrawerOpen(Test));
		CHECK_FALSE(Test.HasItem("OutputLog/Verbosity"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Opening a menu of the menu bar closes the drawer")
	{
		FContentBrowserTest Test;
		OpenDrawer(Test);

		Test.Click("Menu/Edit");

		CHECK(Test.HasItem("Menu/Edit/Undo"));
		CHECK_FALSE(IsDrawerOpen(Test));
		Test.PressKey(EKey::Escape);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Content Drawer in the Window menu opens the drawer, with the keyboard in its search field")
	{
		FContentBrowserTest Test;
		Test.WriteOneOfEach();
		Test.Refresh();

		Test.Click("Menu/Window");
		Test.Click("Menu/Window/Content Drawer");

		REQUIRE(IsDrawerOpen(Test));
		Test.Type("sky");
		CHECK(Test.HasItem("ContentDrawer/Tile/Sky.hdr"));
		CHECK_FALSE(Test.HasItem("ContentDrawer/Tile/Brick.wwmaterial"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The drawer's view is its own, and is where it was left when the drawer is opened again")
	{
		FContentBrowserTest Test;
		Test.WriteOneOfEach();
		Test.Refresh();
		OpenDrawer(Test);

		Test.DoubleClick("ContentDrawer/Folder/Models");
		Test.Click("ContentDrawer/Tile/Models/Crate.gltf");

		// The panel shows the top of the content still.
		CHECK(Test.HasItem("ContentBrowser/Folder/Models"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tile/Models/Crate.gltf"));

		// And where the panel goes while the drawer is closed, the drawer does not follow.
		PressDrawerKey(Test);
		REQUIRE_FALSE(IsDrawerOpen(Test));
		Test.DoubleClick("ContentBrowser/Folder/Textures");
		REQUIRE(Test.HasItem("ContentBrowser/Tile/Textures/Wood.png"));

		OpenDrawer(Test);
		CHECK(Test.HasItem("ContentDrawer/Tile/Models/Crate.gltf"));
		CHECK_FALSE(Test.HasItem("ContentDrawer/Tile/Textures/Wood.png"));
		CHECK(Test.IsTileSelected("ContentDrawer/Tile/Models/Crate.gltf"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("What a window makes while the drawer is open is gone to and selected in the drawer, and the panel stays")
	{
		FContentBrowserTest Test;
		std::filesystem::create_directories(Test.Content / "Textures");
		Test.Refresh();
		const std::filesystem::path Source = Test.WriteDownload("Oak.png");
		OpenDrawer(Test);

		Test.Click("ContentDrawer/Folder/Textures", EMouseButton::Right);
		Test.Click("ContentDrawer/Menu/Import...");
		AnswerImportWindow(Test, Source);

		REQUIRE(std::filesystem::is_regular_file(Test.Content / "Textures" / "Oak.png"));
		REQUIRE(IsDrawerOpen(Test));
		CHECK(Test.IsTileSelected("ContentDrawer/Tile/Textures/Oak.png"));
		// The panel is where it was, at the top, where the folder is a tile.
		CHECK(Test.HasItem("ContentBrowser/Folder/Textures"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tile/Textures/Oak.png"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("What a window makes while the drawer is closed is gone to in the panel, and the drawer's view stays")
	{
		FContentBrowserTest Test;
		std::filesystem::create_directories(Test.Content / "Models");
		std::filesystem::create_directories(Test.Content / "Textures");
		Test.Refresh();
		const std::filesystem::path Source = Test.WriteDownload("Oak.png");
		OpenDrawer(Test);
		Test.DoubleClick("ContentDrawer/Folder/Models");
		REQUIRE(Test.HasItem("ContentDrawer/Empty"));
		PressDrawerKey(Test);
		REQUIRE_FALSE(IsDrawerOpen(Test));

		Test.Click("ContentBrowser/Folder/Textures", EMouseButton::Right);
		Test.Click("ContentBrowser/Menu/Import...");
		AnswerImportWindow(Test, Source);

		REQUIRE(std::filesystem::is_regular_file(Test.Content / "Textures" / "Oak.png"));
		CHECK_FALSE(IsDrawerOpen(Test));
		CHECK(Test.IsTileSelected("ContentBrowser/Tile/Textures/Oak.png"));
		OpenDrawer(Test);
		CHECK(Test.HasItem("ContentDrawer/Empty"));
		CHECK_FALSE(Test.HasItem("ContentDrawer/Tile/Textures/Oak.png"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE(
		"Files dropped on the drawer are imported into the folder that it shows, and selected wherever that folder "
		"is shown")
	{
		FContentBrowserTest Test;
		Test.WritePicture("Wood.png");
		Test.Refresh();
		const std::filesystem::path Oak = Test.WriteDownload("Oak.png");
		OpenDrawer(Test);

		Test.DropFiles("ContentDrawer/Tiles", {Oak});
		Test.DrawFrames(3);

		REQUIRE(std::filesystem::is_regular_file(Test.Content / "Oak.png"));
		REQUIRE(IsDrawerOpen(Test));
		CHECK(Test.IsTileSelected("ContentDrawer/Tile/Oak.png"));
		// The panel shows the same folder and selects the file too, which is seen once the drawer is off it.
		PressDrawerKey(Test);
		REQUIRE_FALSE(IsDrawerOpen(Test));
		CHECK(Test.IsTileSelected("ContentBrowser/Tile/Oak.png"));

		// The views were asked once: a tile that is clicked after is the one selected, in the frames that follow too.
		Test.Click("ContentBrowser/Tile/Wood.png");
		Test.DrawFrames(3);
		CHECK(Test.IsTileSelected("ContentBrowser/Tile/Wood.png"));
		CHECK_FALSE(Test.IsTileSelected("ContentBrowser/Tile/Oak.png"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE(
		"Files dropped on the drawer go into the folder that it shows, which is not the one of the panel under it")
	{
		FContentBrowserTest Test;
		std::filesystem::create_directories(Test.Content / "Textures");
		Test.Refresh();
		const std::filesystem::path Oak = Test.WriteDownload("Oak.png");
		OpenDrawer(Test);
		// Only the drawer shows the folder. The panel, whose tiles lie under the place of the drop, shows the top.
		Test.DoubleClick("ContentDrawer/Folder/Textures");
		REQUIRE(Test.HasItem("ContentDrawer/Empty"));
		REQUIRE(Test.HasItem("ContentBrowser/Folder/Textures"));

		Test.DropFiles("ContentDrawer/Tiles", {Oak});
		Test.DrawFrames(3);

		REQUIRE(std::filesystem::is_regular_file(Test.Content / "Textures" / "Oak.png"));
		CHECK_FALSE(std::filesystem::exists(Test.Content / "Oak.png"));
		REQUIRE(IsDrawerOpen(Test));
		CHECK(Test.IsTileSelected("ContentDrawer/Tile/Textures/Oak.png"));
		// The panel is where it was, and has no tile of the file to select.
		CHECK(Test.HasItem("ContentBrowser/Folder/Textures"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tile/Textures/Oak.png"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tile/Oak.png"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A file that was dropped and imported while the drawer was closed is selected in it once it is opened")
	{
		FContentBrowserTest Test;
		const std::filesystem::path Oak = Test.WriteDownload("Oak.png");

		SUBCASE("in a drawer that was not opened since the project was, whose view has not seen the project")
		{
		}
		SUBCASE("in a drawer that was opened before, and closed")
		{
			OpenDrawer(Test);
			PressDrawerKey(Test);
		}
		REQUIRE_FALSE(IsDrawerOpen(Test));

		Test.DropFiles("ContentBrowser/Tiles", {Oak});
		Test.DrawFrames(3);
		REQUIRE(std::filesystem::is_regular_file(Test.Content / "Oak.png"));
		REQUIRE_FALSE(IsDrawerOpen(Test));

		// Its view shows the folder that the file went into, and selected the file while it was not laid out.
		OpenDrawer(Test);
		CHECK(Test.IsTileSelected("ContentDrawer/Tile/Oak.png"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A file dropped on the drawer is selected in a panel that was closed when its project was opened")
	{
		FContentBrowserTest Test;
		Test.Click("Menu/Window");
		Test.Click("Menu/Window/Content Browser");
		REQUIRE_FALSE(Test.HasItem("Tab/Content Browser"));
		// Another project, which the view of the panel has not seen: it is not laid out while the panel is closed.
		const std::filesystem::path Content = CreateTestProject(Test.Editor, Test.Directory.GetPath(), "Second");
		Test.DrawFrames(3);
		const std::filesystem::path Oak = Test.WriteDownload("Oak.png");
		OpenDrawer(Test);

		Test.DropFiles("ContentDrawer/Tiles", {Oak});
		Test.DrawFrames(3);
		REQUIRE(std::filesystem::is_regular_file(Content / "Oak.png"));

		// The menu closes the drawer, and the panel that it opens shows the top of the project with the file selected.
		Test.Click("Menu/Window");
		Test.Click("Menu/Window/Content Browser");
		REQUIRE_FALSE(IsDrawerOpen(Test));
		CHECK(Test.IsTileSelected("ContentBrowser/Tile/Oak.png"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE(
		"A tile dragged out of the drawer onto the viewport is placed there, and the drawer closes for the viewport")
	{
		FContentBrowserTest Test;
		LookDownAtOrigin(Test.Editor);
		OpenDrawer(Test);
		ShowShapesInDrawer(Test);

		Test.DragBetween(Test.RequireItem(CubeTile).GetCenter(), Test.RequireItem("Viewport").GetCenter());

		CHECK_FALSE(IsDrawerOpen(Test));
		const std::vector<int64> Selection = Test.Editor.GetSelection();
		REQUIRE(Selection.size() == 1);
		const WEntity* const Cube = Test.Editor.GetScene().FindEntityById(Selection.front());
		REQUIRE(Cube != nullptr);
		CHECK(Cube->GetName() == "Cube");
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == std::vector<std::string>{"Place Cube"});

		// The viewport has the keyboard, as after a tile of the panel: Delete acts on what was placed.
		Test.PressKey(EKey::Delete);
		CHECK(Test.Editor.GetScene().GetRootEntities().empty());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("During a game, Escape two frames after a tile of the drawer is let go of stops the game")
	{
		FContentBrowserTest Test;
		LookDownAtOrigin(Test.Editor);
		// Without the panel, whose view would end the drag of any tile: the drawer's own view has to.
		Test.Click("Menu/Window");
		Test.Click("Menu/Window/Content Browser");
		REQUIRE_FALSE(Test.HasItem("Tab/Content Browser"));
		Test.Editor.StartPlay();
		Test.DrawFrames(3);
		OpenDrawer(Test);
		ShowShapesInDrawer(Test);
		Test.HoldDragBetween(Test.RequireItem(CubeTile).GetCenter(), Test.RequireItem("Viewport").GetCenter());

		// The frame in which the button comes up, in which the drawer is still laid out, and the one after it, in which
		// no key does anything (D-102).
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
		Test.DrawFrames(2);
		REQUIRE(Test.Editor.IsPlaying());
		REQUIRE_FALSE(IsDrawerOpen(Test));
		Test.Input.HandleKeyEvent(EKey::Escape, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleKeyEvent(EKey::Escape, EInputEvent::Released);
		Test.DrawFrames(3);

		CHECK_FALSE(Test.Editor.IsPlaying());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE(
		"A tile of the drawer that is let go of where nothing takes it leaves the drawer open, and gives no command")
	{
		FContentBrowserTest Test;
		Test.WritePicture("Wood.png");
		Test.Refresh();
		OpenDrawer(Test);

		SUBCASE("A shape let go of on another panel")
		{
			ShowShapesInDrawer(Test);
			Test.DragBetween(Test.RequireItem(CubeTile).GetCenter(), FindEmptyPlaceIn(Test, "Outliner"));
		}
		SUBCASE("A picture let go of on the viewport, which has no use for one")
		{
			Test.DragBetween(
				Test.RequireItem("ContentDrawer/Tile/Wood.png").GetCenter(), Test.RequireItem("Viewport").GetCenter());
		}

		CHECK(IsDrawerOpen(Test));
		CHECK(Test.Editor.GetScene().GetRootEntities().empty());
		CHECK_FALSE(Test.Editor.GetHistory().CanUndo());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE(
		"Escape gives up the drag of a tile of the drawer, which stays open, and the next Escape closes the drawer")
	{
		FContentBrowserTest Test;
		LookDownAtOrigin(Test.Editor);
		OpenDrawer(Test);
		ShowShapesInDrawer(Test);
		Test.HoldDragBetween(Test.RequireItem(CubeTile).GetCenter(), Test.RequireItem("Viewport").GetCenter());
		REQUIRE(Test.HasItem("ContentDrawer/Drag"));

		// The press is the library's, for the tile that it holds: it does that one thing.
		Test.PressKey(EKey::Escape);
		CHECK_FALSE(Test.HasItem("ContentDrawer/Drag"));
		CHECK(IsDrawerOpen(Test));

		// The button comes up over the picture, where nothing is dragged any more, and the keyboard is the drawer's
		// still.
		Test.ReleaseMouseButton();
		CHECK(Test.Editor.GetScene().GetRootEntities().empty());
		CHECK_FALSE(Test.Editor.GetHistory().CanUndo());
		CHECK(IsDrawerOpen(Test));

		Test.PressKey(EKey::Escape);
		CHECK_FALSE(IsDrawerOpen(Test));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The drawer stays open under a window that has to be answered, which its keys leave alone")
	{
		FContentBrowserTest Test;
		OpenDrawer(Test);

		Test.Click("ContentDrawer/Import");
		REQUIRE(Test.HasItem("Import/Source"));
		CHECK(IsDrawerOpen(Test));

		PressDrawerKey(Test);
		CHECK(IsDrawerOpen(Test));
		CHECK(Test.HasItem("Import/Source"));

		// Escape answers the window. The keyboard is then back in the drawer, which the next Escape closes.
		Test.PressKey(EKey::Escape);
		CHECK_FALSE(Test.HasItem("Import/Source"));
		CHECK(IsDrawerOpen(Test));
		Test.PressKey(EKey::Escape);
		CHECK_FALSE(IsDrawerOpen(Test));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Asked for in the frame in which a window that has to be answered opens, the drawer stays closed")
	{
		FContentBrowserTest Test;

		// Ctrl+O and Ctrl+Space within one frame, as a hand that rolls over the two keys.
		Test.SetKeyDown(EKey::LeftControl, true);
		Test.Input.HandleKeyEvent(EKey::O, EInputEvent::Pressed);
		Test.Input.HandleKeyEvent(EKey::Space, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleKeyEvent(EKey::O, EInputEvent::Released);
		Test.Input.HandleKeyEvent(EKey::Space, EInputEvent::Released);
		Test.DrawFrame();
		Test.SetKeyDown(EKey::LeftControl, false);
		Test.DrawFrames(3);

		REQUIRE(Test.HasItem("OpenScene/Path"));
		CHECK_FALSE(IsDrawerOpen(Test));
		Test.Click("OpenScene/Cancel");
		CHECK_FALSE(IsDrawerOpen(Test));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A window that a key opens in the frame after the drawer did has the keyboard, and the drawer is closed")
	{
		FContentBrowserTest Test;
		RunCommand(Test, "Entity.Create", R"({"Name": "Hero"})");
		RunCommand(Test, "Scene.Save", R"({"Path": "One.wwscene"})");
		RunCommand(Test, "Scene.New");
		Test.DrawFrames(3);

		// Ctrl+Space and Ctrl+O in two frames that follow each other, as a hand that rolls over the two keys: the
		// second is the frame in which the library would give the drawer's field the keyboard.
		Test.SetKeyDown(EKey::LeftControl, true);
		Test.Input.HandleKeyEvent(EKey::Space, EInputEvent::Pressed);
		Test.DrawFrame();
		REQUIRE(IsDrawerOpen(Test));
		Test.Input.HandleKeyEvent(EKey::O, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleKeyEvent(EKey::Space, EInputEvent::Released);
		Test.Input.HandleKeyEvent(EKey::O, EInputEvent::Released);
		Test.DrawFrame();
		Test.SetKeyDown(EKey::LeftControl, false);
		Test.DrawFrames(3);
		REQUIRE(Test.HasItem("OpenScene/Path"));
		CHECK_FALSE(IsDrawerOpen(Test));

		// What is typed is the window's, whose field has the keyboard: it names the scene that Enter opens.
		Test.Type("One.wwscene");
		Test.PressKey(EKey::Enter);
		CHECK_FALSE(Test.HasItem("OpenScene/Path"));
		CHECK(Test.Editor.GetScene().FindEntityByName("Hero") != nullptr);
		CHECK_FALSE(IsDrawerOpen(Test));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE(
		"A button that is pressed in the frame after the drawer opened is clicked, and the drawer is closed again")
	{
		FContentBrowserTest Test;
		Test.MoveMouse(Test.RequireItem("Toolbar/Play").GetCenter());

		PressMouseInFrameAfterOpening(Test, EMouseButton::Left);

		CHECK_FALSE(IsDrawerOpen(Test));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
		REQUIRE(Test.Editor.IsPlaying());
		Test.Editor.StopPlay();
	}

	TEST_CASE("A press beside the drawer in the frame after it opened is taken, and the drawer is closed again")
	{
		FContentBrowserTest Test;
		const int64 PlayerId = CreateEntity(Test, "Player");
		Test.DrawFrames(3);

		// Neither press takes the keyboard before the drawer is laid out, as one on a button does: the drawer's field
		// would be given the keyboard, and be what the library holds when the press is looked at.
		SUBCASE("The left button on an empty place of a panel, which has the keyboard after")
		{
			Test.MoveMouse(Test.RequireItem("Outliner/Empty").GetCenter());

			PressMouseInFrameAfterOpening(Test, EMouseButton::Left);

			CHECK_FALSE(IsDrawerOpen(Test));
		}
		SUBCASE("The right button on a row, which is selected and whose menu opens")
		{
			Test.MoveMouse(Test.RequireItem(std::format("Outliner/{}", PlayerId)).GetCenter());

			PressMouseInFrameAfterOpening(Test, EMouseButton::Right);

			CHECK_FALSE(IsDrawerOpen(Test));
			CHECK(Test.Editor.GetSelection() == std::vector<int64>{PlayerId});
			CHECK(Test.HasItem("Outliner/Menu/Rename"));
			Test.PressKey(EKey::Escape);
		}
		SUBCASE("The middle button, which nothing there has a use for")
		{
			Test.MoveMouse(Test.RequireItem("Outliner/Empty").GetCenter());

			PressMouseInFrameAfterOpening(Test, EMouseButton::Middle);

			CHECK_FALSE(IsDrawerOpen(Test));
		}
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE(
		"A press on the drawer itself in the frame after it opened leaves it open, with the keyboard in its field")
	{
		FContentBrowserTest Test;
		Test.WriteOneOfEach();
		Test.Refresh();
		// Where the drawer comes to lie, over the panels below the viewport.
		const FUiRectangle LogTab = Test.RequireItem("Tab/Output Log");
		Test.MoveMouse(LogTab.GetCenter());

		PressMouseInFrameAfterOpening(Test, EMouseButton::Left);

		REQUIRE(IsDrawerOpen(Test));
		REQUIRE(LogTab.Top > Test.RequireItem("ContentDrawer").Top);
		REQUIRE_FALSE(Test.HasItem("OutputLog/Verbosity"));
		Test.Type("sky");
		CHECK(Test.HasItem("ContentDrawer/Tile/Sky.hdr"));
		CHECK_FALSE(Test.HasItem("ContentDrawer/Tile/Brick.wwmaterial"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("While a game plays, Escape closes the drawer first, and the next Escape stops the game")
	{
		FContentBrowserTest Test;
		Test.WritePicture("Wood.png");
		Test.Refresh();
		Test.Editor.StartPlay();
		Test.DrawFrames(3);
		OpenDrawer(Test);
		Test.Click("ContentDrawer/Tile/Wood.png");

		Test.PressKey(EKey::Escape);
		CHECK_FALSE(IsDrawerOpen(Test));
		CHECK(Test.Editor.IsPlaying());

		Test.PressKey(EKey::Escape);
		CHECK_FALSE(Test.Editor.IsPlaying());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Ctrl+Space is the drawer's also while the keyboard's mark is on a button, which it does not press")
	{
		FContentBrowserTest Test;
		// The mark of the keyboard on the panel's Import button, beside the one that was clicked.
		Test.Click("ContentBrowser/Refresh");
		Test.PressKey(EKey::Left);

		SUBCASE("Space by itself presses the button")
		{
			Test.PressKey(EKey::Space);
			CHECK(Test.HasItem("Import/Source"));
			CHECK_FALSE(IsDrawerOpen(Test));
			Test.Click("Import/Cancel");
		}
		SUBCASE("Ctrl+Space opens the drawer, and the button is not pressed")
		{
			PressDrawerKey(Test);
			CHECK(IsDrawerOpen(Test));
			CHECK_FALSE(Test.HasItem("Import/Source"));

			// Closed again with its key, the drawer leaves the mark on the button, where it was: Space presses it.
			PressDrawerKey(Test);
			REQUIRE_FALSE(IsDrawerOpen(Test));
			Test.PressKey(EKey::Space);
			CHECK(Test.HasItem("Import/Source"));
			Test.Click("Import/Cancel");
		}
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE(
		"Closed with its keys, the drawer leaves the keyboard's mark hidden as it was: Space is the gizmo's still")
	{
		FContentBrowserTest Test;
		// The picture was clicked: it is what the keyboard is on again once the drawer is gone.
		Test.Click("Viewport");
		REQUIRE(Test.Editor.GetGizmoSettings().Mode == EGizmoMode::Translate);

		SUBCASE("Ctrl+Space, and Ctrl+Space again")
		{
			OpenDrawer(Test);
			PressDrawerKey(Test);
		}
		SUBCASE("Something typed, Escape for the field, and Escape for the drawer")
		{
			OpenDrawer(Test);
			Test.Type("sky");
			Test.PressKey(EKey::Escape);
			REQUIRE(IsDrawerOpen(Test));
			Test.PressKey(EKey::Escape);
		}
		REQUIRE_FALSE(IsDrawerOpen(Test));

		Test.PressKey(EKey::Space);

		CHECK(Test.Editor.GetGizmoSettings().Mode == EGizmoMode::Rotate);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A press on the bar that a panel is scrolled with closes the drawer and leaves Space the gizmo's key")
	{
		FContentBrowserTest Test;
		// More entities than the outliner has room for. The first was clicked, so that the keyboard is on its row
		// whenever the outliner has it, and the picture after it, which hides the mark of the keyboard.
		WScene& Scene = Test.Editor.GetScene();
		const std::string FirstRow = std::format("Outliner/{}", Scene.CreateEntity("First")->GetId());
		constexpr int32 FurtherRowCount = 60;
		for (int32 Index = 0; Index < FurtherRowCount; ++Index)
		{
			Scene.CreateEntity("Thing");
		}
		// The bar to scroll with comes a frame after the rows.
		Test.DrawFrames(3);
		Test.Click(FirstRow);
		Test.Click("Viewport");
		REQUIRE(Test.Editor.GetGizmoSettings().Mode == EGizmoMode::Translate);
		OpenDrawer(Test);

		// The bar is the last of the outliner, between the eyes of its rows and the edge of the window, and reaches
		// down to the Details panel. Low on it, below its handle, a press brings the rows further down into sight.
		const FUiRectangle Row = Test.RequireItem(FirstRow);
		const double EyeRight = Test.RequireItem(FirstRow + "/Eye").Right;
		const double WindowRight = Test.RequireItem("StatusBar").Right;
		const double PanelBottom = Test.RequireItem("Tab/Details").Top;
		const FVector2D LowOnBar(
			WindowRight - (WindowRight - EyeRight) / 4.0, Row.Top + (PanelBottom - Row.Top) * 0.75);
		REQUIRE(LowOnBar.y < Test.RequireItem("ContentDrawer").Top);
		Test.ClickAt(LowOnBar);

		// The press was the bar's: the rows have gone up. It took the keyboard for the outliner, and the drawer is
		// gone.
		REQUIRE_FALSE(Test.HasItem(FirstRow));
		REQUIRE_FALSE(IsDrawerOpen(Test));

		// The library hides the mark of the keyboard for a click on a row or a button, and not for one on such a bar:
		// the mark that the drawer's field had shown would be on the row that was clicked first, and Space its key.
		Test.PressKey(EKey::Space);

		CHECK(Test.Editor.GetGizmoSettings().Mode == EGizmoMode::Rotate);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The keys that act on entities leave the scene alone while the keyboard is in the drawer's tiles")
	{
		FContentBrowserTest Test;
		Test.WritePicture("Wood.png");
		Test.Refresh();
		const int64 PlayerId = CreateEntity(Test, "Player");
		Test.DrawFrames(3);
		Test.Click(std::format("Outliner/{}", PlayerId));
		REQUIRE(Test.Editor.GetSelection() == std::vector<int64>{PlayerId});
		const std::vector<std::string> UndoSteps = Test.Editor.GetHistory().GetUndoStepNames();
		OpenDrawer(Test);
		Test.Click("ContentDrawer/Tile/Wood.png");

		Test.PressKey(EKey::Delete);
		Test.PressKey(EKey::D, {EKey::LeftControl});
		Test.PressKey(EKey::F2);

		CHECK(IsDrawerOpen(Test));
		CHECK(Test.Editor.GetScene().GetRootEntities().size() == 1);
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == UndoSteps);
		CHECK_FALSE(Test.HasItem("Outliner/Rename"));

		// Once the drawer is closed, the keyboard is back where it was, and the keys act on the scene again.
		Test.PressKey(EKey::Escape);
		REQUIRE_FALSE(IsDrawerOpen(Test));
		Test.PressKey(EKey::Delete);
		CHECK(Test.Editor.GetScene().FindEntityById(PlayerId) == nullptr);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A scene that is opened from the drawer closes it")
	{
		FContentBrowserTest Test;
		RunCommand(Test, "Entity.Create", R"({"Name": "Hero"})");
		RunCommand(Test, "Scene.Save", R"({"Path": "One.wwscene"})");
		RunCommand(Test, "Scene.New");
		Test.DrawFrames(3);
		OpenDrawer(Test);

		Test.DoubleClick("ContentDrawer/Tile/One.wwscene");

		CHECK_FALSE(IsDrawerOpen(Test));
		CHECK(Test.Editor.GetScene().FindEntityByName("Hero") != nullptr);
		CHECK(Test.Editor.GetScenePath() == Test.Content / "One.wwscene");
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("During a game a double click on a scene in the drawer opens nothing, and the drawer stays open")
	{
		FContentBrowserTest Test;
		RunCommand(Test, "Scene.Save", R"({"Path": "One.wwscene"})");
		Test.Editor.StartPlay();
		Test.DrawFrames(3);
		OpenDrawer(Test);

		Test.DoubleClick("ContentDrawer/Tile/One.wwscene");

		CHECK(IsDrawerOpen(Test));
		CHECK(Test.Editor.IsPlaying());
		CHECK_FALSE(Test.HasItem("OpenScene/Path"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
		Test.Editor.StopPlay();
	}

	TEST_CASE("A scene of the drawer that cannot be opened closes it too, and the window for scenes says why")
	{
		FContentBrowserTest Test;
		RunCommand(Test, "Entity.Create", R"({"Name": "Hero"})");
		Test.WriteText("Broken.wwscene", "This is no scene");
		Test.Refresh();
		OpenDrawer(Test);

		Test.DoubleClick("ContentDrawer/Tile/Broken.wwscene");

		// The scene being edited is the one it was, and the window that says why has the keyboard, not the drawer.
		CHECK_FALSE(IsDrawerOpen(Test));
		REQUIRE(Test.HasItem("OpenScene/Path"));
		CHECK(Test.Editor.GetScene().FindEntityByName("Hero") != nullptr);
		Test.Click("OpenScene/Cancel");
		CHECK_FALSE(Test.HasItem("OpenScene/Path"));
		CHECK_FALSE(IsDrawerOpen(Test));
		// The command that failed is the one problem that was logged.
		CHECK(CountLoggedProblems(Test.Capture) == 1);
	}

	TEST_CASE("Ctrl+Space does nothing while a mouse button is held")
	{
		FContentBrowserTest Test;
		PressOnViewport(Test, EMouseButton::Right);

		PressDrawerKey(Test);
		CHECK_FALSE(IsDrawerOpen(Test));

		Release(Test, EMouseButton::Right);
		Test.DrawFrames(3);
		CHECK_FALSE(IsDrawerOpen(Test));
		PressDrawerKey(Test);
		CHECK(IsDrawerOpen(Test));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The drawer is neither moved, docked nor sized with the mouse")
	{
		FContentBrowserTest Test;
		OpenDrawer(Test);
		const FUiRectangle Drawer = Test.RequireItem("ContentDrawer");
		const auto IsWhereItWas = [&Test, &Drawer]()
		{
			const FUiRectangle Now = Test.RequireItem("ContentDrawer");
			return Now.Left == Drawer.Left && Now.Top == Drawer.Top && Now.Right == Drawer.Right &&
				Now.Bottom == Drawer.Bottom;
		};

		// What is seen of the viewport above the drawer. A window that is dragged to be docked is shown the places
		// for it there, over the picture.
		FUiRectangle Panel = Test.RequireItem("Viewport");
		const FVector2D PanelCenter = Panel.GetCenter();
		REQUIRE(PanelCenter.y < static_cast<double>(Drawer.Top));
		Panel.Bottom = std::min(Panel.Bottom, Drawer.Top);
		const FImage PictureBefore = Test.ReadPicture();

		SUBCASE("Dragged by an empty place among its tiles onto a panel")
		{
			const FUiRectangle Tiles = Test.RequireItem("ContentDrawer/Tiles");
			Test.HoldDragBetween(FVector2D(Tiles.Right - 20.0f, Tiles.Bottom - 20.0f), PanelCenter);
		}
		SUBCASE("Dragged by its corner onto a panel, as a window is dragged by its bar to be docked there")
		{
			constexpr double CornerInset = 3.0;
			Test.HoldDragBetween(FVector2D(Drawer.Left + CornerInset, Drawer.Top + CornerInset), PanelCenter);
		}
		SUBCASE("Dragged by its top edge, where a window is made higher")
		{
			const FVector2D Edge(Drawer.GetCenter().x, static_cast<double>(Drawer.Top) + 1.0);
			Test.HoldDragBetween(Edge, Edge + FVector2D(0.0, -100.0));
		}
		// The places to dock at are shown once the mouse has been over a panel for a frame.
		Test.DrawFrames(2);

		CHECK(IsWhereItWas());
		CHECK(CountChangedPixels(PictureBefore, Test.ReadPicture(), Panel) == 0);
		Test.ReleaseMouseButton();
		REQUIRE(IsDrawerOpen(Test));
		CHECK(IsWhereItWas());
		CHECK(CountChangedPixels(PictureBefore, Test.ReadPicture(), Panel) == 0);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("On a surface whose bars leave less room than the drawer takes, the drawer has the room that is left")
	{
		// Too low for two fifths of its height to be free between the toolbar and the status bar.
		FEditorUiTest Test(1280, 110);

		OpenDrawer(Test);

		const FUiRectangle Drawer = Test.RequireItem("ContentDrawer");
		CHECK(Drawer.Bottom == Test.RequireItem("StatusBar").Top);
		CHECK(Drawer.Top >= Test.RequireItem("Toolbar/Add").Bottom);
		CHECK(Drawer.GetHeight() > 0.0f);
		CHECK(Drawer.GetHeight() < 44.0f);
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}

	TEST_CASE("The drawer ends on the status bar in a window whose two fifths are no whole number of pixels")
	{
		// Two fifths of this height are 400.4 pixels. The library cuts where a window lies and how high it is to whole
		// pixels, each by itself: a drawer of that height would lie at 577 and end at 977, a pixel above the bar.
		constexpr int32 Height = 1001;
		FEditorUiTest Test(FEditorUiTest::DefaultWidth, Height);

		OpenDrawer(Test);

		const FUiRectangle Drawer = Test.RequireItem("ContentDrawer");
		CHECK(Drawer.Bottom == Test.RequireItem("StatusBar").Top);
		CHECK(Drawer.GetHeight() == 400.0f);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("On a surface too small for anything, the drawer opens and closes and fails nothing")
	{
		FEditorUiTest Test(48, 32);

		PressDrawerKey(Test);
		REQUIRE(IsDrawerOpen(Test));
		// Its bars leave no room: the drawer is a sliver, and not as high as what it holds.
		CHECK(Test.RequireItem("ContentDrawer").GetHeight() < 8.0f);
		PressDrawerKey(Test);
		CHECK_FALSE(IsDrawerOpen(Test));
		CHECK(CountLoggedErrors(Test.Capture) == 0);
	}
}
