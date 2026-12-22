#include "Assets/AssetManager.h"
#include "Assets/TestAssets.h"
#include "Commands/CommandResult.h"
#include "Editor.h"
#include "Input/InputEvent.h"
#include "Input/Key.h"
#include "Input/MouseButton.h"
#include "Json/JsonValue.h"
#include "Math/Color.h"
#include "Math/Srgb.h"
#include "Math/Vector.h"
#include "Play/PlayState.h"
#include "Rendering/CameraComponent.h"
#include "Rendering/Image.h"
#include "Rendering/SceneViewMode.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "TestEditorObjects.h"
#include "Ui/EditorUi.h"
#include "Ui/Panels/TestContentBrowser.h"
#include "Ui/Panels/TestViewport.h"
#include "Ui/TestClipboard.h"
#include "Ui/TestEditorUi.h"
#include "Ui/UiRectangle.h"
#include "Viewport/GizmoMode.h"
#include "Viewport/GizmoSettings.h"
#include "Viewport/TestViewportCamera.h"
#include "Viewport/ViewportCamera.h"
#include "Viewport/ViewportPicture.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <format>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

// The viewport while a game's camera shows the picture (D-133): the picture is drawn through the game's camera, and
// the user's eye, the editor's camera, with the gizmo, the clicks and the line around what is selected that go with
// it, has nothing to do there until the game ends or its camera is gone.

namespace
{
	/** Returns the byte that what the viewport shows where the scene has nothing comes out as, unlit. */
	uint8 GetEmptySpaceByte()
	{
		const float Encoded = FSrgb::Encode(FViewportPicture::GetEmptySpaceColor(ESceneViewMode::Unlit).R);
		return static_cast<uint8>(std::lround(Encoded * 255.0f));
	}

	/** Returns true if each channel of a colour, but alpha, is within one of a grey of the given byte. */
	bool IsGrey(const FColor& Color, uint8 Byte)
	{
		return std::abs(Color.R - Byte) <= 1 && std::abs(Color.G - Byte) <= 1 && std::abs(Color.B - Byte) <= 1;
	}

	/** Returns the pixel of the surface in the middle of the viewport's picture, as the last frame drew it. */
	FColor ReadViewportMiddle(const FEditorUiTest& Test)
	{
		const FVector2D Middle = Test.RequireItem("Viewport").GetCenter();
		return Test.ReadPicture().GetPixel(static_cast<int32>(Middle.x), static_cast<int32>(Middle.y));
	}

	/** Returns true for the orange of the line around what is selected: much red, some green and hardly any blue. */
	bool IsOrange(FColor Pixel)
	{
		return Pixel.R > 200 && Pixel.G > 100 && Pixel.G < 190 && Pixel.B < 60;
	}

	/** Returns how many pixels of the viewport's picture are that orange. */
	int32 CountOrangePixels(const FEditorUiTest& Test)
	{
		const FUiRectangle Picture = Test.RequireItem("Viewport");
		const FImage Image = Test.ReadPicture();
		int32 Count = 0;
		for (int32 Y = static_cast<int32>(Picture.Top); Y < static_cast<int32>(Picture.Bottom); ++Y)
		{
			for (int32 X = static_cast<int32>(Picture.Left); X < static_cast<int32>(Picture.Right); ++X)
			{
				Count += IsOrange(Image.GetPixel(X, Y)) ? 1 : 0;
			}
		}
		return Count;
	}

	/**
	 * Adds an entity with a camera of a game at a place of the scene that the editor shows, facing along -Z, and
	 * returns its identifier.
	 */
	int64 AddGameCamera(FEditorUiTest& Test, const FVector& Location)
	{
		WEntity* const Eye = Test.Editor.GetScene().CreateEntity("Eye");
		REQUIRE(Eye != nullptr);
		Eye->SetWorldLocation(Location);
		REQUIRE(Eye->AddComponent<WCameraComponent>() != nullptr);
		return Eye->GetId();
	}

	/** Looks from ten metres along Z away from the origin, along +Z: nothing at the origin is in sight. */
	void LookAwayFromOrigin(FEditor& Editor)
	{
		LookFromFront(Editor);
		FViewportCamera Camera = Editor.GetViewportCamera();
		Camera.Yaw = 180.0f;
		Editor.SetViewportCamera(Camera);
	}

	/**
	 * A white cube that the engine has built in at the origin, seen unlit by the editor's camera from in front, and a
	 * camera of a game where the editor's camera is, so that both see the same picture. Returns the cube's entity.
	 */
	int64 SetUpSameViews(FEditorUiTest& Test)
	{
		Test.Editor.SetViewMode(ESceneViewMode::Unlit);
		LookFromFront(Test.Editor);
		const int64 Cube = AddShape(Test, "Cube", FAssetManager::CubeShape, FVector(0.0));
		AddGameCamera(Test, FVector(0.0, 0.0, 10.0));
		return Cube;
	}

