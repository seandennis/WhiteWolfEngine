#include "Commands/PlayCommands.h"

#include "Commands/CommandEffect.h"
#include "Commands/CommandRegistry.h"
#include "Editor.h"
#include "Input/InputEvent.h"
#include "Input/InputState.h"
#include "Input/Key.h"
#include "Input/MouseButton.h"
#include "Json/JsonValue.h"
#include "Math/Vector.h"
#include "Play/PlayState.h"
#include "Reflection/EnumValueName.h"
#include "Scene/Scene.h"

#include <cmath>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace
{
	/** The most frames that Play.Step plays at once: a minute of the game's time, in frames of a sixtieth of a second.
	 */
	constexpr int64 MaxStepFrames = 3600;

	/** What a command that needs a game says without one. */
	constexpr std::string_view NoGameError = "No game is playing. Play.Start starts one.";

	/** Returns the name of a state of play, as the commands write it. */
	std::string_view GetStateName(EPlayState State)
	{
		switch (State)
		{
			case EPlayState::Playing:
				return "Playing";
			case EPlayState::Paused:
				return "Paused";
			case EPlayState::Stopped:
			default:
				return "Stopped";
		}
	}

	/**
	 * Returns the state of play: whether a game exists and is paused, and while it exists, the frames played, the
	 * game time they make and the length of a frame.
	 */
	FJsonValue DescribePlayState(const FEditor& Editor)
	{
		const EPlayState State = Editor.GetPlayState();
		FJsonValue Value = FJsonValue::MakeObject();
		Value.SetMember("State", std::string(GetStateName(State)));
		const FInputState* const Input = Editor.GetPlayInput();
		if (State != EPlayState::Stopped && Input != nullptr)
		{
			const WScene& Played = Editor.GetScene();
			Value.SetMember("Frame", Played.GetPlayedFrameCount());
			Value.SetMember("Time", Played.GetPlayedSeconds());
			Value.SetMember("FrameSeconds", Played.GetFrameSeconds());

			// What is held, in the order of the names of the enums, so that an agent that forgot a key sees it.
			FJsonValue HeldKeys = FJsonValue::MakeArray();
			for (const TEnumValueName<EKey>& Entry : TEnumNames<EKey>::Values)
			{
				if (Entry.Value != EKey::Unknown && Input->IsKeyDown(Entry.Value))
				{
					HeldKeys.AddElement(FJsonValue(Entry.Name));
				}
			}
			Value.SetMember("HeldKeys", std::move(HeldKeys));
			FJsonValue HeldButtons = FJsonValue::MakeArray();
			for (const TEnumValueName<EMouseButton>& Entry : TEnumNames<EMouseButton>::Values)
			{
				if (Input->IsMouseButtonDown(Entry.Value))
				{
					HeldButtons.AddElement(FJsonValue(Entry.Name));
				}
			}
			Value.SetMember("HeldButtons", std::move(HeldButtons));
		}
		return Value;
	}

	/** Returns the names of the values of an enum that a command takes, with a comma between two, but Unknown. */
	template <typename EnumType>
	std::string ListNames()
	{
		std::string List;
		for (const TEnumValueName<EnumType>& Entry : TEnumNames<EnumType>::Values)
		{
			if (Entry.Name == "Unknown")
			{
				continue;
			}
			if (!List.empty())
			{
				List += ", ";
			}
			List += Entry.Name;
		}
		return List;
	}

	/**
	 * Finds the value of an enum by its name, letter for letter.
	 *
	 * @param What What a value of the enum is, for the sentence of a name that no value has: "key" or "button".
	 * @param OutError Receives the sentence where no value has the name.
	 */
	template <typename EnumType>
	std::optional<EnumType> FindByName(const std::string& Name, std::string_view What, std::string& OutError)
	{
		for (const TEnumValueName<EnumType>& Entry : TEnumNames<EnumType>::Values)
		{
			if (Entry.Name == Name)
			{
				return Entry.Value;
			}
		}
		OutError = std::format("No {} is called \"{}\". The {}s are {}.", What, Name, What, ListNames<EnumType>());
		return std::nullopt;
	}

	FCommandResult SetKey(FEditor& Editor, const FCommandArguments& Arguments)
	{
		FInputState* const Input = Editor.GetPlayInput();
		if (Input == nullptr)
		{
			return FCommandResult::Failure(std::string(NoGameError));
		}
		std::string Error;
		const std::optional<EKey> Key = FindByName<EKey>(Arguments.GetString("Key"), "key", Error);
		if (!Key.has_value())
		{
			return FCommandResult::Failure(std::move(Error));
		}
		if (*Key == EKey::Unknown)
		{
			return FCommandResult::Failure(
				"Unknown is no key: it is what a property of a key holds when it names none, and cannot be held.");
		}

		// A key that is set as it is already changes nothing, and is no second press or release.
		Input->HandleKeyEvent(*Key, Arguments.GetBoolean("Down") ? EInputEvent::Pressed : EInputEvent::Released);
		return FCommandResult::Success(DescribePlayState(Editor));
	}

	FCommandResult SetMouseButton(FEditor& Editor, const FCommandArguments& Arguments)
	{
		FInputState* const Input = Editor.GetPlayInput();
		if (Input == nullptr)
		{
			return FCommandResult::Failure(std::string(NoGameError));
		}
		std::string Error;
		const std::optional<EMouseButton> Button =
			FindByName<EMouseButton>(Arguments.GetString("Button"), "button", Error);
		if (!Button.has_value())
		{
			return FCommandResult::Failure(std::move(Error));
		}

		Input->HandleMouseButtonEvent(
			*Button, Arguments.GetBoolean("Down") ? EInputEvent::Pressed : EInputEvent::Released);
		return FCommandResult::Success(DescribePlayState(Editor));
	}

	FCommandResult MoveMouse(FEditor& Editor, const FCommandArguments& Arguments)
	{
		FInputState* const Input = Editor.GetPlayInput();
		if (Input == nullptr)
		{
			return FCommandResult::Failure(std::string(NoGameError));
		}
		const FVector2D Movement(Arguments.GetNumber("X"), Arguments.GetNumber("Y"));
		const FVector2D Sum = Input->GetMouseDelta() + Movement;
		if (!std::isfinite(Sum.x) || !std::isfinite(Sum.y))
		{
			return FCommandResult::Failure(
				"The movement, with what the next frame has already, would be no finite number of pixels.");
		}

		Input->HandleMouseMovement(Movement);
		return FCommandResult::Success(DescribePlayState(Editor));
	}

	FCommandResult ScrollMouse(FEditor& Editor, const FCommandArguments& Arguments)
	{
		FInputState* const Input = Editor.GetPlayInput();
		if (Input == nullptr)
		{
			return FCommandResult::Failure(std::string(NoGameError));
		}
		const double Amount = Arguments.GetNumber("Amount");
		if (!std::isfinite(Input->GetScrollDelta().y + Amount))
		{
			return FCommandResult::Failure(
				"The amount, with what the next frame has already, would be no finite number of notches.");
		}

		Input->HandleScroll(FVector2D(0.0, Amount));
		return FCommandResult::Success(DescribePlayState(Editor));
	}

	FCommandResult StartPlay(FEditor& Editor, const FCommandArguments& /*Arguments*/)
	{
		if (Editor.IsPlaying())
		{
			return FCommandResult::Failure("A game is playing already. Play.Stop stops it.");
		}

		Editor.StartPlay();
		return FCommandResult::Success(DescribePlayState(Editor));
	}

	FCommandResult StepPlay(FEditor& Editor, const FCommandArguments& Arguments)
	{
		if (!Editor.IsPlaying())
		{
			return FCommandResult::Failure(std::string(NoGameError));
		}
		const int64 FrameCount = Arguments.Has("Frames") ? Arguments.GetInteger("Frames") : 1;
		if (FrameCount < 1 || FrameCount > MaxStepFrames)
		{
			return FCommandResult::Failure(
				std::format("Frames must be from 1 to {}, a minute of the game's time, and {} was given.",
					MaxStepFrames,
					FrameCount));
		}

		Editor.StepPlay(static_cast<int32>(FrameCount));
		return FCommandResult::Success(DescribePlayState(Editor));
	}

	FCommandResult PausePlay(FEditor& Editor, const FCommandArguments& /*Arguments*/)
	{
		if (!Editor.IsPlaying())
		{
			return FCommandResult::Failure(std::string(NoGameError));
		}

		Editor.PausePlay();
		return FCommandResult::Success(DescribePlayState(Editor));
	}

	FCommandResult ResumePlay(FEditor& Editor, const FCommandArguments& /*Arguments*/)
	{
		if (!Editor.IsPlaying())
		{
			return FCommandResult::Failure(std::string(NoGameError));
		}

		Editor.ResumePlay();
		return FCommandResult::Success(DescribePlayState(Editor));
	}

	FCommandResult StopPlay(FEditor& Editor, const FCommandArguments& /*Arguments*/)
	{
		if (!Editor.IsPlaying())
		{
			return FCommandResult::Failure("No game is playing, so there is nothing to stop.");
		}

		const WScene& Played = Editor.GetScene();
		const int64 PlayedFrames = Played.GetPlayedFrameCount();
		const double PlayedSeconds = Played.GetPlayedSeconds();
		Editor.StopPlay();

		FJsonValue Value = FJsonValue::MakeObject();
		Value.SetMember("State", std::string(GetStateName(EPlayState::Stopped)));
		Value.SetMember("PlayedFrames", PlayedFrames);
		Value.SetMember("PlayedSeconds", PlayedSeconds);
		Value.SetMember("ScriptsWaiting", Editor.AreScriptsWaiting());
		return FCommandResult::Success(std::move(Value));
	}

	FCommandResult GetPlayState(FEditor& Editor, const FCommandArguments& /*Arguments*/)
	{
		return FCommandResult::Success(DescribePlayState(Editor));
	}
}

