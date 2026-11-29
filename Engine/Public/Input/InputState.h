#pragma once

#include "CoreMinimal.h"

#include "Input/InputEvent.h"
#include "Input/Key.h"
#include "Input/KeyboardEvent.h"
#include "Input/MouseButton.h"

#include <bitset>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

/**
 * The state of the keyboard and mouse as one window sees it: which keys and buttons are down, which went down or
 * came up during the current frame, what was typed, where the mouse is and how far it and the scroll wheel moved.
 *
 * The state changes through the Handle functions. A window calls them with the events the operating system
 * reports; tests and tools call them to simulate input, which is how the engine is driven without a person at the
 * keyboard. BeginFrame separates one frame's events from the next.
 */
class FInputState
{
public:
	/**
	 * Starts a new frame: forgets which keys and buttons were pressed or released during the previous frame, what was
	 * typed, what the keyboard did and what was dropped, and resets the mouse and scroll deltas. Keys that are held
	 * stay down. Call it once per frame, before the frame's events are handled.
	 */
	ENGINE_API void BeginFrame();

	/**
	 * Records that a key went down or came up. Pressing a key that is already down, or releasing one that is up,
	 * changes nothing. EKey::Unknown, which is no key and stands for a character among what the keyboard did
	 * (FKeyboardEvent), and a key outside the range of EKey are ignored.
	 */
	ENGINE_API void HandleKeyEvent(EKey Key, EInputEvent Event);

	/**
	 * Records that a character was typed. Typing is not the same as pressing keys: the keyboard layout, the shift
	 * keys and dead keys decide which character a key gives, a key that is held down types its character again and
	 * again, and some characters take several keys. Use keys for controls and typed characters for text.
	 *
	 * @param Character A Unicode code point. Control characters, such as those of Enter, Tab and Backspace, are
	 * ignored, because those are keys; so is a value that is not a character.
	 */
	ENGINE_API void HandleTypedCharacter(char32_t Character);

	/** Records that a mouse button went down or came up, with the same rules as HandleKeyEvent. */
	ENGINE_API void HandleMouseButtonEvent(EMouseButton Button, EInputEvent Event);

	/**
	 * Records the position of the mouse, in pixels from the top left corner of the window's content. The first
	 * position after the state is created, after HandleMouseLeave or after ReleaseAll sets the position without
	 * counting as movement.
	 */
	ENGINE_API void HandleMouseMove(const FVector2D& Position);

	/**
	 * Records that the mouse has left the window: where it is, is no longer known, and the position that comes
	 * when it returns is not a movement.
	 */
	ENGINE_API void HandleMouseLeave();

	/** Records movement of the scroll wheel; y is the usual vertical wheel, positive away from the user. */
	ENGINE_API void HandleScroll(const FVector2D& Delta);

	/**
	 * Releases every key and button that is down, each counting as released in the current frame, and forgets the
	 * mouse position.
	 */
	ENGINE_API void ReleaseAll();

	/**
	 * Records that the window has lost the keyboard focus, and releases everything, as ReleaseAll does: the
	 * releases then go to another window and would otherwise never be seen. Whoever reads the state can ask
	 * HasFocus to tell keys that the focus took from keys that a hand let go of.
	 */
	ENGINE_API void HandleFocusLost();

	/** Records that the window has the keyboard focus again. */
	ENGINE_API void HandleFocusGained();

	/**
	 * Records that files were dropped on the window, as the operating system reports a drag from another program that
	 * ends there. The mouse position is where they were dropped: the window reports it first.
	 *
	 * @param Paths The files and folders, each its whole path in UTF-8, in the order the system gives them. They are
	 * added after those dropped before in the same frame; an empty list adds nothing.
	 */
	ENGINE_API void HandleFilesDropped(const std::vector<std::string>& Paths);

	/** Returns true while the key is held down. */
	ENGINE_API bool IsKeyDown(EKey Key) const;

	/** Returns true if the key went down during the current frame, even if it has come up again since. */
	ENGINE_API bool WasKeyPressed(EKey Key) const;

