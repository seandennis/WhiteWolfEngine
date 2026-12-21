#include "Input/InputEvent.h"
#include "Input/InputState.h"
#include "Input/Key.h"
#include "Input/MouseButton.h"
#include "Input/TestInputObjects.h"
#include "Math/Vector.h"
#include "Math/WorldSector.h"
#include "Object/Class.h"
#include "Object/ObjectGlobals.h"
#include "Reflection/Function.h"
#include "Reflection/Property.h"
#include "Scene/Entity.h"
#include "Scene/PlayServices.h"
#include "Scene/PlaySession.h"
#include "Scene/Scene.h"
#include "Scene/TestSceneObjects.h"
#include "TestSupport/FatalErrorException.h"
#include "TestSupport/ScopedLogCapture.h"

#include <doctest/doctest.h>

#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

// The input of a game (FPlayServices::Input, D-132): what the scene's functions of the category Input say in the
// frames of a game, which is what a script reads.

namespace
{
	/** Makes a scene that nothing keeps alive yet, with an entity that reads the input, and returns its reader. */
	WTestInputReaderComponent* MakeReadingScene(WScene*& OutScene)
	{
		OutScene = NewObject<WScene>();
		WEntity* const Entity = OutScene->CreateEntity("Player");
		REQUIRE(Entity != nullptr);
		WTestInputReaderComponent* const Reader = Entity->AddComponent<WTestInputReaderComponent>();
		REQUIRE(Reader != nullptr);
		return Reader;
	}

	/** What a reader reads in a tick of a frame where nothing is down, pressed, released or moved. */
	FTestInputReading MakeNothing(int64 Frame)
	{
		FTestInputReading Reading;
		Reading.When = "Tick";
		Reading.Frame = Frame;
		return Reading;
	}

	/** What a reader reads in a tick of a frame where its key is only held. */
	FTestInputReading MakeKeyHeld(int64 Frame)
	{
		FTestInputReading Reading = MakeNothing(Frame);
		Reading.bIsKeyDown = true;
		return Reading;
	}
}

namespace doctest
{
	template <>
	struct StringMaker<FTestInputReading>
	{
		static String convert(const FTestInputReading& Reading)
		{
			const std::string Text = Reading.When + " " + std::to_string(Reading.Frame) +
				" key:" + (Reading.bIsKeyDown ? "D" : "-") + (Reading.bWasKeyPressed ? "P" : "-") +
				(Reading.bWasKeyReleased ? "R" : "-") + " button:" + (Reading.bIsButtonDown ? "D" : "-") +
				(Reading.bWasButtonPressed ? "P" : "-") + (Reading.bWasButtonReleased ? "R" : "-") +
				" move:" + std::to_string(Reading.MovementX) + "," + std::to_string(Reading.MovementY) +
				" scroll:" + std::to_string(Reading.Scroll);
			return String(Text.c_str());
		}
	};
}

