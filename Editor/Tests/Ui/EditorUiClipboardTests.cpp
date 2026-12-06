#include "Assets/TestAssets.h"
#include "Editor.h"
#include "History/UndoHistory.h"
#include "Input/InputEvent.h"
#include "Input/Key.h"
#include "Input/MouseButton.h"
#include "Json/JsonFormat.h"
#include "Json/JsonValue.h"
#include "Json/JsonWriter.h"
#include "Logging/LogMessage.h"
#include "Logging/LogVerbosity.h"
#include "Math/Vector.h"
#include "Object/ObjectGlobals.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"
#include "TestEditorObjects.h"
#include "TestSupport/ScopedLogCapture.h"
#include "Ui/EditorUi.h"
#include "Ui/TestClipboard.h"
#include "Ui/TestEditorUi.h"

#include <doctest/doctest.h>

#include <cstddef>
#include <format>
#include <ostream>
#include <string>
#include <vector>

// Ctrl+C and Ctrl+V, and the entries of the Edit menu that do the same, tested as a person uses them: what they put
// on the clipboard and take from it, in the scene and in a text field. What a document of entities holds, and what
// pasting one makes of it, is tested with the commands (Entity.Copy, Entity.Paste).

namespace
{
	/**
	 * How many frames a key is held down for by a test that holds one: a second, which is longer than the library
	 * waits before it repeats a held key, and long enough for many of its repeats.
	 */
	constexpr int32 HeldFrameCount = 60;

	void PressCopy(FEditorUiTest& Test)
	{
		Test.PressKey(EKey::C, {EKey::LeftControl});
	}

	void PressPaste(FEditorUiTest& Test)
	{
		Test.PressKey(EKey::V, {EKey::LeftControl});
	}

