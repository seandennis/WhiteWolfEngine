#include "Assets/TestAssets.h"
#include "Editor.h"
#include "Input/InputEvent.h"
#include "Input/Key.h"
#include "Input/MouseButton.h"
#include "Math/Vector.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Ui/TestEditorUi.h"
#include "Ui/UiRectangle.h"

#include <doctest/doctest.h>

#include <cmath>
#include <format>
#include <string>
#include <string_view>
#include <vector>

// The window of the outliner where it has no rows: the bar along its top where the panel floats, which the library
// takes for a part of the window and for no item, and the empty part of the list below the rows. What a click on a row
// does is with the tests of the user interface as a whole.

namespace
{
	std::string Row(int64 EntityId)
	{
		return std::format("Outliner/{}", EntityId);
	}

	/** Creates an entity in the scene, selects it alone and returns its identifier. */
	int64 CreateSelectedEntity(FEditorUiTest& Test, std::string_view Name)
	{
		const int64 EntityId = Test.Editor.GetScene().CreateEntity(std::string(Name))->GetId();
		Test.Editor.SetSelection({EntityId});
		Test.DrawFrames(3);
		return EntityId;
	}

	/**
	 * Drags the outliner out of its place, after which it is a window of its own with a bar along its top, and returns
	 * a point on that bar: above the field that is searched with, by as much as the field is high.
	 */
	FVector2D FloatOutliner(FEditorUiTest& Test)
	{
		Test.DragBy("Tab/Outliner", FVector2D(-600.0, 80.0));
		REQUIRE_FALSE(Test.HasItem("Tab/Outliner"));
		const FUiRectangle Search = Test.RequireItem("Outliner/Search");
		return FVector2D(Search.GetCenter().x, static_cast<double>(Search.Top - Search.GetHeight()));
	}

	/**
	 * Clicks twice at a place on the surface, quickly enough to be one double click, after letting more than the time
	 * of a double click pass, so that the two clicks are not counted with clicks before them at the same place.
	 */
	void DoubleClickAt(FEditorUiTest& Test, const FVector2D& Position)
	{
		constexpr int32 PauseFrameCount = 30;
		Test.DrawFrames(PauseFrameCount);
		Test.ClickAt(Position);
		Test.ClickAt(Position);
	}

	/** Returns true if two places on the surface are no more than a pixel apart. */
	bool IsWithinAPixel(float First, float Second)
	{
		return std::abs(First - Second) <= 1.0f;
	}
}