TEST_SUITE("WScene input")
{
	TEST_CASE("A key pressed between two frames is pressed in the next frame only, and down until it is released")
	{
		const FScopedSceneTest SceneTest;
		WScene* Scene = nullptr;
		WTestInputReaderComponent* const Reader = MakeReadingScene(Scene);
		FPlaySession Session(*Scene);

		Session.Step(1);
		CHECK(Reader->Readings.back() == MakeNothing(1));

		Session.GetInput().HandleKeyEvent(EKey::Space, EInputEvent::Pressed);
		Session.Step(1);
		FTestInputReading Pressed = MakeKeyHeld(2);
		Pressed.bWasKeyPressed = true;
		CHECK(Reader->Readings.back() == Pressed);

		Session.Step(2);
		REQUIRE(Reader->Readings.size() == 4);
		CHECK(Reader->Readings[2] == MakeKeyHeld(3));
		CHECK(Reader->Readings[3] == MakeKeyHeld(4));

		Session.GetInput().HandleKeyEvent(EKey::Space, EInputEvent::Released);
		Session.Step(2);
		FTestInputReading Released = MakeNothing(5);
		Released.bWasKeyReleased = true;
		REQUIRE(Reader->Readings.size() == 6);
		CHECK(Reader->Readings[4] == Released);
		CHECK(Reader->Readings[5] == MakeNothing(6));
	}

	TEST_CASE("A key pressed and released between two frames is both pressed and released in the next, and not down")
	{
		const FScopedSceneTest SceneTest;
		WScene* Scene = nullptr;
		WTestInputReaderComponent* const Reader = MakeReadingScene(Scene);
		FPlaySession Session(*Scene);

		Session.GetInput().HandleKeyEvent(EKey::Space, EInputEvent::Pressed);
		Session.GetInput().HandleKeyEvent(EKey::Space, EInputEvent::Released);
		Session.GetInput().HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		Session.GetInput().HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
		Session.Step(2);

		FTestInputReading Tapped = MakeNothing(1);
		Tapped.bWasKeyPressed = true;
		Tapped.bWasKeyReleased = true;
		Tapped.bWasButtonPressed = true;
		Tapped.bWasButtonReleased = true;
		REQUIRE(Reader->Readings.size() == 2);
		CHECK(Reader->Readings[0] == Tapped);
		CHECK(Reader->Readings[1] == MakeNothing(2));
	}

	TEST_CASE("Of five frames played after one press, the first reads the press, and all five the key held")
	{
		const FScopedSceneTest SceneTest;
		WScene* Scene = nullptr;
		WTestInputReaderComponent* const Reader = MakeReadingScene(Scene);
		FPlaySession Session(*Scene);

		Session.GetInput().HandleKeyEvent(EKey::Space, EInputEvent::Pressed);
		Session.GetInput().HandleMouseButtonEvent(EMouseButton::Right, EInputEvent::Pressed);
		Reader->Button = EMouseButton::Right;
		// Five frames at once, as Advance plays them when a window cannot keep up.
		CHECK(Session.Advance(5.0 * WScene::DefaultFrameSeconds + 0.001) == FPlaySession::MaxFramesPerAdvance);

		REQUIRE(Reader->Readings.size() == 5);
		for (int64 Frame = 1; Frame <= 5; ++Frame)
		{
			FTestInputReading Expected = MakeKeyHeld(Frame);
			Expected.bIsButtonDown = true;
			Expected.bWasKeyPressed = Frame == 1;
			Expected.bWasButtonPressed = Frame == 1;
			CHECK(Reader->Readings[static_cast<std::size_t>(Frame - 1)] == Expected);
		}
	}

	TEST_CASE("The mouse's movement and the wheel are read in the frame after they were given, and in no other")
	{
		const FScopedSceneTest SceneTest;
		WScene* Scene = nullptr;
		WTestInputReaderComponent* const Reader = MakeReadingScene(Scene);
		FPlaySession Session(*Scene);

		// Movements add up between two frames, and so does the wheel; only its vertical turn is read.
		Session.GetInput().HandleMouseMovement(FVector2D(4.0, -1.5));
		Session.GetInput().HandleMouseMovement(FVector2D(2.0, 3.0));
		Session.GetInput().HandleScroll(FVector2D(5.0, 1.0));
		Session.GetInput().HandleScroll(FVector2D(0.0, 1.0));
		Session.Step(2);

		FTestInputReading Moved = MakeNothing(1);
		Moved.MovementX = 6.0;
		Moved.MovementY = 1.5;
		Moved.Scroll = 2.0;
		REQUIRE(Reader->Readings.size() == 2);
		CHECK(Reader->Readings[0] == Moved);
		CHECK(Reader->Readings[1] == MakeNothing(2));
	}

	TEST_CASE("A game without input, and a scene outside a game, read nothing down, pressed, released or moved")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WEntity* const Entity = Scene->CreateEntity("Player");
		REQUIRE(Entity != nullptr);
		WTestInputReaderComponent* const Reader = Entity->AddComponent<WTestInputReaderComponent>();
		REQUIRE(Reader != nullptr);

		FTestInputReading Outside = MakeNothing(0);
		Outside.When = "Outside";
		CHECK(Reader->Read("Outside") == Outside);

		Scene->BeginPlay();
		Scene->StepFrame();
		Scene->StepFrame();
		REQUIRE(Reader->Readings.size() == 2);
		CHECK(Reader->Readings[0] == MakeNothing(1));
		CHECK(Reader->Readings[1] == MakeNothing(2));
		Scene->EndPlay();
	}

	TEST_CASE("A scene whose game has ended reads nothing of the input that its session still has")
	{
		const FScopedSceneTest SceneTest;
		WScene* Scene = nullptr;
		WTestInputReaderComponent* const Reader = MakeReadingScene(Scene);
		FPlaySession Session(*Scene);

		Session.GetInput().HandleKeyEvent(EKey::Space, EInputEvent::Pressed);
		Session.GetInput().HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		Session.GetInput().HandleMouseMovement(FVector2D(3.0, 3.0));
		Session.GetInput().HandleScroll(FVector2D(0.0, 1.0));
		Session.Step(1);
		REQUIRE(Reader->Readings.back().bIsKeyDown);

		// Held in the session's input, which lives on, and given again for a frame that no game plays.
		Session.GetInput().HandleMouseMovement(FVector2D(3.0, 3.0));
		Session.GetInput().HandleScroll(FVector2D(0.0, 1.0));
		Scene->EndPlay();
		REQUIRE(Session.GetInput().IsKeyDown(EKey::Space));
		CHECK_FALSE(Scene->IsKeyDown(EKey::Space));
		CHECK_FALSE(Scene->IsMouseButtonDown(EMouseButton::Left));
		double MovementX = -1.0;
		double MovementY = -1.0;
		Scene->GetMouseMovement(MovementX, MovementY);
		CHECK(MovementX == 0.0);
		CHECK(MovementY == 0.0);
		CHECK(Scene->GetScroll() == 0.0);
	}

	TEST_CASE("A game that ends reads nothing down, pressed, released or moved as its components end play")
	{
		const FScopedSceneTest SceneTest;
		WScene* Scene = nullptr;
		WTestInputReaderComponent* const Reader = MakeReadingScene(Scene);
		FPlaySession Session(*Scene);

		Session.GetInput().HandleKeyEvent(EKey::Space, EInputEvent::Pressed);
		Session.GetInput().HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		Session.Step(1);
		FTestInputReading Held = MakeKeyHeld(1);
		Held.bWasKeyPressed = true;
		Held.bIsButtonDown = true;
		Held.bWasButtonPressed = true;
		REQUIRE(Reader->Readings.size() == 1);
		CHECK(Reader->Readings[0] == Held);

		// Given while the key and the button are still held, so that the input has all of it as the game ends.
		Session.GetInput().HandleKeyEvent(EKey::Space, EInputEvent::Released);
		Session.GetInput().HandleMouseMovement(FVector2D(3.0, 3.0));
		Session.GetInput().HandleScroll(FVector2D(0.0, 1.0));
		Session.GetInput().HandleKeyEvent(EKey::Space, EInputEvent::Pressed);
		Scene->EndPlay();

		FTestInputReading Ended = MakeNothing(1);
		Ended.When = "Ended";
		REQUIRE(Reader->Readings.size() == 2);
		CHECK(Reader->Readings[1] == Ended);
		CHECK(Session.GetInput().IsKeyDown(EKey::Space));
		CHECK(Session.GetInput().IsMouseButtonDown(EMouseButton::Left));
	}

	TEST_CASE(
		"What a tick feeds the input is read from then on in its frame, and of it the next frame reads what is down")
	{
		const FScopedSceneTest SceneTest;
		WScene* Scene = nullptr;
		WTestInputReaderComponent* const Before = MakeReadingScene(Scene);
		WEntity* const Feeder = Scene->CreateEntity("Feeder");
		REQUIRE(Feeder != nullptr);
		REQUIRE(Feeder->AddComponent<WTestPlayComponent>() != nullptr);
		WEntity* const Later = Scene->CreateEntity("Later");
		REQUIRE(Later != nullptr);
		WTestInputReaderComponent* const After = Later->AddComponent<WTestInputReaderComponent>();
		REQUIRE(After != nullptr);
		FPlaySession Session(*Scene);
		FTestComponentStats::Get().OnTick = [&Session](WTestComponent& Component)
		{
			if (Component.GetScene()->GetPlayedFrameCount() == 1)
			{
				Session.GetInput().HandleKeyEvent(EKey::Space, EInputEvent::Pressed);
				Session.GetInput().HandleMouseMovement(FVector2D(5.0, -2.0));
				Session.GetInput().HandleScroll(FVector2D(0.0, 1.0));
			}
		};

		Session.Step(2);

		FTestInputReading Fed = MakeKeyHeld(1);
		Fed.bWasKeyPressed = true;
		Fed.MovementX = 5.0;
		Fed.MovementY = -2.0;
		Fed.Scroll = 1.0;
		REQUIRE(Before->Readings.size() == 2);
		REQUIRE(After->Readings.size() == 2);
		// The first reader ticked before the feeding, and the second after it, in the same frame.
		CHECK(Before->Readings[0] == MakeNothing(1));
		CHECK(After->Readings[0] == Fed);
		CHECK(Before->Readings[1] == MakeKeyHeld(2));
		CHECK(After->Readings[1] == MakeKeyHeld(2));
	}

	TEST_CASE("A scene given an input without a session reads a key pressed before its game, and begins frames of it")
	{
		const FScopedSceneTest SceneTest;
		const FScopedTestScene Scene;
		WEntity* const Entity = Scene->CreateEntity("Player");
		REQUIRE(Entity != nullptr);
		WTestInputReaderComponent* const Reader = Entity->AddComponent<WTestInputReaderComponent>();
		REQUIRE(Reader != nullptr);
		FInputState Input;
		Input.HandleKeyEvent(EKey::Space, EInputEvent::Pressed);
		FPlayServices Services;
		Services.Input = &Input;

		Scene->BeginPlay(WScene::DefaultFrameSeconds, Services);
		Scene->StepFrame();
		FTestInputReading Pressed = MakeKeyHeld(1);
		Pressed.bWasKeyPressed = true;
		REQUIRE(Reader->Readings.size() == 1);
		CHECK(Reader->Readings[0] == Pressed);
		// The scene began a frame of the caller's input as the first frame ended.
		CHECK_FALSE(Input.WasKeyPressed(EKey::Space));
		CHECK(Input.IsKeyDown(EKey::Space));

		Scene->StepFrame();
		REQUIRE(Reader->Readings.size() == 2);
		CHECK(Reader->Readings[1] == MakeKeyHeld(2));

		Scene->EndPlay();
		CHECK(Input.IsKeyDown(EKey::Space));
		CHECK_FALSE(Scene->IsKeyDown(EKey::Space));
		FTestInputReading Outside = MakeNothing(2);
		Outside.When = "Outside";
		CHECK(Reader->Read("Outside") == Outside);
	}

	TEST_CASE("A play session given an input is a mistake in the code, and a fatal error, and no game begins")
	{
		const FScopedSceneTest SceneTest;
		FScopedLogCapture Capture;
		WScene* Scene = nullptr;
		MakeReadingScene(Scene);
		FInputState Input;
		FPlayServices Services;
		Services.Input = &Input;

		CHECK_THROWS_AS(FPlaySession(*Scene, WScene::DefaultFrameSeconds, Services), FFatalErrorException);
		CHECK_FALSE(Scene->IsPlaying());
		REQUIRE_FALSE(Capture.GetMessages().empty());
		CHECK(Capture.GetMessages().back().Text.ends_with("A play session cannot be given an input: its game reads the "
														  "session's own, which GetInput returns to be fed"));
	}

	TEST_CASE("What is told of a moved origin at the end of a frame reads the input of that frame")
	{
		const FScopedSceneTest SceneTest;
		WScene* Scene = nullptr;
		WTestInputReaderComponent* const Reader = MakeReadingScene(Scene);
		WEntity* const Mover = Scene->CreateEntity("Mover");
		REQUIRE(Mover != nullptr);
		REQUIRE(Mover->AddComponent<WTestPlayComponent>() != nullptr);
		// Asked from a tick, so that the scene is moved at the end of the frame, after the sound.
		FTestComponentStats::Get().OnTick = [](WTestComponent& Component)
		{
			WScene* const Played = Component.GetScene();
			if (Played->GetPlayedFrameCount() == 1)
			{
				FWorldSector Sector;
				Sector.X = 1;
				CHECK(Played->SetWorldOrigin(Sector));
			}
		};
		FPlaySession Session(*Scene);

		Session.GetInput().HandleKeyEvent(EKey::Space, EInputEvent::Pressed);
		Session.GetInput().HandleScroll(FVector2D(0.0, -1.0));
		Session.Step(1);

		FTestInputReading Ticked = MakeKeyHeld(1);
		Ticked.bWasKeyPressed = true;
		Ticked.Scroll = -1.0;
		FTestInputReading Shifted = Ticked;
		Shifted.When = "Shifted";
		REQUIRE(Reader->Readings.size() == 2);
		CHECK(Reader->Readings[0] == Ticked);
		CHECK(Reader->Readings[1] == Shifted);
		FTestComponentStats::Get().OnTick = nullptr;
	}

	TEST_CASE("The scene's functions of the input are pure functions of the category Input, which a script calls")
	{
		const FScopedSceneTest SceneTest;
		WScene* Scene = nullptr;
		MakeReadingScene(Scene);
		FPlaySession Session(*Scene);
		Session.GetInput().HandleKeyEvent(EKey::W, EInputEvent::Pressed);
		Session.GetInput().HandleMouseMovement(FVector2D(-2.0, 7.0));
		Session.Step(1);
		Session.GetInput().HandleMouseMovement(FVector2D(-2.0, 7.0));
		Session.GetInput().HandleScroll(FVector2D(0.0, 3.0));

		constexpr std::array<std::string_view, 8> Names = {"IsKeyDown",
			"WasKeyPressed",
			"WasKeyReleased",
			"IsMouseButtonDown",
			"WasMouseButtonPressed",
			"WasMouseButtonReleased",
			"GetMouseMovement",
			"GetScroll"};
		for (const std::string_view Name : Names)
		{
			CAPTURE(Name);
			const FFunction* const Function = WScene::StaticClass()->FindFunction(std::string(Name));
			REQUIRE(Function != nullptr);
			CHECK(Function->GetCategory() == "Input");
			CHECK(Function->HasAnyFlags(EFunctionFlags::BlueprintPure));
			CHECK(Function->HasAnyFlags(EFunctionFlags::Const));
		}

		// Its parameter is a key, which a script names.
		const FFunction* const IsKeyDown = WScene::StaticClass()->FindFunction("IsKeyDown");
		REQUIRE(IsKeyDown->GetParameters().size() == 1);
		CHECK(IsKeyDown->GetParameters()[0]->GetTypeName() == "EKey");
		EKey Key = EKey::W;
		const std::array<void*, 1> KeyArguments{&Key};
		bool bIsDown = false;
		IsKeyDown->Invoke(Scene, KeyArguments, &bIsDown);
		CHECK(bIsDown);

		const FFunction* const IsButtonDown = WScene::StaticClass()->FindFunction("IsMouseButtonDown");
		REQUIRE(IsButtonDown->GetParameters().size() == 1);
		CHECK(IsButtonDown->GetParameters()[0]->GetTypeName() == "EMouseButton");

		// The movement is given through two outputs, and the wheel returned: what was given since the last frame, which
		// the next frame reads.
		const FFunction* const GetMouseMovement = WScene::StaticClass()->FindFunction("GetMouseMovement");
		REQUIRE(GetMouseMovement->GetParameters().size() == 2);
		CHECK(GetMouseMovement->GetParameters()[0]->GetName() == "OutX");
		CHECK(GetMouseMovement->GetParameters()[0]->HasAnyFlags(EPropertyFlags::OutParameter));
		CHECK(GetMouseMovement->GetParameters()[1]->GetName() == "OutY");
		CHECK(GetMouseMovement->GetParameters()[1]->HasAnyFlags(EPropertyFlags::OutParameter));
		double MovementX = 0.0;
		double MovementY = 0.0;
		const std::array<void*, 2> MovementArguments{&MovementX, &MovementY};
		GetMouseMovement->Invoke(Scene, MovementArguments, nullptr);
		CHECK(MovementX == -2.0);
		CHECK(MovementY == 7.0);

		const FFunction* const GetScroll = WScene::StaticClass()->FindFunction("GetScroll");
		double Scroll = -1.0;
		GetScroll->Invoke(Scene, {}, &Scroll);
		CHECK(Scroll == 3.0);

		// The other five, each called by reflection as what it asks holds and as it does not.
		const auto Ask = [Scene](std::string_view Name, auto Value)
		{
			CAPTURE(Name);
			const FFunction* const Function = WScene::StaticClass()->FindFunction(std::string(Name));
			REQUIRE(Function != nullptr);
			const std::array<void*, 1> Arguments{&Value};
			// Asked into a false and into a true, so that an answer that is not written cannot pass for either.
			bool bFromFalse = false;
			Function->Invoke(Scene, Arguments, &bFromFalse);
			bool bFromTrue = true;
			Function->Invoke(Scene, Arguments, &bFromTrue);
			REQUIRE(bFromFalse == bFromTrue);
			return bFromFalse;
		};
		Session.GetInput().HandleKeyEvent(EKey::W, EInputEvent::Released);
		Session.GetInput().HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		CHECK_FALSE(Ask("WasKeyPressed", EKey::W));
		CHECK(Ask("WasKeyReleased", EKey::W));
		CHECK(Ask("IsMouseButtonDown", EMouseButton::Left));
		CHECK(Ask("WasMouseButtonPressed", EMouseButton::Left));
		CHECK_FALSE(Ask("WasMouseButtonReleased", EMouseButton::Left));
		// A key and a button that are up and were never down were not let go of either.
		CHECK_FALSE(Ask("WasKeyReleased", EKey::A));
		CHECK_FALSE(Ask("WasMouseButtonReleased", EMouseButton::Right));

		// The button held from the frame before, and the key pressed again.
		Session.Step(1);
		Session.GetInput().HandleKeyEvent(EKey::W, EInputEvent::Pressed);
		CHECK(Ask("WasKeyPressed", EKey::W));
		CHECK_FALSE(Ask("WasKeyReleased", EKey::W));
		CHECK(Ask("IsMouseButtonDown", EMouseButton::Left));
		CHECK_FALSE(Ask("WasMouseButtonPressed", EMouseButton::Left));
		CHECK_FALSE(Ask("WasMouseButtonReleased", EMouseButton::Left));

		// The key held from the frame before, and the button let go of.
		Session.Step(1);
		Session.GetInput().HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Released);
		CHECK_FALSE(Ask("WasKeyPressed", EKey::W));
		CHECK_FALSE(Ask("IsMouseButtonDown", EMouseButton::Left));
		CHECK(Ask("WasMouseButtonReleased", EMouseButton::Left));
	}
}