	/**
	 * Presses Ctrl and a key within one frame, as quick fingers do, and lets both go in the next: the test says by the
	 * frames that it has drawn before in which frame the key comes.
	 */
	void PressWithCtrlInOneFrame(FEditorUiTest& Test, EKey Key)
	{
		Test.Input.HandleKeyEvent(EKey::LeftControl, EInputEvent::Pressed);
		Test.Input.HandleKeyEvent(Key, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleKeyEvent(Key, EInputEvent::Released);
		Test.Input.HandleKeyEvent(EKey::LeftControl, EInputEvent::Released);
		Test.DrawFrame();
	}

	/** Returns the text that copying entities puts on the clipboard. */
	std::string MakeCopiedText(const WScene& Scene, const std::vector<int64>& EntityIds)
	{
		return FJsonWriter::Write(FSceneSerializer::SaveEntitiesToJson(Scene, EntityIds), EJsonFormat::Pretty);
	}

	/**
	 * Returns the text of a document of one entity with a name, which the editor of the test has not copied: what
	 * another editor put on the clipboard, or somebody out of a file.
	 */
	std::string MakeForeignText(const std::string& Name)
	{
		WScene* const Other = NewObject<WScene>();
		const WEntity* const Entity = Other->CreateEntity(Name);
		REQUIRE(Entity != nullptr);
		std::string Text = MakeCopiedText(*Other, {Entity->GetId()});
		Other->Destroy();
		return Text;
	}

	/** Returns how many steps the history of the editor has that can be undone. */
	std::size_t CountSteps(const FEditorUiTest& Test)
	{
		return Test.Editor.GetHistory().GetUndoStepNames().size();
	}

	/**
	 * Makes an entity with a command, selects it and returns its identifier. The history has then seen the entity,
	 * which it has not seen of one that a test makes without a command: that one would be a step of its own as soon
	 * as a step begins, and a test that counts steps would count it.
	 */
	int64 CreateSelectedEntity(FEditorUiTest& Test, const std::string& Name)
	{
		FJsonValue Arguments = FJsonValue::MakeObject();
		Arguments.SetMember("Name", Name);
		const FCommandResult Result = Test.Editor.ExecuteCommand("Entity.Create", Arguments);
		REQUIRE(Result.HasSucceeded());
		const int64 EntityId = Result.GetValue().FindMember("Id")->GetInteger();
		Test.Editor.SetSelection({EntityId});
		Test.DrawFrame();
		return EntityId;
	}

	/** Returns the text of the warning or error that was logged last, or no text if none was. */
	std::string FindLoggedProblem(const FScopedLogCapture& Capture)
	{
		std::string Problem;
		for (const FLogMessage& Message : Capture.GetMessages())
		{
			if (Message.Verbosity <= ELogVerbosity::Warning)
			{
				Problem = Message.Text;
			}
		}
		return Problem;
	}
}

TEST_SUITE("FEditorUi clipboard")
{
	TEST_CASE("Ctrl+C puts what is selected on the clipboard as a document of entities, and changes nothing else")
	{
		FTestClipboard Clipboard;
		FEditorUiTest Test;
		Test.Ui->SetClipboard(&Clipboard);
		WScene& Scene = Test.Editor.GetScene();
		WEntity* const Player = Scene.CreateEntity("Player");
		const int64 Camera = Scene.CreateEntity("Camera", Player)->GetId();
		const int64 Ground = Scene.CreateEntity("Ground")->GetId();
		const std::vector<int64> Selection = {Camera, Ground, Player->GetId()};
		Test.Editor.SetSelection(Selection);
		Test.DrawFrame();
		const std::size_t StepCountBefore = CountSteps(Test);

		PressCopy(Test);

		// The player with its camera, and the ground, in the order of the scene: the camera is written with the
		// player, not once more. As text that a person can read.
		CHECK(Clipboard.Text == MakeCopiedText(Scene, {Player->GetId(), Ground}));
		CHECK(Clipboard.Text.find('\n') != std::string::npos);
		CHECK(Clipboard.WriteCount == 1);
		CHECK(Scene.GetAllEntities().size() == 3);
		CHECK(Test.Editor.GetSelection() == Selection);
		CHECK(CountSteps(Test) == StepCountBefore);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Ctrl+C with nothing selected leaves the clipboard as it is")
	{
		FTestClipboard Clipboard;
		Clipboard.Text = "Kept";
		FEditorUiTest Test;
		Test.Ui->SetClipboard(&Clipboard);
		REQUIRE(Test.Editor.GetScene().CreateEntity("Player") != nullptr);
		Test.DrawFrame();

		PressCopy(Test);

		CHECK(Clipboard.Text == "Kept");
		CHECK(Clipboard.WriteCount == 0);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Ctrl+V makes the entities that were copied, as one step, and selects the copies")
	{
		// Without a clipboard of the test's: the user interface keeps what is copied itself.
		FEditorUiTest Test;
		WScene& Scene = Test.Editor.GetScene();
		WEntity* const Player = Scene.CreateEntity("Player");
		const int64 Camera = Scene.CreateEntity("Camera", Player)->GetId();
		const int64 Ground = Scene.CreateEntity("Ground")->GetId();
		Test.Editor.SetSelection({Player->GetId(), Camera, Ground});
		Test.DrawFrame();

		PressCopy(Test);
		PressPaste(Test);

		REQUIRE(Scene.GetRootEntities().size() == 4);
		const WEntity* const PlayerCopy = Scene.GetRootEntities()[2];
		const WEntity* const GroundCopy = Scene.GetRootEntities()[3];
		CHECK(PlayerCopy->GetName() == "Player");
		REQUIRE(PlayerCopy->GetChildren().size() == 1);
		CHECK(PlayerCopy->GetChildren()[0]->GetName() == "Camera");
		CHECK(GroundCopy->GetName() == "Ground");
		CHECK(Scene.GetAllEntities().size() == 6);
		// Those of the copies that are not below another, as after Ctrl+D.
		const std::vector<int64> Copies = {PlayerCopy->GetId(), GroundCopy->GetId()};
		CHECK(Test.Editor.GetSelection() == Copies);
		CHECK(Test.Editor.GetHistory().GetUndoStepNames().front() == "Paste");
		CHECK(CountLoggedProblems(Test.Capture) == 0);

		// What was copied stays on the clipboard, and is pasted as often as it is asked for.
		PressPaste(Test);
		CHECK(Test.Editor.GetScene().GetAllEntities().size() == 9);

		// Each paste is one step.
		Test.PressKey(EKey::Z, {EKey::LeftControl});
		CHECK(Test.Editor.GetScene().GetAllEntities().size() == 6);
		Test.PressKey(EKey::Z, {EKey::LeftControl});
		CHECK(Test.Editor.GetScene().GetAllEntities().size() == 3);
		Test.PressKey(EKey::Y, {EKey::LeftControl});
		CHECK(Test.Editor.GetScene().GetAllEntities().size() == 6);
	}

	TEST_CASE(
		"What was copied in the scene is pasted below the parent of its original, and in another scene at the root")
	{
		FEditorUiTest Test;
		WEntity* const Mount = Test.Editor.GetScene().CreateEntity("Mount");
		Mount->SetWorldLocation(FVector(10.0, 0.0, 0.0));
		WEntity* const Arm = Test.Editor.GetScene().CreateEntity("Arm", Mount);
		Arm->SetWorldLocation(FVector(11.0, 2.0, 3.0));
		const int64 MountId = Mount->GetId();
		Test.Editor.SetSelection({Arm->GetId()});
		Test.DrawFrame();
		PressCopy(Test);

		// The text that went over the clipboard is known again as what the editor copied last.
		PressPaste(Test);
		const WEntity* const MountAfter = Test.Editor.GetScene().FindEntityById(MountId);
		REQUIRE(MountAfter->GetChildren().size() == 2);
		const WEntity* const Copy = MountAfter->GetChildren()[1];
		CHECK(Copy->GetName() == "Arm");
		CHECK(Test.Editor.GetSelection() == std::vector<int64>{Copy->GetId()});

		// A scene that has no such parent gets the arm where it was in the world.
		REQUIRE(Test.Editor.ExecuteCommand("Scene.New", FJsonValue()).HasSucceeded());
		Test.DrawFrame();
		PressPaste(Test);
		const WScene& NewScene = Test.Editor.GetScene();
		REQUIRE(NewScene.GetRootEntities().size() == 1);
		CHECK(NewScene.GetRootEntities()[0]->GetName() == "Arm");
		CHECK(NewScene.GetRootEntities()[0]->GetWorldLocation() == FVector(11.0, 2.0, 3.0));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Entities that something else put on the clipboard are pasted too")
	{
		FTestClipboard Clipboard;
		FEditorUiTest Test;
		Test.Ui->SetClipboard(&Clipboard);
		const int64 Player = Test.Editor.GetScene().CreateEntity("Player")->GetId();
		Test.Editor.SetSelection({Player});
		Test.DrawFrame();
		Clipboard.Text = MakeForeignText("Crate");

		PressPaste(Test);

		const WScene& Scene = Test.Editor.GetScene();
		REQUIRE(Scene.GetRootEntities().size() == 2);
		const WEntity* const Crate = Scene.GetRootEntities()[1];
		CHECK(Crate->GetName() == "Crate");
		CHECK(Test.Editor.GetSelection() == std::vector<int64>{Crate->GetId()});
		CHECK(Test.Editor.GetHistory().GetUndoStepNames().front() == "Paste");
		// Pasting reads the clipboard and leaves it as it is.
		CHECK(Clipboard.WriteCount == 0);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Ctrl+V does nothing, and logs nothing, while the clipboard holds no document of entities")
	{
		FTestClipboard Clipboard;
		FEditorUiTest Test;
		Test.Ui->SetClipboard(&Clipboard);
		const int64 Player = CreateSelectedEntity(Test, "Player");
		const std::size_t StepCountBefore = CountSteps(Test);

		SUBCASE("Nothing")
		{
		}
		SUBCASE("Text that was copied in another program")
		{
			Clipboard.Text = "A line of a letter";
		}
		SUBCASE("JSON that is no object")
		{
			Clipboard.Text = "[1, 2, 3]";
		}
		SUBCASE("A document of another kind")
		{
			Clipboard.Text = R"({"Format": "WhiteWolfScene", "Version": 1, "NextId": 1, "Entities": []})";
		}
		SUBCASE("A document of entities that is cut short")
		{
			Clipboard.Text = MakeForeignText("Crate");
			Clipboard.Text.pop_back();
		}
		SUBCASE("Text that is not UTF-8")
		{
			Clipboard.Text = "{\"Format\": \"WhiteWolfEntities\", \"Version\": 1, \"Entities\": [], \"Caf\xE9\": 1}";
		}

		PressPaste(Test);

		CHECK(Test.Editor.GetScene().GetAllEntities().size() == 1);
		CHECK(Test.Editor.GetSelection() == std::vector<int64>{Player});
		CHECK(CountSteps(Test) == StepCountBefore);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A document of entities that cannot be read is not pasted, and the log says why")
	{
		FTestClipboard Clipboard;
		FEditorUiTest Test;
		Test.Ui->SetClipboard(&Clipboard);
		const int64 Player = CreateSelectedEntity(Test, "Player");
		const std::size_t StepCountBefore = CountSteps(Test);
		// As an editor of a later version would have copied it.
		Clipboard.Text = R"({"Format": "WhiteWolfEntities", "Version": 2, "Entities": []})";

		PressPaste(Test);

		CHECK(Test.Editor.GetScene().GetAllEntities().size() == 1);
		CHECK(Test.Editor.GetSelection() == std::vector<int64>{Player});
		CHECK(CountSteps(Test) == StepCountBefore);
		REQUIRE(CountLoggedProblems(Test.Capture) == 1);
		CHECK(FindLoggedProblem(Test.Capture) ==
			"Command Entity.Paste failed: The entities were not pasted: the entities were written in format version "
			"2, but this build reads only up to version 1.");
	}

	TEST_CASE("A document without entities is pasted as nothing, and leaves what is selected")
	{
		FTestClipboard Clipboard;
		FEditorUiTest Test;
		Test.Ui->SetClipboard(&Clipboard);
		const int64 Player = CreateSelectedEntity(Test, "Player");
		const std::size_t StepCountBefore = CountSteps(Test);
		Clipboard.Text = R"({"Format": "WhiteWolfEntities", "Version": 1, "Entities": []})";

		PressPaste(Test);

		CHECK(Test.Editor.GetScene().GetAllEntities().size() == 1);
		CHECK(Test.Editor.GetSelection() == std::vector<int64>{Player});
		CHECK(CountSteps(Test) == StepCountBefore);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("C and V without Ctrl, or with more than Ctrl, neither copy nor paste")
	{
		FTestClipboard Clipboard;
		FEditorUiTest Test;
		Test.Ui->SetClipboard(&Clipboard);
		const int64 Player = Test.Editor.GetScene().CreateEntity("Player")->GetId();
		Test.Editor.SetSelection({Player});
		Test.DrawFrame();

		Test.PressKey(EKey::C);
		Test.PressKey(EKey::C, {EKey::LeftControl, EKey::LeftShift});
		Test.PressKey(EKey::C, {EKey::LeftControl, EKey::LeftAlt});
		CHECK(Clipboard.WriteCount == 0);

		Clipboard.Text = MakeForeignText("Crate");
		Test.PressKey(EKey::V);
		Test.PressKey(EKey::V, {EKey::LeftControl, EKey::LeftShift});
		Test.PressKey(EKey::V, {EKey::LeftControl, EKey::LeftAlt});
		CHECK(Test.Editor.GetScene().GetAllEntities().size() == 1);

		// The Ctrl key on the right is as good as the one on the left.
		Test.PressKey(EKey::C, {EKey::RightControl});
		CHECK(Clipboard.WriteCount == 1);
		Test.PressKey(EKey::V, {EKey::RightControl});
		CHECK(Test.Editor.GetScene().GetAllEntities().size() == 2);
	}

	TEST_CASE("Ctrl+C and Ctrl+V that are held down copy and paste once")
	{
		FTestClipboard Clipboard;
		FEditorUiTest Test;
		Test.Ui->SetClipboard(&Clipboard);
		CreateSelectedEntity(Test, "Player");
		const std::size_t StepCountBefore = CountSteps(Test);

		Test.SetKeyDown(EKey::LeftControl, true);
		Test.SetKeyDown(EKey::C, true);
		Test.DrawFrames(HeldFrameCount);
		Test.SetKeyDown(EKey::C, false);
		CHECK(Clipboard.WriteCount == 1);

		Test.SetKeyDown(EKey::V, true);
		Test.DrawFrames(HeldFrameCount);
		Test.SetKeyDown(EKey::V, false);
		Test.SetKeyDown(EKey::LeftControl, false);

		// One copy of the player, in one step, however many times the library repeated the key.
		CHECK(Test.Editor.GetScene().GetAllEntities().size() == 2);
		CHECK(CountSteps(Test) == StepCountBefore + 1);
		CHECK(Clipboard.WriteCount == 1);
	}

	TEST_CASE("Ctrl+C and Ctrl+V that are pressed as the field that renames opens are not turned on the scene")
	{
		FTestClipboard Clipboard;
		FEditorUiTest Test;
		Test.Ui->SetClipboard(&Clipboard);
		CreateSelectedEntity(Test, "Player");
		const std::size_t StepCountBefore = CountSteps(Test);
		Clipboard.Text = MakeForeignText("Crate");
		const std::string TextBefore = Clipboard.Text;
		EKey Key = EKey::C;
		int32 FrameCountBeforeKey = 0;

		// F2 asks for the field, which is given the keyboard in the frame after the key. The library gives a field
		// its own keys only from the second frame after that one: until then they are still given to the menu bar.
		SUBCASE("Ctrl+C in the frame in which the field is given the keyboard")
		{
			Key = EKey::C;
			FrameCountBeforeKey = 0;
		}
		SUBCASE("Ctrl+C in the frame after it")
		{
			Key = EKey::C;
			FrameCountBeforeKey = 1;
		}
		SUBCASE("Ctrl+V in the frame in which the field is given the keyboard")
		{
			Key = EKey::V;
			FrameCountBeforeKey = 0;
		}
		SUBCASE("Ctrl+V in the frame after it")
		{
			Key = EKey::V;
			FrameCountBeforeKey = 1;
		}

		Test.Input.HandleKeyEvent(EKey::F2, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleKeyEvent(EKey::F2, EInputEvent::Released);
		Test.DrawFrames(FrameCountBeforeKey);
		PressWithCtrlInOneFrame(Test, Key);
		Test.DrawFrames(3);

		// The key is lost: the player is not copied in the place of what the clipboard holds, and the crate that it
		// holds is not pasted.
		REQUIRE(Test.HasItem("Outliner/Rename"));
		CHECK(Clipboard.Text == TextBefore);
		CHECK(Clipboard.WriteCount == 0);
		CHECK(Test.Editor.GetScene().GetAllEntities().size() == 1);
		CHECK(CountSteps(Test) == StepCountBefore);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("From its third frame on, the field that renames has Ctrl+C and Ctrl+V for its text")
	{
		FTestClipboard Clipboard;
		FEditorUiTest Test;
		Test.Ui->SetClipboard(&Clipboard);
		CreateSelectedEntity(Test, "Player");

		Test.Input.HandleKeyEvent(EKey::F2, EInputEvent::Pressed);
		Test.DrawFrame();
		Test.Input.HandleKeyEvent(EKey::F2, EInputEvent::Released);
		Test.DrawFrames(2);
		PressWithCtrlInOneFrame(Test, EKey::C);

		// The name, which the field shows selected.
		CHECK(Clipboard.Text == "Player");
		CHECK(Clipboard.WriteCount == 1);
	}

	TEST_CASE("Ctrl+C and Ctrl+V in the frame after a click into a text field are not turned on the scene")
	{
		FTestClipboard Clipboard;
		FEditorUiTest Test;
		Test.Ui->SetClipboard(&Clipboard);
		CreateSelectedEntity(Test, "Player");
		const std::size_t StepCountBefore = CountSteps(Test);
		Clipboard.Text = MakeForeignText("Crate");
		const std::string TextBefore = Clipboard.Text;
		EKey Key = EKey::C;

		SUBCASE("Ctrl+C")
		{
			Key = EKey::C;
		}
		SUBCASE("Ctrl+V")
		{
			Key = EKey::V;
		}

		// The button goes down on the field that narrows the outliner, which has the keyboard at once, and is still
		// down as the keys come, a frame later.
		Test.MoveMouse(Test.RequireItem("Outliner/Search").GetCenter());
		Test.Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		Test.DrawFrame();
		PressWithCtrlInOneFrame(Test, Key);
		Test.ReleaseMouseButton();

		CHECK(Clipboard.Text == TextBefore);
		CHECK(Clipboard.WriteCount == 0);
		CHECK(Test.Editor.GetScene().GetAllEntities().size() == 1);
		CHECK(CountSteps(Test) == StepCountBefore);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("In a text field, Ctrl+C and Ctrl+V are for its text, on the same clipboard")
	{
		FTestClipboard Clipboard;
		FEditorUiTest Test;
		Test.Ui->SetClipboard(&Clipboard);
		WScene& Scene = Test.Editor.GetScene();
		const int64 Arm = Scene.CreateEntity("Arm")->GetId();
		const int64 ArmArm = Scene.CreateEntity("ArmArm")->GetId();
		Test.Editor.SetSelection({Arm});
		Test.DrawFrame();

		// The field that narrows the outliner to the names that hold its text.
		Test.Click("Outliner/Search");
		Test.Type("Arm");
		REQUIRE(Test.HasItem(std::format("Outliner/{}", Arm)));
		REQUIRE(Test.HasItem(std::format("Outliner/{}", ArmArm)));
		Test.PressKey(EKey::A, {EKey::LeftControl});
		PressCopy(Test);

		// The text of the field, not the entity that is selected.
		CHECK(Clipboard.Text == "Arm");
		CHECK(Clipboard.WriteCount == 1);

		// Pasted after itself, the text is the name of only one of the two.
		Test.PressKey(EKey::End);
		PressPaste(Test);
		CHECK_FALSE(Test.HasItem(std::format("Outliner/{}", Arm)));
		CHECK(Test.HasItem(std::format("Outliner/{}", ArmArm)));

		// Entities that wait on the clipboard are text to the field as well: none is made.
		Clipboard.Text = MakeForeignText("Crate");
		PressPaste(Test);
		CHECK(Scene.GetAllEntities().size() == 2);
		CHECK_FALSE(Test.HasItem(std::format("Outliner/{}", ArmArm)));
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("Text that is copied in a field takes the place of entities that were copied before")
	{
		// Without a clipboard of the test's: the one that the user interface keeps is one clipboard too.
		FEditorUiTest Test;
		WScene& Scene = Test.Editor.GetScene();
		const int64 Player = Scene.CreateEntity("Player")->GetId();
		const int64 Ground = Scene.CreateEntity("Ground")->GetId();
		Test.Editor.SetSelection({Player});
		Test.DrawFrame();
		PressCopy(Test);

		// The name of the player, which the field that renames it shows selected.
		Test.PressKey(EKey::F2);
		REQUIRE(Test.HasItem("Outliner/Rename"));
		PressCopy(Test);
		Test.PressKey(EKey::Escape);
		REQUIRE_FALSE(Test.HasItem("Outliner/Rename"));

		// A name is no entity to paste.
		PressPaste(Test);
		CHECK(Scene.GetAllEntities().size() == 2);

		// In the field of another entity it is a name.
		Test.Editor.SetSelection({Ground});
		Test.DrawFrame();
		Test.PressKey(EKey::F2);
		REQUIRE(Test.HasItem("Outliner/Rename"));
		PressPaste(Test);
		Test.PressKey(EKey::Enter);
		CHECK(Test.Editor.GetScene().FindEntityById(Ground)->GetName() == "Player");
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("A clipboard that is taken away again is neither read nor written")
	{
		FTestClipboard Clipboard;
		FEditorUiTest Test;
		Test.Ui->SetClipboard(&Clipboard);
		const int64 Player = Test.Editor.GetScene().CreateEntity("Player")->GetId();
		const int64 Ground = Test.Editor.GetScene().CreateEntity("Ground")->GetId();
		Test.Editor.SetSelection({Player});
		Test.DrawFrame();
		PressCopy(Test);
		REQUIRE(Clipboard.WriteCount == 1);
		const std::string CopiedPlayer = Clipboard.Text;

		Test.Ui->SetClipboard(nullptr);
		const int32 ReadCountBefore = Clipboard.ReadCount;

		// The clipboard that the user interface keeps itself holds nothing of what went to the other.
		PressPaste(Test);
		CHECK(Test.Editor.GetScene().GetAllEntities().size() == 2);

		Test.Editor.SetSelection({Ground});
		Test.DrawFrame();
		PressCopy(Test);
		PressPaste(Test);
		REQUIRE(Test.Editor.GetScene().GetRootEntities().size() == 3);
		CHECK(Test.Editor.GetScene().GetRootEntities()[2]->GetName() == "Ground");
		CHECK(Clipboard.Text == CopiedPlayer);
		CHECK(Clipboard.WriteCount == 1);
		CHECK(Clipboard.ReadCount == ReadCountBefore);
	}

	TEST_CASE("The Edit menu copies and pastes, and offers each only while there is something for it")
	{
		FTestClipboard Clipboard;
		FEditorUiTest Test;
		Test.Ui->SetClipboard(&Clipboard);
		const int64 Player = Test.Editor.GetScene().CreateEntity("Player")->GetId();
		Test.DrawFrame();

		// With nothing selected and nothing to paste, the entries are there and cannot be chosen: the menu stays open.
		Test.Click("Menu/Edit");
		Test.Click("Menu/Edit/Copy");
		Test.Click("Menu/Edit/Paste");
		CHECK(Test.HasItem("Menu/Edit/Paste"));
		Test.PressKey(EKey::Escape);
		CHECK(Clipboard.WriteCount == 0);
		CHECK(Test.Editor.GetScene().GetAllEntities().size() == 1);

		Test.Click(std::format("Outliner/{}", Player));
		Test.Click("Menu/Edit");
		Test.Click("Menu/Edit/Copy");
		CHECK_FALSE(Test.HasItem("Menu/Edit/Copy"));
		CHECK(Clipboard.Text == MakeCopiedText(Test.Editor.GetScene(), {Player}));

		Test.Click("Menu/Edit");
		Test.Click("Menu/Edit/Paste");
		CHECK_FALSE(Test.HasItem("Menu/Edit/Paste"));
		REQUIRE(Test.Editor.GetScene().GetRootEntities().size() == 2);
		const int64 Copy = Test.Editor.GetScene().GetRootEntities()[1]->GetId();
		CHECK(Test.Editor.GetSelection() == std::vector<int64>{Copy});
		CHECK(Test.Editor.GetHistory().GetUndoStepNames().front() == "Paste");

		// Text of another program on the clipboard is nothing to paste: the entry cannot be chosen again.
		Clipboard.Text = "A line of a letter";
		Test.Click("Menu/Edit");
		Test.Click("Menu/Edit/Paste");
		CHECK(Test.HasItem("Menu/Edit/Paste"));
		Test.PressKey(EKey::Escape);
		CHECK(Test.Editor.GetScene().GetAllEntities().size() == 2);
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}

	TEST_CASE("The clipboard is read when the Edit menu opens, and not again while it is open")
	{
		FTestClipboard Clipboard;
		Clipboard.Text = MakeForeignText("Crate");
		FEditorUiTest Test;
		Test.Ui->SetClipboard(&Clipboard);

		// Frames in which nothing is asked of it read nothing.
		Test.DrawFrames(10);
		CHECK(Clipboard.ReadCount == 0);

		Test.Click("Menu/Edit");
		Test.DrawFrames(30);
		REQUIRE(Test.HasItem("Menu/Edit/Paste"));
		CHECK(Clipboard.ReadCount == 1);

		// Closed and opened again, it looks again.
		Test.PressKey(EKey::Escape);
		REQUIRE_FALSE(Test.HasItem("Menu/Edit/Paste"));
		Test.Click("Menu/Edit");
		Test.DrawFrames(30);
		REQUIRE(Test.HasItem("Menu/Edit/Paste"));
		CHECK(Clipboard.ReadCount == 2);

		// Choosing the entry reads what is pasted, which may be something else by then.
		Clipboard.Text = MakeForeignText("Barrel");
		Test.Click("Menu/Edit/Paste");
		CHECK(Clipboard.ReadCount == 3);
		REQUIRE(Test.Editor.GetScene().GetRootEntities().size() == 1);
		CHECK(Test.Editor.GetScene().GetRootEntities()[0]->GetName() == "Barrel");
	}

	TEST_CASE("While a window waits for an answer, Ctrl+C and Ctrl+V do nothing")
	{
		FTestClipboard Clipboard;
		FEditorUiTest Test;
		Test.Ui->SetClipboard(&Clipboard);
		const int64 Player = Test.Editor.GetScene().CreateEntity("Player")->GetId();
		Test.Editor.SetSelection({Player});
		Test.DrawFrame();

		Test.Click("Menu/Help");
		Test.Click("Menu/Help/About White Wolf Engine");
		REQUIRE(Test.HasItem("About/Close"));

		PressCopy(Test);
		CHECK(Clipboard.WriteCount == 0);
		Clipboard.Text = MakeForeignText("Crate");
		PressPaste(Test);
		CHECK(Test.Editor.GetScene().GetAllEntities().size() == 1);

		Test.Click("About/Close");
		REQUIRE_FALSE(Test.HasItem("About/Close"));
		PressPaste(Test);
		CHECK(Test.Editor.GetScene().GetAllEntities().size() == 2);
	}

	TEST_CASE("In a game, entities are copied and pasted in the game's copy of the scene, and no step is made")
	{
		FEditorUiTest Test;
		CreateSelectedEntity(Test, "Player");
		const std::size_t StepCountBefore = CountSteps(Test);

		Test.Click("Toolbar/Play");
		REQUIRE(Test.Editor.IsPlaying());
		PressCopy(Test);
		PressPaste(Test);

		// The game has the copy, and it is selected there.
		REQUIRE(Test.Editor.GetScene().GetRootEntities().size() == 2);
		const int64 Copy = Test.Editor.GetScene().GetRootEntities()[1]->GetId();
		CHECK(Test.Editor.GetSelection() == std::vector<int64>{Copy});
		CHECK(CountSteps(Test) == StepCountBefore);

		// The entries of the Edit menu do the same there: a game does not take them away, as it takes Undo and Redo.
		Test.Click("Menu/Edit");
		Test.Click("Menu/Edit/Copy");
		CHECK_FALSE(Test.HasItem("Menu/Edit/Copy"));
		Test.Click("Menu/Edit");
		Test.Click("Menu/Edit/Paste");
		CHECK_FALSE(Test.HasItem("Menu/Edit/Paste"));
		CHECK(Test.Editor.GetScene().GetRootEntities().size() == 3);
		CHECK(CountSteps(Test) == StepCountBefore);

		// The scene being edited has none, until what was copied in the game is pasted into it.
		Test.Click("Toolbar/Stop");
		REQUIRE_FALSE(Test.Editor.IsPlaying());
		CHECK(Test.Editor.GetScene().GetRootEntities().size() == 1);
		CHECK(CountSteps(Test) == StepCountBefore);

		PressPaste(Test);
		CHECK(Test.Editor.GetScene().GetRootEntities().size() == 2);
		CHECK(Test.Editor.GetHistory().GetUndoStepNames().front() == "Paste");
		CHECK(CountLoggedProblems(Test.Capture) == 0);
	}
}
