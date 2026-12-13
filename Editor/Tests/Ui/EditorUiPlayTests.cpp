#include "Assets/TestAssets.h"
#include "Editor.h"
#include "Input/InputEvent.h"
#include "Input/Key.h"
#include "Input/MouseButton.h"
#include "Math/Color.h"
#include "Play/PlayState.h"
#include "Rendering/SceneViewMode.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "TestEditorObjects.h"
#include "TestSupport/ScopedTempDirectory.h"
#include "Ui/TestEditorUi.h"
#include "Ui/UiRectangle.h"
#include "Viewport/GizmoMode.h"
#include "Viewport/GizmoSettings.h"
#include "Viewport/ViewportCamera.h"

#include <doctest/doctest.h>

#include <cstdlib>
#include <filesystem>
#include <format>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

// The keys and the menu entries that play the game, and what the window does while a game exists, tested as a
// person uses them. A test of the user interface lets no real time pass, so a game goes on only by Step Frame.

namespace
{
	/** Gives the editor a command with arguments written as JSON text, which the test expects to succeed. */
	FJsonValue Run(FEditorUiTest& Test, std::string_view Name, std::string_view ArgumentText = "{}")
	{
		const FCommandResult Result = Test.Editor.ExecuteCommand(Name, ParseTestJson(ArgumentText));
		INFO("Command ", std::string(Name), ": ", Result.GetError());
		REQUIRE(Result.HasSucceeded());
		return Result.GetValue();
	}

	/** Creates an entity through a command, so that it is a step of the history, and returns its identifier. */
	int64 CreateEntity(FEditorUiTest& Test, std::string_view Name)
	{
		return Run(Test, "Entity.Create", std::format(R"({{"Name": "{}"}})", Name)).FindMember("Id")->GetInteger();
	}

	/** Presses Alt+P. */
	void PressPlayKey(FEditorUiTest& Test)
	{
		Test.PressKey(EKey::P, {EKey::LeftAlt});
	}

	/** Holds a mouse button down at a place, or lets it go, from the next frame on. */
	void SetButtonDown(FEditorUiTest& Test, EMouseButton Button, bool bIsDown)
	{
		Test.Input.HandleMouseButtonEvent(Button, bIsDown ? EInputEvent::Pressed : EInputEvent::Released);
		Test.DrawFrame();
	}

	/** Opens a menu of the menu bar and chooses an entry of it. */
	void ChooseMenuEntry(FEditorUiTest& Test, std::string_view Menu, std::string_view Entry)
	{
		Test.Click(std::format("Menu/{}", Menu));
		Test.Click(std::format("Menu/{}/{}", Menu, Entry));
	}

	/** Returns true if a pixel is grey within two of a byte: the empty space of the unlit viewport, or a white cube. */
	bool IsGrey(const FColor& Pixel, int32 Byte)
	{
		return std::abs(Pixel.R - Byte) <= 2 && std::abs(Pixel.G - Byte) <= 2 && std::abs(Pixel.B - Byte) <= 2;
	}
}

