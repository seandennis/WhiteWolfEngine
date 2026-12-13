#include "Assets/TestAssets.h"
#include "Editor.h"
#include "History/UndoHistory.h"
#include "Input/InputEvent.h"
#include "Input/Key.h"
#include "Input/MouseButton.h"
#include "Json/JsonValue.h"
#include "Math/Vector.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Ui/Panels/TestContentBrowser.h"
#include "Ui/Panels/TestViewport.h"
#include "Ui/TestEditorUi.h"
#include "Ui/UiRectangle.h"
#include "Viewport/ViewportCamera.h"

#include <doctest/doctest.h>

#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The text field that the row of an entity turns into, where the library does not look after it: in the frames around
// the one in which it is given the keyboard, the frame after the renaming began, by which the keyboard may be something
// else's and a button of the mouse may have gone down; while its row or its panel is out of sight, of which the library
// says nothing; and when a renaming is asked for while a name is being typed. What typing a name does is with the tests
// of the user interface as a whole.

namespace
{
	std::string Row(int64 EntityId)
	{
		return std::format("Outliner/{}", EntityId);
	}

	/** Creates an entity through a command, selects it alone and returns its identifier. */
	int64 CreateSelectedEntity(FEditorUiTest& Test, std::string_view Name)
	{
		const int64 EntityId =
			RunCommand(Test, "Entity.Create", std::format(R"({{"Name": "{}"}})", Name)).FindMember("Id")->GetInteger();
		Test.Editor.SetSelection({EntityId});
		Test.DrawFrames(3);
		return EntityId;
	}

	/** Saves a scene with one entity of the given name as a file of the project, and leaves a new scene to edit. */
	void SaveSceneWithEntity(FEditorUiTest& Test, std::string_view File, std::string_view EntityName)
	{
		RunCommand(Test, "Entity.Create", std::format(R"({{"Name": "{}"}})", EntityName));
		RunCommand(Test, "Scene.Save", std::format(R"({{"Path": "{}"}})", File));
		RunCommand(Test, "Scene.New");
	}

	/** Types the name of a scene into the window that opens one, which is open, and confirms it. */
	void AnswerOpenSceneWindow(FEditorUiTest& Test, std::string_view File)
	{
		REQUIRE(Test.HasItem("OpenScene/Path"));
		Test.Type(File);
		Test.PressKey(EKey::Enter);
	}

	/** Creates an entity below another through a command and returns its identifier. */
	int64 CreateChildEntity(FEditorUiTest& Test, std::string_view Name, int64 ParentId)
	{
		const std::string Arguments = std::format(R"({{"Name": "{}", "Parent": {}}})", Name, ParentId);
		return RunCommand(Test, "Entity.Create", Arguments).FindMember("Id")->GetInteger();
	}

	/** Clicks on the arrow of the row of an entity, which opens the row or closes it. */
	void ClickArrow(FEditorUiTest& Test, int64 EntityId)
	{
		const FUiRectangle Place = Test.RequireItem(Row(EntityId));
		Test.ClickAt(FVector2D(Place.Left + 8.0, Place.GetCenter().y));
	}

