#include "Editor.h"

#include "Commands/CommandResult.h"
#include "Json/JsonValue.h"
#include "Play/PlayState.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "TestEditorObjects.h"

#include <doctest/doctest.h>

#include <format>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace
{
	/** Gives the editor a command with arguments written as JSON text, which the test expects to succeed. */
	FJsonValue Execute(FEditor& Editor, std::string_view Name, std::string_view ArgumentText = "{}")
	{
		const FCommandResult Result = Editor.ExecuteCommand(Name, ParseTestJson(ArgumentText));
		INFO("Command ", std::string(Name), ": ", Result.GetError());
		REQUIRE(Result.HasSucceeded());
		return Result.GetValue();
	}

	/** Gives the editor a command that the test expects to fail, and returns why it failed. */
	std::string ExecuteFailing(FEditor& Editor, std::string_view Name, std::string_view ArgumentText = "{}")
	{
		const FCommandResult Result = Editor.ExecuteCommand(Name, ParseTestJson(ArgumentText));
		REQUIRE_FALSE(Result.HasSucceeded());
		return Result.GetError();
	}

	/**
	 * Puts an entity with a mover into the scene being edited, and returns the identifier of the mover. The mover
	 * moves its entity one metre along X in a frame of a sixtieth of a second, exactly.
	 */
	int64 AddMover(FEditor& Editor)
	{
		WEntity* const Entity = Editor.GetScene().CreateEntity("Mover");
		REQUIRE(Entity != nullptr);
		return Entity->AddComponent<WEditorTestMoverComponent>()->GetId();
	}

	/**
	 * Returns the state of play that a command returned, as compact JSON.
	 *
	 * @param HeldKeys The keys that are held, as a JSON list of their names.
	 * @param HeldButtons The mouse buttons that are held, as a JSON list of their names.
	 */
	std::string DescribeState(
		std::string_view State, int64 Frame, std::string_view HeldKeys = "[]", std::string_view HeldButtons = "[]")
	{
		return std::format(R"({{"State":"{}","Frame":{},"Time":{},"FrameSeconds":{},"HeldKeys":{},"HeldButtons":{}}})",
			State,
			Frame,
			WriteTestJson(FJsonValue(static_cast<double>(Frame) * WScene::DefaultFrameSeconds)),
			WriteTestJson(FJsonValue(WScene::DefaultFrameSeconds)),
			HeldKeys,
			HeldButtons);
	}

	/** Puts an entity with an input reader into the scene being edited, which writes down the keys Space and A. */
	void AddInputReader(FEditor& Editor)
	{
		WEntity* const Entity = Editor.GetScene().CreateEntity("Reader");
		REQUIRE(Entity != nullptr);
		WEditorTestInputReaderComponent* const Reader = Entity->AddComponent<WEditorTestInputReaderComponent>();
		REQUIRE(Reader != nullptr);
		Reader->Keys = {EKey::Space, EKey::A};
		Reader->Buttons = {EMouseButton::Left, EMouseButton::Right};
	}

	/** Returns what the input readers wrote down, a line for each frame, and forgets it. */
	std::vector<std::string> TakeReadFrames()
	{
		std::vector<std::string> Frames = std::move(FEditorTestInputRecord::Get().Frames);
		FEditorTestInputRecord::Get().Frames.clear();
		return Frames;
	}

	/** What a reader writes down in a frame in which nothing of the input is down or happens. */
	constexpr std::string_view NothingRead = "Space up, A up | Left up, Right up | Move (0, 0) | Scroll 0";
}

