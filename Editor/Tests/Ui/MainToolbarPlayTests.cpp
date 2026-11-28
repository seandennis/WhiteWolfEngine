#include "Assets/TestAssets.h"
#include "Editor.h"
#include "Input/Key.h"
#include "Math/Color.h"
#include "Play/PlayState.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "TestEditorObjects.h"
#include "Ui/TestEditorUi.h"
#include "Ui/UiRectangle.h"

#include <doctest/doctest.h>

#include <ostream>
#include <string>
#include <vector>

// The buttons of the toolbar that play the game, tested as a person uses them. A test of the user interface lets
// no real time pass, so a game goes on only by Step Frame.

namespace
{
	/** Puts an entity with a mover into the scene being edited, and selects it. Returns the entity's identifier. */
	int64 AddSelectedMover(FEditorUiTest& Test)
	{
		WEntity* const Entity = Test.Editor.GetScene().CreateEntity("Mover");
		REQUIRE(Entity != nullptr);
		REQUIRE(Entity->AddComponent<WEditorTestMoverComponent>() != nullptr);
		Test.Editor.SetSelection({Entity->GetId()});
		Test.DrawFrames(3);
		return Entity->GetId();
	}

	/** Returns where an entity of the scene that the editor shows is, relative to its parent. */
	FVector GetLocation(const FEditorUiTest& Test, int64 EntityId)
	{
		const WEntity* const Entity = Test.Editor.GetScene().FindEntityById(EntityId);
		REQUIRE(Entity != nullptr);
		return Entity->GetRelativeTransform().Location;
	}

	/** Returns the pixel of the surface on the ground of a button: beside its letters, at half its height. */
	FColor ReadGround(const FEditorUiTest& Test, const std::string& ItemName)
	{
		// The letters begin farther in from the left edge than this, and the corners are rounded by no more.
		constexpr float FromLeft = 3.0f;
		const FUiRectangle Item = Test.RequireItem(ItemName);
		return Test.ReadPicture().GetPixel(
			static_cast<int32>(Item.Left + FromLeft), static_cast<int32>(Item.GetCenter().y));
	}

	/** The accent of a button that says what is in force: a blue, and none of the greys. */
	bool IsAccent(FColor Pixel)
	{
		return Pixel.B > 200 && Pixel.R < 40;
	}
}