	/**
	 * Presses F2 and, in the frame after, a button of the mouse where the mouse is, and lets go of both. The button
	 * goes down in the frame in which the library would give the field of the name the keyboard.
	 */
	void PressMouseInFrameAfterF2(FEditorUiTest& Test, EMouseButton Button)
	{
		Test.Input.HandleKeyEvent(EKey::F2, EInputEvent::Pressed);
		Test.DrawFrame();
		REQUIRE(Test.HasItem("Outliner/Rename"));
		Test.Input.HandleMouseButtonEvent(Button, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleMouseButtonEvent(Button, EInputEvent::Released);
		Test.DrawFrame();
		Test.Input.HandleKeyEvent(EKey::F2, EInputEvent::Released);
		Test.DrawFrames(3);
	}

	/**
	 * Returns a place on the picture of the viewport, in the corner below its toolbar's side, which the gizmo of what
	 * is selected does not reach: a press there is on the scene, and on nothing in it.
	 */
	FVector2D FindPlaceOnPicture(const FEditorUiTest& Test)
	{
		constexpr double FromCorner = 24.0;
		const FUiRectangle Picture = Test.RequireItem("Viewport");
		const FVector2D Place(
			static_cast<double>(Picture.Left) + FromCorner, static_cast<double>(Picture.Bottom) - FromCorner);
		const std::optional<FUiRectangle> Gizmo = Test.Ui->FindItem("Viewport/Gizmo");
		const bool bIsOnGizmo = Gizmo.has_value() && Place.x >= static_cast<double>(Gizmo->Left) &&
			Place.x < static_cast<double>(Gizmo->Right) && Place.y >= static_cast<double>(Gizmo->Top) &&
			Place.y < static_cast<double>(Gizmo->Bottom);
		REQUIRE_FALSE(bIsOnGizmo);
		return Place;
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
}

TEST_SUITE("FOutlinerPanel renaming")
{
	TEST_CASE("A window that a key opens in the frame after F2 has the keyboard, and the renaming is given up")
	{
		FContentBrowserTest Test;
		SaveSceneWithEntity(Test, "Town.wwscene", "Mayor");
		CreateSelectedEntity(Test, "Player");

		// F2 and Ctrl+O in two frames that follow each other: the second is the frame in which the library would give
		// the field of the name the keyboard.
		Test.Input.HandleKeyEvent(EKey::F2, EInputEvent::Pressed);
		Test.DrawFrame();
		REQUIRE(Test.HasItem("Outliner/Rename"));
		Test.Input.HandleKeyEvent(EKey::LeftControl, EInputEvent::Pressed);
		Test.Input.HandleKeyEvent(EKey::O, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleKeyEvent(EKey::F2, EInputEvent::Released);
		Test.Input.HandleKeyEvent(EKey::O, EInputEvent::Released);
		Test.DrawFrame();
		Test.SetKeyDown(EKey::LeftControl, false);
		Test.DrawFrames(3);
		REQUIRE(Test.HasItem("OpenScene/Path"));
		CHECK_FALSE(Test.HasItem("Outliner/Rename"));

		// What is typed is the window's, whose field has the keyboard: it names the scene that Enter opens. Typed into
		// the field of the row, it would be the name of the entity.
		AnswerOpenSceneWindow(Test, "Town.wwscene");
		CHECK_FALSE(Test.HasItem("OpenScene/Path"));
		CHECK(Test.Editor.GetScene().FindEntityByName("Mayor") != nullptr);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A button that is pressed in the frame after F2 is clicked, and the renaming is given up")
	{
		FEditorUiTest Test;
		const int64 Player = CreateSelectedEntity(Test, "Player");
		Test.MoveMouse(Test.RequireItem("Toolbar/Play").GetCenter());

		// The toolbar is laid out before the outliner: its button has taken the keyboard by the time the outliner
		// looks.
		PressMouseInFrameAfterF2(Test, EMouseButton::Left);

		CHECK_FALSE(Test.HasItem("Outliner/Rename"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
		REQUIRE(Test.Editor.IsPlaying());
		CHECK(Test.Editor.GetScene().FindEntityById(Player)->GetName() == "Player");
		Test.Editor.StopPlay();
	}

	TEST_CASE("A press in the frame after F2 is taken where it lands, and the renaming is given up")
	{
		FEditorUiTest Test;
		const int64 Player = CreateSelectedEntity(Test, "Player");
		const int64 Enemy = CreateSelectedEntity(Test, "Enemy");
		Test.Editor.SetSelection({Player});
		Test.DrawFrames(3);
		const std::vector<std::string> Steps = Test.Editor.GetHistory().GetUndoStepNames();

		// The viewport is laid out after the outliner, and so is the row of an entity below the one that is renamed:
		// with the field laid out, the library would hold the field when the press is looked at there.
		SUBCASE("The left button on the picture of the viewport, where a click on nothing selects nothing")
		{
			Test.MoveMouse(FindPlaceOnPicture(Test));

			PressMouseInFrameAfterF2(Test, EMouseButton::Left);

			CHECK(Test.Editor.GetSelection().empty());
		}
		SUBCASE("The right button on the picture of the viewport, which flies the camera")
		{
			Test.MoveMouse(FindPlaceOnPicture(Test));
			Test.Input.HandleKeyEvent(EKey::F2, EInputEvent::Pressed);
			Test.DrawFrame();
			REQUIRE(Test.HasItem("Outliner/Rename"));
			Test.Input.HandleMouseButtonEvent(EMouseButton::Right, EInputEvent::Pressed);
			Test.DrawFrame();
			Test.Input.HandleKeyEvent(EKey::F2, EInputEvent::Released);
			Test.DrawFrame();

			const float Yaw = Test.Editor.GetViewportCamera().Yaw;
			MoveBy(Test, FVector2D(40.0, 0.0));
			CHECK(Test.Editor.GetViewportCamera().Yaw != Yaw);
			Release(Test, EMouseButton::Right);
			Test.DrawFrames(3);
			CHECK(Test.Editor.GetSelection() == std::vector<int64>{Player});
		}
		SUBCASE("The left button on the row of another entity, which is selected")
		{
			Test.MoveMouse(Test.RequireItem(Row(Enemy)).GetCenter());

			PressMouseInFrameAfterF2(Test, EMouseButton::Left);

			CHECK(Test.Editor.GetSelection() == std::vector<int64>{Enemy});
		}

		// The row is a row again, and nothing was given a name.
		CHECK_FALSE(Test.HasItem("Outliner/Rename"));
		REQUIRE(Test.HasItem(Row(Player)));
		CHECK(Test.Editor.GetScene().FindEntityById(Player)->GetName() == "Player");
		CHECK(Test.Editor.GetScene().FindEntityById(Enemy)->GetName() == "Enemy");
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == Steps);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("F2 that comes with a press on a button begins no renaming, and the button is clicked")
	{
		FEditorUiTest Test;
		const int64 Player = CreateSelectedEntity(Test, "Player");
		Test.MoveMouse(Test.RequireItem("Toolbar/Play").GetCenter());

		// The key and the button go down between two frames, and are taken in together.
		Test.Input.HandleKeyEvent(EKey::F2, EInputEvent::Pressed);
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		Test.DrawFrame();
		CHECK_FALSE(Test.HasItem("Outliner/Rename"));
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
		Test.DrawFrame();
		Test.Input.HandleKeyEvent(EKey::F2, EInputEvent::Released);
		Test.DrawFrames(3);

		// What was asked while the button was down has not waited for it to come up.
		CHECK_FALSE(Test.HasItem("Outliner/Rename"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
		REQUIRE(Test.Editor.IsPlaying());
		CHECK(Test.Editor.GetScene().FindEntityById(Player)->GetName() == "Player");
		Test.Editor.StopPlay();
	}

	TEST_CASE("F2 begins no renaming while a button of the mouse is held, and what the button holds goes on")
	{
		FEditorUiTest Test;
		const int64 Player = CreateSelectedEntity(Test, "Player");

		// The right button down on the picture of the viewport flies its camera, which turns with the mouse.
		PressAt(Test, FindPlaceOnPicture(Test), EMouseButton::Right);
		const float YawWhenPressed = Test.Editor.GetViewportCamera().Yaw;
		MoveBy(Test, FVector2D(40.0, 0.0));
		const float YawBeforeKey = Test.Editor.GetViewportCamera().Yaw;
		REQUIRE(YawBeforeKey != YawWhenPressed);

		Test.PressKey(EKey::F2);

		// A field would have asked for the keyboard, and the library would have let go of the picture for it.
		CHECK_FALSE(Test.HasItem("Outliner/Rename"));
		MoveBy(Test, FVector2D(40.0, 0.0));
		CHECK(Test.Editor.GetViewportCamera().Yaw != YawBeforeKey);
		Release(Test, EMouseButton::Right);
		Test.DrawFrames(3);

		CHECK_FALSE(Test.HasItem("Outliner/Rename"));
		CHECK(Test.Editor.GetScene().FindEntityById(Player)->GetName() == "Player");
		// Asked for with the hand off the mouse, the renaming begins.
		Test.PressKey(EKey::F2);
		CHECK(Test.HasItem("Outliner/Rename"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A renaming that a menu asked for is not begun in the frame in which a window to be answered opens")
	{
		FContentBrowserTest Test;
		SaveSceneWithEntity(Test, "Town.wwscene", "Mayor");
		const int64 Player = CreateSelectedEntity(Test, "Player");

		// Rename is chosen in the menu of the row while Ctrl is held, and O goes down in the next frame: the one in
		// which the outliner would begin the renaming that the menu asked for, and in which the menu bar, laid out
		// before it, opens the window.
		Test.Click(Row(Player), EMouseButton::Right);
		Test.MoveMouse(Test.RequireItem("Outliner/Menu/Rename").GetCenter());
		Test.SetKeyDown(EKey::LeftControl, true);
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
		Test.DrawFrame();
		Test.Input.HandleKeyEvent(EKey::O, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleKeyEvent(EKey::O, EInputEvent::Released);
		Test.DrawFrame();
		Test.SetKeyDown(EKey::LeftControl, false);
		Test.DrawFrames(3);
		REQUIRE(Test.HasItem("OpenScene/Path"));
		CHECK_FALSE(Test.HasItem("Outliner/Rename"));

		SUBCASE("The window is answered, and what is typed names the scene that it opens")
		{
			AnswerOpenSceneWindow(Test, "Town.wwscene");
			CHECK_FALSE(Test.HasItem("OpenScene/Path"));
			CHECK(Test.Editor.GetScene().FindEntityByName("Mayor") != nullptr);
		}
		SUBCASE("The window is given up, and the entity is there under its name")
		{
			Test.PressKey(EKey::Escape);
			REQUIRE_FALSE(Test.HasItem("OpenScene/Path"));
			REQUIRE(Test.HasItem(Row(Player)));
			CHECK(Test.Editor.GetScene().FindEntityById(Player)->GetName() == "Player");
		}

		// What was asked has not waited behind the window: no row is a field once the window is gone.
		Test.DrawFrames(3);
		CHECK_FALSE(Test.HasItem("Outliner/Rename"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("F2 for the entity whose name is being typed changes nothing: the typing goes on")
	{
		FEditorUiTest Test;
		const int64 Player = CreateSelectedEntity(Test, "Player");
		Test.PressKey(EKey::F2);
		REQUIRE(Test.HasItem("Outliner/Rename"));
		Test.Type("Hero");
		const std::vector<std::string> Steps = Test.Editor.GetHistory().GetUndoStepNames();

		// F2 is the menu bar's key also while a name is typed.
		SUBCASE("A press on a button in the frame after the key gives the entity the name, as a click elsewhere does")
		{
			Test.MoveMouse(Test.RequireItem("Toolbar/Add").GetCenter());
			// A renaming that began anew with the key would be given up for the press, with what was typed.
			Test.Input.HandleKeyEvent(EKey::F2, EInputEvent::Pressed);
			Test.DrawFrame();
			REQUIRE(Test.HasItem("Outliner/Rename"));
			Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
			Test.DrawFrame();
			Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
			Test.DrawFrame();
			Test.Input.HandleKeyEvent(EKey::F2, EInputEvent::Released);
			Test.DrawFrames(3);

			CHECK_FALSE(Test.HasItem("Outliner/Rename"));
			CHECK(Test.Editor.GetScene().FindEntityById(Player)->GetName() == "Hero");
			CHECK(Test.HasItem("Toolbar/Add/Cube"));
		}
		SUBCASE("Escape after the key leaves the entity its name, of which nothing was given")
		{
			Test.PressKey(EKey::F2);
			REQUIRE(Test.HasItem("Outliner/Rename"));
			CHECK(Test.Editor.GetScene().FindEntityById(Player)->GetName() == "Player");
			CHECK(Test.Editor.GetHistory().GetUndoStepNames() == Steps);

			Test.PressKey(EKey::Escape);

			CHECK_FALSE(Test.HasItem("Outliner/Rename"));
			CHECK(Test.Editor.GetScene().FindEntityById(Player)->GetName() == "Player");
			CHECK(Test.Editor.GetHistory().GetUndoStepNames() == Steps);
		}
		SUBCASE("What is typed after the key goes on from what was typed before it")
		{
			Test.PressKey(EKey::F2);
			REQUIRE(Test.HasItem("Outliner/Rename"));
			Test.Type("es");
			Test.PressKey(EKey::Enter);

			CHECK_FALSE(Test.HasItem("Outliner/Rename"));
			CHECK(Test.Editor.GetScene().FindEntityById(Player)->GetName() == "Heroes");
			CHECK(Test.Editor.GetHistory().GetUndoStepNames().size() == Steps.size() + 1);
		}
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Escape leaves the entity the name that a command gave it while its name was being typed")
	{
		FEditorUiTest Test;
		const int64 Player = CreateSelectedEntity(Test, "Player");
		Test.PressKey(EKey::F2);
		REQUIRE(Test.HasItem("Outliner/Rename"));
		Test.Type("Hero");

		// An agent renames the entity while its name is typed in the outliner.
		RunCommand(Test, "Entity.Rename", std::format(R"({{"Entity": {}, "Name": "Boss"}})", Player));
		Test.DrawFrames(3);
		REQUIRE(Test.HasItem("Outliner/Rename"));
		const std::vector<std::string> Steps = Test.Editor.GetHistory().GetUndoStepNames();

		// The library puts back in the field what it held when it was given the keyboard, the name before the agent's.
		// Escape gives none of it: the entity keeps the name that it has.
		Test.PressKey(EKey::Escape);

		CHECK_FALSE(Test.HasItem("Outliner/Rename"));
		CHECK(Test.Editor.GetScene().FindEntityById(Player)->GetName() == "Boss");
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == Steps);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A renaming that a menu asked for begins nothing if the entity is gone by the next frame")
	{
		FEditorUiTest Test;
		const int64 Player = CreateSelectedEntity(Test, "Player");
		Test.Click(Row(Player), EMouseButton::Right);
		Test.MoveMouse(Test.RequireItem("Outliner/Menu/Rename").GetCenter());
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
		Test.DrawFrame();

		// An agent deletes the entity between the frame in which the menu asked and the one in which the outliner
		// would begin.
		RunCommand(Test, "Entity.Delete", std::format(R"({{"Entity": {}}})", Player));
		Test.DrawFrames(3);

		CHECK_FALSE(Test.HasItem("Outliner/Rename"));
		CHECK_FALSE(Test.HasItem(Row(Player)));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("F2 for another entity gives the name that was typed to the entity that it was typed for")
	{
		FEditorUiTest Test;
		const int64 Lamp = CreateSelectedEntity(Test, "Lamp");
		const int64 Door = CreateSelectedEntity(Test, "Door");

		// Rows that have no rows below them share what the library knows the field of a name by; a row with rows below
		// it has a scope of its own.
		SUBCASE("The other entity has no entities below it")
		{
			REQUIRE(Test.Editor.GetScene().FindEntityById(Door)->GetChildren().empty());
		}
		SUBCASE("The other entity has an entity below it")
		{
			CreateChildEntity(Test, "Handle", Door);
		}
		Test.Editor.SetSelection({Lamp, Door});
		Test.DrawFrames(3);
		const std::vector<std::string> Steps = Test.Editor.GetHistory().GetUndoStepNames();

		// Rename in the menu of a row is about that row, and F2 about the entity that was selected last.
		Test.Click(Row(Lamp), EMouseButton::Right);
		Test.Click("Outliner/Menu/Rename");
		REQUIRE(Test.HasItem("Outliner/Rename"));
		REQUIRE(Test.Editor.GetSelection() == std::vector<int64>{Lamp, Door});
		Test.Type("Lantern");
		Test.PressKey(EKey::F2);

		// The first renaming was left, as by going elsewhere, and the second has its own field, with the keyboard.
		CHECK(Test.Editor.GetScene().FindEntityById(Lamp)->GetName() == "Lantern");
		CHECK(Test.Editor.GetScene().FindEntityById(Door)->GetName() == "Door");
		REQUIRE(Test.HasItem("Outliner/Rename"));
		Test.Type("Gate");
		Test.PressKey(EKey::Enter);

		CHECK_FALSE(Test.HasItem("Outliner/Rename"));
		CHECK(Test.Editor.GetScene().FindEntityById(Lamp)->GetName() == "Lantern");
		CHECK(Test.Editor.GetScene().FindEntityById(Door)->GetName() == "Gate");
		const std::vector<std::string> StepsAfter = Test.Editor.GetHistory().GetUndoStepNames();
		REQUIRE(StepsAfter.size() == Steps.size() + 2);
		CHECK(StepsAfter[0] == "Rename");
		CHECK(StepsAfter[1] == "Rename");
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A click on a button of another window gives the entity the name that was typed")
	{
		FEditorUiTest Test;
		const int64 Player = CreateSelectedEntity(Test, "Player");
		Test.PressKey(EKey::F2);
		REQUIRE(Test.HasItem("Outliner/Rename"));
		Test.Type("Hero");

		// The toolbar is laid out before the outliner: the keyboard is the toolbar's by the time the field is looked
		// at, long after the frame in which a renaming that has lost the keyboard is given up.
		Test.Click("Toolbar/Add");

		CHECK_FALSE(Test.HasItem("Outliner/Rename"));
		CHECK(Test.Editor.GetScene().FindEntityById(Player)->GetName() == "Hero");
		CHECK(Test.HasItem("Toolbar/Add/Cube"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("F2 renames nothing while the outliner is closed, also once the panel is open again")
	{
		FEditorUiTest Test;
		const int64 Player = CreateSelectedEntity(Test, "Player");
		Test.Click("Menu/Window");
		Test.Click("Menu/Window/Outliner");
		REQUIRE_FALSE(Test.HasItem("Outliner/Search"));

		Test.PressKey(EKey::F2);
		Test.Click("Menu/Window");
		Test.Click("Menu/Window/Outliner");
		Test.DrawFrames(3);

		// What was asked of the panel while it was closed has not waited for it.
		REQUIRE(Test.HasItem(Row(Player)));
		CHECK_FALSE(Test.HasItem("Outliner/Rename"));
		// Asked for with the panel in sight, the renaming begins.
		Test.PressKey(EKey::F2);
		CHECK(Test.HasItem("Outliner/Rename"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("F2 renames nothing while the outliner is behind another tab, also once it is in front again")
	{
		FEditorUiTest Test;
		const int64 Player = CreateSelectedEntity(Test, "Player");
		DockOutlinerWithDetails(Test);
		Test.Click("Tab/Details");
		REQUIRE_FALSE(Test.HasItem("Outliner/Search"));

		Test.PressKey(EKey::F2);
		Test.Click("Tab/Outliner");
		Test.DrawFrames(3);

		REQUIRE(Test.HasItem(Row(Player)));
		CHECK_FALSE(Test.HasItem("Outliner/Rename"));
		Test.PressKey(EKey::F2);
		CHECK(Test.HasItem("Outliner/Rename"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("F2 renames nothing while the outliner is folded up, also once it is unfolded again")
	{
		FEditorUiTest Test;
		const int64 Player = CreateSelectedEntity(Test, "Player");
		// Dragged out of its place, the panel is a window of its own, which a double click on its bar folds up and
		// unfolds. The bar is above the field that is searched with, about as high as the field.
		Test.DragBy("Tab/Outliner", FVector2D(-600.0, 80.0));
		REQUIRE_FALSE(Test.HasItem("Tab/Outliner"));
		const FUiRectangle Search = Test.RequireItem("Outliner/Search");
		const FVector2D OnBar(Search.GetCenter().x, static_cast<double>(Search.Top - Search.GetHeight()));
		DoubleClickAt(Test, OnBar);
		REQUIRE_FALSE(Test.HasItem("Outliner/Search"));
		REQUIRE(Test.Editor.GetSelection() == std::vector<int64>{Player});

		Test.PressKey(EKey::F2);
		DoubleClickAt(Test, OnBar);

		REQUIRE(Test.HasItem(Row(Player)));
		REQUIRE(Test.Editor.GetSelection() == std::vector<int64>{Player});
		CHECK_FALSE(Test.HasItem("Outliner/Rename"));
		Test.PressKey(EKey::F2);
		CHECK(Test.HasItem("Outliner/Rename"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("F2 renames nothing for an entity whose row is not laid out, also once the row is back")
	{
		FEditorUiTest Test;
		const int64 Player = CreateSelectedEntity(Test, "Player");
		const int64 Camera = CreateChildEntity(Test, "Camera", Player);
		Test.Editor.SetSelection({Camera});
		Test.DrawFrames(3);
		REQUIRE(Test.HasItem(Row(Camera)));
		const std::vector<std::string> Steps = Test.Editor.GetHistory().GetUndoStepNames();

		SUBCASE("Below a row that is closed")
		{
			ClickArrow(Test, Player);
			REQUIRE_FALSE(Test.HasItem(Row(Camera)));
			REQUIRE(Test.Editor.GetSelection() == std::vector<int64>{Camera});

			Test.PressKey(EKey::F2);
			CHECK_FALSE(Test.HasItem("Outliner/Rename"));
			ClickArrow(Test, Player);
		}

		SUBCASE("Left out by what is searched for")
		{
			Test.Click("Outliner/Search");
			Test.Type("Play");
			REQUIRE_FALSE(Test.HasItem(Row(Camera)));
			REQUIRE(Test.Editor.GetSelection() == std::vector<int64>{Camera});

			// F2 is the menu bar's key also while the field that is searched with has the keyboard.
			Test.PressKey(EKey::F2);
			CHECK_FALSE(Test.HasItem("Outliner/Rename"));
			Test.PressKey(EKey::A, {EKey::LeftControl});
			Test.PressKey(EKey::Delete);
		}

		// The row is back, and is a row: the renaming did not wait for it, and gave the entity no name.
		Test.DrawFrames(3);
		REQUIRE(Test.HasItem(Row(Camera)));
		CHECK_FALSE(Test.HasItem("Outliner/Rename"));
		CHECK(Test.Editor.GetScene().FindEntityById(Camera)->GetName() == "Camera");
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == Steps);
		// Asked for with the row in sight, the renaming begins.
		Test.PressKey(EKey::F2);
		CHECK(Test.HasItem("Outliner/Rename"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Closing the row above the one whose name is being typed gives the entity the name")
	{
		FEditorUiTest Test;
		const int64 Player = CreateSelectedEntity(Test, "Player");
		const int64 Camera = CreateChildEntity(Test, "Camera", Player);
		Test.Editor.SetSelection({Camera});
		Test.DrawFrames(3);
		Test.PressKey(EKey::F2);
		REQUIRE(Test.HasItem("Outliner/Rename"));
		Test.Type("Main Camera");

		// The press on the arrow takes the keyboard from the field and closes the row in the same frame, so that the
		// row of the name is not laid out in the frame in which its field would say that it was left.
		ClickArrow(Test, Player);

		REQUIRE_FALSE(Test.HasItem(Row(Camera)));
		CHECK(Test.Editor.GetScene().FindEntityById(Camera)->GetName() == "Main Camera");
		ClickArrow(Test, Player);
		REQUIRE(Test.HasItem(Row(Camera)));
		CHECK_FALSE(Test.HasItem("Outliner/Rename"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Going to another tab of the outliner's place with the keyboard gives the entity the name that was typed")
	{
		FEditorUiTest Test;
		const int64 Player = CreateSelectedEntity(Test, "Player");
		DockOutlinerWithDetails(Test);
		// The Details panel had the keyboard before the outliner: Ctrl+Tab goes back to it, and brings it in front.
		Test.Click("Tab/Details");
		Test.Click("Tab/Outliner");
		REQUIRE(Test.HasItem(Row(Player)));
		Test.PressKey(EKey::F2);
		REQUIRE(Test.HasItem("Outliner/Rename"));
		Test.Type("Hero");

		Test.PressKey(EKey::Tab, {EKey::LeftControl});

		// The outliner is behind the Details panel from the frame on in which its field lost the keyboard.
		REQUIRE_FALSE(Test.HasItem("Outliner/Search"));
		CHECK(Test.Editor.GetScene().FindEntityById(Player)->GetName() == "Hero");
		Test.Click("Tab/Outliner");
		REQUIRE(Test.HasItem(Row(Player)));
		CHECK_FALSE(Test.HasItem("Outliner/Rename"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}
}
