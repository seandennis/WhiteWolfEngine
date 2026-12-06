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
#include "TestEditorObjects.h"
#include "TestSupport/ScopedLogCapture.h"
#include "Ui/TestEditorUi.h"
#include "Viewport/GizmoMode.h"
#include "Viewport/GizmoSettings.h"
#include "Viewport/ViewportCamera.h"

#include <doctest/doctest.h>

#include <ostream>
#include <string>
#include <vector>

// The keys of the menu bar that a text field has a meaning for, pressed in the frames in which a field has just got the
// keyboard: Dear ImGui still gives them to the menu bar then, which leaves them alone. Ctrl+C and Ctrl+V are tested
// with the clipboard (EditorUiClipboardTests.cpp), and what the keys do in a field that has the keyboard for longer,
// with the panels.

namespace
{
	/** A key, the keys that are held down with it, and what a test calls the two together. */
	struct FTestShortcut
	{
		const char* Name;
		EKey Key;
		std::vector<EKey> HeldKeys;
	};

	/**
	 * Presses a shortcut within one frame, as quick fingers do, and lets its keys go in the next: the test says by the
	 * frames that it has drawn before in which frame the key comes.
	 */
	void PressInOneFrame(FEditorUiTest& Test, const FTestShortcut& Shortcut)
	{
		for (const EKey HeldKey : Shortcut.HeldKeys)
		{
			Test.Input.HandleKeyEvent(HeldKey, EInputEvent::Pressed);
		}
		Test.Input.HandleKeyEvent(Shortcut.Key, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleKeyEvent(Shortcut.Key, EInputEvent::Released);
		for (const EKey HeldKey : Shortcut.HeldKeys)
		{
			Test.Input.HandleKeyEvent(HeldKey, EInputEvent::Released);
		}
		Test.DrawFrame();
	}

	/**
	 * Presses F2 and draws the frame that takes the key in. The field that renames is given the keyboard in the frame
	 * after it, and the library gives a field its own keys only from the second frame after that one.
	 */
	void PressRename(FEditorUiTest& Test)
	{
		Test.Input.HandleKeyEvent(EKey::F2, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleKeyEvent(EKey::F2, EInputEvent::Released);
	}

	/**
	 * Gives the scene of a test a history that an undo and a redo would both change: a player, made by a command,
	 * which an undo would take away, and an enemy that was made and undone, which a redo would bring back. The player
	 * is selected.
	 *
	 * @return The identifier of the player.
	 */
	int64 BuildSceneWithHistory(FEditorUiTest& Test)
	{
		REQUIRE(Test.Editor.ExecuteCommand("Entity.Create", ParseTestJson(R"({"Name": "Player"})")).HasSucceeded());
		REQUIRE(Test.Editor.ExecuteCommand("Entity.Create", ParseTestJson(R"({"Name": "Enemy"})")).HasSucceeded());
		REQUIRE(Test.Editor.ExecuteCommand("Edit.Undo", FJsonValue()).HasSucceeded());

		const WEntity* const Player = Test.Editor.GetScene().FindEntityByName("Player");
		REQUIRE(Player != nullptr);
		const int64 PlayerId = Player->GetId();
		Test.Editor.SetSelection({PlayerId});
		Test.DrawFrame();
		REQUIRE(Test.Editor.GetScene().GetAllEntities().size() == 1);
		REQUIRE(Test.Editor.GetHistory().GetUndoStepNames().size() == 1);
		REQUIRE(Test.Editor.GetHistory().GetRedoStepNames().size() == 1);
		return PlayerId;
	}

	/** Checks that the scene and its history are as BuildSceneWithHistory left them. */
	void CheckSceneWithHistoryIsUnchanged(const FEditorUiTest& Test, int64 PlayerId)
	{
		const std::vector<WEntity*> Entities = Test.Editor.GetScene().GetAllEntities();
		REQUIRE(Entities.size() == 1);
		CHECK(Entities[0]->GetId() == PlayerId);
		CHECK(Entities[0]->GetName() == "Player");
		CHECK(Test.Editor.GetHistory().GetUndoStepNames().size() == 1);
		CHECK(Test.Editor.GetHistory().GetRedoStepNames().size() == 1);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	const std::vector<FTestShortcut>& GetHistoryShortcuts()
	{
		static const std::vector<FTestShortcut> Shortcuts = {
			{"Ctrl+Z", EKey::Z, {EKey::LeftControl}},
			{"Ctrl+Y", EKey::Y, {EKey::LeftControl}},
			{"Ctrl+Shift+Z", EKey::Z, {EKey::LeftControl, EKey::LeftShift}},
		};
		return Shortcuts;
	}
}

TEST_SUITE("FEditorUi shortcuts")
{
	TEST_CASE("Outside a text field, the keys of the history and Delete act on the scene")
	{
		// What the cases below take from the keys, they take only around a text field: here each does its work, in the
		// scene that those cases use, pressed within one frame as they press it.
		FEditorUiTest Test;
		const int64 Player = BuildSceneWithHistory(Test);

		PressInOneFrame(Test, GetHistoryShortcuts()[1]);
		CHECK(Test.Editor.GetScene().GetAllEntities().size() == 2);
		PressInOneFrame(Test, GetHistoryShortcuts()[0]);
		CHECK(Test.Editor.GetScene().GetAllEntities().size() == 1);
		PressInOneFrame(Test, GetHistoryShortcuts()[2]);
		CHECK(Test.Editor.GetScene().GetAllEntities().size() == 2);
		PressInOneFrame(Test, GetHistoryShortcuts()[0]);
		REQUIRE(Test.Editor.GetScene().GetAllEntities().size() == 1);

		Test.Editor.SetSelection({Player});
		Test.DrawFrame();
		PressInOneFrame(Test, {"Delete", EKey::Delete, {}});
		CHECK(Test.Editor.GetScene().GetAllEntities().empty());
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Ctrl+Z and Ctrl+Y that are pressed as the field that renames opens are not turned on the scene")
	{
		for (const FTestShortcut& Shortcut : GetHistoryShortcuts())
		{
			// In the frame in which the field is given the keyboard, and in the frame after it.
			for (int32 FrameCountBeforeKey = 0; FrameCountBeforeKey < 2; ++FrameCountBeforeKey)
			{
				CAPTURE(Shortcut.Name);
				CAPTURE(FrameCountBeforeKey);
				FEditorUiTest Test;
				const int64 Player = BuildSceneWithHistory(Test);

				PressRename(Test);
				Test.DrawFrames(FrameCountBeforeKey);
				PressInOneFrame(Test, Shortcut);
				Test.DrawFrames(3);

				// The key is lost: the player, whose name is being typed, is not taken away by an undo, and the enemy
				// does not come back.
				CHECK(Test.HasItem("Outliner/Rename"));
				CheckSceneWithHistoryIsUnchanged(Test, Player);
			}
		}
	}

	TEST_CASE("Delete that is pressed as the field that renames opens does not delete the entity")
	{
		for (int32 FrameCountBeforeKey = 0; FrameCountBeforeKey < 2; ++FrameCountBeforeKey)
		{
			CAPTURE(FrameCountBeforeKey);
			FEditorUiTest Test;
			const int64 Player = BuildSceneWithHistory(Test);

			PressRename(Test);
			Test.DrawFrames(FrameCountBeforeKey);
			PressInOneFrame(Test, {"Delete", EKey::Delete, {}});
			Test.DrawFrames(3);

			// The player is still there, under its name: what the key did to the text of the field, the field has not
			// given the entity.
			CHECK(Test.HasItem("Outliner/Rename"));
			CheckSceneWithHistoryIsUnchanged(Test, Player);
		}
	}

	TEST_CASE("A letter that is pressed as the field that renames opens does not reach the viewport")
	{
		/** A key of the viewport, and a mode of the gizmo that the key would change, were it the viewport's. */
		struct FTestLetter
		{
			const char* Name;
			EKey Key;
			EGizmoMode ModeBefore;
		};
		// A letter from a mode that is not its own, Space, which goes on from any, and F, which would bring the camera
		// to the player.
		const std::vector<FTestLetter> Letters = {
			{"W", EKey::W, EGizmoMode::Rotate},
			{"E", EKey::E, EGizmoMode::Scale},
			{"R", EKey::R, EGizmoMode::Translate},
			{"Space", EKey::Space, EGizmoMode::Translate},
			{"F", EKey::F, EGizmoMode::Translate},
		};
		for (const FTestLetter& Letter : Letters)
		{
			for (int32 FrameCountBeforeKey = 0; FrameCountBeforeKey < 2; ++FrameCountBeforeKey)
			{
				CAPTURE(Letter.Name);
				CAPTURE(FrameCountBeforeKey);
				FEditorUiTest Test;
				WEntity* const Player = Test.Editor.GetScene().CreateEntity("Player");
				REQUIRE(Player != nullptr);
				// Far from what the camera looks at, so that F would take the camera somewhere else.
				Player->SetWorldLocation(FVector(100.0, 0.0, 0.0));
				Test.Editor.SetSelection({Player->GetId()});
				FGizmoSettings Settings = Test.Editor.GetGizmoSettings();
				Settings.Mode = Letter.ModeBefore;
				Test.Editor.SetGizmoSettings(Settings);
				Test.DrawFrame();
				const FViewportCamera CameraBefore = Test.Editor.GetViewportCamera();

				PressRename(Test);
				Test.DrawFrames(FrameCountBeforeKey);
				PressInOneFrame(Test, {Letter.Name, Letter.Key, {}});
				Test.DrawFrames(3);

				CHECK(Test.HasItem("Outliner/Rename"));
				CHECK(Test.Editor.GetGizmoSettings().Mode == Letter.ModeBefore);
				CHECK(Test.Editor.GetViewportCamera() == CameraBefore);
			}
		}
	}

	TEST_CASE("Alt+P that is pressed as the field that renames opens begins no game")
	{
		for (int32 FrameCountBeforeKey = 0; FrameCountBeforeKey < 2; ++FrameCountBeforeKey)
		{
			CAPTURE(FrameCountBeforeKey);
			FEditorUiTest Test;
			const int64 Player = BuildSceneWithHistory(Test);

			PressRename(Test);
			Test.DrawFrames(FrameCountBeforeKey);
			PressInOneFrame(Test, {"Alt+P", EKey::P, {EKey::LeftAlt}});
			Test.DrawFrames(3);

			// No game, and the player as it was. Whether the field is still open is the library's: Alt that is let go
			// of with no key having followed it in a frame of its own takes the keyboard to the menus, as Alt by itself
			// does, and a field that has the keyboard by then loses it.
			CHECK_FALSE(Test.Editor.IsPlaying());
			CheckSceneWithHistoryIsUnchanged(Test, Player);
		}
	}

	TEST_CASE("Escape that is pressed as the field that renames opens does not stop the game")
	{
		for (int32 FrameCountBeforeKey = 0; FrameCountBeforeKey < 2; ++FrameCountBeforeKey)
		{
			CAPTURE(FrameCountBeforeKey);
			FEditorUiTest Test;
			BuildSceneWithHistory(Test);
			Test.Editor.StartPlay();
			Test.DrawFrames(3);
			REQUIRE(Test.Editor.IsPlaying());

			PressRename(Test);
			Test.DrawFrames(FrameCountBeforeKey);
			PressInOneFrame(Test, {"Escape", EKey::Escape, {}});
			Test.DrawFrames(3);

			// The game goes on. In the frame in which the field is given the keyboard, the key is lost, and the field
			// stays open; in the frame after it the key is the field's, whose typing it ends.
			CHECK(Test.Editor.IsPlaying());
			const bool bIsFieldOpen = Test.HasItem("Outliner/Rename");
			CHECK(bIsFieldOpen == (FrameCountBeforeKey == 0));
			CHECK(CountLoggedProblems(Test.Capture) == 0);
		}
	}

	TEST_CASE("A frame after a click into a text field, the keys of the history and Delete are not turned on the scene")
	{
		std::vector<FTestShortcut> Shortcuts = GetHistoryShortcuts();
		Shortcuts.push_back({"Delete", EKey::Delete, {}});
		for (const FTestShortcut& Shortcut : Shortcuts)
		{
			CAPTURE(Shortcut.Name);
			FEditorUiTest Test;
			const int64 Player = BuildSceneWithHistory(Test);

			// The button goes down on the field that narrows the outliner, which has the keyboard at once, and is still
			// down as the keys come, a frame later.
			Test.MoveMouse(Test.RequireItem("Outliner/Search").GetCenter());
			Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
			Test.DrawFrame();
			PressInOneFrame(Test, Shortcut);
			Test.ReleaseMouseButton();

			CheckSceneWithHistoryIsUnchanged(Test, Player);
		}
	}

	TEST_CASE("Once a name is given, the keys are the scene's again")
	{
		FEditorUiTest Test;
		const int64 Player = BuildSceneWithHistory(Test);
		Test.PressKey(EKey::F2);
		REQUIRE(Test.HasItem("Outliner/Rename"));
		Test.Type("Hero");

		// Enter gives the name and closes the field, and the key after it, a frame later, is no longer the field's.
		Test.Input.HandleKeyEvent(EKey::Enter, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleKeyEvent(EKey::Enter, EInputEvent::Released);
		Test.DrawFrame();
		REQUIRE_FALSE(Test.HasItem("Outliner/Rename"));
		REQUIRE(Test.Editor.GetScene().FindEntityById(Player)->GetName() == "Hero");

		PressInOneFrame(Test, GetHistoryShortcuts()[0]);
		CHECK(Test.Editor.GetScene().FindEntityById(Player)->GetName() == "Player");
		PressInOneFrame(Test, {"Delete", EKey::Delete, {}});
		CHECK(Test.Editor.GetScene().GetAllEntities().empty());
	}
}
