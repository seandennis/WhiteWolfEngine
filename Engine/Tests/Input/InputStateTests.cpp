#include "Input/InputState.h"

#include "Input/FileDrop.h"
#include "Input/InputEvent.h"
#include "Input/Key.h"
#include "Input/KeyboardEvent.h"

#include <doctest/doctest.h>

#include <optional>
#include <ostream>
#include <string>
#include <vector>

TEST_SUITE("FInputState")
{
	TEST_CASE("A new input state has nothing down, nothing typed and no movement")
	{
		const FInputState Input;

		CHECK_FALSE(Input.IsKeyDown(EKey::W));
		CHECK_FALSE(Input.WasKeyPressed(EKey::W));
		CHECK_FALSE(Input.WasKeyReleased(EKey::W));
		CHECK_FALSE(Input.IsMouseButtonDown(EMouseButton::Left));
		CHECK(Input.GetTypedText().empty());
		CHECK_FALSE(Input.HasMousePosition());
		CHECK(Input.GetMousePosition() == FVector2D(0.0));
		CHECK(Input.GetMouseDelta() == FVector2D(0.0));
		CHECK(Input.GetScrollDelta() == FVector2D(0.0));
		// Whoever simulates input does not have to say that the window has the keyboard.
		CHECK(Input.HasFocus());
	}

	TEST_CASE("A pressed key is down and counts as pressed in that frame")
	{
		FInputState Input;

		Input.HandleKeyEvent(EKey::W, EInputEvent::Pressed);

		CHECK(Input.IsKeyDown(EKey::W));
		CHECK(Input.WasKeyPressed(EKey::W));
		CHECK_FALSE(Input.WasKeyReleased(EKey::W));
		CHECK_FALSE(Input.IsKeyDown(EKey::S));
	}

	TEST_CASE("A held key stays down in the next frame but is no longer newly pressed")
	{
		FInputState Input;
		Input.HandleKeyEvent(EKey::W, EInputEvent::Pressed);

		Input.BeginFrame();

		CHECK(Input.IsKeyDown(EKey::W));
		CHECK_FALSE(Input.WasKeyPressed(EKey::W));
	}

	TEST_CASE("A released key is up and counts as released in that frame only")
	{
		FInputState Input;
		Input.HandleKeyEvent(EKey::W, EInputEvent::Pressed);
		Input.BeginFrame();

		Input.HandleKeyEvent(EKey::W, EInputEvent::Released);
		CHECK_FALSE(Input.IsKeyDown(EKey::W));
		CHECK(Input.WasKeyReleased(EKey::W));

		Input.BeginFrame();
		CHECK_FALSE(Input.WasKeyReleased(EKey::W));
	}

	TEST_CASE("A key pressed and released within one frame is seen as both")
	{
		FInputState Input;

		Input.HandleKeyEvent(EKey::Space, EInputEvent::Pressed);
		Input.HandleKeyEvent(EKey::Space, EInputEvent::Released);

		CHECK_FALSE(Input.IsKeyDown(EKey::Space));
		CHECK(Input.WasKeyPressed(EKey::Space));
		CHECK(Input.WasKeyReleased(EKey::Space));
	}

	TEST_CASE("Pressing a key that is down, or releasing one that is up, changes nothing")
	{
		FInputState Input;
		Input.HandleKeyEvent(EKey::A, EInputEvent::Pressed);
		Input.BeginFrame();

		Input.HandleKeyEvent(EKey::A, EInputEvent::Pressed);
		Input.HandleKeyEvent(EKey::D, EInputEvent::Released);

		CHECK(Input.IsKeyDown(EKey::A));
		CHECK_FALSE(Input.WasKeyPressed(EKey::A));
		CHECK_FALSE(Input.IsKeyDown(EKey::D));
		CHECK_FALSE(Input.WasKeyReleased(EKey::D));
	}

	TEST_CASE("Keys are tracked independently, across the whole range of key codes")
	{
		FInputState Input;

		Input.HandleKeyEvent(EKey::Space, EInputEvent::Pressed);
		Input.HandleKeyEvent(EKey::LeftControl, EInputEvent::Pressed);
		Input.HandleKeyEvent(EKey::RightSuper, EInputEvent::Pressed);
		Input.HandleKeyEvent(EKey::LeftControl, EInputEvent::Released);

		CHECK(Input.IsKeyDown(EKey::Space));
		CHECK_FALSE(Input.IsKeyDown(EKey::LeftControl));
		CHECK(Input.IsKeyDown(EKey::RightSuper));
		CHECK_FALSE(Input.IsKeyDown(EKey::RightControl));
	}

	TEST_CASE("A key code outside the range of EKey is ignored")
	{
		FInputState Input;
		const EKey OutOfRange = static_cast<EKey>(static_cast<uint16>(EKey::Last) + 1);
		const EKey FarOutOfRange = static_cast<EKey>(60000);

		Input.HandleKeyEvent(OutOfRange, EInputEvent::Pressed);
		Input.HandleKeyEvent(FarOutOfRange, EInputEvent::Pressed);

		CHECK_FALSE(Input.IsKeyDown(OutOfRange));
		CHECK_FALSE(Input.WasKeyPressed(FarOutOfRange));
		CHECK_FALSE(Input.WasKeyReleased(FarOutOfRange));
	}

	TEST_CASE("Typed characters add up to text, in the order they were typed")
	{
		FInputState Input;

		Input.HandleTypedCharacter(U'H');
		Input.HandleTypedCharacter(U'i');
		Input.HandleTypedCharacter(U' ');
		Input.HandleTypedCharacter(U'!');

		CHECK(Input.GetTypedText() == "Hi !");
	}

	TEST_CASE("Typed text is UTF-8, whatever the character")
	{
		FInputState Input;

		Input.HandleTypedCharacter(U'\xE9');
		Input.HandleTypedCharacter(U'\x20AC');
		Input.HandleTypedCharacter(U'\x1F600');
		Input.HandleTypedCharacter(U'\xA0');

		CHECK(Input.GetTypedText() == "\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80\xC2\xA0");
	}

	TEST_CASE("What was typed is forgotten when the next frame begins")
	{
		FInputState Input;
		Input.HandleTypedCharacter(U'a');

		Input.BeginFrame();
		CHECK(Input.GetTypedText().empty());

		Input.HandleTypedCharacter(U'b');
		CHECK(Input.GetTypedText() == "b");
	}

	TEST_CASE("Control characters are keys, not text")
	{
		FInputState Input;

		Input.HandleTypedCharacter(U'\0');
		Input.HandleTypedCharacter(U'\b');
		Input.HandleTypedCharacter(U'\t');
		Input.HandleTypedCharacter(U'\n');
		Input.HandleTypedCharacter(U'\r');
		Input.HandleTypedCharacter(U'\x1B');
		Input.HandleTypedCharacter(U'\x1F');
		Input.HandleTypedCharacter(U'\x7F');
		Input.HandleTypedCharacter(U'\x80');
		Input.HandleTypedCharacter(U'\x9F');

		CHECK(Input.GetTypedText().empty());
	}

	TEST_CASE("A value that is not a character is not text")
	{
		FInputState Input;

		Input.HandleTypedCharacter(static_cast<char32_t>(0xD800));
		Input.HandleTypedCharacter(static_cast<char32_t>(0xDFFF));
		Input.HandleTypedCharacter(static_cast<char32_t>(0x110000));
		Input.HandleTypedCharacter(static_cast<char32_t>(0xFFFFFFFF));

		CHECK(Input.GetTypedText().empty());
	}

	TEST_CASE("Typing and pressing keys are told apart")
	{
		FInputState Input;

		Input.HandleKeyEvent(EKey::A, EInputEvent::Pressed);
		CHECK(Input.GetTypedText().empty());

		Input.HandleTypedCharacter(U'w');
		CHECK_FALSE(Input.IsKeyDown(EKey::W));
		CHECK_FALSE(Input.WasKeyPressed(EKey::W));
		CHECK(Input.GetTypedText() == "w");
	}

	TEST_CASE("What the keyboard did is kept in the order it came, the characters between the keys")
	{
		FInputState Input;

		Input.HandleTypedCharacter(U'd');
		Input.HandleKeyEvent(EKey::Enter, EInputEvent::Pressed);
		Input.HandleKeyEvent(EKey::Enter, EInputEvent::Released);
		Input.HandleKeyEvent(EKey::Backspace, EInputEvent::Pressed);
		Input.HandleTypedCharacter(U'\xE9');

		CHECK(Input.GetKeyboardEvents() ==
			std::vector<FKeyboardEvent>{{EKey::Unknown, EInputEvent::Pressed, U'd'},
				{EKey::Enter, EInputEvent::Pressed, 0},
				{EKey::Enter, EInputEvent::Released, 0},
				{EKey::Backspace, EInputEvent::Pressed, 0},
				{EKey::Unknown, EInputEvent::Pressed, U'\xE9'}});
	}

	TEST_CASE("What changes no key, and a character that is no text, is no event of the keyboard")
	{
		FInputState Input;
		Input.HandleKeyEvent(EKey::A, EInputEvent::Pressed);
		Input.BeginFrame();

		Input.HandleKeyEvent(EKey::A, EInputEvent::Pressed);
		Input.HandleKeyEvent(EKey::B, EInputEvent::Released);
		Input.HandleKeyEvent(static_cast<EKey>(1000), EInputEvent::Pressed);
		// Unknown is no key, and would read as a character among the events.
		Input.HandleKeyEvent(EKey::Unknown, EInputEvent::Pressed);
		Input.HandleTypedCharacter(U'\r');
		Input.HandleTypedCharacter(static_cast<char32_t>(0xD800));

		CHECK(Input.GetKeyboardEvents().empty());
		CHECK_FALSE(Input.IsKeyDown(EKey::Unknown));
		Input.HandleFocusLost();
		CHECK(Input.GetKeyboardEvents() == std::vector<FKeyboardEvent>{{EKey::A, EInputEvent::Released, 0}});
	}

	TEST_CASE("Letting go of everything is a release of each key that was down, and a new frame forgets the events")
	{
		FInputState Input;
		Input.HandleKeyEvent(EKey::LeftAlt, EInputEvent::Pressed);
		Input.HandleKeyEvent(EKey::Tab, EInputEvent::Pressed);
		Input.BeginFrame();

		Input.HandleFocusLost();

		CHECK(Input.GetKeyboardEvents() ==
			std::vector<FKeyboardEvent>{
				{EKey::Tab, EInputEvent::Released, 0}, {EKey::LeftAlt, EInputEvent::Released, 0}});
		Input.BeginFrame();
		CHECK(Input.GetKeyboardEvents().empty());
	}

	TEST_CASE("Mouse buttons follow the same rules as keys")
	{
		FInputState Input;

		Input.HandleMouseButtonEvent(EMouseButton::Right, EInputEvent::Pressed);
		CHECK(Input.IsMouseButtonDown(EMouseButton::Right));
		CHECK(Input.WasMouseButtonPressed(EMouseButton::Right));
		CHECK_FALSE(Input.IsMouseButtonDown(EMouseButton::Left));

		Input.BeginFrame();
		CHECK(Input.IsMouseButtonDown(EMouseButton::Right));
		CHECK_FALSE(Input.WasMouseButtonPressed(EMouseButton::Right));

		Input.HandleMouseButtonEvent(EMouseButton::Right, EInputEvent::Released);
		CHECK_FALSE(Input.IsMouseButtonDown(EMouseButton::Right));
		CHECK(Input.WasMouseButtonReleased(EMouseButton::Right));
	}

	TEST_CASE("A mouse button code outside the range of EMouseButton is ignored")
	{
		FInputState Input;
		const EMouseButton OutOfRange = static_cast<EMouseButton>(200);

		Input.HandleMouseButtonEvent(OutOfRange, EInputEvent::Pressed);

		CHECK_FALSE(Input.IsMouseButtonDown(OutOfRange));
		CHECK_FALSE(Input.WasMouseButtonPressed(OutOfRange));
		CHECK_FALSE(Input.WasMouseButtonReleased(OutOfRange));
	}

	TEST_CASE("The first mouse position is not a movement")
	{
		FInputState Input;

		Input.HandleMouseMove(FVector2D(400.0, 300.0));

		CHECK(Input.HasMousePosition());
		CHECK(Input.GetMousePosition() == FVector2D(400.0, 300.0));
		CHECK(Input.GetMouseDelta() == FVector2D(0.0));
	}

	TEST_CASE("Once the mouse has left, its position is not known and its return is not a movement")
	{
		FInputState Input;
		Input.HandleMouseMove(FVector2D(630.0, 300.0));
		Input.BeginFrame();

		Input.HandleMouseLeave();
		CHECK_FALSE(Input.HasMousePosition());
		CHECK(Input.GetMousePosition() == FVector2D(630.0, 300.0));
		CHECK(Input.GetMouseDelta() == FVector2D(0.0));

		Input.HandleMouseMove(FVector2D(10.0, 20.0));
		CHECK(Input.HasMousePosition());
		CHECK(Input.GetMousePosition() == FVector2D(10.0, 20.0));
		CHECK(Input.GetMouseDelta() == FVector2D(0.0));

		Input.HandleMouseMove(FVector2D(12.0, 21.0));
		CHECK(Input.GetMouseDelta() == FVector2D(2.0, 1.0));
	}

	TEST_CASE("The mouse leaving keeps the movement of that frame and the buttons that are down")
	{
		FInputState Input;
		Input.HandleMouseMove(FVector2D(100.0, 100.0));
		Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		Input.HandleMouseMove(FVector2D(90.0, 100.0));

		Input.HandleMouseLeave();

		CHECK(Input.GetMouseDelta() == FVector2D(-10.0, 0.0));
		CHECK(Input.IsMouseButtonDown(EMouseButton::Left));
	}

	TEST_CASE("Mouse movement adds up within a frame and starts again in the next")
	{
		FInputState Input;
		Input.HandleMouseMove(FVector2D(100.0, 100.0));

		Input.HandleMouseMove(FVector2D(110.0, 95.0));
		Input.HandleMouseMove(FVector2D(125.0, 90.0));
		CHECK(Input.GetMousePosition() == FVector2D(125.0, 90.0));
		CHECK(Input.GetMouseDelta() == FVector2D(25.0, -10.0));

		Input.BeginFrame();
		CHECK(Input.GetMouseDelta() == FVector2D(0.0));
		CHECK(Input.GetMousePosition() == FVector2D(125.0, 90.0));

		Input.HandleMouseMove(FVector2D(120.0, 90.0));
		CHECK(Input.GetMouseDelta() == FVector2D(-5.0, 0.0));
	}

	TEST_CASE("Scrolling adds up within a frame and starts again in the next")
	{
		FInputState Input;

		Input.HandleScroll(FVector2D(0.0, 1.0));
		Input.HandleScroll(FVector2D(0.5, 2.0));
		CHECK(Input.GetScrollDelta() == FVector2D(0.5, 3.0));

		Input.BeginFrame();
		CHECK(Input.GetScrollDelta() == FVector2D(0.0));
	}

	TEST_CASE("ReleaseAll releases every key and button, each seen as released in that frame")
	{
		FInputState Input;
		Input.HandleKeyEvent(EKey::W, EInputEvent::Pressed);
		Input.HandleKeyEvent(EKey::LeftShift, EInputEvent::Pressed);
		Input.HandleMouseButtonEvent(EMouseButton::Left, EInputEvent::Pressed);
		Input.BeginFrame();

		Input.ReleaseAll();

		CHECK_FALSE(Input.IsKeyDown(EKey::W));
		CHECK_FALSE(Input.IsKeyDown(EKey::LeftShift));
		CHECK_FALSE(Input.IsMouseButtonDown(EMouseButton::Left));
		CHECK(Input.WasKeyReleased(EKey::W));
		CHECK(Input.WasKeyReleased(EKey::LeftShift));
		CHECK(Input.WasMouseButtonReleased(EMouseButton::Left));
		CHECK_FALSE(Input.WasKeyReleased(EKey::S));
	}

	TEST_CASE("ReleaseAll leaves what was typed in that frame")
	{
		FInputState Input;
		Input.HandleTypedCharacter(U'x');

		Input.ReleaseAll();

		CHECK(Input.GetTypedText() == "x");
	}

	TEST_CASE("After ReleaseAll the next mouse position is not a movement")
	{
		FInputState Input;
		Input.HandleMouseMove(FVector2D(10.0, 10.0));
		Input.BeginFrame();

		Input.ReleaseAll();
		CHECK_FALSE(Input.HasMousePosition());
		Input.HandleMouseMove(FVector2D(500.0, 500.0));

		CHECK(Input.HasMousePosition());
		CHECK(Input.GetMousePosition() == FVector2D(500.0, 500.0));
		CHECK(Input.GetMouseDelta() == FVector2D(0.0));
	}

	TEST_CASE("A window that loses the keyboard lets go of everything, and says that it has lost it until it is back")
	{
		FInputState Input;
		Input.HandleKeyEvent(EKey::LeftAlt, EInputEvent::Pressed);
		Input.HandleMouseButtonEvent(EMouseButton::Right, EInputEvent::Pressed);
		Input.HandleMouseMove(FVector2D(10.0, 10.0));
		Input.BeginFrame();

		Input.HandleFocusLost();

		CHECK_FALSE(Input.HasFocus());
		CHECK_FALSE(Input.IsKeyDown(EKey::LeftAlt));
		CHECK(Input.WasKeyReleased(EKey::LeftAlt));
		CHECK_FALSE(Input.IsMouseButtonDown(EMouseButton::Right));
		CHECK(Input.WasMouseButtonReleased(EMouseButton::Right));
		CHECK_FALSE(Input.HasMousePosition());

		// It goes on not having it in the frames that follow, and losing it twice is losing it once.
		Input.BeginFrame();
		Input.HandleFocusLost();
		CHECK_FALSE(Input.HasFocus());
		CHECK_FALSE(Input.WasKeyReleased(EKey::LeftAlt));

		Input.HandleFocusGained();
		CHECK(Input.HasFocus());
		// What was down when the keyboard was lost is not down again because it is back.
		CHECK_FALSE(Input.IsKeyDown(EKey::LeftAlt));
	}

	TEST_CASE("ReleaseAll by itself does not take the keyboard from the window")
	{
		FInputState Input;
		Input.HandleKeyEvent(EKey::W, EInputEvent::Pressed);

		Input.ReleaseAll();

		CHECK(Input.HasFocus());
	}

	TEST_CASE("Drops of files are kept for their frame, each with its files and where they were dropped, in order")
	{
		FInputState Input;
		CHECK(Input.GetFileDrops().empty());

		Input.HandleMouseMove(FVector2D(10.0, 20.0));
		Input.HandleFilesDropped({"C:/Downloads/Oak.png", "C:/Downloads/Crate.glb"});
		// The mouse goes on, and the next drop is where it is then; an empty one is no drop.
		Input.HandleMouseMove(FVector2D(50.0, 60.0));
		Input.HandleFilesDropped({});
		Input.HandleFilesDropped({"D:/Sky.hdr"});
		Input.HandleMouseMove(FVector2D(70.0, 80.0));

		const std::vector<FFileDrop> Expected = {
			{{"C:/Downloads/Oak.png", "C:/Downloads/Crate.glb"}, FVector2D(10.0, 20.0)},
			{{"D:/Sky.hdr"}, FVector2D(50.0, 60.0)},
		};
		CHECK(Input.GetFileDrops() == Expected);
		Input.BeginFrame();
		CHECK(Input.GetFileDrops().empty());

		// Where the mouse is not known, neither is where files were dropped.
		Input.HandleMouseLeave();
		Input.HandleFilesDropped({"C:/Downloads/Oak.png"});
		REQUIRE(Input.GetFileDrops().size() == 1);
		CHECK_FALSE(Input.GetFileDrops()[0].Position.has_value());
	}

	TEST_CASE("Letting go of everything and losing the keyboard keep what was dropped, and a drop moves nothing")
	{
		FInputState Input;
		Input.HandleMouseMove(FVector2D(10.0, 20.0));
		Input.BeginFrame();

		// As a drag from another program ends: the window is told where the mouse is, then what was dropped there,
		// while the other program has the keyboard.
		Input.HandleFocusLost();
		Input.HandleMouseMove(FVector2D(30.0, 40.0));
		Input.HandleFilesDropped({"C:/Downloads/Oak.png"});
		const std::vector<FFileDrop> Dropped = {{{"C:/Downloads/Oak.png"}, FVector2D(30.0, 40.0)}};
		CHECK(Input.GetFileDrops() == Dropped);

		// Losing the keyboard, and letting go of everything, after the drop in the same frame.
		Input.HandleFocusLost();
		CHECK(Input.GetFileDrops() == Dropped);
		Input.ReleaseAll();
		CHECK(Input.GetFileDrops() == Dropped);

		CHECK_FALSE(Input.HasFocus());
		CHECK(Input.GetMousePosition() == FVector2D(30.0, 40.0));
		CHECK_FALSE(Input.WasMouseButtonPressed(EMouseButton::Left));
	}

	TEST_CASE("A movement of the mouse is added to the frame's whether or not it is known where the mouse is")
	{
		FInputState Input;
		REQUIRE_FALSE(Input.HasMousePosition());

		// No place is known: a movement given as a place would be the first place, and no movement.
		Input.HandleMouseMovement(FVector2D(3.0, -2.0));
		CHECK(Input.GetMouseDelta() == FVector2D(3.0, -2.0));
		CHECK_FALSE(Input.HasMousePosition());
		CHECK(Input.GetMousePosition() == FVector2D(0.0));

		// Two add up, and with what places move it.
		Input.HandleMouseMovement(FVector2D(0.5, 4.0));
		CHECK(Input.GetMouseDelta() == FVector2D(3.5, 2.0));
		Input.HandleMouseMove(FVector2D(100.0, 50.0));
		Input.HandleMouseMove(FVector2D(110.0, 40.0));
		CHECK(Input.GetMouseDelta() == FVector2D(13.5, -8.0));
		Input.HandleMouseMovement(FVector2D(1.0, 1.0));
		CHECK(Input.GetMouseDelta() == FVector2D(14.5, -7.0));
		// The place is where the mouse was put, and is still known.
		CHECK(Input.HasMousePosition());
		CHECK(Input.GetMousePosition() == FVector2D(110.0, 40.0));

		// A new frame forgets the movement, and keeps the place.
		Input.BeginFrame();
		CHECK(Input.GetMouseDelta() == FVector2D(0.0));
		CHECK(Input.HasMousePosition());
		CHECK(Input.GetMousePosition() == FVector2D(110.0, 40.0));
	}

	TEST_CASE("A movement of the mouse after everything was let go of is a movement, and no place")
	{
		FInputState Input;
		Input.HandleMouseMove(FVector2D(20.0, 30.0));
		Input.ReleaseAll();
		REQUIRE_FALSE(Input.HasMousePosition());

		Input.HandleMouseMovement(FVector2D(-6.0, 2.5));
		CHECK(Input.GetMouseDelta() == FVector2D(-6.0, 2.5));
		CHECK_FALSE(Input.HasMousePosition());
		CHECK(Input.GetMousePosition() == FVector2D(20.0, 30.0));

		Input.BeginFrame();
		CHECK(Input.GetMouseDelta() == FVector2D(0.0));
		CHECK_FALSE(Input.HasMousePosition());
	}
}