TEST_SUITE("FOutlinerPanel window")
{
	TEST_CASE("A click on the bar of the outliner, where the panel floats, leaves what is selected as it is")
	{
		FEditorUiTest Test;
		const int64 Player = CreateSelectedEntity(Test, "Player");
		const FVector2D OnBar = FloatOutliner(Test);
		REQUIRE(Test.Editor.GetSelection() == std::vector<int64>{Player});

		Test.ClickAt(OnBar);

		CHECK(Test.Editor.GetSelection() == std::vector<int64>{Player});
		CHECK(Test.HasItem(Row(Player)));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A double click on the bar of the floating outliner folds it up and leaves what is selected as it is")
	{
		FEditorUiTest Test;
		const int64 Player = CreateSelectedEntity(Test, "Player");
		const FVector2D OnBar = FloatOutliner(Test);

		DoubleClickAt(Test, OnBar);

		REQUIRE_FALSE(Test.HasItem("Outliner/Search"));
		CHECK(Test.Editor.GetSelection() == std::vector<int64>{Player});
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A double click on the bar of the folded-up outliner unfolds it and leaves what is selected as it is")
	{
		FEditorUiTest Test;
		const int64 Player = CreateSelectedEntity(Test, "Player");
		const FVector2D OnBar = FloatOutliner(Test);
		DoubleClickAt(Test, OnBar);
		REQUIRE_FALSE(Test.HasItem("Outliner/Search"));
		// Selected again, so that the case is about the double click that unfolds the panel alone: the one that folds
		// it up is the case before's.
		Test.Editor.SetSelection({Player});
		Test.DrawFrames(3);

		DoubleClickAt(Test, OnBar);

		REQUIRE(Test.HasItem(Row(Player)));
		CHECK(Test.Editor.GetSelection() == std::vector<int64>{Player});
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Dragging the floating outliner by its bar moves it and leaves what is selected as it is")
	{
		FEditorUiTest Test;
		const int64 Player = CreateSelectedEntity(Test, "Player");
		const FVector2D OnBar = FloatOutliner(Test);
		const FUiRectangle SearchBefore = Test.RequireItem("Outliner/Search");

		// The press that begins the drag is on the bar, and the button is held there from then on.
		const FVector2D Distance(40.0, 30.0);
		Test.HoldDragBetween(OnBar, OnBar + Distance);
		CHECK(Test.Editor.GetSelection() == std::vector<int64>{Player});
		Test.ReleaseMouseButton();

		REQUIRE_FALSE(Test.HasItem("Tab/Outliner"));
		const FUiRectangle SearchAfter = Test.RequireItem("Outliner/Search");
		CHECK(IsWithinAPixel(SearchAfter.Left, SearchBefore.Left + static_cast<float>(Distance.x)));
		CHECK(IsWithinAPixel(SearchAfter.Top, SearchBefore.Top + static_cast<float>(Distance.y)));
		CHECK(Test.Editor.GetSelection() == std::vector<int64>{Player});
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A click below the rows of the outliner, where the panel floats, selects nothing, as where it is docked")
	{
		FEditorUiTest Test;
		CreateSelectedEntity(Test, "Player");
		FloatOutliner(Test);

		Test.Click("Outliner/Empty");

		CHECK(Test.Editor.GetSelection().empty());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A right click on the bar of the floating outliner opens no menu")
	{
		FEditorUiTest Test;
		const FVector2D OnBar = FloatOutliner(Test);

		Test.ClickAt(OnBar, EMouseButton::Right);

		CHECK_FALSE(Test.HasItem("Outliner/Menu/Create Entity"));
		CHECK(Test.HasItem("Outliner/Search"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A right click that ends on the bar of the floating outliner leaves its open menu where it is")
	{
		FEditorUiTest Test;
		const FVector2D OnBar = FloatOutliner(Test);
		Test.Click("Outliner/Empty", EMouseButton::Right);
		const FUiRectangle EntryBefore = Test.RequireItem("Outliner/Menu/Create Entity");

		// The right button goes down on the entry of the menu, which it does not choose, and comes up on the bar, while
		// the menu is open over the panel.
		Test.MoveMouse(EntryBefore.GetCenter());
		Test.Input.HandleMouseButtonEvent(EMouseButton::Right, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.MoveMouse(OnBar);
		Test.ReleaseMouseButton(EMouseButton::Right);

		const FUiRectangle EntryAfter = Test.RequireItem("Outliner/Menu/Create Entity");
		CHECK(EntryAfter.Left == EntryBefore.Left);
		CHECK(EntryAfter.Top == EntryBefore.Top);
		CHECK(Test.Editor.GetScene().GetRootEntities().empty());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Shift+F10 in the outliner opens the menu that creates an entity, wherever the mouse is")
	{
		FEditorUiTest Test;
		const FVector2D OnBar = FloatOutliner(Test);
		// A click below the rows gives the outliner the keyboard. The scene has no rows that would have a menu of their
		// own.
		Test.Click("Outliner/Empty");
		SUBCASE("The mouse on the bar of the panel")
		{
			Test.MoveMouse(OnBar);
		}
		SUBCASE("The mouse on the status bar, away from the panel, which floats over the middle of the window")
		{
			const FUiRectangle StatusBar = Test.RequireItem("StatusBar");
			REQUIRE(StatusBar.Top > Test.RequireItem("Outliner/Empty").Bottom);
			Test.MoveMouse(StatusBar.GetCenter());
		}

		Test.PressKey(EKey::F10, {EKey::LeftShift});

		CHECK(Test.HasItem("Outliner/Menu/Create Entity"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Shift+F10 opens the menu of the outliner also in the frame in which a right click elsewhere ends")
	{
		FEditorUiTest Test;
		// A click below the rows gives the outliner the keyboard. The right button then goes down on the status bar,
		// far from the panel, with Shift held.
		Test.Click("Outliner/Empty");
		Test.MoveMouse(Test.RequireItem("StatusBar").GetCenter());
		Test.Input.HandleKeyEvent(EKey::LeftShift, EInputEvent::Pressed);
		Test.Input.HandleMouseButtonEvent(EMouseButton::Right, EInputEvent::Pressed);
		Test.DrawFrame();

		// F10 goes down and the right button comes up in one frame, which the library takes in whole, the key first.
		Test.Input.HandleKeyEvent(EKey::F10, EInputEvent::Pressed);
		Test.Input.HandleMouseButtonEvent(EMouseButton::Right, EInputEvent::Released);
		Test.DrawFrame();
		Test.Input.HandleKeyEvent(EKey::F10, EInputEvent::Released);
		Test.Input.HandleKeyEvent(EKey::LeftShift, EInputEvent::Released);
		Test.DrawFrames(3);

		CHECK(Test.HasItem("Outliner/Menu/Create Entity"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A right click below the rows of the floating outliner opens the menu that creates an entity")
	{
		FEditorUiTest Test;
		FloatOutliner(Test);

		Test.Click("Outliner/Empty", EMouseButton::Right);
		REQUIRE(Test.HasItem("Outliner/Menu/Create Entity"));
		Test.Click("Outliner/Menu/Create Entity");

		CHECK(Test.Editor.GetScene().GetRootEntities().size() == 1);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}
}
