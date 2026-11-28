#pragma once

#include "CoreMinimal.h"

class FInputState;
struct ImGuiIO;

/**
 * Tells Dear ImGui what the keyboard and mouse did, from the engine's input state, frame by frame. It remembers whether
 * the library was last told that the window has the keyboard, because the library is to be told only when that
 * changes.
 */
class FUiInput
{
public:
	/**
	 * Passes on one frame of input: whether the window has the keyboard, if that changed, the keys and mouse buttons
	 * that are down, where the mouse is, how far the wheel turned and what was typed. A key or button that went down
	 * and came up again within the frame is passed on as both, so that a quick tap is not lost.
	 */
	void Feed(const FInputState& Input, ImGuiIO& Io);

private:
	/** Whether the library was last told that the window has the keyboard. It begins with it, as the library does. */
	bool bHasToldFocus = true;
};