	/** Returns true if the key came up during the current frame. */
	ENGINE_API bool WasKeyReleased(EKey Key) const;

	ENGINE_API bool IsMouseButtonDown(EMouseButton Button) const;
	ENGINE_API bool WasMouseButtonPressed(EMouseButton Button) const;
	ENGINE_API bool WasMouseButtonReleased(EMouseButton Button) const;

	/**
	 * Returns true while the window has the keyboard focus. A state that has never been told otherwise has it, so
	 * whoever simulates input need not say so.
	 */
	bool HasFocus() const
	{
		return bHasFocus;
	}

	/** Returns the text that was typed during the current frame, in the order it was typed, as UTF-8. */
	const std::string& GetTypedText() const
	{
		return TypedText;
	}

	/**
	 * Returns what the keyboard did during the current frame, in the order it came: the keys that went down or came
	 * up, and the characters that were typed, where they were typed between them. A press of a key that is down
	 * already, or a release of one that is up, is no event, and neither is a character that HandleTypedCharacter
	 * ignores; letting go of everything (ReleaseAll) is a release of each key that was down.
	 */
	const std::vector<FKeyboardEvent>& GetKeyboardEvents() const
	{
		return KeyboardEvents;
	}

	/**
	 * Returns the files that were dropped on the window during the current frame, in the order they came: whole paths
	 * in UTF-8. Letting go of the keys and buttons, or losing the keyboard, keeps them: a drag from another program
	 * ends while that program has the keyboard.
	 */
	const std::vector<std::string>& GetDroppedFiles() const
	{
		return DroppedFiles;
	}

	/**
	 * Returns where the files that were dropped during the current frame were dropped: where the mouse was when they
	 * were, which the window reports first. The mouse may have gone on since, within the same frame. Nothing in a
	 * frame in which nothing was dropped, or where it was not known where the mouse was; where several drops came in
	 * one frame, where the last of them came.
	 */
	const std::optional<FVector2D>& GetDropPosition() const
	{
		return DropPosition;
	}

	/**
	 * Returns true while it is known where the mouse is: a position has been reported, and since then the mouse
	 * has not left the window and ReleaseAll has not been called. What is under the mouse can only be said while
	 * this is true.
	 */
	bool HasMousePosition() const
	{
		return bHasMousePosition;
	}

	/** Returns the last known position of the mouse, or zero if it has not been seen yet. */
	const FVector2D& GetMousePosition() const
	{
		return MousePosition;
	}

	/** Returns how far the mouse has moved during the current frame. */
	const FVector2D& GetMouseDelta() const
	{
		return MouseDelta;
	}

	/** Returns how far the scroll wheel has moved during the current frame. */
	const FVector2D& GetScrollDelta() const
	{
		return ScrollDelta;
	}

private:
	static constexpr std::size_t KeyCount = static_cast<std::size_t>(EKey::Last) + 1;
	static constexpr std::size_t MouseButtonCount = static_cast<std::size_t>(EMouseButton::Last) + 1;

	std::bitset<KeyCount> KeysDown;
	std::bitset<KeyCount> KeysPressed;
	std::bitset<KeyCount> KeysReleased;

	std::bitset<MouseButtonCount> MouseButtonsDown;
	std::bitset<MouseButtonCount> MouseButtonsPressed;
	std::bitset<MouseButtonCount> MouseButtonsReleased;

	std::string TypedText;
	std::vector<FKeyboardEvent> KeyboardEvents;
	std::vector<std::string> DroppedFiles;
	std::optional<FVector2D> DropPosition;

	FVector2D MousePosition = FVector2D(0.0);
	FVector2D MouseDelta = FVector2D(0.0);
	FVector2D ScrollDelta = FVector2D(0.0);

	/**
	 * False until a mouse position arrives, and again once the mouse has left, so that the position that comes
	 * next is not mistaken for a movement from the last one.
	 */
	bool bHasMousePosition = false;

	/** False from HandleFocusLost to HandleFocusGained. */
	bool bHasFocus = true;
};
