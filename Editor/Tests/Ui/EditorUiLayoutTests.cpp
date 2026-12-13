#include "Assets/TestAssets.h"
#include "Core/FileHelper.h"
#include "Editor.h"
#include "Input/Key.h"
#include "Math/Vector.h"
#include "Rendering/TestRendering.h"
#include "Settings/EditorSettings.h"
#include "Settings/TestEditorSettings.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "Ui/EditorUi.h"
#include "Ui/Panels/TestContentBrowser.h"
#include "Ui/TestEditorUi.h"
#include "Ui/UiLayoutText.h"
#include "Ui/UiRectangle.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <filesystem>
#include <format>
#include <initializer_list>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

// How the panels are laid out is read off the places of their tabs and of something that each shows: DescribeLayout
// writes those down, and two layouts are the same where the two texts are. A test leaves the panels in some way, has
// the editor's user interface made anew, as it is when the editor is started again (RestartUi), and compares. Time
// passes for a user interface only as a test says that a frame took it (DrawFrameOf), so a test waits for nothing.

namespace
{
	/** The titles of the panels, in the order in which the editor's own part of a layout names them. */
	constexpr std::array<std::string_view, 5> PanelTitles = {
		"Viewport",
		"Outliner",
		"Details",
		"Content Browser",
		"Output Log",
	};

	/** The items whose places say how the panels are laid out: the tab of each, and something that each shows. */
	constexpr std::array<std::string_view, 11> LayoutItems = {
		"Tab/Viewport",
		"Tab/Outliner",
		"Tab/Details",
		"Tab/Content Browser",
		"Tab/Output Log",
		"Viewport",
		"Outliner/Search",
		"Details/NothingSelected",
		"ContentBrowser/NoProject",
		"ContentBrowser/Tree",
		"OutputLog/Verbosity",
	};

	/** What the editor's own part of a layout's settings begins with. */
	constexpr std::string_view PanelsHeading = "[WhiteWolfEditor][Panels]\n";

	/** What a layout begins with, before its checksum, as this version of the editor writes it. */
	constexpr std::string_view FirstVersionBeginning = "WhiteWolfEditorLayout 1 ";

	/**
	 * How far beyond the picture of the viewport the mouse is on the edge between two docked panels, in pixels: the
	 * edge begins right beside the picture and is a few pixels wide.
	 */
	constexpr double EdgeOffset = 2.0;

	/** How many frames of a user interface that was just made are drawn before a test looks at how it is laid out. */
	constexpr int32 FirstFrameCount = 3;

	/** Returns how the panels are laid out, as text: where each of LayoutItems is, or that it is not in sight. */
	std::string DescribeLayout(const FEditorUiTest& Test)
	{
		std::string Description;
		for (const std::string_view Name : LayoutItems)
		{
			const std::optional<FUiRectangle> Place = Test.Ui->FindItem(Name);
			Description += Place.has_value()
				? std::format("{}: {} {} {} {}\n", Name, Place->Left, Place->Top, Place->Right, Place->Bottom)
				: std::format("{}: not in sight\n", Name);
		}
		return Description;
	}

	/** Returns the layout that the editor of a test remembers, which is no text at all while it remembers none. */
	const std::string& GetRememberedLayout(const FEditorUiTest& Test)
	{
		return Test.Editor.GetSettings().GetUiLayout();
	}

	/** Returns true if the editor of a test remembers a layout that a user interface would take. */
	bool IsRememberedLayoutTaken(const FEditorUiTest& Test)
	{
		std::string Error;
		return FUiLayoutText::Open(GetRememberedLayout(Test), Error).has_value();
	}

	/**
	 * Gives a test, which has destroyed its user interface, a new one: made as the editor makes one when it starts,
	 * laid out as the editor remembers. No frame of it is drawn.
	 */
	void CreateUi(FEditorUiTest& Test)
	{
		REQUIRE(Test.Ui == nullptr);
		std::string Error;
		Test.Ui = FEditorUi::Create(Test.Editor, *Test.Device, Error);
		INFO("Error: ", Error);
		REQUIRE(Test.Ui != nullptr);
	}

	/**
	 * Gives a test another user interface in the place of the one it has, as the editor has one when it is started
	 * again: the one before is destroyed first, which is when it has the editor remember how it was left.
	 */
	void RestartUi(FEditorUiTest& Test)
	{
		Test.Ui.reset();
		CreateUi(Test);
		Test.DrawFrames(FirstFrameCount);
	}

	/** Draws a frame that is said to have taken the given time, which is how time passes for a user interface. */
	void DrawFrameOf(FEditorUiTest& Test, double Seconds)
	{
		std::string Error;
		const bool bDrawn = Test.Ui->Draw(*Test.Target, Test.Input, Seconds, Error);
		INFO("Error: ", Error);
		REQUIRE(bDrawn);
		Test.Input.BeginFrame();
	}

	/** Chooses an entry of the Window menu: the title of a panel, which opens or closes it, or Load Default Layout. */
	void ChooseInWindowMenu(FEditorUiTest& Test, std::string_view Entry)
	{
		Test.Click("Menu/Window");
		Test.Click(std::format("Menu/Window/{}", Entry));
	}

	/**
	 * Drags the edge between the viewport and the panels on its right by a distance in pixels, to the left for a
	 * distance below zero.
	 */
	void DragViewportRightEdge(FEditorUiTest& Test, double Distance)
	{
		const FUiRectangle Viewport = Test.RequireItem("Viewport");
		const FVector2D Edge(Viewport.Right + EdgeOffset, Viewport.GetCenter().y);
		Test.DragBetween(Edge, Edge + FVector2D(Distance, 0.0));
	}

	/** Drags the edge between the viewport and the panels below it by a distance in pixels, up for one below zero. */
	void DragViewportBottomEdge(FEditorUiTest& Test, double Distance)
	{
		const FUiRectangle Viewport = Test.RequireItem("Viewport");
		const FVector2D Edge(Viewport.GetCenter().x, Viewport.Bottom + EdgeOffset);
		Test.DragBetween(Edge, Edge + FVector2D(0.0, Distance));
	}