TEST_SUITE("FEditorUi play")
{
	TEST_CASE("Alt+P plays the game, also with the mouse on the viewport, and lets a paused game go on")
	{
		FEditorUiTest Test;

		PressPlayKey(Test);
		CHECK(Test.Editor.GetPlayState() == EPlayState::Playing);
		Test.Click("Toolbar/Stop");
		REQUIRE_FALSE(Test.Editor.IsPlaying());

		Test.MoveMouse(Test.RequireItem("Viewport").GetCenter());
		PressPlayKey(Test);
		CHECK(Test.Editor.GetPlayState() == EPlayState::Playing);

		Test.Editor.PausePlay();
		PressPlayKey(Test);
		CHECK(Test.Editor.GetPlayState() == EPlayState::Playing);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Alt+P does nothing while a name is typed, while a mouse button is held, or while a game plays")
	{
		FEditorUiTest Test;
		const int64 EntityId = CreateEntity(Test, "Player");
		Test.Editor.SetSelection({EntityId});
		Test.DrawFrames(3);

		Test.PressKey(EKey::F2);
		REQUIRE(Test.HasItem("Outliner/Rename"));
		PressPlayKey(Test);
		CHECK_FALSE(Test.Editor.IsPlaying());
		Test.PressKey(EKey::Enter);

		Test.MoveMouse(Test.RequireItem("Viewport").GetCenter());
		SetButtonDown(Test, EMouseButton::Right, true);
		PressPlayKey(Test);
		SetButtonDown(Test, EMouseButton::Right, false);
		CHECK_FALSE(Test.Editor.IsPlaying());

		PressPlayKey(Test);
		REQUIRE(Test.Editor.IsPlaying());
		const WScene* const Copy = &Test.Editor.GetScene();
		PressPlayKey(Test);
		CHECK(Test.Editor.GetPlayState() == EPlayState::Playing);
		CHECK(&Test.Editor.GetScene() == Copy);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("After Alt+P with the mouse on the viewport, Space still sets what the gizmo does")
	{
		FEditorUiTest Test;
		Test.MoveMouse(Test.RequireItem("Viewport").GetCenter());
		PressPlayKey(Test);
		REQUIRE(Test.Editor.IsPlaying());

		Test.PressKey(EKey::Space);

		CHECK(Test.Editor.GetGizmoSettings().Mode == EGizmoMode::Rotate);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Escape stops a game that plays, and one that is paused")
	{
		FEditorUiTest Test;

		Test.Editor.StartPlay();
		Test.DrawFrames(3);
		Test.PressKey(EKey::Escape);
		CHECK_FALSE(Test.Editor.IsPlaying());

		Test.Editor.StartPlay();
		Test.Editor.PausePlay();
		Test.DrawFrames(3);
		Test.PressKey(EKey::Escape);
		CHECK_FALSE(Test.Editor.IsPlaying());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("While a game plays, Escape does only what it does without one, and the next Escape stops the game")
	{
		FEditorUiTest Test;
		const int64 EntityId = CreateEntity(Test, "Player");
		Test.Editor.SetSelection({EntityId});
		Test.Editor.StartPlay();
		Test.DrawFrames(3);

		SUBCASE("It closes the Add menu")
		{
			Test.Click("Toolbar/Add");
			REQUIRE(Test.HasItem("Toolbar/Add/Cube"));
			Test.PressKey(EKey::Escape);
			CHECK_FALSE(Test.HasItem("Toolbar/Add/Cube"));
		}
		SUBCASE("It closes the menu of the outliner")
		{
			Test.Click(std::format("Outliner/{}", EntityId), EMouseButton::Right);
			REQUIRE(Test.HasItem("Outliner/Menu/Delete"));
			Test.PressKey(EKey::Escape);
			CHECK_FALSE(Test.HasItem("Outliner/Menu/Delete"));
		}
		SUBCASE("It closes the Edit menu")
		{
			Test.Click("Menu/Edit");
			REQUIRE(Test.HasItem("Menu/Edit/Stop"));
			Test.PressKey(EKey::Escape);
			CHECK_FALSE(Test.HasItem("Menu/Edit/Stop"));
		}
		SUBCASE("It ends the typing of a new name, and keeps the old one")
		{
			Test.PressKey(EKey::F2);
			REQUIRE(Test.HasItem("Outliner/Rename"));
			Test.Type("Typed");
			Test.PressKey(EKey::Escape);
			CHECK_FALSE(Test.HasItem("Outliner/Rename"));
			CHECK(Test.Editor.GetScene().FindEntityById(EntityId)->GetName() == "Player");
		}
		SUBCASE("It takes the keyboard from the tabs of the panels")
		{
			Test.MoveMouse(Test.RequireItem("Details/Name").GetCenter());
			Test.SetKeyDown(EKey::LeftAlt, true);
			Test.SetKeyDown(EKey::LeftAlt, false);
			Test.DrawFrames(3);
			Test.PressKey(EKey::Escape);
		}

		CHECK(Test.Editor.IsPlaying());
		Test.DrawFrames(3);
		Test.PressKey(EKey::Escape);
		CHECK_FALSE(Test.Editor.IsPlaying());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("With nothing else to do, Escape stops the game also while the keyboard's mark is shown")
	{
		FEditorUiTest Test;
		const int64 EntityId = CreateEntity(Test, "Player");
		Test.Editor.SetSelection({EntityId});
		Test.DrawFrames(3);
		// Typing a name and taking it back leaves the keyboard's mark on the field, without a game as with one.
		Test.PressKey(EKey::F2);
		Test.Type("Typed");
		Test.PressKey(EKey::Escape);
		Test.Editor.StartPlay();
		Test.DrawFrames(3);

		Test.PressKey(EKey::Escape);

		CHECK_FALSE(Test.Editor.IsPlaying());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Escape while the camera is flown does nothing to the game")
	{
		FEditorUiTest Test;
		Test.Editor.StartPlay();
		Test.MoveMouse(Test.RequireItem("Viewport").GetCenter());

		SetButtonDown(Test, EMouseButton::Right, true);
		Test.PressKey(EKey::Escape);
		SetButtonDown(Test, EMouseButton::Right, false);

		CHECK(Test.Editor.IsPlaying());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Escape without a game does nothing")
	{
		FEditorUiTest Test;
		const int64 EntityId = CreateEntity(Test, "Player");
		const std::vector<std::string> UndoSteps = Test.Editor.GetHistory().GetUndoStepNames();

		Test.PressKey(EKey::Escape);

		CHECK_FALSE(Test.Editor.IsPlaying());
		CHECK(Test.Editor.GetScene().FindEntityById(EntityId) != nullptr);
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == UndoSteps);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Without a game, Escape is the library's: it takes the keyboard's mark away, and Space is the gizmo's")
	{
		FEditorUiTest Test;
		REQUIRE(Test.Editor.GetGizmoSettings().Mode == EGizmoMode::Translate);
		SUBCASE("The mark on the tabs of the panels")
		{
			// Alt by itself over a panel takes the keyboard's mark to the tabs of the panels.
			Test.MoveMouse(Test.RequireItem("Details/NothingSelected").GetCenter());
			Test.SetKeyDown(EKey::LeftAlt, true);
			Test.SetKeyDown(EKey::LeftAlt, false);
			Test.DrawFrames(3);
		}
		SUBCASE("The mark on a row of a panel, where Escape has nothing else to do")
		{
			// A click on the row of an entity takes the keyboard there, and the arrow key below takes it to the next
			// row and shows the keyboard's mark on it.
			const int64 PlayerId = CreateEntity(Test, "Player");
			CreateEntity(Test, "Enemy");
			Test.DrawFrames(3);
			Test.Click(std::format("Outliner/{}", PlayerId));
			Test.PressKey(EKey::Down);
		}
		// While the mark is shown, Space presses what is marked, and the gizmo stays as it is.
		Test.PressKey(EKey::Space);
		REQUIRE(Test.Editor.GetGizmoSettings().Mode == EGizmoMode::Translate);

		Test.PressKey(EKey::Escape);
		Test.PressKey(EKey::Space);

		CHECK(Test.Editor.GetGizmoSettings().Mode == EGizmoMode::Rotate);
		CHECK_FALSE(Test.Editor.IsPlaying());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The play entries of the Edit menu do what the buttons do")
	{
		FEditorUiTest Test;

		ChooseMenuEntry(Test, "Edit", "Play");
		CHECK(Test.Editor.GetPlayState() == EPlayState::Playing);
		ChooseMenuEntry(Test, "Edit", "Pause");
		CHECK(Test.Editor.GetPlayState() == EPlayState::Paused);
		ChooseMenuEntry(Test, "Edit", "Step Frame");
		CHECK(Test.Editor.GetScene().GetPlayedFrameCount() == 1);
		ChooseMenuEntry(Test, "Edit", "Pause");
		CHECK(Test.Editor.GetPlayState() == EPlayState::Playing);
		// While the game plays, Play cannot be chosen, and its menu stays open until Escape closes it, which is all
		// that Escape does then.
		ChooseMenuEntry(Test, "Edit", "Play");
		REQUIRE(Test.HasItem("Menu/Edit/Stop"));
		Test.PressKey(EKey::Escape);
		CHECK_FALSE(Test.HasItem("Menu/Edit/Stop"));
		CHECK(Test.Editor.GetPlayState() == EPlayState::Playing);
		ChooseMenuEntry(Test, "Edit", "Stop");
		CHECK_FALSE(Test.Editor.IsPlaying());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("While a game exists, what would act on the scene being edited, its file, its history or the project "
			  "does nothing")
	{
		FEditorUiTest Test;
		const FScopedTempDirectory Directory;
		const std::filesystem::path Content = CreateTestProject(Test.Editor, Directory.GetPath());
		CreateEntity(Test, "Player");
		const std::vector<std::string> UndoSteps = Test.Editor.GetHistory().GetUndoStepNames();
		Test.Editor.StartPlay();
		const WScene* const Copy = &Test.Editor.GetScene();
		Test.DrawFrames(3);

		SUBCASE("The keys")
		{
			Test.PressKey(EKey::N, {EKey::LeftControl});
			Test.PressKey(EKey::O, {EKey::LeftControl});
			Test.PressKey(EKey::S, {EKey::LeftControl});
			Test.PressKey(EKey::S, {EKey::LeftControl, EKey::LeftShift});
			Test.PressKey(EKey::Z, {EKey::LeftControl});
			Test.PressKey(EKey::Y, {EKey::LeftControl});
			Test.PressKey(EKey::Z, {EKey::LeftControl, EKey::LeftShift});
		}
		SUBCASE("The entries of the menus")
		{
			for (const char* const Entry :
				{"New Project...", "Open Project...", "New Scene", "Open Scene...", "Save", "Save Scene As..."})
			{
				CAPTURE(Entry);
				ChooseMenuEntry(Test, "File", Entry);
				CHECK_FALSE(Test.HasItem("NewProject/Create"));
				CHECK_FALSE(Test.HasItem("OpenProject/Open"));
				CHECK_FALSE(Test.HasItem("OpenScene/Open"));
				CHECK_FALSE(Test.HasItem("SaveScene/Path"));
				// An entry that cannot be chosen leaves its menu open; one that is chosen closes it.
				REQUIRE(Test.HasItem(std::format("Menu/File/{}", Entry)));
				Test.PressKey(EKey::Escape);
			}
			for (const char* const Entry : {"Undo", "Redo"})
			{
				CAPTURE(Entry);
				ChooseMenuEntry(Test, "Edit", Entry);
				REQUIRE(Test.HasItem(std::format("Menu/Edit/{}", Entry)));
				Test.PressKey(EKey::Escape);
			}
		}
		CHECK(Test.Editor.IsPlaying());
		CHECK(&Test.Editor.GetScene() == Copy);
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == UndoSteps);
		CHECK_FALSE(Test.HasItem("SaveScene/Path"));
		CHECK_FALSE(Test.HasItem("OpenScene/Open"));
		CHECK_FALSE(Test.HasItem("OpenProject/Open"));
		CHECK_FALSE(Test.HasItem("NewProject/Create"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);

		// A material can be made during a game: it is a file of the project, and nothing that the game has.
		ChooseMenuEntry(Test, "File", "New Material...");
		REQUIRE(Test.HasItem("NewMaterial/Path"));
		Test.Click("NewMaterial/Create");
		CHECK_FALSE(Test.HasItem("NewMaterial/Path"));
		CHECK(std::filesystem::is_regular_file(Content / "Materials" / "NewMaterial.wwmaterial"));
		CHECK(Test.Editor.IsPlaying());
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == UndoSteps);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("No window for the scene being edited opens in the frame in which a game begins")
	{
		FEditorUiTest Test;

		SUBCASE("Ctrl+Shift+S pressed in the frame after Play was clicked")
		{
			// Ctrl and Shift are held during the click, so that S goes down in the very next frame.
			Test.MoveMouse(Test.RequireItem("Toolbar/Play").GetCenter());
			Test.Input.HandleKeyEvent(EKey::LeftControl, EInputEvent::Pressed);
			Test.Input.HandleKeyEvent(EKey::LeftShift, EInputEvent::Pressed);
			SetButtonDown(Test, EMouseButton::Left, true);
			SetButtonDown(Test, EMouseButton::Left, false);
			Test.SetKeyDown(EKey::S, true);
			Test.SetKeyDown(EKey::S, false);
			Test.Input.HandleKeyEvent(EKey::LeftShift, EInputEvent::Released);
			Test.Input.HandleKeyEvent(EKey::LeftControl, EInputEvent::Released);
		}
		SUBCASE("Alt+P pressed in the frame after Save was clicked, for a scene that has no file")
		{
			Test.MoveMouse(Test.RequireItem("Toolbar/Save").GetCenter());
			SetButtonDown(Test, EMouseButton::Left, true);
			Test.Input.HandleKeyEvent(EKey::LeftAlt, EInputEvent::Pressed);
			SetButtonDown(Test, EMouseButton::Left, false);
			Test.SetKeyDown(EKey::P, true);
			Test.SetKeyDown(EKey::P, false);
			Test.Input.HandleKeyEvent(EKey::LeftAlt, EInputEvent::Released);
		}
		Test.DrawFrames(3);

		// The game began, and the window that would have asked where to save the scene being edited did not open.
		CHECK(Test.Editor.IsPlaying());
		CHECK_FALSE(Test.HasItem("SaveScene/Path"));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
		Test.Click("Toolbar/Stop");
		CHECK_FALSE(Test.Editor.IsPlaying());
	}

	TEST_CASE("Asking for a project while a game exists opens no window")
	{
		FEditorUiTest Test;
		Test.Editor.StartPlay();
		Test.DrawFrames(3);

		Test.Ui->AskForProject();
		Test.DrawFrames(3);

		CHECK_FALSE(Test.HasItem("OpenProject/Open"));
		CHECK(Test.Editor.IsPlaying());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("After a game, Ctrl+Z undoes the last step made before it")
	{
		FEditorUiTest Test;
		CreateEntity(Test, "Before");
		Test.Click("Toolbar/Play");
		CreateEntity(Test, "During");
		Test.Click("Toolbar/Stop");

		Test.PressKey(EKey::Z, {EKey::LeftControl});

		CHECK(Test.Editor.GetScene().FindEntityByName("Before") == nullptr);
		CHECK(Test.Editor.GetScene().FindEntityByName("During") == nullptr);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The viewport shows the game: frames that move a cube out of the middle, and the cube back at Stop")
	{
		FEditorUiTest Test;
		const int64 CubeId = CreateEntity(Test, "Cube");
		const int64 MeshId =
			Run(Test, "Component.Add", std::format(R"({{"Entity": {}, "Class": "WStaticMeshComponent"}})", CubeId))
				.FindMember("Id")
				->GetInteger();
		Run(Test,
			"Object.SetProperty",
			std::format(R"({{"Object": {}, "Property": "Mesh", "Value": "Engine/Shapes#Cube"}})", MeshId));
		Run(Test, "Component.Add", std::format(R"({{"Entity": {}, "Class": "WEditorTestMoverComponent"}})", CubeId));
		Run(Test, "Viewport.SetCamera", R"({"Location": [0, 0, 5], "LookAt": [0, 0, 0]})");
		Test.Editor.SetViewMode(ESceneViewMode::Unlit);
		Test.DrawFrames(3);
		const FVector2D Middle = Test.RequireItem("Viewport").GetCenter();
		const auto ReadMiddle = [&Test, &Middle]()
		{
			return Test.ReadPicture().GetPixel(static_cast<int32>(Middle.x), static_cast<int32>(Middle.y));
		};
		REQUIRE(IsGrey(ReadMiddle(), 255));

		Test.Click("Toolbar/Play");
		Test.Click("Toolbar/Pause");
		for (int32 Frame = 0; Frame < 3; ++Frame)
		{
			Test.Click("Toolbar/StepFrame");
		}
		Test.MoveMouse(Test.RequireItem("Toolbar/Add").GetCenter());

		CHECK_FALSE(IsGrey(ReadMiddle(), 255));
		Test.Click("Toolbar/Stop");
		CHECK(IsGrey(ReadMiddle(), 255));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("An entity made in the outliner during a game has a row until the game stops")
	{
		FEditorUiTest Test;
		Test.Click("Toolbar/Play");

		Test.Click("Outliner/Empty", EMouseButton::Right);
		Test.Click("Outliner/Menu/Create Entity");

		REQUIRE(Test.Editor.GetScene().GetRootEntities().size() == 1);
		const int64 MadeId = Test.Editor.GetScene().GetRootEntities()[0]->GetId();
		CHECK(Test.HasItem(std::format("Outliner/{}", MadeId)));
		Test.Click("Toolbar/Stop");
		CHECK_FALSE(Test.HasItem(std::format("Outliner/{}", MadeId)));
		CHECK(Test.Editor.GetScene().GetRootEntities().empty());
	}

	TEST_CASE("A drag of the gizmo during a game moves the copy, and is no step")
	{
		FEditorUiTest Test;
		const int64 EntityId = CreateEntity(Test, "Mover");
		Test.Editor.SetSelection({EntityId});
		FViewportCamera Camera;
		Camera.Location = FVector(0.0, 0.0, 10.0);
		Camera.Yaw = 0.0f;
		Camera.Pitch = 0.0f;
		Test.Editor.SetViewportCamera(Camera);
		const std::vector<std::string> UndoSteps = Test.Editor.GetHistory().GetUndoStepNames();
		Test.Click("Toolbar/Play");
		Test.DrawFrames(3);

		Test.DragBy("Viewport/Gizmo/X", FVector2D(40.0, 0.0));

		CHECK(Test.Editor.GetScene().FindEntityById(EntityId)->GetRelativeTransform().Location.x > 0.0);
		CHECK(Test.Editor.GetHistory().GetUndoStepNames() == UndoSteps);
		Test.Click("Toolbar/Stop");
		CHECK(Test.Editor.GetScene().FindEntityById(EntityId)->GetRelativeTransform().Location == FVector(0.0));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}
}