TEST_SUITE("Play commands")
{
	TEST_CASE("Play.Start plays a copy of the scene being edited and returns the state at frame 0")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		AddMover(Editor);
		const WScene* const Edited = &Editor.GetScene();

		const FJsonValue State = Execute(Editor, "Play.Start");

		CHECK(WriteTestJson(State) == DescribeState("Playing", 0));
		CHECK(Editor.IsPlaying());
		CHECK(&Editor.GetScene() != Edited);
		CHECK(FEditorTestMoverEvents::Get().BeginPlayCount == 1);
		Editor.StopPlay();
	}

	TEST_CASE("Play.Start fails while a game plays, and changes nothing")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		AddMover(Editor);
		Execute(Editor, "Play.Start");
		Execute(Editor, "Play.Step", R"({"Frames": 2})");
		const WScene* const Copy = &Editor.GetScene();

		CHECK(ExecuteFailing(Editor, "Play.Start") == "A game is playing already. Play.Stop stops it.");

		CHECK(&Editor.GetScene() == Copy);
		CHECK(Copy->GetPlayedFrameCount() == 2);
		CHECK(FEditorTestMoverEvents::Get().BeginPlayCount == 1);
		Editor.StopPlay();
	}

	TEST_CASE("Play.Step plays the frames it is given, and one if it is given none")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		const int64 MoverId = AddMover(Editor);
		const int64 EntityId = Editor.GetScene().FindComponentById(MoverId)->GetOwner()->GetId();
		Execute(Editor, "Play.Start");

		CHECK(WriteTestJson(Execute(Editor, "Play.Step")) == DescribeState("Playing", 1));
		const FJsonValue State = Execute(Editor, "Play.Step", R"({"Frames": 119})");

		CHECK(WriteTestJson(State) == DescribeState("Playing", 120));
		CHECK(State.FindMember("Time")->GetNumber() == 2.0);
		CHECK(WriteTestJson(Execute(Editor,
				  "Object.GetProperty",
				  std::format(R"({{"Object": {}, "Property": "FrameCount"}})", MoverId))) == "120");
		CHECK(Editor.GetScene().FindEntityById(EntityId)->GetRelativeTransform().Location == FVector(120.0, 0.0, 0.0));
		Editor.StopPlay();
	}

	TEST_CASE("Play.Step plays from 1 to 3600 frames, and refuses any other number with a sentence")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		Execute(Editor, "Play.Start");

		for (const int64 Frames : {int64{0}, int64{-1}, int64{3601}})
		{
			CAPTURE(Frames);
			CHECK(ExecuteFailing(Editor, "Play.Step", std::format(R"({{"Frames": {}}})", Frames)) ==
				std::format("Frames must be from 1 to 3600, a minute of the game's time, and {} was given.", Frames));
		}
		CHECK(ExecuteFailing(Editor, "Play.Step", R"({"Frames": 1.5})") ==
			"The argument \"Frames\" of the command \"Play.Step\" must be an integer, but it is a number that is not "
			"written as an integer.");
		CHECK(ExecuteFailing(Editor, "Play.Step", R"({"Frames": "2"})") ==
			"The argument \"Frames\" of the command \"Play.Step\" must be an integer, but it is a string.");
		CHECK(Editor.GetScene().GetPlayedFrameCount() == 0);

		CHECK(WriteTestJson(Execute(Editor, "Play.Step", R"({"Frames": 3600})")) == DescribeState("Playing", 3600));
		Editor.StopPlay();
	}

	TEST_CASE("Play.Step plays a paused game, which stays paused")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		Execute(Editor, "Play.Start");
		Execute(Editor, "Play.Pause");

		const FJsonValue State = Execute(Editor, "Play.Step", R"({"Frames": 3})");

		CHECK(WriteTestJson(State) == DescribeState("Paused", 3));
		Editor.StopPlay();
	}

	TEST_CASE("Play.Pause and Play.Resume change the state, and asking for the state there is changes nothing")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		Execute(Editor, "Play.Start");

		CHECK(WriteTestJson(Execute(Editor, "Play.Pause")) == DescribeState("Paused", 0));
		CHECK(WriteTestJson(Execute(Editor, "Play.Pause")) == DescribeState("Paused", 0));
		CHECK(WriteTestJson(Execute(Editor, "Play.GetState")) == DescribeState("Paused", 0));
		CHECK(WriteTestJson(Execute(Editor, "Play.Resume")) == DescribeState("Playing", 0));
		CHECK(WriteTestJson(Execute(Editor, "Play.Resume")) == DescribeState("Playing", 0));
		CHECK(WriteTestJson(Execute(Editor, "Play.GetState")) == DescribeState("Playing", 0));
		Editor.StopPlay();
	}

	TEST_CASE("Play.Stop ends the game, gives the scene being edited back and says how long the game played")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		AddMover(Editor);
		const WScene* const Edited = &Editor.GetScene();
		Execute(Editor, "Play.Start");
		Execute(Editor, "Play.Step", R"({"Frames": 120})");

		const FJsonValue Result = Execute(Editor, "Play.Stop");

		CHECK(WriteTestJson(Result) ==
			R"({"State":"Stopped","PlayedFrames":120,"PlayedSeconds":2.0,"ScriptsWaiting":false})");
		CHECK_FALSE(Editor.IsPlaying());
		CHECK(&Editor.GetScene() == Edited);
		CHECK(FEditorTestMoverEvents::Get().EndPlayCount == 1);
		CHECK(WriteTestJson(Execute(Editor, "Play.GetState")) == R"({"State":"Stopped"})");
	}

	TEST_CASE("Without a game the play commands fail with a sentence, and Play.GetState says that there is none")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;

		for (const std::string_view Name : {"Play.Pause", "Play.Resume", "Play.Step"})
		{
			CAPTURE(Name);
			CHECK(ExecuteFailing(Editor, Name) == "No game is playing. Play.Start starts one.");
		}
		CHECK(ExecuteFailing(Editor, "Play.Stop") == "No game is playing, so there is nothing to stop.");
		CHECK(WriteTestJson(Execute(Editor, "Play.GetState")) == R"({"State":"Stopped"})");
		CHECK_FALSE(Editor.IsPlaying());
	}

	TEST_CASE("No play command is a step of the history")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		AddMover(Editor);
		Execute(Editor, "Entity.Create", R"({"Name": "Before"})");
		const std::vector<std::string> UndoSteps = Editor.GetHistory().GetUndoStepNames();

		Execute(Editor, "Play.Start");
		Execute(Editor, "Play.Step", R"({"Frames": 10})");
		Execute(Editor, "Play.Pause");
		Execute(Editor, "Play.Resume");
		Execute(Editor, "Play.GetState");
		Execute(Editor, "Play.Stop");

		CHECK(Editor.GetHistory().GetUndoStepNames() == UndoSteps);
		CHECK(Editor.GetHistory().GetRedoStepNames().empty());
	}

	TEST_CASE("Scene.GetHierarchy says whether a game plays, and shows the scene that the commands act on")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		Execute(Editor, "Entity.Create", R"({"Name": "Edited"})");
		Execute(Editor, "Play.Start");
		Execute(Editor, "Entity.Create", R"({"Name": "Made in the game"})");

		const FJsonValue During = Execute(Editor, "Scene.GetHierarchy");

		CHECK(During.FindMember("Playing")->GetBoolean());
		CHECK(During.FindMember("Entities")->GetElements().size() == 2);
		Execute(Editor, "Play.Stop");
		const FJsonValue After = Execute(Editor, "Scene.GetHierarchy");
		CHECK_FALSE(After.FindMember("Playing")->GetBoolean());
		REQUIRE(After.FindMember("Entities")->GetElements().size() == 1);
		CHECK(After.FindMember("Entities")->GetElements()[0].FindMember("Name")->GetString() == "Edited");
	}

	TEST_CASE("The same commands on the same scene give the same game")
	{
		const FScopedEditorTest EditorTest;
		std::vector<std::string> Results;
		for (int32 Run = 0; Run < 2; ++Run)
		{
			FEditor Editor;
			const int64 MoverId = AddMover(Editor);
			Execute(Editor,
				"Object.SetProperty",
				std::format(R"({{"Object": {}, "Property": "Velocity", "Value": [1.1, -2.3, 0.7]}})", MoverId));
			Execute(Editor, "Play.Start");
			Execute(Editor, "Play.Step", R"({"Frames": 120})");

			const FJsonValue Hierarchy = Execute(Editor, "Scene.GetHierarchy");
			const FJsonValue Entity = Execute(Editor,
				"Object.GetProperties",
				std::format(R"({{"Object": {}}})", Editor.GetScene().FindComponentById(MoverId)->GetOwner()->GetId()));
			const FJsonValue Mover =
				Execute(Editor, "Object.GetProperties", std::format(R"({{"Object": {}}})", MoverId));
			Results.push_back(WriteTestJson(Hierarchy) + WriteTestJson(Entity) + WriteTestJson(Mover));
			Execute(Editor, "Play.Stop");
		}

		CHECK(Results[0] == Results[1]);
		CHECK(Results[0].find(R"("FrameCount":120)") != std::string::npos);
	}
}