	/** Drags the right edge of a named item by a distance in pixels, to the right for one above zero. */
	void DragRightEdgeOf(FEditorUiTest& Test, std::string_view Item, double Distance)
	{
		const FUiRectangle Place = Test.RequireItem(Item);
		const FVector2D Edge(Place.Right, Place.GetCenter().y);
		Test.DragBetween(Edge, Edge + FVector2D(Distance, 0.0));
	}

	/** Drags the right edge of the Content Browser's tree by a distance in pixels, to the right for one above zero. */
	void DragTreeEdge(FEditorUiTest& Test, double Distance)
	{
		DragRightEdgeOf(Test, "ContentBrowser/Tree", Distance);
	}

	/** Drags the right edge of the tree of the Content Drawer, which is open, as DragTreeEdge does the panel's. */
	void DragDrawerTreeEdge(FEditorUiTest& Test, double Distance)
	{
		DragRightEdgeOf(Test, "ContentDrawer/Tree", Distance);
	}

	/** Presses Ctrl+Space, which opens the Content Drawer, or closes it. */
	void PressDrawerKey(FEditorUiTest& Test)
	{
		Test.PressKey(EKey::Space, {EKey::LeftControl});
	}

	/** Opens the Content Drawer, which is closed, with its key. */
	void OpenDrawer(FEditorUiTest& Test)
	{
		REQUIRE_FALSE(Test.HasItem("ContentDrawer"));
		PressDrawerKey(Test);
		REQUIRE(Test.HasItem("ContentDrawer"));
	}

	/**
	 * Returns the editor's own part of a layout's settings, as a user interface writes it whose panels are all open
	 * but the given ones.
	 */
	std::string MakePanelsPart(const std::vector<std::string_view>& Closed)
	{
		std::string Part(PanelsHeading);
		for (const std::string_view Title : PanelTitles)
		{
			const bool bIsClosed = std::ranges::find(Closed, Title) != Closed.end();
			Part += std::format("{}={}\n", Title, bIsClosed ? 0 : 1);
		}
		Part += "\n";
		return Part;
	}

	/**
	 * Returns a layout that has the given text in the place of the editor's own part of another: behind what the
	 * library wrote of its windows, and sealed, so that a user interface takes it as one that the editor wrote.
	 */
	std::string ReplacePanelsPart(std::string_view Layout, std::string_view Part)
	{
		std::string Error;
		const std::optional<std::string_view> Settings = FUiLayoutText::Open(Layout, Error);
		INFO("Error: ", Error);
		REQUIRE(Settings.has_value());
		// The editor's part is the last, and one entry.
		const std::size_t PartStart = Settings->find(PanelsHeading);
		REQUIRE(PartStart != std::string_view::npos);
		REQUIRE(Settings->find("\n[", PartStart) == std::string_view::npos);
		return FUiLayoutText::Seal(std::string(Settings->substr(0, PartStart)) + std::string(Part));
	}

	/** The editor of the cube that the engine has built in, which needs no project: its tab, and what the tab shows. */
	constexpr std::string_view CubeTab = "Tab/Engine/Shapes#Cube";
	constexpr std::string_view CubeEditor = "AssetEditor/Engine/Shapes#Cube";

	/**
	 * How far to the right of the middle of a place a tab is let go of to be docked in the right half of the place: on
	 * the mark that the library shows there for it, at any size of the place.
	 */
	constexpr double RightHalfOffset = 43.0;

	/**
	 * Opens the editor of the cube in its tab, which is then in front of the viewport, and draws the frames after the
	 * double click in which the new tab is given its whole width.
	 */
	void OpenCubeEditor(FEditorUiTest& Test)
	{
		constexpr int32 NewTabFrameCount = 2;
		ShowShapes(Test);
		Test.DoubleClick("ContentBrowser/Tile/Engine/Shapes#Cube");
		Test.DrawFrames(NewTabFrameCount);
		REQUIRE(Test.HasItem(CubeEditor));
	}

	/** Returns how many places for docked windows the layout that the editor of a test remembers has. */
	int32 CountRememberedDockNodes(const FEditorUiTest& Test)
	{
		std::string Error;
		const std::optional<std::string_view> Settings = FUiLayoutText::Open(GetRememberedLayout(Test), Error);
		INFO("Error: ", Error);
		REQUIRE(Settings.has_value());
		// The library writes a line for each, which begins with what it is: the space that the panels are docked in, or
		// a place in it.
		int32 Count = 0;
		for (const std::string_view Kind : {"DockSpace ", "DockNode "})
		{
			for (std::size_t At = Settings->find(Kind); At != std::string_view::npos; At = Settings->find(Kind, At + 1))
			{
				++Count;
			}
		}
		return Count;
	}
}

