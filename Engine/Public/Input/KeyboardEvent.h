#pragma once

#include "CoreMinimal.h"

#include "Input/InputEvent.h"
#include "Input/Key.h"

/**
 * One thing that the keyboard did in a frame: a key that went down or came up, or a character that was typed.
 * FInputState keeps them in the order they came (GetKeyboardEvents), for whoever needs that order, as a text field
 * does when a letter and Enter come within one frame.
 */
struct FKeyboardEvent
{
	/** The key that went down or came up; EKey::Unknown for a character that was typed. */
	EKey Key = EKey::Unknown;

	/** Whether the key went down or came up; Pressed for a character. */
	EInputEvent Event = EInputEvent::Pressed;

	/** The character that was typed, for an event that is no key's; zero for a key's. */
	char32_t Character = 0;

	bool operator==(const FKeyboardEvent& Other) const = default;
};