TEST_SUITE("Play commands that give a game its input")
{
	TEST_CASE("A key set down is pressed in the next frame and held after it, until it is set up, which a frame sees")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		AddInputReader(Editor);
		Execute(Editor, "Play.Start");
		TakeReadFrames();

		CHECK(WriteTestJson(Execute(Editor, "Play.SetKey", R"({"Key": "Space", "Down": true})")) ==
			DescribeState("Playing", 0, R"(["Space"])"));
		Execute(Editor, "Play.Step", R"({"Frames": 2})");
		Execute(Editor, "Play.Step");
		CHECK(TakeReadFrames() ==
			std::vector<std::string>{"Space pressed down, A up | Left up, Right up | Move (0, 0) | Scroll 0",
				"Space down, A up | Left up, Right up | Move (0, 0) | Scroll 0",
				"Space down, A up | Left up, Right up | Move (0, 0) | Scroll 0"});

		CHECK(WriteTestJson(Execute(Editor, "Play.SetKey", R"({"Key": "Space", "Down": false})")) ==
			DescribeState("Playing", 3));
		Execute(Editor, "Play.Step", R"({"Frames": 2})");
		CHECK(TakeReadFrames() ==
			std::vector<std::string>{
				"Space released up, A up | Left up, Right up | Move (0, 0) | Scroll 0", std::string(NothingRead)});
		Editor.StopPlay();
	}

	TEST_CASE("A key or a button set as it is already is no second press or release")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		AddInputReader(Editor);
		Execute(Editor, "Play.Start");
		Execute(Editor, "Play.SetKey", R"({"Key": "A", "Down": true})");
		Execute(Editor, "Play.SetMouseButton", R"({"Button": "Right", "Down": true})");
		Execute(Editor, "Play.Step");
		TakeReadFrames();

		Execute(Editor, "Play.SetKey", R"({"Key": "A", "Down": true})");
		Execute(Editor, "Play.SetMouseButton", R"({"Button": "Right", "Down": true})");
		Execute(Editor, "Play.SetKey", R"({"Key": "Space", "Down": false})");
		Execute(Editor, "Play.SetMouseButton", R"({"Button": "Left", "Down": false})");
		Execute(Editor, "Play.Step");

		CHECK(TakeReadFrames() ==
			std::vector<std::string>{"Space up, A down | Left up, Right down | Move (0, 0) | Scroll 0"});
		Editor.StopPlay();
	}

	TEST_CASE(
		"A button set down is pressed in the next frame and held after it, until it is set up, which a frame sees")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		AddInputReader(Editor);
		Execute(Editor, "Play.Start");
		TakeReadFrames();

		CHECK(WriteTestJson(Execute(Editor, "Play.SetMouseButton", R"({"Button": "Right", "Down": true})")) ==
			DescribeState("Playing", 0, "[]", R"(["Right"])"));
		Execute(Editor, "Play.Step", R"({"Frames": 2})");
		Execute(Editor, "Play.SetMouseButton", R"({"Button": "Right", "Down": false})");
		Execute(Editor, "Play.Step", R"({"Frames": 2})");

		CHECK(TakeReadFrames() ==
			std::vector<std::string>{"Space up, A up | Left up, Right pressed down | Move (0, 0) | Scroll 0",
				"Space up, A up | Left up, Right down | Move (0, 0) | Scroll 0",
				"Space up, A up | Left up, Right released up | Move (0, 0) | Scroll 0",
				std::string(NothingRead)});
		Editor.StopPlay();
	}

	TEST_CASE("A movement and a turn of the wheel are seen by the next frame only, and two before one frame add up")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		AddInputReader(Editor);
		Execute(Editor, "Play.Start");
		TakeReadFrames();

		Execute(Editor, "Play.MoveMouse", R"({"X": 3, "Y": -4})");
		Execute(Editor, "Play.MoveMouse", R"({"X": 0.5, "Y": 1})");
		Execute(Editor, "Play.ScrollMouse", R"({"Amount": 2})");
		Execute(Editor, "Play.ScrollMouse", R"({"Amount": -0.5})");
		Execute(Editor, "Play.Step", R"({"Frames": 2})");

		CHECK(TakeReadFrames() ==
			std::vector<std::string>{
				"Space up, A up | Left up, Right up | Move (3.5, -3) | Scroll 1.5", std::string(NothingRead)});
		Editor.StopPlay();
	}

	TEST_CASE("The same input given by the same commands gives the same frames")
	{
		const FScopedEditorTest EditorTest;
		std::vector<std::vector<std::string>> Runs;
		for (int32 Run = 0; Run < 2; ++Run)
		{
			FEditor Editor;
			AddInputReader(Editor);
			Execute(Editor, "Play.Start");
			Execute(Editor, "Play.SetKey", R"({"Key": "A", "Down": true})");
			Execute(Editor, "Play.MoveMouse", R"({"X": 7, "Y": 2})");
			Execute(Editor, "Play.Step", R"({"Frames": 2})");
			Execute(Editor, "Play.SetMouseButton", R"({"Button": "Left", "Down": true})");
			Execute(Editor, "Play.ScrollMouse", R"({"Amount": 1})");
			Execute(Editor, "Play.SetKey", R"({"Key": "A", "Down": false})");
			Execute(Editor, "Play.Step", R"({"Frames": 2})");
			Runs.push_back(TakeReadFrames());
			Execute(Editor, "Play.Stop");
		}

		CHECK(Runs[0] == Runs[1]);
		CHECK(Runs[0].size() == 4);
	}

	TEST_CASE("A game that stops and starts again has nothing held")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		AddInputReader(Editor);
		Execute(Editor, "Play.Start");
		Execute(Editor, "Play.SetKey", R"({"Key": "Space", "Down": true})");
		Execute(Editor, "Play.SetMouseButton", R"({"Button": "Left", "Down": true})");
		Execute(Editor, "Play.MoveMouse", R"({"X": 1, "Y": 1})");
		Execute(Editor, "Play.Stop");
		TakeReadFrames();

		CHECK(WriteTestJson(Execute(Editor, "Play.Start")) == DescribeState("Playing", 0));
		Execute(Editor, "Play.Step");

		CHECK(TakeReadFrames() == std::vector<std::string>{std::string(NothingRead)});
		Editor.StopPlay();
	}

	TEST_CASE("A key that is held when the game is paused is held in the frames that are stepped")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		AddInputReader(Editor);
		Execute(Editor, "Play.Start");
		TakeReadFrames();
		Execute(Editor, "Play.SetKey", R"({"Key": "Space", "Down": true})");

		CHECK(WriteTestJson(Execute(Editor, "Play.Pause")) == DescribeState("Paused", 0, R"(["Space"])"));
		CHECK(WriteTestJson(Execute(Editor, "Play.Step", R"({"Frames": 2})")) ==
			DescribeState("Paused", 2, R"(["Space"])"));

		CHECK(TakeReadFrames() ==
			std::vector<std::string>{"Space pressed down, A up | Left up, Right up | Move (0, 0) | Scroll 0",
				"Space down, A up | Left up, Right up | Move (0, 0) | Scroll 0"});
		Editor.StopPlay();
	}

	TEST_CASE("A paused game is given its input by the commands, which the frame stepped next reads")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		AddInputReader(Editor);
		Execute(Editor, "Play.Start");
		Execute(Editor, "Play.Pause");
		TakeReadFrames();

		CHECK(WriteTestJson(Execute(Editor, "Play.SetKey", R"({"Key": "A", "Down": true})")) ==
			DescribeState("Paused", 0, R"(["A"])"));
		CHECK(WriteTestJson(Execute(Editor, "Play.SetMouseButton", R"({"Button": "Left", "Down": true})")) ==
			DescribeState("Paused", 0, R"(["A"])", R"(["Left"])"));
		CHECK(WriteTestJson(Execute(Editor, "Play.MoveMouse", R"({"X": 2, "Y": -1})")) ==
			DescribeState("Paused", 0, R"(["A"])", R"(["Left"])"));
		CHECK(WriteTestJson(Execute(Editor, "Play.ScrollMouse", R"({"Amount": 3})")) ==
			DescribeState("Paused", 0, R"(["A"])", R"(["Left"])"));
		Execute(Editor, "Play.Step", R"({"Frames": 2})");

		CHECK(TakeReadFrames() ==
			std::vector<std::string>{"Space up, A pressed down | Left pressed down, Right up | Move (2, -1) | Scroll 3",
				"Space up, A down | Left down, Right up | Move (0, 0) | Scroll 0"});
		CHECK(Editor.GetPlayState() == EPlayState::Paused);
		Editor.StopPlay();
	}

	TEST_CASE("Every state of play names what is held, in the order of the keys and of the buttons")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		Execute(Editor, "Play.Start");
		for (const char* const Key : {"LeftShift", "F1", "A", "Space"})
		{
			Execute(Editor, "Play.SetKey", std::format(R"({{"Key": "{}", "Down": true}})", Key));
		}
		for (const char* const Button : {"Extra2", "Right", "Left"})
		{
			Execute(Editor, "Play.SetMouseButton", std::format(R"({{"Button": "{}", "Down": true}})", Button));
		}
		constexpr std::string_view Keys = R"(["Space","A","F1","LeftShift"])";
		constexpr std::string_view Buttons = R"(["Left","Right","Extra2"])";

		CHECK(WriteTestJson(Execute(Editor, "Play.GetState")) == DescribeState("Playing", 0, Keys, Buttons));
		CHECK(WriteTestJson(Execute(Editor, "Play.Step")) == DescribeState("Playing", 1, Keys, Buttons));
		CHECK(WriteTestJson(Execute(Editor, "Play.Pause")) == DescribeState("Paused", 1, Keys, Buttons));
		CHECK(WriteTestJson(Execute(Editor, "Play.Resume")) == DescribeState("Playing", 1, Keys, Buttons));
		CHECK(WriteTestJson(Execute(Editor, "Play.MoveMouse", R"({"X": 1, "Y": 0})")) ==
			DescribeState("Playing", 1, Keys, Buttons));
		CHECK(WriteTestJson(Execute(Editor, "Play.ScrollMouse", R"({"Amount": 1})")) ==
			DescribeState("Playing", 1, Keys, Buttons));
		Editor.StopPlay();

		// A game that starts has nothing held, which Play.Start says.
		CHECK(WriteTestJson(Execute(Editor, "Play.Start")) == DescribeState("Playing", 0));
		Editor.StopPlay();
	}

	TEST_CASE("Without a game, the commands of the input fail with a sentence and change nothing")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		const std::vector<std::string> UndoSteps = Editor.GetHistory().GetUndoStepNames();

		CHECK(ExecuteFailing(Editor, "Play.SetKey", R"({"Key": "Space", "Down": true})") ==
			"No game is playing. Play.Start starts one.");
		CHECK(ExecuteFailing(Editor, "Play.SetMouseButton", R"({"Button": "Left", "Down": true})") ==
			"No game is playing. Play.Start starts one.");
		CHECK(ExecuteFailing(Editor, "Play.MoveMouse", R"({"X": 1, "Y": 2})") ==
			"No game is playing. Play.Start starts one.");
		CHECK(ExecuteFailing(Editor, "Play.ScrollMouse", R"({"Amount": 1})") ==
			"No game is playing. Play.Start starts one.");

		CHECK_FALSE(Editor.IsPlaying());
		CHECK(Editor.GetPlayInput() == nullptr);
		CHECK(Editor.GetHistory().GetUndoStepNames() == UndoSteps);
	}

	TEST_CASE("A name that no key or button has is refused with the names that there are, and Unknown as no key")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		AddInputReader(Editor);
		Execute(Editor, "Play.Start");
		Execute(Editor, "Play.SetKey", R"({"Key": "A", "Down": true})");
		TakeReadFrames();

		const std::string KeyError = ExecuteFailing(Editor, "Play.SetKey", R"({"Key": "space", "Down": true})");
		CHECK(KeyError.starts_with("No key is called \"space\". The keys are Space, Apostrophe, "));
		CHECK(KeyError.ends_with(", RightControl, RightAlt, RightSuper."));
		CHECK(KeyError.find("Unknown") == std::string::npos);
		CHECK(ExecuteFailing(Editor, "Play.SetKey", R"({"Key": "Unknown", "Down": true})") ==
			"Unknown is no key: it is what a property of a key holds when it names none, and cannot be held.");
		CHECK(ExecuteFailing(Editor, "Play.SetMouseButton", R"({"Button": "Back", "Down": true})") ==
			"No button is called \"Back\". The buttons are Left, Right, Middle, Extra1, Extra2.");

		// Nothing changed: the key that was held is held, and no frame sees anything else.
		CHECK(WriteTestJson(Execute(Editor, "Play.GetState")) == DescribeState("Playing", 0, R"(["A"])"));
		Execute(Editor, "Play.Step");
		CHECK(TakeReadFrames() ==
			std::vector<std::string>{"Space up, A pressed down | Left up, Right up | Move (0, 0) | Scroll 0"});
		Editor.StopPlay();
	}

	TEST_CASE("A movement or a turn that would make the next frame's no finite number is refused, and changes nothing")
	{
		const FScopedEditorTest EditorTest;
		FEditor Editor;
		AddInputReader(Editor);
		Execute(Editor, "Play.Start");
		TakeReadFrames();
		Execute(Editor, "Play.MoveMouse", R"({"X": 1e308, "Y": -1e308})");
		Execute(Editor, "Play.ScrollMouse", R"({"Amount": -1e308})");

		CHECK(ExecuteFailing(Editor, "Play.MoveMouse", R"({"X": 1e308, "Y": 0})") ==
			"The movement, with what the next frame has already, would be no finite number of pixels.");
		CHECK(ExecuteFailing(Editor, "Play.MoveMouse", R"({"X": 0, "Y": -1e308})") ==
			"The movement, with what the next frame has already, would be no finite number of pixels.");
		CHECK(ExecuteFailing(Editor, "Play.ScrollMouse", R"({"Amount": -1e308})") ==
			"The amount, with what the next frame has already, would be no finite number of notches.");

		// What was given before is what the frame sees.
		Execute(Editor, "Play.Step");
		CHECK(TakeReadFrames() ==
			std::vector<std::string>{"Space up, A up | Left up, Right up | Move (1e+308, -1e+308) | Scroll -1e+308"});
		Editor.StopPlay();
	}
}