	/** Returns which of the places where the mouse takes hold of the gizmo are there now. */
	int32 CountGizmoItems(const FEditorUiTest& Test)
	{
		int32 Count = Test.HasItem("Viewport/Gizmo") ? 1 : 0;
		for (const char* const Name : {"Viewport/Gizmo/X", "Viewport/Gizmo/Y", "Viewport/Gizmo/XY"})
		{
			Count += Test.HasItem(Name) ? 1 : 0;
		}
		return Count;
	}
}

TEST_SUITE("FViewportPanel with a game's camera")
{
	TEST_CASE("While a game has a camera, playing or paused, the viewport shows what the game's camera sees")
	{
		FEditorUiTest Test;
		Test.Editor.SetViewMode(ESceneViewMode::Unlit);
		LookAwayFromOrigin(Test.Editor);
		AddShape(Test, "Cube", FAssetManager::CubeShape, FVector(0.0));
		AddGameCamera(Test, FVector(0.0, 0.0, 10.0));
		const FViewportCamera Camera = Test.Editor.GetViewportCamera();
		Test.DrawFrames(2);
		REQUIRE(IsGrey(ReadViewportMiddle(Test), GetEmptySpaceByte()));

		Test.Editor.StartPlay();
		Test.DrawFrames(2);
		CHECK(Test.Editor.IsGameCameraShown());
		CHECK(IsGrey(ReadViewportMiddle(Test), 255));
		// The toolbar is laid out as always.
		CHECK(Test.HasItem("Viewport/Toolbar/Move"));

		Test.Editor.PausePlay();
		Test.DrawFrames(2);
		CHECK(IsGrey(ReadViewportMiddle(Test), 255));

		// The editor's camera was not moved by any of it, and is what the picture is seen from again.
		Test.Editor.StopPlay();
		Test.DrawFrames(2);
		CHECK(IsGrey(ReadViewportMiddle(Test), GetEmptySpaceByte()));
		CHECK(Test.Editor.GetViewportCamera() == Camera);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE(
		"A game without a camera is seen through the editor's camera, and one that begins is the game's from then")
	{
		FEditorUiTest Test;
		Test.Editor.SetViewMode(ESceneViewMode::Unlit);
		LookAwayFromOrigin(Test.Editor);
		AddShape(Test, "Cube", FAssetManager::CubeShape, FVector(0.0));
		Test.Editor.StartPlay();
		Test.DrawFrames(2);
		CHECK_FALSE(Test.Editor.IsGameCameraShown());
		CHECK(IsGrey(ReadViewportMiddle(Test), GetEmptySpaceByte()));

		// A camera attached during a game begins at the start of the next frame, and is the game's from then on.
		AddGameCamera(Test, FVector(0.0, 0.0, 10.0));
		Test.DrawFrames(2);
		CHECK(IsGrey(ReadViewportMiddle(Test), GetEmptySpaceByte()));
		Test.Editor.StepPlay(1);
		Test.DrawFrames(2);
		CHECK(IsGrey(ReadViewportMiddle(Test), 255));
		Test.Editor.StopPlay();
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("While a game's camera has the viewport, there is no gizmo on what is selected")
	{
		FEditorUiTest Test;
		const int64 Cube = SetUpSameViews(Test);
		Test.Editor.SetSelection({Cube});
		Test.DrawFrames(2);
		REQUIRE(CountGizmoItems(Test) == 4);

		Test.Editor.StartPlay();
		Test.DrawFrames(2);
		REQUIRE(Test.Editor.GetSelection() == std::vector<int64>{Cube});
		CHECK(CountGizmoItems(Test) == 0);

		Test.Editor.StopPlay();
		Test.DrawFrames(2);
		CHECK(CountGizmoItems(Test) == 4);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("While a game's camera has the viewport, what is selected has no line around it")
	{
		FEditorUiTest Test;
		const int64 Cube = SetUpSameViews(Test);
		Test.Editor.SetSelection({Cube});
		Test.DrawFrames(2);
		REQUIRE(CountOrangePixels(Test) > 100);

		Test.Editor.StartPlay();
		Test.DrawFrames(2);
		REQUIRE(Test.Editor.GetSelection() == std::vector<int64>{Cube});
		CHECK(CountOrangePixels(Test) == 0);

		Test.Editor.StopPlay();
		Test.DrawFrames(2);
		CHECK(CountOrangePixels(Test) > 100);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("While a game's camera has the viewport, a click on the picture leaves what is selected as it was")
	{
		FEditorUiTest Test;
		const int64 Cube = SetUpSameViews(Test);
		Test.Editor.StartPlay();
		Test.DrawFrames(2);

		// On the cube, and beside it with the cube selected.
		Test.Click("Viewport");
		CHECK(Test.Editor.GetSelection().empty());
		Test.Editor.SetSelection({Cube});
		Test.ClickAt(Test.RequireItem("Viewport").GetCenter() + FVector2D(200.0, 0.0));
		CHECK(Test.Editor.GetSelection() == std::vector<int64>{Cube});

		// Without the game, the same click selects the cube.
		Test.Editor.StopPlay();
		Test.Editor.SetSelection({});
		Test.DrawFrames(2);
		Test.Click("Viewport");
		CHECK(Test.Editor.GetSelection() == std::vector<int64>{Cube});
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("While a game's camera has the viewport, the mouse and the keys do not steer the editor's camera")
	{
		FEditorUiTest Test;
		SetUpSameViews(Test);
		Test.Editor.StartPlay();
		Test.DrawFrames(2);
		const FViewportCamera Camera = Test.Editor.GetViewportCamera();

		// The right button with the mouse moved and W held flies nothing, and does not take the mouse.
		PressOnViewport(Test, EMouseButton::Right);
		MoveBy(Test, FVector2D(50.0, 20.0));
		Test.Input.HandleKeyEvent(EKey::W, EInputEvent::Pressed);
		Test.DrawFrames(3);
		CHECK_FALSE(Test.Ui->WantsMouseCaptured());
		Test.Input.HandleKeyEvent(EKey::W, EInputEvent::Released);
		Release(Test, EMouseButton::Right);
		CHECK(Test.Editor.GetViewportCamera() == Camera);

		// Nor does the middle button, Alt with the left, or the wheel.
		PressOnViewport(Test, EMouseButton::Middle);
		MoveBy(Test, FVector2D(30.0, 30.0));
		Release(Test, EMouseButton::Middle);
		Test.Input.HandleKeyEvent(EKey::LeftAlt, EInputEvent::Pressed);
		PressOnViewport(Test, EMouseButton::Left);
		MoveBy(Test, FVector2D(30.0, 30.0));
		Release(Test, EMouseButton::Left);
		Test.Input.HandleKeyEvent(EKey::LeftAlt, EInputEvent::Released);
		Test.Input.HandleScroll(FVector2D(0.0, 2.0));
		Test.DrawFrame();
		CHECK(Test.Editor.GetViewportCamera() == Camera);

		// Without the game, the right button turns the camera.
		Test.Editor.StopPlay();
		Test.DrawFrames(2);
		PressOnViewport(Test, EMouseButton::Right);
		MoveBy(Test, FVector2D(50.0, 20.0));
		Release(Test, EMouseButton::Right);
		CHECK_FALSE(Test.Editor.GetViewportCamera() == Camera);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A drag of the gizmo ends, its step closed, once a game's camera begins in the middle of it")
	{
		FEditorUiTest Test;
		Test.Editor.SetViewMode(ESceneViewMode::Unlit);
		LookFromFront(Test.Editor);
		WEntity* const Crate = Test.Editor.GetScene().CreateEntity("Crate");
		REQUIRE(Crate != nullptr);
		const int64 CrateId = Crate->GetId();
		Test.Editor.SetSelection({CrateId});
		Test.Editor.StartPlay();
		Test.DrawFrames(2);

		// The arrow along X is held and dragged in the game's copy.
		Test.MoveMouse(Test.RequireItem("Viewport/Gizmo/X").GetCenter());
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		Test.DrawFrame();
		MoveBy(Test, FVector2D(40.0, 0.0));
		REQUIRE(Test.Editor.IsStepOpen());
		const WEntity* const Moved = Test.Editor.GetScene().FindEntityById(CrateId);
		REQUIRE(Moved != nullptr);
		const double MovedX = Moved->GetRelativeTransform().Location.x;
		REQUIRE(MovedX > 0.1);

		// A camera begins, and the next frame of the user interface lets go of the drag.
		AddGameCamera(Test, FVector(0.0, 0.0, 10.0));
		Test.Editor.StepPlay(1);
		Test.DrawFrame();
		CHECK_FALSE(Test.Editor.IsStepOpen());
		CHECK(CountGizmoItems(Test) == 0);

		// The mouse that goes on moves nothing.
		MoveBy(Test, FVector2D(60.0, 0.0));
		Release(Test, EMouseButton::Left);
		CHECK(Test.Editor.GetScene().FindEntityById(CrateId)->GetRelativeTransform().Location.x == MovedX);
		Test.Editor.StopPlay();
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}
}

namespace
{
	/** The parts of a line of an input reader: its keys, its buttons, the movement of the mouse and the wheel. */
	enum class EReadPart : uint8
	{
		Keys,
		Buttons,
		Move,
		Scroll,
	};

	/** Returns one part of a line that an input reader wrote down, as "A pressed down" of its keys. */
	std::string ReadPart(const std::string& Line, EReadPart Part)
	{
		constexpr std::string_view Separator = " | ";
		std::size_t Begin = 0;
		for (int32 Index = 0; Index < static_cast<int32>(Part); ++Index)
		{
			const std::size_t Found = Line.find(Separator, Begin);
			REQUIRE(Found != std::string::npos);
			Begin = Found + Separator.size();
		}
		const std::size_t End = Line.find(Separator, Begin);
		return Line.substr(Begin, End == std::string::npos ? std::string::npos : End - Begin);
	}

	/** Puts an input reader of the given keys, and of the buttons Left and Right, into the scene being edited. */
	void AddInputReader(FEditorUiTest& Test, const std::vector<EKey>& Keys)
	{
		WEntity* const Entity = Test.Editor.GetScene().CreateEntity("Reader");
		REQUIRE(Entity != nullptr);
		WEditorTestInputReaderComponent* const Reader = Entity->AddComponent<WEditorTestInputReaderComponent>();
		REQUIRE(Reader != nullptr);
		Reader->Keys = Keys;
		Reader->Buttons = {EMouseButton::Left, EMouseButton::Right};
	}

	/** Plays one frame of the game and returns the line that its input reader wrote down in it. */
	std::string StepAndRead(FEditorUiTest& Test)
	{
		FEditorTestInputRecord::Get().Frames.clear();
		Test.Editor.StepPlay(1);
		const std::vector<std::string>& Frames = FEditorTestInputRecord::Get().Frames;
		REQUIRE(Frames.size() == 1);
		return Frames.front();
	}

	/**
	 * Begins a game that the viewport gives its keys and mouse to: the cube and the camera of SetUpSameViews and an
	 * input reader of the given keys, the keyboard first in the outliner, as nothing of the viewport holds it then, and
	 * a click on the picture that gives the viewport the keyboard. Returns the cube's entity.
	 */
	int64 BeginFedGame(FEditorUiTest& Test, const std::vector<EKey>& Keys)
	{
		const int64 Cube = SetUpSameViews(Test);
		AddInputReader(Test, Keys);
		Test.Editor.StartPlay();
		Test.DrawFrames(2);
		Test.Click("Tab/Outliner");
		Test.Click("Viewport");
		return Cube;
	}

	/** Holds the key A down in a game that BeginFedGame began, and plays the frame that sees it go down. */
	void HoldDownA(FEditorUiTest& Test)
	{
		BeginFedGame(Test, {EKey::A});
		Test.SetKeyDown(EKey::A, true);
		REQUIRE(ReadPart(StepAndRead(Test), EReadPart::Keys) == "A pressed down");
	}
}

TEST_SUITE("FViewportPanel giving a game its keys and mouse")
{
	TEST_CASE(
		"A key that goes down while the viewport has the keyboard is pressed in the game, and held until it is up")
	{
		FEditorUiTest Test;
		BeginFedGame(Test, {EKey::A});
		CHECK(ReadPart(StepAndRead(Test), EReadPart::Keys) == "A up");

		Test.SetKeyDown(EKey::A, true);
		CHECK(ReadPart(StepAndRead(Test), EReadPart::Keys) == "A pressed down");
		CHECK(ReadPart(StepAndRead(Test), EReadPart::Keys) == "A down");
		Test.DrawFrames(2);
		CHECK(ReadPart(StepAndRead(Test), EReadPart::Keys) == "A down");
		Test.SetKeyDown(EKey::A, false);
		CHECK(ReadPart(StepAndRead(Test), EReadPart::Keys) == "A released up");
		CHECK(ReadPart(StepAndRead(Test), EReadPart::Keys) == "A up");

		// A typed character is no key of the game.
		Test.Type("a");
		CHECK(ReadPart(StepAndRead(Test), EReadPart::Keys) == "A up");
		Test.Editor.StopPlay();
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("While the game has the keys, the editor's keys do nothing, and they do again once the game is paused")
	{
		FTestClipboard Clipboard;
		FEditorUiTest Test;
		Test.Ui->SetClipboard(&Clipboard);
		const int64 Cube = BeginFedGame(Test, {EKey::W});
		Test.Editor.SetSelection({Cube});
		const FCommandResult Copied =
			Test.Editor.ExecuteCommand("Entity.Copy", ParseTestJson(std::format(R"({{"Entities": [{}]}})", Cube)));
		REQUIRE(Copied.HasSucceeded());
		Clipboard.Text = WriteTestJson(Copied.GetValue());
		Test.DrawFrames(2);
		const FViewportCamera Camera = Test.Editor.GetViewportCamera();
		const std::size_t RootCount = Test.Editor.GetScene().GetRootEntities().size();

		// In an order that ends with the gizmo turning things if the letters are carried out: W moves, Space takes the
		// next of the three, R sizes and E turns.
		for (const EKey Key : {EKey::W, EKey::Space, EKey::R, EKey::E, EKey::F, EKey::Delete})
		{
			Test.PressKey(Key);
		}
		Test.PressKey(EKey::F2);
		CHECK_FALSE(Test.HasItem("Outliner/Rename"));
		for (const EKey Key : {EKey::Space, EKey::D, EKey::Z, EKey::Y, EKey::C, EKey::V})
		{
			Test.PressKey(Key, {EKey::LeftControl});
		}
		CHECK(Test.Editor.GetGizmoSettings().Mode == EGizmoMode::Translate);
		CHECK(Test.Editor.GetViewportCamera() == Camera);
		CHECK(Test.Editor.GetScene().FindEntityById(Cube) != nullptr);
		CHECK_FALSE(Test.HasItem("ContentDrawer"));
		// Neither duplicated nor pasted, and nothing copied.
		CHECK(Test.Editor.GetScene().GetRootEntities().size() == RootCount);
		CHECK(Clipboard.WriteCount == 0);
		// The game was given them.
		CHECK(ReadPart(StepAndRead(Test), EReadPart::Keys) == "W pressed released up");

		Test.Editor.PausePlay();
		Test.DrawFrames(2);
		Test.PressKey(EKey::E);
		CHECK(Test.Editor.GetGizmoSettings().Mode == EGizmoMode::Rotate);
		Test.PressKey(EKey::Delete);
		CHECK(Test.Editor.GetScene().FindEntityById(Cube) == nullptr);
		Test.PressKey(EKey::Space, {EKey::LeftControl});
		CHECK(Test.HasItem("ContentDrawer"));
		Test.Editor.StopPlay();
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A paused game is given no key, and the keys that it had come up")
	{
		FEditorUiTest Test;
		HoldDownA(Test);
		Test.Editor.PausePlay();
		Test.DrawFrame();
		CHECK(ReadPart(StepAndRead(Test), EReadPart::Keys) == "A released up");

		Test.SetKeyDown(EKey::A, false);
		Test.SetKeyDown(EKey::A, true);
		CHECK(ReadPart(StepAndRead(Test), EReadPart::Keys) == "A up");
		Test.Editor.StopPlay();
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Escape stops the game and is not the game's, and with a button held on the picture it does neither")
	{
		FEditorUiTest Test;
		BeginFedGame(Test, {EKey::Escape});
		PressOnViewport(Test, EMouseButton::Right);
		Test.PressKey(EKey::Escape);
		CHECK(Test.Editor.IsPlaying());
		CHECK(ReadPart(StepAndRead(Test), EReadPart::Keys) == "Escape up");
		Release(Test, EMouseButton::Right);
		Test.DrawFrames(2);

		Test.PressKey(EKey::Escape);
		CHECK_FALSE(Test.Editor.IsPlaying());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The keys of Alt+P are not seen by the game that they begin, nor by the one that they let go on")
	{
		FEditorUiTest Test;
		SetUpSameViews(Test);
		AddInputReader(Test, {EKey::P, EKey::LeftAlt});
		Test.DrawFrames(2);
		Test.Click("Viewport");

		Test.PressKey(EKey::P, {EKey::LeftAlt});
		REQUIRE(Test.Editor.GetPlayState() == EPlayState::Playing);
		CHECK(ReadPart(StepAndRead(Test), EReadPart::Keys) == "P up, LeftAlt up");

		Test.Editor.PausePlay();
		Test.DrawFrames(2);
		Test.PressKey(EKey::P, {EKey::LeftAlt});
		REQUIRE(Test.Editor.GetPlayState() == EPlayState::Playing);
		CHECK(ReadPart(StepAndRead(Test), EReadPart::Keys) == "P up, LeftAlt up");
		Test.Editor.StopPlay();
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The click that gives the viewport the keyboard is not the game's, nor a key that went down with it")
	{
		FEditorUiTest Test;
		SetUpSameViews(Test);
		AddInputReader(Test, {EKey::A});
		Test.Editor.StartPlay();
		Test.DrawFrames(2);
		Test.Click("Tab/Outliner");

		Test.MoveMouse(Test.RequireItem("Viewport").GetCenter());
		Test.Input.HandleKeyEvent(EKey::A, EInputEvent::Pressed);
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		Test.DrawFrame();
		Release(Test, EMouseButton::Left);
		Test.DrawFrames(2);
		const std::string Line = StepAndRead(Test);
		CHECK(ReadPart(Line, EReadPart::Keys) == "A up");
		CHECK(ReadPart(Line, EReadPart::Buttons) == "Left up, Right up");

		// The key is the game's once it goes down again.
		Test.SetKeyDown(EKey::A, false);
		Test.SetKeyDown(EKey::A, true);
		CHECK(ReadPart(StepAndRead(Test), EReadPart::Keys) == "A pressed down");
		Test.Editor.StopPlay();
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE(
		"While the game has the keys, the arrow keys, Tab, Enter and Space press nothing of the viewport's toolbar")
	{
		FEditorUiTest Test;
		BeginFedGame(Test, {EKey::A});
		// A click on the toolbar keeps the keyboard in the viewport, and the keys the game's.
		Test.Click("Viewport/Toolbar/Move");
		const FGizmoSettings Settings = Test.Editor.GetGizmoSettings();
		const FViewportCamera Camera = Test.Editor.GetViewportCamera();
		const ESceneViewMode ViewMode = Test.Editor.GetViewMode();

		for (const EKey Key : {EKey::Right, EKey::Space, EKey::Down, EKey::Enter, EKey::Tab, EKey::Space, EKey::Enter})
		{
			Test.PressKey(Key);
		}
		CHECK(Test.Editor.GetGizmoSettings() == Settings);
		CHECK(Test.Editor.GetViewportCamera() == Camera);
		CHECK(Test.Editor.GetViewMode() == ViewMode);
		Test.SetKeyDown(EKey::A, true);
		CHECK(ReadPart(StepAndRead(Test), EReadPart::Keys) == "A pressed down");
		Test.Editor.StopPlay();
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("While the game has the keys, Alt by itself does not take the keyboard to the menus")
	{
		FEditorUiTest Test;
		HoldDownA(Test);
		// Away from the picture, which keeps Alt for itself, Alt pressed and let go of goes to the menus elsewhere.
		Test.MoveMouse(Test.RequireItem("Tab/Outliner").GetCenter());
		Test.PressKey(EKey::LeftAlt);
		CHECK(ReadPart(StepAndRead(Test), EReadPart::Keys) == "A down");
		Test.Editor.StopPlay();
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A button pressed on the picture is the game's until it comes up, also over another panel")
	{
		FEditorUiTest Test;
		BeginFedGame(Test, {EKey::A});
		PressOnViewport(Test, EMouseButton::Right);
		CHECK(ReadPart(StepAndRead(Test), EReadPart::Buttons) == "Left up, Right pressed down");

		// The way from the picture to the other panel is the game's too, as the button that it holds is.
		const FVector2D From = Test.Input.GetMousePosition();
		const FVector2D To = Test.RequireItem("Tab/Outliner").GetCenter();
		Test.MoveMouse(To);
		const std::string Line = StepAndRead(Test);
		CHECK(ReadPart(Line, EReadPart::Buttons) == "Left up, Right down");
		CHECK(ReadPart(Line, EReadPart::Move) == std::format("Move ({}, {})", To.x - From.x, To.y - From.y));
		Release(Test, EMouseButton::Right);
		CHECK(ReadPart(StepAndRead(Test), EReadPart::Buttons) == "Left up, Right released up");
		Test.Editor.StopPlay();
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A button held on the picture across a pause is not the game's once the game goes on")
	{
		FEditorUiTest Test;
		BeginFedGame(Test, {EKey::A});
		PressOnViewport(Test, EMouseButton::Right);
		REQUIRE(ReadPart(StepAndRead(Test), EReadPart::Buttons) == "Left up, Right pressed down");

		Test.Editor.PausePlay();
		Test.DrawFrame();
		Test.Editor.ResumePlay();
		Test.DrawFrames(2);
		REQUIRE(ReadPart(StepAndRead(Test), EReadPart::Buttons) == "Left up, Right released up");

		// The button is still held, beside the picture now, and the mouse that it moves there is not the game's.
		Test.MoveMouse(Test.RequireItem("Tab/Outliner").GetCenter());
		MoveBy(Test, FVector2D(5.0, 0.0));
		const std::string Line = StepAndRead(Test);
		CHECK(ReadPart(Line, EReadPart::Buttons) == "Left up, Right up");
		CHECK(ReadPart(Line, EReadPart::Move) == "Move (0, 0)");
		Release(Test, EMouseButton::Right);
		Test.Editor.StopPlay();
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Within one frame, a button let go of and pressed again stays down, and one pressed and let go of is up")
	{
		FEditorUiTest Test;
		BeginFedGame(Test, {EKey::A});
		PressOnViewport(Test, EMouseButton::Left);
		CHECK(ReadPart(StepAndRead(Test), EReadPart::Buttons) == "Left pressed down, Right up");

		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		Test.DrawFrame();
		CHECK(ReadPart(StepAndRead(Test), EReadPart::Buttons) == "Left pressed released down, Right up");
		Release(Test, EMouseButton::Left);
		CHECK(ReadPart(StepAndRead(Test), EReadPart::Buttons) == "Left released up, Right up");
		Test.DrawFrames(2);

		Test.Input.HandleMouseButtonEvent(EMouseButton::Right, EInputEvent::Pressed);
		Test.Input.HandleMouseButtonEvent(EMouseButton::Right, EInputEvent::Released);
		Test.DrawFrame();
		CHECK(ReadPart(StepAndRead(Test), EReadPart::Buttons) == "Left up, Right pressed released up");
		Test.Editor.StopPlay();
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The mouse moves and the wheel turns for the game over the picture, and not beside it")
	{
		FEditorUiTest Test;
		BeginFedGame(Test, {EKey::A});
		MoveBy(Test, FVector2D(30.0, -10.0));
		Test.Input.HandleScroll(FVector2D(0.0, 2.0));
		Test.DrawFrame();
		std::string Line = StepAndRead(Test);
		CHECK(ReadPart(Line, EReadPart::Move) == "Move (30, -10)");
		CHECK(ReadPart(Line, EReadPart::Scroll) == "Scroll 2");

		Test.MoveMouse(Test.RequireItem("Tab/Outliner").GetCenter());
		MoveBy(Test, FVector2D(5.0, 0.0));
		Test.Input.HandleScroll(FVector2D(0.0, 1.0));
		Test.DrawFrame();
		Line = StepAndRead(Test);
		CHECK(ReadPart(Line, EReadPart::Move) == "Move (0, 0)");
		CHECK(ReadPart(Line, EReadPart::Scroll) == "Scroll 0");
		Test.Editor.StopPlay();
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The game is let go of when another panel takes the keyboard, by a click or by Ctrl+Tab")
	{
		{
			FEditorUiTest Test;
			HoldDownA(Test);
			Test.Click("Tab/Outliner");
			CHECK(ReadPart(StepAndRead(Test), EReadPart::Keys) == "A released up");
			// Nor is it given the key that is still held.
			Test.DrawFrames(2);
			CHECK(ReadPart(StepAndRead(Test), EReadPart::Keys) == "A up");
			Test.Editor.StopPlay();
			CHECK(CountLoggedProblems(Test.Capture) == 0);
		}
		{
			FEditorUiTest Test;
			HoldDownA(Test);
			Test.PressKey(EKey::Tab, {EKey::LeftControl});
			CHECK(ReadPart(StepAndRead(Test), EReadPart::Keys) == "A released up");
			Test.Editor.StopPlay();
			CHECK(CountLoggedProblems(Test.Capture) == 0);
		}
	}

	TEST_CASE("The game is let go of while a list of the viewport's toolbar is open, and fed again once it has closed")
	{
		FEditorUiTest Test;
		HoldDownA(Test);
		Test.Click("Viewport/Toolbar/ViewMode");
		REQUIRE(Test.HasItem("Viewport/Toolbar/ViewMode/Lit"));
		CHECK(ReadPart(StepAndRead(Test), EReadPart::Keys) == "A released up");

		// A key that goes down while the list is open is the list's, not the game's.
		Test.SetKeyDown(EKey::A, false);
		Test.SetKeyDown(EKey::A, true);
		CHECK(ReadPart(StepAndRead(Test), EReadPart::Keys) == "A up");

		// A line of the list closes it, and the keys are the game's again.
		Test.Click("Viewport/Toolbar/ViewMode/Lit");
		CHECK(Test.Editor.GetViewMode() == ESceneViewMode::Lit);
		REQUIRE_FALSE(Test.HasItem("Viewport/Toolbar/ViewMode/Lit"));
		Test.SetKeyDown(EKey::A, false);
		Test.SetKeyDown(EKey::A, true);
		CHECK(ReadPart(StepAndRead(Test), EReadPart::Keys) == "A pressed down");
		Test.Editor.StopPlay();
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A window that has lost the focus gives the game nothing, and the press that brings it back is no game's")
	{
		FEditorUiTest Test;
		HoldDownA(Test);
		PressOnViewport(Test, EMouseButton::Right);
		REQUIRE(ReadPart(StepAndRead(Test), EReadPart::Buttons) == "Left up, Right pressed down");

		Test.Input.HandleFocusLost();
		Test.DrawFrame();
		std::string Line = StepAndRead(Test);
		CHECK(ReadPart(Line, EReadPart::Keys) == "A released up");
		CHECK(ReadPart(Line, EReadPart::Buttons) == "Left up, Right released up");

		// The mouse that passes over the picture of a window without the focus moves nothing of the game. The window
		// forgot where the mouse was when it lost the focus, so the first place is no movement, and the second is.
		const FVector2D Middle = Test.RequireItem("Viewport").GetCenter();
		Test.MoveMouse(Middle);
		Test.Input.HandleMouseMove(Middle + FVector2D(30.0, -10.0));
		REQUIRE(Test.Input.GetMouseDelta() == FVector2D(30.0, -10.0));
		Test.Input.HandleScroll(FVector2D(0.0, 2.0));
		Test.DrawFrame();
		Line = StepAndRead(Test);
		CHECK(ReadPart(Line, EReadPart::Move) == "Move (0, 0)");
		CHECK(ReadPart(Line, EReadPart::Scroll) == "Scroll 0");

		// The focus comes back with a press on the picture, which the game is not given.
		Test.Input.HandleFocusGained();
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		Test.DrawFrame();
		Release(Test, EMouseButton::Left);
		Test.DrawFrames(2);
		CHECK(ReadPart(StepAndRead(Test), EReadPart::Buttons) == "Left up, Right up");

		// A key that goes down after that is the game's.
		Test.SetKeyDown(EKey::A, true);
		CHECK(ReadPart(StepAndRead(Test), EReadPart::Keys) == "A pressed down");
		Test.Editor.StopPlay();
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The game is let go of when the viewport is closed, and when the tab of an asset is put in front of it")
	{
		{
			FEditorUiTest Test;
			HoldDownA(Test);
			Test.Click("Tab/Viewport/Close");
			REQUIRE_FALSE(Test.HasItem("Viewport"));
			CHECK(ReadPart(StepAndRead(Test), EReadPart::Keys) == "A released up");
			Test.Editor.StopPlay();
			CHECK(CountLoggedProblems(Test.Capture) == 0);
		}
		{
			FEditorUiTest Test;
			HoldDownA(Test);
			ShowShapes(Test);
			Test.DoubleClick("ContentBrowser/Tile/Engine/Shapes#Cube");
			Test.DrawFrames(3);
			REQUIRE_FALSE(Test.HasItem("Viewport"));
			CHECK(ReadPart(StepAndRead(Test), EReadPart::Keys) == "A released up");
			Test.Editor.StopPlay();
			CHECK(CountLoggedProblems(Test.Capture) == 0);
		}
	}

	TEST_CASE("A key that comes in the frame of a drop of files reaches the game in that frame")
	{
		FEditorUiTest Test;
		BeginFedGame(Test, {EKey::A});
		// One frame, drawn by hand, in which the files are dropped and the key goes down; the game reads it before the
		// frames in which the editor takes the drop are drawn.
		Test.Input.HandleMouseMove(Test.RequireItem("Viewport").GetCenter());
		Test.Input.HandleFilesDropped({"Dropped.png"});
		Test.Input.HandleKeyEvent(EKey::A, EInputEvent::Pressed);
		Test.DrawFrame();
		CHECK(ReadPart(StepAndRead(Test), EReadPart::Keys) == "A pressed down");
		Test.DrawFrames(3);
		Test.Editor.StopPlay();
		// What nothing takes is not imported, and the user is told so.
		CHECK(CountLoggedProblems(Test.Capture) == 1);
	}

	TEST_CASE("A key in the frame of a press on a row of the outliner is nobody's, and one on a tile is the game's")
	{
		{
			// The outliner is laid out before the viewport, and its row takes the keyboard as it is laid out: the
			// viewport has none to give in that frame, and the menu bar goes by the frame before, when the game had it.
			FEditorUiTest Test;
			const int64 Cube = BeginFedGame(Test, {EKey::A});
			Test.MoveMouse(Test.RequireItem(std::format("Outliner/{}", Cube)).GetCenter());
			Test.Input.HandleKeyEvent(EKey::A, EInputEvent::Pressed);
			Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
			Test.DrawFrame();
			Release(Test, EMouseButton::Left);
			Test.DrawFrames(2);
			CHECK(ReadPart(StepAndRead(Test), EReadPart::Keys) == "A up");
			CHECK(Test.Editor.GetSelection() == std::vector<int64>{Cube});
			Test.Editor.StopPlay();
			CHECK(CountLoggedProblems(Test.Capture) == 0);
		}
		{
			// The Content Browser is laid out after the viewport, which still has the keyboard as it is laid out.
			FEditorUiTest Test;
			SetUpSameViews(Test);
			AddInputReader(Test, {EKey::A});
			ShowShapes(Test);
			Test.Editor.StartPlay();
			Test.DrawFrames(2);
			Test.Click("Tab/Outliner");
			Test.Click("Viewport");
			Test.MoveMouse(Test.RequireItem("ContentBrowser/Tile/Engine/Shapes#Cube").GetCenter());
			Test.Input.HandleKeyEvent(EKey::A, EInputEvent::Pressed);
			Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
			Test.DrawFrame();
			Release(Test, EMouseButton::Left);
			Test.DrawFrames(2);
			CHECK(ReadPart(StepAndRead(Test), EReadPart::Keys) == "A pressed released up");
			Test.Editor.StopPlay();
			CHECK(CountLoggedProblems(Test.Capture) == 0);
		}
	}

	TEST_CASE("A game without a camera is given nothing by the viewport, whose picture is steered as outside a game")
	{
		FEditorUiTest Test;
		Test.Editor.SetViewMode(ESceneViewMode::Unlit);
		LookFromFront(Test.Editor);
		AddShape(Test, "Cube", FAssetManager::CubeShape, FVector(0.0));
		AddInputReader(Test, {EKey::A});
		Test.Editor.StartPlay();
		Test.DrawFrames(2);
		Test.Click("Tab/Outliner");
		Test.Click("Viewport");
		REQUIRE_FALSE(Test.Editor.IsGameCameraShown());

		Test.SetKeyDown(EKey::A, true);
		MoveBy(Test, FVector2D(30.0, -10.0));
		const std::string Line = StepAndRead(Test);
		CHECK(ReadPart(Line, EReadPart::Keys) == "A up");
		CHECK(ReadPart(Line, EReadPart::Move) == "Move (0, 0)");
		Test.SetKeyDown(EKey::A, false);

		const FViewportCamera Camera = Test.Editor.GetViewportCamera();
		PressOnViewport(Test, EMouseButton::Right);
		MoveBy(Test, FVector2D(50.0, 20.0));
		Release(Test, EMouseButton::Right);
		CHECK_FALSE(Test.Editor.GetViewportCamera() == Camera);
		Test.Editor.StopPlay();
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE(
		"A game whose camera is deleted while the viewport feeds it is let go of, and the picture is the editor's")
	{
		FEditorUiTest Test;
		HoldDownA(Test);
		const WEntity* const Eye = Test.Editor.GetScene().FindEntityByName("Eye");
		REQUIRE(Eye != nullptr);
		const FCommandResult Deleted = Test.Editor.ExecuteCommand(
			"Entity.Delete", ParseTestJson(std::format(R"({{"Entity": {}}})", Eye->GetId())));
		REQUIRE(Deleted.HasSucceeded());
		CHECK_FALSE(Test.Editor.IsGameCameraShown());
		const FCommandResult Captured =
			Test.Editor.ExecuteCommand("Viewport.Capture", ParseTestJson(R"({"Width": 64, "Height": 36})"));
		REQUIRE(Captured.HasSucceeded());
		CHECK(WriteTestJson(Captured.GetValue()).find(R"("View":"Editor")") != std::string::npos);

		Test.DrawFrame();
		CHECK(ReadPart(StepAndRead(Test), EReadPart::Keys) == "A released up");

		Test.SetKeyDown(EKey::A, false);
		const FViewportCamera Camera = Test.Editor.GetViewportCamera();
		PressOnViewport(Test, EMouseButton::Right);
		MoveBy(Test, FVector2D(50.0, 20.0));
		Release(Test, EMouseButton::Right);
		CHECK_FALSE(Test.Editor.GetViewportCamera() == Camera);
		Test.Editor.StopPlay();
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}
}