void FPlayCommands::Register(FCommandRegistry& Registry)
{
	Registry.Register(
		{"Play.Start",
			"Starts the game: plays a copy of the scene being edited, in which every component begins play, while the "
			"scene being edited waits exactly as it is. Until Play.Stop, every command that reads or changes the scene "
			"acts on the game's copy, which has the same identifiers, and nothing is a step of the history; the "
			"commands that would act on what waits unchanged are refused (Editor.ListCommands says which, "
			"\"AllowedWhilePlaying\"). The game runs in frames of a sixtieth of a second of game time; in an agent's "
			"session only Play.Step runs them, so the same commands always give the same game. Returns the game's "
			"state, as Play.GetState does.",
			{},
			ECommandEffect::LeavesScene},
		StartPlay);

	Registry.Register(
		{"Play.Step",
			"Plays frames of the game now, paused or not, and returns its state after them. A frame is a fixed "
			"sixtieth of a second of game time (\"FrameSeconds\"), so the same frames of the same scene always give "
			"the same game.",
			{FCommandParameter::Optional("Frames",
				ECommandArgumentType::Integer,
				"How many frames to play, from 1 to 3600 (a minute of game time). One if left out.")},
			ECommandEffect::LeavesScene},
		StepPlay);

	Registry.Register(
		{"Play.Pause",
			"Pauses the game: in the editor's window, time no longer passes for it and its sounds fall silent; "
			"Play.Step still plays frames, which are not heard there. In an agent's session only Play.Step plays "
			"frames, and mixes their sounds paused or not, so only the state changes. Returns the game's state; "
			"pausing a paused game changes nothing.",
			{},
			ECommandEffect::LeavesScene},
		PausePlay);

	Registry.Register(
		{"Play.Resume",
			"Lets a paused game go on with the time that passes in the editor's window, where its sounds are heard "
			"again from where they fell silent. In an agent's session only Play.Step plays frames, so only the state "
			"changes. Returns the game's state; resuming a game that is not paused changes nothing.",
			{},
			ECommandEffect::LeavesScene},
		ResumePlay);

	Registry.Register(
		{"Play.Stop",
			"Stops the game: every component that began play ends it, the game's copy is thrown away with everything "
			"done to it, and the scene being edited is shown again exactly as it was when the game started; what is "
			"selected stays selected where the scene being edited has it. The viewport's camera stays where it is. "
			"Identifiers of entities made during the game mean nothing afterwards, and are given to other entities. "
			"Returns how many frames were played (\"PlayedFrames\"), the game time they made (\"PlayedSeconds\"), and "
			"whether scripts that were built during the game wait to be loaded (\"ScriptsWaiting\"): the editor tries "
			"to load them, and the scene with them, before the next command of an agent's session is carried out or, "
			"while a build of scripts runs, once that build has ended and no game exists. Where they cannot be loaded, "
			"the log says why (LogScripts), and so does Script.GetStatus, as \"LoadFailed\", unless a build that was "
			"begun after them runs or has failed, which it says first: build them again then with Script.Build.",
			{},
			ECommandEffect::LeavesScene},
		StopPlay);

	Registry.Register(
		{"Play.GetState",
			"Returns whether a game exists: \"State\" is \"Stopped\", \"Playing\" or \"Paused\"; while there is a "
			"game, \"Frame\" is the number of frames played, \"Time\" the seconds of game time they make, "
			"\"FrameSeconds\" the length of a frame, and \"HeldKeys\" and \"HeldButtons\" the names of the keys and "
			"the mouse buttons that are down in the game's input (Play.SetKey, Play.SetMouseButton), in the order "
			"of the keys and of the buttons.",
			{},
			ECommandEffect::LeavesScene},
		GetPlayState);

	Registry.Register(
		{"Play.SetKey",
			"Holds a key down in the game's input, or lets it go, as a player's hand does: the next frame played "
			"sees it pressed or released, and the frames after it see it held, or not, until this command changes it "
			"or the game stops. Pausing changes nothing of it. Setting a key as it is already succeeds and is no "
			"second press or release. Returns the game's state, as Play.GetState does, with what is held.",
			{FCommandParameter::Required("Key",
				 ECommandArgumentType::String,
				 "The name of the key, as a script names it: \"A\" to \"Z\", \"Space\", \"Escape\", \"Left\", "
				 "\"LeftShift\", \"F1\" and so on, named after its place on a US keyboard."),
				FCommandParameter::Required(
					"Down", ECommandArgumentType::Boolean, "True to hold the key down, false to let it go.")},
			ECommandEffect::LeavesScene},
		SetKey);

	Registry.Register(
		{"Play.SetMouseButton",
			"Holds a mouse button down in the game's input, or lets it go: the next frame played sees it pressed or "
			"released, and the frames after it see it held, or not, until this command changes it or the game stops. "
			"Pausing changes nothing of it. Setting a button as it is already succeeds and is no second press or "
			"release. Returns the game's state, as Play.GetState does, with what is held.",
			{FCommandParameter::Required("Button",
				 ECommandArgumentType::String,
				 "The name of the button: \"Left\", \"Right\", \"Middle\", \"Extra1\" or \"Extra2\"."),
				FCommandParameter::Required(
					"Down", ECommandArgumentType::Boolean, "True to hold the button down, false to let it go.")},
			ECommandEffect::LeavesScene},
		SetMouseButton);

	Registry.Register(
		{"Play.MoveMouse",
			"Moves the mouse in the game's input: the next frame played sees the movement, and no frame after it. "
			"Two movements before one frame add up. The mouse has no place in a game, only movement. Returns the "
			"game's state, as Play.GetState does.",
			{FCommandParameter::Required("X",
				 ECommandArgumentType::Number,
				 "How far to the right the mouse moves, in pixels; left below zero."),
				FCommandParameter::Required(
					"Y", ECommandArgumentType::Number, "How far down the mouse moves, in pixels; up below zero.")},
			ECommandEffect::LeavesScene},
		MoveMouse);

	Registry.Register(
		{"Play.ScrollMouse",
			"Turns the mouse's wheel in the game's input: the next frame played sees the turn, and no frame after it. "
			"Two turns before one frame add up. Returns the game's state, as Play.GetState does.",
			{FCommandParameter::Required("Amount",
				ECommandArgumentType::Number,
				"How far the wheel turns, in notches: away from the user above zero, towards the user below.")},
			ECommandEffect::LeavesScene},
		ScrollMouse);
}
