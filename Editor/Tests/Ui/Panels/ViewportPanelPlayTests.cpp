#include "Assets/AssetManager.h"
#include "Assets/TestAssets.h"
#include "Editor.h"
#include "Input/InputEvent.h"
#include "Input/Key.h"
#include "Input/MouseButton.h"
#include "Math/Color.h"
#include "Math/Srgb.h"
#include "Math/Vector.h"
#include "Rendering/CameraComponent.h"
#include "Rendering/Image.h"
#include "Rendering/SceneViewMode.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Ui/EditorUi.h"
#include "Ui/Panels/TestViewport.h"
#include "Ui/TestEditorUi.h"
#include "Ui/UiRectangle.h"
#include "Viewport/TestViewportCamera.h"
#include "Viewport/ViewportCamera.h"
#include "Viewport/ViewportPicture.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <initializer_list>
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