TEST_SUITE("FMainToolbar play")
{
	TEST_CASE("The toolbar has Play, Pause, Stop and Step Frame after Save and Add")
	{
		FEditorUiTest Test;

		const FUiRectangle Add = Test.RequireItem("Toolbar/Add");
		const FUiRectangle Play = Test.RequireItem("Toolbar/Play");
		const FUiRectangle Pause = Test.RequireItem("Toolbar/Pause");
		const FUiRectangle Stop = Test.RequireItem("Toolbar/Stop");
		const FUiRectangle StepFrame = Test.RequireItem("Toolbar/StepFrame");
		CHECK(Add.Right < Play.Left);
		CHECK(Play.Right < Pause.Left);
		CHECK(Pause.Right < Stop.Left);
		CHECK(Stop.Right < StepFrame.Left);
		CHECK(Play.Top == Add.Top);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Each play button does something only while the state of the game lets it")
	{
		FEditorUiTest Test;
		AddSelectedMover(Test);

		// Without a game, only Play does something.
		for (const char* const Button : {"Toolbar/Pause", "Toolbar/Stop", "Toolbar/StepFrame"})
		{
			CAPTURE(Button);
			Test.Click(Button);
			CHECK(Test.Editor.GetPlayState() == EPlayState::Stopped);
		}
		Test.MoveMouse(Test.RequireItem("Toolbar/Add").GetCenter());
		const FColor Dim = ReadGround(Test, "Toolbar/StepFrame");
		Test.Click("Toolbar/Play");
		REQUIRE(Test.Editor.GetPlayState() == EPlayState::Playing);

		// While it plays, Play and Step Frame do nothing, and Step Frame is drawn dim as before.
		Test.Click("Toolbar/Play");
		Test.Click("Toolbar/StepFrame");
		CHECK(Test.Editor.GetPlayState() == EPlayState::Playing);
		CHECK(Test.Editor.GetScene().GetPlayedFrameCount() == 0);
		Test.MoveMouse(Test.RequireItem("Toolbar/Add").GetCenter());
		CHECK(ReadGround(Test, "Toolbar/StepFrame") == Dim);

		// Paused, Step Frame can be pressed.
		Test.Click("Toolbar/Pause");
		Test.MoveMouse(Test.RequireItem("Toolbar/Add").GetCenter());
		CHECK(ReadGround(Test, "Toolbar/StepFrame") != Dim);

		Test.Click("Toolbar/Stop");
		CHECK(Test.Editor.GetPlayState() == EPlayState::Stopped);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Play plays a copy of the scene, and Stop gives the very scene being edited back, with what is selected")
	{
		FEditorUiTest Test;
		const int64 MoverId = AddSelectedMover(Test);
		const WScene* const Edited = &Test.Editor.GetScene();
		const std::string EditedText = FSceneSerializer::SaveToText(*Edited);

		Test.Click("Toolbar/Play");

		REQUIRE(Test.Editor.IsPlaying());
		CHECK(&Test.Editor.GetScene() != Edited);
		CHECK(Test.Editor.GetSelection() == std::vector<int64>{MoverId});

		Test.Click("Toolbar/Stop");

		CHECK_FALSE(Test.Editor.IsPlaying());
		CHECK(&Test.Editor.GetScene() == Edited);
		CHECK(FSceneSerializer::SaveToText(Test.Editor.GetScene()) == EditedText);
		CHECK(Test.Editor.GetSelection() == std::vector<int64>{MoverId});
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Pause pauses the game and is in the accent, and a second click lets the game go on")
	{
		FEditorUiTest Test;
		Test.Click("Toolbar/Play");
		CHECK_FALSE(IsAccent(ReadGround(Test, "Toolbar/Pause")));

		Test.Click("Toolbar/Pause");
		CHECK(Test.Editor.GetPlayState() == EPlayState::Paused);
		// The mouse goes away from the button, which the accent of a button under it would hide.
		Test.MoveMouse(Test.RequireItem("Toolbar/Add").GetCenter());
		CHECK(IsAccent(ReadGround(Test, "Toolbar/Pause")));
		CHECK(IsAccent(ReadGround(Test, "Toolbar/Play")));

		Test.Click("Toolbar/Pause");
		CHECK(Test.Editor.GetPlayState() == EPlayState::Playing);
		Test.Click("Toolbar/Stop");
	}

	TEST_CASE("Step Frame plays one frame of the paused game, which stays paused, and Play lets it go on")
	{
		FEditorUiTest Test;
		const int64 MoverId = AddSelectedMover(Test);
		Test.Click("Toolbar/Play");
		Test.Click("Toolbar/Pause");

		Test.Click("Toolbar/StepFrame");

		CHECK(Test.Editor.GetPlayState() == EPlayState::Paused);
		CHECK(Test.Editor.GetScene().GetPlayedFrameCount() == 1);
		CHECK(GetLocation(Test, MoverId) == FVector(1.0, 0.0, 0.0));

		Test.Click("Toolbar/Play");
		CHECK(Test.Editor.GetPlayState() == EPlayState::Playing);
		Test.Click("Toolbar/Stop");
		CHECK(GetLocation(Test, MoverId) == FVector(0.0));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Save cannot be pressed while a game plays, and does nothing")
	{
		FEditorUiTest Test;
		const FColor Enabled = ReadGround(Test, "Toolbar/Save");
		Test.Click("Toolbar/Play");
		Test.MoveMouse(Test.RequireItem("Toolbar/Add").GetCenter());

		// Drawn dim, as what cannot be pressed is.
		CHECK(ReadGround(Test, "Toolbar/Save") != Enabled);
		Test.Click("Toolbar/Save");
		Test.PressKey(EKey::S, {EKey::LeftControl});

		// A scene without a file would have the user asked where to save it.
		CHECK_FALSE(Test.HasItem("SaveScene/Path"));
		CHECK(Test.Editor.IsPlaying());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
		Test.Click("Toolbar/Stop");
	}

	TEST_CASE("A name that is being typed in the outliner when Play is pressed is the scene being edited's")
	{
		FEditorUiTest Test;
		const int64 MoverId = AddSelectedMover(Test);
		Test.PressKey(EKey::F2);
		REQUIRE(Test.HasItem("Outliner/Rename"));
		Test.PressKey(EKey::A, {EKey::LeftControl});
		Test.Type("Renamed");

		Test.Click("Toolbar/Play");

		REQUIRE(Test.Editor.IsPlaying());
		CHECK(Test.Editor.GetScene().FindEntityById(MoverId)->GetName() == "Renamed");
		Test.Click("Toolbar/Stop");
		CHECK(Test.Editor.GetScene().FindEntityById(MoverId)->GetName() == "Renamed");
		CHECK(Test.Editor.GetHistory().GetUndoStepNames().front() == "Rename");
	}

	TEST_CASE("A name that is being typed in the Details panel when Stop is pressed is the game's, and goes with it")
	{
		FEditorUiTest Test;
		const int64 MoverId = AddSelectedMover(Test);
		Test.Click("Toolbar/Play");
		Test.Click("Details/Name");
		Test.PressKey(EKey::A, {EKey::LeftControl});
		Test.Type("Played");

		Test.Click("Toolbar/Stop");

		CHECK_FALSE(Test.Editor.IsPlaying());
		CHECK(Test.Editor.GetScene().FindEntityById(MoverId)->GetName() == "Mover");
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}
}