TEST_SUITE("FEditorUi layout")
{
	TEST_CASE("The editor is given a layout once it has been another for the time that a change waits")
	{
		FEditorUiTest Test;
		// The first frames put the panels in their places, which is a change, and took no time to speak of.
		REQUIRE(GetRememberedLayout(Test).empty());

		DrawFrameOf(Test, FEditorUi::LayoutSaveSeconds - 1.0);
		CHECK(GetRememberedLayout(Test).empty());

		DrawFrameOf(Test, 1.5);
		const std::string Stored = GetRememberedLayout(Test);
		CHECK(IsRememberedLayoutTaken(Test));
		CHECK(Stored.find(MakePanelsPart({})) != std::string::npos);
		// Nothing in it says on which day a panel was last shown, which the library would write: the same layout would
		// be another one on every day.
		CHECK(Stored.find("LastUsed=") == std::string::npos);

		// A panel that is made narrower is a change that waits as long.
		DragViewportRightEdge(Test, -100.0);
		CHECK(GetRememberedLayout(Test) == Stored);

		DrawFrameOf(Test, FEditorUi::LayoutSaveSeconds - 1.0);
		CHECK(GetRememberedLayout(Test) == Stored);

		DrawFrameOf(Test, 1.5);
		CHECK(GetRememberedLayout(Test) != Stored);
		CHECK(IsRememberedLayoutTaken(Test));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A user interface that is destroyed has the editor remember the layout as it was left")
	{
		FEditorUiTest Test;
		DragViewportRightEdge(Test, -100.0);
		const std::string Left = DescribeLayout(Test);
		// The change is too short a time ago for the editor to have been given it.
		REQUIRE(GetRememberedLayout(Test).empty());

		Test.Ui.reset();

		REQUIRE(IsRememberedLayoutTaken(Test));
		CreateUi(Test);
		Test.DrawFrames(FirstFrameCount);
		CHECK(DescribeLayout(Test) == Left);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A layout that is taken and left alone is given back as it was")
	{
		FEditorUiTest Test;
		DragViewportRightEdge(Test, -100.0);
		DragTreeEdge(Test, 60.0);
		Test.Click("Tab/Output Log");
		Test.Ui.reset();
		const std::string Left = GetRememberedLayout(Test);
		REQUIRE_FALSE(Left.empty());
		CreateUi(Test);

		// For as long as a change waits to be given to the editor, and as long again.
		Test.DrawFrames(FirstFrameCount);
		DrawFrameOf(Test, FEditorUi::LayoutSaveSeconds + 1.0);
		DrawFrameOf(Test, FEditorUi::LayoutSaveSeconds + 1.0);

		// The same text, which an editor that keeps its settings in a file does not write there again.
		CHECK(GetRememberedLayout(Test) == Left);
		Test.Ui.reset();
		CHECK(GetRememberedLayout(Test) == Left);
	}

	TEST_CASE("A user interface of which no frame was drawn leaves what the editor remembers as it is")
	{
		FEditorUiTest Test;

		SUBCASE("Nothing, for an editor that remembers no layout")
		{
			Test.Ui.reset();
			Test.Editor.SetUiLayout(std::string());
			CreateUi(Test);

			Test.Ui.reset();

			// Its panels were put nowhere yet: a layout of that would have the next user interface begin with them
			// wherever the library first puts a window, in the place of the default layout.
			CHECK(GetRememberedLayout(Test).empty());
		}
		SUBCASE("The layout that it was made with")
		{
			DragViewportRightEdge(Test, -100.0);
			Test.Ui.reset();
			const std::string Left = GetRememberedLayout(Test);
			REQUIRE_FALSE(Left.empty());
			CreateUi(Test);

			Test.Ui.reset();

			CHECK(GetRememberedLayout(Test) == Left);
		}
	}

	TEST_CASE("One frame is enough for the editor to remember the whole default layout")
	{
		FEditorUiTest Test;
		const std::string Default = DescribeLayout(Test);
		Test.Ui.reset();
		Test.Editor.SetUiLayout(std::string());
		CreateUi(Test);

		Test.DrawFrame();
		Test.Ui.reset();

		// What the one frame left is a layout that the next user interface takes, and does not build anew.
		REQUIRE(IsRememberedLayoutTaken(Test));
		CreateUi(Test);
		Test.DrawFrames(FirstFrameCount);
		CHECK(DescribeLayout(Test) == Default);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The default layout is built below a window that has to be answered, which stays open")
	{
		FEditorUiTest Test;
		const std::string Default = DescribeLayout(Test);
		Test.Ui.reset();
		Test.Editor.SetUiLayout(std::string());
		CreateUi(Test);

		// As the editor begins when it is started: with the window that asks which project to work on.
		Test.Ui->AskForProject();
		Test.DrawFrames(FirstFrameCount);

		REQUIRE(Test.HasItem("OpenProject/Cancel"));
		CHECK(DescribeLayout(Test) == Default);

		Test.Click("OpenProject/Cancel");
		REQUIRE_FALSE(Test.HasItem("OpenProject/Cancel"));
		CHECK(DescribeLayout(Test) == Default);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Panels are as large in the next user interface as they were left")
	{
		FEditorUiTest Test;
		const FUiRectangle Before = Test.RequireItem("Viewport");
		DragViewportRightEdge(Test, -100.0);
		DragViewportBottomEdge(Test, -80.0);
		const FUiRectangle Dragged = Test.RequireItem("Viewport");
		REQUIRE(Dragged.Right == Before.Right - 100.0f);
		REQUIRE(Dragged.Bottom == Before.Bottom - 80.0f);
		const std::string Left = DescribeLayout(Test);

		RestartUi(Test);

		CHECK(Test.RequireItem("Viewport") == Dragged);
		CHECK(DescribeLayout(Test) == Left);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A panel that was closed is closed in the next user interface, and opens again in its place")
	{
		FEditorUiTest Test;
		const std::string Default = DescribeLayout(Test);

		std::string_view Closed;
		// What the panel shows, by which it is seen to be in front.
		std::string_view Shown;
		// True if the layout is the default one again once the panel is open again.
		bool bComesBackAsItWas = true;
		SUBCASE("The viewport")
		{
			Closed = "Viewport";
			Shown = "Viewport";
		}
		SUBCASE("The outliner")
		{
			Closed = "Outliner";
			Shown = "Outliner/Search";
		}
		SUBCASE("The Details panel")
		{
			Closed = "Details";
			Shown = "Details/NothingSelected";
		}
		SUBCASE("The Content Browser, the last of its row of tabs")
		{
			Closed = "Content Browser";
			Shown = "ContentBrowser/Tree";
		}
		SUBCASE("The Output Log, the first of its row of tabs")
		{
			Closed = "Output Log";
			Shown = "OutputLog/Verbosity";
			// The library puts a tab that comes back at the end of its row, and the log's was before another.
			bComesBackAsItWas = false;
		}
		INFO("Panel: ", std::string(Closed));
		const std::string Tab = std::format("Tab/{}", Closed);
		const FUiRectangle TabBefore = Test.RequireItem(Tab);

		ChooseInWindowMenu(Test, Closed);
		REQUIRE_FALSE(Test.HasItem(Tab));
		const std::string Left = DescribeLayout(Test);

		RestartUi(Test);

		CHECK(DescribeLayout(Test) == Left);
		for (const std::string_view Title : PanelTitles)
		{
			INFO("Tab of: ", std::string(Title));
			CHECK(Test.HasItem(std::format("Tab/{}", Title)) == (Title != Closed));
		}
		// What the first user interface left says which panel is closed in the editor's own part.
		CHECK(GetRememberedLayout(Test).find(MakePanelsPart({Closed})) != std::string::npos);

		// The Window menu opens the panel where it was: in the place that it had to itself, or in its row of tabs, of
		// which it is in front.
		ChooseInWindowMenu(Test, Closed);
		CHECK(Test.RequireItem(Tab).Top == TabBefore.Top);
		CHECK(Test.HasItem(Shown));
		CHECK((DescribeLayout(Test) == Default) == bComesBackAsItWas);
		if (!bComesBackAsItWas)
		{
			// Its tab is the last of its row now, behind the one that it was before.
			CHECK(Test.RequireItem("Tab/Content Browser").Left < Test.RequireItem(Tab).Left);
		}
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The panel that was in front of its row of tabs is in front in the next user interface")
	{
		FEditorUiTest Test;
		Test.Click("Tab/Output Log");
		REQUIRE(Test.HasItem("OutputLog/Verbosity"));
		REQUIRE_FALSE(Test.HasItem("ContentBrowser/Tree"));
		const std::string Left = DescribeLayout(Test);
		Test.Ui.reset();
		CreateUi(Test);

		SUBCASE("In a user interface that begins with its panels")
		{
			Test.DrawFrames(FirstFrameCount);
			CHECK(DescribeLayout(Test) == Left);

			// A menu stays open: the panels are brought in front once, and not in every frame. The keyboard goes back
			// from the menu to the panel that had it last, whose row then shows that panel.
			Test.Click("Menu/Edit");
			REQUIRE(Test.HasItem("Menu/Edit/Undo"));
			Test.PressKey(EKey::Escape);
			REQUIRE_FALSE(Test.HasItem("Menu/Edit/Undo"));
			CHECK(DescribeLayout(Test) == Left);
		}
		SUBCASE("In one that begins with a window that has to be answered, which keeps the keyboard")
		{
			Test.Ui->AskForProject();
			Test.DrawFrames(FirstFrameCount);
			REQUIRE(Test.HasItem("OpenProject/Cancel"));
			CHECK(DescribeLayout(Test) == Left);

			// The keyboard goes from the window to a panel that the layout has in front.
			Test.Click("OpenProject/Cancel");
			REQUIRE_FALSE(Test.HasItem("OpenProject/Cancel"));
			CHECK(DescribeLayout(Test) == Left);
		}
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The tabs of a row are in the order in which they were left")
	{
		FEditorUiTest Test;
		REQUIRE(Test.RequireItem("Tab/Output Log").Left < Test.RequireItem("Tab/Content Browser").Left);
		// The tab of the Content Browser, dragged to the left of the log's.
		Test.DragBy("Tab/Content Browser", FVector2D(-150.0, 0.0));
		REQUIRE(Test.RequireItem("Tab/Content Browser").Left < Test.RequireItem("Tab/Output Log").Left);
		const std::string Left = DescribeLayout(Test);

		RestartUi(Test);

		CHECK(DescribeLayout(Test) == Left);
	}

	TEST_CASE("A panel that was dragged out of its place floats where it was left")
	{
		FEditorUiTest Test;
		Test.DragBy("Tab/Outliner", FVector2D(-600.0, 80.0));
		// A panel that floats by itself has no tab, and the panel that was below it has its room.
		REQUIRE_FALSE(Test.HasItem("Tab/Outliner"));
		const FUiRectangle Floating = Test.RequireItem("Outliner/Search");
		const std::string Left = DescribeLayout(Test);

		RestartUi(Test);

		CHECK(Test.RequireItem("Outliner/Search") == Floating);
		CHECK(DescribeLayout(Test) == Left);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The tree of the Content Browser is as wide in the next user interface as it was left")
	{
		FEditorUiTest Test;
		const FUiRectangle Before = Test.RequireItem("ContentBrowser/Tree");
		DragTreeEdge(Test, 60.0);
		const FUiRectangle Dragged = Test.RequireItem("ContentBrowser/Tree");
		REQUIRE(Dragged.Right == Before.Right + 60.0f);
		const std::string Left = DescribeLayout(Test);

		RestartUi(Test);

		CHECK(Test.RequireItem("ContentBrowser/Tree") == Dragged);
		CHECK(DescribeLayout(Test) == Left);
	}

	TEST_CASE("The layout is written to the editor's settings file, and read from it")
	{
		// Made before the editor, which writes its settings there until it is destroyed.
		const FScopedTempDirectory Directory;
		const std::filesystem::path File = Directory.GetPath() / "Editor.json";
		FEditorUiTest Test;
		Test.Editor.SetSettingsFile(File);
		DragViewportRightEdge(Test, -100.0);
		Test.Click("Tab/Output Log");
		const std::string Left = DescribeLayout(Test);

		Test.Ui.reset();

		const std::string Written = LoadTestSettings(File).GetUiLayout();
		REQUIRE_FALSE(Written.empty());
		CHECK(Written == GetRememberedLayout(Test));

		// The editor forgets the layout, as one that was just started knows none, and reads its settings.
		Test.Editor.SetSettingsFile(std::filesystem::path());
		Test.Editor.SetUiLayout(std::string());
		REQUIRE(GetRememberedLayout(Test).empty());
		Test.Editor.SetSettingsFile(File);
		CreateUi(Test);
		Test.DrawFrames(FirstFrameCount);

		CHECK(DescribeLayout(Test) == Left);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A layout that the settings file did not take is written there when the user interface is destroyed")
	{
		// Made before the editor, which writes its settings there until it is destroyed.
		const FScopedTempDirectory Directory;
		const std::filesystem::path Blocked = Directory.GetPath() / "Settings";
		const std::filesystem::path File = Blocked / "Editor.json";
		std::string Error;
		// Below a file there is no room for another: the settings cannot be written.
		REQUIRE(FFileHelper::SaveStringToFile("A file, not a directory", Blocked, Error));
		FEditorUiTest Test;
		Test.Editor.SetSettingsFile(File);
		DragViewportRightEdge(Test, -100.0);

		// The time that a change waits has passed: the editor is given the layout, and cannot write it.
		DrawFrameOf(Test, FEditorUi::LayoutSaveSeconds + 1.0);
		REQUIRE(IsRememberedLayoutTaken(Test));
		REQUIRE(CountWarnings(Test.Capture, "The editor's settings were not written: ") == 1);
		const std::string Remembered = GetRememberedLayout(Test);

		// What kept the file from being written is gone, and the user interface is left as it is.
		REQUIRE(std::filesystem::remove(Blocked));
		Test.Ui.reset();

		// It gave the same layout again, which is in the file now.
		REQUIRE(GetRememberedLayout(Test) == Remembered);
		REQUIRE(std::filesystem::is_regular_file(File));
		CHECK(LoadTestSettings(File).GetUiLayout() == Remembered);
		CHECK(CountLoggedProblems(Test.Capture) == 1);
	}

	TEST_CASE("Load Default Layout puts every panel back where the editor first has it, however it was left")
	{
		FEditorUiTest Test;
		const std::string Default = DescribeLayout(Test);

		SUBCASE("With the log in front of its row, and the keyboard in it")
		{
			Test.Click("Tab/Output Log");
		}
		SUBCASE("With the log in front of its row, and the keyboard in the viewport")
		{
			Test.Click("Tab/Output Log");
			Test.Click("Tab/Viewport");
		}
		SUBCASE("With the tabs of a row the other way around")
		{
			Test.DragBy("Tab/Content Browser", FVector2D(-150.0, 0.0));
		}
		SUBCASE("With the panel closed that is in front of its row")
		{
			ChooseInWindowMenu(Test, "Content Browser");
		}
		SUBCASE("With the panel closed that is behind another")
		{
			ChooseInWindowMenu(Test, "Output Log");
		}
		SUBCASE("With panels closed that have a place to themselves")
		{
			ChooseInWindowMenu(Test, "Viewport");
			ChooseInWindowMenu(Test, "Outliner");
			ChooseInWindowMenu(Test, "Output Log");
		}
		SUBCASE("With every panel closed")
		{
			for (const std::string_view Title : PanelTitles)
			{
				ChooseInWindowMenu(Test, Title);
			}
		}
		SUBCASE("With panels that float")
		{
			Test.DragBy("Tab/Outliner", FVector2D(-600.0, 80.0));
			Test.DragBy("Tab/Output Log", FVector2D(300.0, -200.0));
		}
		SUBCASE("With panels of other sizes")
		{
			DragViewportRightEdge(Test, -100.0);
			DragViewportBottomEdge(Test, -80.0);
		}
		SUBCASE("With the tree of the Content Browser made wider")
		{
			DragTreeEdge(Test, 60.0);
		}
		SUBCASE("With the tree made wider and the Content Browser behind the log")
		{
			DragTreeEdge(Test, 60.0);
			Test.Click("Tab/Output Log");
		}
		SUBCASE("With a layout that the editor remembered")
		{
			DragViewportRightEdge(Test, -100.0);
			DragTreeEdge(Test, 60.0);
			Test.Click("Tab/Output Log");
			RestartUi(Test);
		}
		REQUIRE(DescribeLayout(Test) != Default);

		ChooseInWindowMenu(Test, "Load Default Layout");

		CHECK(DescribeLayout(Test) == Default);
		// The default layout is what the editor then remembers.
		RestartUi(Test);
		CHECK(DescribeLayout(Test) == Default);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The tree that Load Default Layout made as wide as it first was can be dragged again")
	{
		FEditorUiTest Test;
		const FUiRectangle Before = Test.RequireItem("ContentBrowser/Tree");
		DragTreeEdge(Test, 60.0);
		ChooseInWindowMenu(Test, "Load Default Layout");
		REQUIRE(Test.RequireItem("ContentBrowser/Tree") == Before);

		DragTreeEdge(Test, 40.0);

		CHECK(Test.RequireItem("ContentBrowser/Tree").Right == Before.Right + 40.0f);
	}

	TEST_CASE("The Content Drawer is no part of the layout: the next user interface has it closed and as it first was")
	{
		FEditorUiTest Test;
		DrawFrameOf(Test, FEditorUi::LayoutSaveSeconds + 1.0);
		const std::string Stored = GetRememberedLayout(Test);
		REQUIRE_FALSE(Stored.empty());

		OpenDrawer(Test);
		const FUiRectangle Before = Test.RequireItem("ContentDrawer/Tree");
		DragDrawerTreeEdge(Test, 60.0);
		REQUIRE(Test.HasItem("ContentDrawer"));
		REQUIRE(Test.RequireItem("ContentDrawer/Tree").Right == Before.Right + 60.0f);

		// For as long as a change waits to be given to the editor, and as long again.
		DrawFrameOf(Test, FEditorUi::LayoutSaveSeconds + 1.0);
		DrawFrameOf(Test, FEditorUi::LayoutSaveSeconds + 1.0);
		CHECK(GetRememberedLayout(Test) == Stored);

		// Nor is the drawer, or how wide its tree was made, a part of what a user interface leaves that is destroyed
		// with it open.
		RestartUi(Test);
		CHECK(GetRememberedLayout(Test) == Stored);
		CHECK(GetRememberedLayout(Test).find("Content Drawer") == std::string::npos);
		CHECK_FALSE(Test.HasItem("ContentDrawer"));

		OpenDrawer(Test);
		CHECK(Test.RequireItem("ContentDrawer/Tree") == Before);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The tree of the Content Drawer stays as wide as it was left until Load Default Layout puts it back")
	{
		FEditorUiTest Test;
		const FUiRectangle PanelTree = Test.RequireItem("ContentBrowser/Tree");
		OpenDrawer(Test);
		const FUiRectangle Before = Test.RequireItem("ContentDrawer/Tree");
		DragDrawerTreeEdge(Test, 60.0);
		const FUiRectangle Dragged = Test.RequireItem("ContentDrawer/Tree");
		REQUIRE(Dragged.Right == Before.Right + 60.0f);

		// The tree of the panel is another, and as wide as it was. Closed and opened again, the drawer is as it was
		// left.
		PressDrawerKey(Test);
		REQUIRE_FALSE(Test.HasItem("ContentDrawer"));
		CHECK(Test.RequireItem("ContentBrowser/Tree") == PanelTree);
		OpenDrawer(Test);
		CHECK(Test.RequireItem("ContentDrawer/Tree") == Dragged);

		// Opening the menu closes the drawer, which is told of the default layout all the same.
		ChooseInWindowMenu(Test, "Load Default Layout");
		REQUIRE_FALSE(Test.HasItem("ContentDrawer"));
		OpenDrawer(Test);
		CHECK(Test.RequireItem("ContentDrawer/Tree") == Before);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A layout that cannot be taken is told of once, and the user interface is laid out by default")
	{
		FEditorUiTest Test;
		const std::string Default = DescribeLayout(Test);
		// A layout as the editor remembers one, and not the default one: the outliner is closed.
		ChooseInWindowMenu(Test, "Outliner");
		Test.Ui.reset();
		const std::string Real = GetRememberedLayout(Test);
		constexpr std::string_view OutlinerLine = "Outliner=0\n";
		const std::size_t OutlinerLineStart = Real.find(OutlinerLine);
		REQUIRE(OutlinerLineStart != std::string::npos);
		REQUIRE(Real.starts_with(FirstVersionBeginning));

		std::string Refused;
		std::string Reason;
		SUBCASE("Text that is no layout")
		{
			Refused = "[Window][Outliner]\nPos=60,60\nSize=400,400\n";
			Reason = "it does not begin as a layout of the editor's user interface does";
		}
		SUBCASE("A layout of which a character was changed")
		{
			Refused = Real;
			Refused[OutlinerLineStart + OutlinerLine.find('0')] = '1';
			Reason = "it is not as the editor wrote it";
		}
		SUBCASE("A layout that was cut short")
		{
			Refused = Real.substr(0, Real.size() / 2);
			Reason = "it is not as the editor wrote it";
		}
		SUBCASE("A layout of a later version of the format")
		{
			Refused = "WhiteWolfEditorLayout 2 " + Real.substr(FirstVersionBeginning.size());
			Reason = "it is of version 2 of the layout's format, and this editor reads version 1";
		}
		SUBCASE("A layout of no settings")
		{
			Refused = FUiLayoutText::Seal(std::string_view());
			Reason = "it holds no settings";
		}
		Test.Editor.SetUiLayout(Refused);
		REQUIRE(CountLoggedProblems(Test.Capture) == 0);

		CreateUi(Test);
		Test.DrawFrames(FirstFrameCount);

		CHECK(DescribeLayout(Test) == Default);
		const std::string Warning = std::format("The layout of the user interface was not restored: {}.", Reason);
		CHECK(CountWarnings(Test.Capture, Warning) == 1);
		CHECK(CountLoggedProblems(Test.Capture) == 1);

		// The user interface leaves its own layout in the place of the one that could not be taken, so the next one
		// begins without a warning.
		RestartUi(Test);
		CHECK(IsRememberedLayoutTaken(Test));
		CHECK(DescribeLayout(Test) == Default);
		CHECK(CountLoggedProblems(Test.Capture) == 1);
	}

	TEST_CASE("The editor's own part of a layout closes the panels that its lines say are closed, and no others")
	{
		FEditorUiTest Test;
		Test.Ui.reset();
		const std::string Real = GetRememberedLayout(Test);

		std::string Part;
		std::vector<std::string_view> Closed;
		SUBCASE("A layout without the part has every panel open")
		{
			// Nothing follows what the library wrote of its windows.
			Part.clear();
		}
		SUBCASE("So has one whose part has no lines")
		{
			Part = PanelsHeading;
			Part += "\n";
		}
		SUBCASE("Lines that name no panel, or say neither open nor closed, say nothing")
		{
			Part = PanelsHeading;
			Part += "No Such Panel=0\nOutliner\n=0\nDetails=\nViewport=2\nOutput Log=00\n Outliner=0\nOutliner=0 \n"
					"outliner=0\nContent Browser=false\n\n";
		}
		SUBCASE("A line that says nothing leaves a panel as the lines before it left it")
		{
			Part = PanelsHeading;
			Part += "Viewport=0\nViewport=2\nOutput Log=0\nOutput Log=\nDetails=0\nDetails=10\n\n";
			Closed = {"Viewport", "Output Log", "Details"};
		}
		SUBCASE("A panel that is named twice is as its last line says")
		{
			Part = PanelsHeading;
			Part += "Outliner=0\nOutliner=1\nDetails=1\nDetails=0\n\n";
			Closed = {"Details"};
		}
		SUBCASE("A line among others that say nothing is read")
		{
			Part = PanelsHeading;
			Part += "No Such Panel=0\nContent Browser=0\nOutliner\n\n";
			Closed = {"Content Browser"};
		}
		SUBCASE("Another entry of the editor's part says nothing of the panels")
		{
			Part = "[WhiteWolfEditor][Other]\nOutliner=0\nDetails=0\n\n";
		}
		SUBCASE("Every panel can be closed")
		{
			Closed.assign(PanelTitles.begin(), PanelTitles.end());
			Part = MakePanelsPart(Closed);
		}
		Test.Editor.SetUiLayout(ReplacePanelsPart(Real, Part));

		CreateUi(Test);
		Test.DrawFrames(FirstFrameCount);

		for (const std::string_view Title : PanelTitles)
		{
			INFO("Tab of: ", std::string(Title));
			const bool bIsClosed = std::ranges::find(Closed, Title) != Closed.end();
			CHECK(Test.HasItem(std::format("Tab/{}", Title)) != bIsClosed);
		}
		CHECK(CountLoggedProblems(Test.Capture) == 0);

		// What this user interface leaves names every panel once, as it is.
		Test.Ui.reset();
		CHECK(GetRememberedLayout(Test).find(MakePanelsPart(Closed)) != std::string::npos);
	}

	TEST_CASE("A window that has to be answered is no part of the layout")
	{
		FEditorUiTest Test;
		DrawFrameOf(Test, FEditorUi::LayoutSaveSeconds + 1.0);
		const std::string Stored = GetRememberedLayout(Test);
		REQUIRE_FALSE(Stored.empty());

		Test.Click("Menu/Help");
		Test.Click("Menu/Help/About White Wolf Engine");
		REQUIRE(Test.HasItem("About/Close"));
		// For as long as a change waits to be given to the editor, and as long again.
		DrawFrameOf(Test, FEditorUi::LayoutSaveSeconds + 1.0);
		DrawFrameOf(Test, FEditorUi::LayoutSaveSeconds + 1.0);
		CHECK(GetRememberedLayout(Test) == Stored);

		// Nor is the window a part of what a user interface leaves that is destroyed with it open.
		Test.Ui.reset();
		CHECK(GetRememberedLayout(Test) == Stored);
	}

	TEST_CASE("A panel that is closed or opened is a change of the layout, which waits as long as any other")
	{
		FEditorUiTest Test;
		DrawFrameOf(Test, FEditorUi::LayoutSaveSeconds + 1.0);
		const std::string Stored = GetRememberedLayout(Test);
		REQUIRE(Stored.find(MakePanelsPart({})) != std::string::npos);

		// The log is behind the Content Browser: nothing that can be seen moves when it is closed.
		ChooseInWindowMenu(Test, "Output Log");
		REQUIRE_FALSE(Test.HasItem("Tab/Output Log"));
		CHECK(GetRememberedLayout(Test) == Stored);

		DrawFrameOf(Test, FEditorUi::LayoutSaveSeconds - 1.0);
		CHECK(GetRememberedLayout(Test) == Stored);

		DrawFrameOf(Test, 1.5);
		CHECK(GetRememberedLayout(Test).find(MakePanelsPart({"Output Log"})) != std::string::npos);

		ChooseInWindowMenu(Test, "Output Log");
		REQUIRE(Test.HasItem("Tab/Output Log"));
		DrawFrameOf(Test, FEditorUi::LayoutSaveSeconds + 1.0);
		CHECK(GetRememberedLayout(Test).find(MakePanelsPart({})) != std::string::npos);
	}

	TEST_CASE("A layout that was left on a surface of one size fits a surface of another")
	{
		FEditorUiTest Test;
		Test.Click("Tab/Output Log");
		const FUiRectangle Before = Test.RequireItem("Viewport");
		const float RoomBeside = static_cast<float>(FEditorUiTest::DefaultWidth) - Before.Right;
		const float RoomBelow = static_cast<float>(FEditorUiTest::DefaultHeight) - Before.Bottom;
		const std::string Left = DescribeLayout(Test);

		int32 Width = 0;
		int32 Height = 0;
		SUBCASE("A larger one")
		{
			Width = 1600;
			Height = 900;
		}
		SUBCASE("A smaller one")
		{
			Width = 800;
			Height = 600;
		}
		Test.Ui.reset();
		Test.Target = CreateTestTarget(*Test.Device, Width, Height);
		CreateUi(Test);
		Test.DrawFrames(FirstFrameCount);

		// Every panel is on the surface, and the log still in front of its row.
		for (const std::string_view Title : PanelTitles)
		{
			INFO("Tab of: ", std::string(Title));
			const FUiRectangle Tab = Test.RequireItem(std::format("Tab/{}", Title));
			CHECK(Tab.Left >= 0.0f);
			CHECK(Tab.Top >= 0.0f);
			CHECK(Tab.Right <= static_cast<float>(Width));
			CHECK(Tab.Bottom <= static_cast<float>(Height));
		}
		CHECK(Test.HasItem("OutputLog/Verbosity"));
		// The panels beside the viewport and below it are as large as they were left, and the viewport has the rest.
		const FUiRectangle Viewport = Test.RequireItem("Viewport");
		CHECK(Viewport.Left == Before.Left);
		CHECK(Viewport.Top == Before.Top);
		CHECK(static_cast<float>(Width) - Viewport.Right == RoomBeside);
		CHECK(static_cast<float>(Height) - Viewport.Bottom == RoomBelow);

		// On a surface of the first size again, the layout is as it was left there.
		Test.Ui.reset();
		Test.Target = CreateTestTarget(*Test.Device, FEditorUiTest::DefaultWidth, FEditorUiTest::DefaultHeight);
		CreateUi(Test);
		Test.DrawFrames(FirstFrameCount);
		CHECK(DescribeLayout(Test) == Left);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The tab of an asset is no part of a layout: none is there at the next start, nor a place of one")
	{
		FEditorUiTest Test;
		const std::string Default = DescribeLayout(Test);
		OpenCubeEditor(Test);
		REQUIRE_FALSE(Test.HasItem("Viewport"));

		RestartUi(Test);

		// The layout that the user interface left has the windows of the panels and none of the tab, which Dear ImGui
		// would write under the part of its name after "###".
		std::string Error;
		const std::optional<std::string_view> Settings = FUiLayoutText::Open(GetRememberedLayout(Test), Error);
		INFO("Error: ", Error);
		REQUIRE(Settings.has_value());
		REQUIRE(Settings->find("[Window][Viewport]") != std::string_view::npos);
		CHECK(Settings->find("[Window][AssetEditor/") == std::string_view::npos);
		// The viewport, which the tab was in front of, is shown, as it is in the default layout.
		CHECK_FALSE(Test.HasItem(CubeTab));
		CHECK_FALSE(Test.HasItem(CubeEditor));
		CHECK(DescribeLayout(Test) == Default);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The place that the tab of an asset was dragged to beside a panel is gone with the tab at the next start")
	{
		FEditorUiTest Test;
		const std::string Default = DescribeLayout(Test);
		RestartUi(Test);
		REQUIRE(DescribeLayout(Test) == Default);
		const int32 DefaultNodeCount = CountRememberedDockNodes(Test);

		// The tab is let go of on the right half of the place that it shares with the viewport, which the two then
		// have a half of each.
		OpenCubeEditor(Test);
		const FUiRectangle Shared = Test.RequireItem(CubeEditor);
		Test.DragBetween(Test.RequireItem(CubeTab).GetCenter(), Shared.GetCenter() + FVector2D(RightHalfOffset, 0.0));
		REQUIRE(Test.HasItem("Viewport"));
		REQUIRE(Test.RequireItem(CubeEditor).Left >= Test.RequireItem("Viewport").Right);

		// The layout that the user interface leaves has the two places, and the next one takes it without the one that
		// no panel is in.
		RestartUi(Test);
		CHECK(CountRememberedDockNodes(Test) == DefaultNodeCount + 2);
		CHECK_FALSE(Test.HasItem(CubeTab));
		CHECK(DescribeLayout(Test) == Default);

		// What that one leaves has no more places than the default layout: none is kept from one start to the next.
		RestartUi(Test);
		CHECK(CountRememberedDockNodes(Test) == DefaultNodeCount);
		CHECK(DescribeLayout(Test) == Default);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A row of tabs keeps its panel in front when the place of an asset's tab beside it goes")
	{
		FEditorUiTest Test;
		OpenCubeEditor(Test);
		// The tab is let go of in the middle of the row below the viewport, which makes it a tab of that row, and then
		// on the right half of the row, which the log and the Content Browser then have the left half of.
		const FUiRectangle Viewport = Test.RequireItem(CubeEditor);
		const double RowTop = Test.RequireItem("Tab/Content Browser").Top;
		const double RowBottom = Test.RequireItem("StatusBar").Top;
		Test.DragBetween(
			Test.RequireItem(CubeTab).GetCenter(), FVector2D(Viewport.GetCenter().x, (RowTop + RowBottom) * 0.5));
		REQUIRE(Test.RequireItem(CubeTab).Top == static_cast<float>(RowTop));
		const FUiRectangle Row = Test.RequireItem(CubeEditor);
		Test.DragBetween(Test.RequireItem(CubeTab).GetCenter(), Row.GetCenter() + FVector2D(RightHalfOffset, 0.0));
		REQUIRE(Test.HasItem("Tab/Content Browser"));
		REQUIRE(Test.RequireItem(CubeEditor).Left >= Test.RequireItem("Tab/Content Browser").Right);

		// The log is brought in front of the Content Browser, which the row showed when the tab left it.
		Test.Click("Tab/Output Log");
		REQUIRE(Test.HasItem("OutputLog/Verbosity"));
		REQUIRE_FALSE(Test.HasItem("ContentBrowser/Tree"));

		RestartUi(Test);

		CHECK_FALSE(Test.HasItem(CubeTab));
		CHECK(Test.HasItem("OutputLog/Verbosity"));
		CHECK_FALSE(Test.HasItem("ContentBrowser/Tree"));
		// The row has the whole of its room again.
		CHECK(Test.RequireItem("OutputLog/Messages").Right > Row.GetCenter().x + RightHalfOffset);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A row whose tab in front was an asset's shows one of its panels at the next start")
	{
		FEditorUiTest Test;
		OpenCubeEditor(Test);
		// The tab is let go of in the middle of the row below the viewport, which makes it a tab of that row, in front.
		const FUiRectangle Viewport = Test.RequireItem(CubeEditor);
		const double RowTop = Test.RequireItem("Tab/Content Browser").Top;
		const double RowBottom = Test.RequireItem("StatusBar").Top;
		Test.DragBetween(
			Test.RequireItem(CubeTab).GetCenter(), FVector2D(Viewport.GetCenter().x, (RowTop + RowBottom) * 0.5));
		REQUIRE(Test.RequireItem(CubeTab).Top == static_cast<float>(RowTop));
		REQUIRE_FALSE(Test.HasItem("ContentBrowser/Tree"));
		REQUIRE_FALSE(Test.HasItem("OutputLog/Verbosity"));
		// The editor is given the layout with the tab in front of the row.
		DrawFrameOf(Test, FEditorUi::LayoutSaveSeconds + 1.0);

		RestartUi(Test);

		// Which of the two panels is in front is the library's choice; the row shows one of them, and both are there.
		CHECK_FALSE(Test.HasItem(CubeTab));
		CHECK(Test.HasItem("Tab/Content Browser"));
		CHECK(Test.HasItem("Tab/Output Log"));
		CHECK(Test.HasItem("ContentBrowser/Tree") != Test.HasItem("OutputLog/Verbosity"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The middle of the panels keeps its place at the next start when the viewport was dragged out of it")
	{
		FEditorUiTest Test;
		// The viewport's tab is let go of in the middle of the row below it: the place that it leaves is the middle of
		// the space that the panels are docked in, which Dear ImGui keeps with nothing in it.
		const FUiRectangle Viewport = Test.RequireItem("Viewport");
		const double RowTop = Test.RequireItem("Tab/Content Browser").Top;
		const double RowBottom = Test.RequireItem("StatusBar").Top;
		Test.DragBetween(Test.RequireItem("Tab/Viewport").GetCenter(),
			FVector2D(Viewport.GetCenter().x, (RowTop + RowBottom) * 0.5));
		REQUIRE(Test.RequireItem("Tab/Viewport").Top == static_cast<float>(RowTop));
		const std::string Left = DescribeLayout(Test);

		RestartUi(Test);

		// That place is no half that the tab of an asset left: the row below it does not take its room.
		CHECK(DescribeLayout(Test) == Left);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}
}
