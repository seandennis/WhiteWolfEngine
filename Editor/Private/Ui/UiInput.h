#pragma once

#include "CoreMinimal.h"

#include "Math/Vector.h"

#include <optional>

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
	 *
	 * @param DropPosition Where the files were dropped that the frame takes, if it takes any and that is known: the
	 * library is told that the mouse is there, wherever it went after, so that the files go where they were dropped.
	 */
	void Feed(const FInputState& Input, ImGuiIO& Io, const std::optional<FVector2D>& DropPosition);

private:
	/** Whether the library was last told that the window has the keyboard. It begins with it, as the library does. */
	bool bHasToldFocus = true;
};
