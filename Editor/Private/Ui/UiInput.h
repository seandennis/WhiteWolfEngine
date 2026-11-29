#pragma once

#include "CoreMinimal.h"

#include "Input/InputState.h"

#include <vector>

struct FFileDrop;
struct ImGuiIO;

/**
 * Tells Dear ImGui what the keyboard and mouse did, from the engine's input state, frame by frame. It remembers whether
 * the library was last told that the window has the keyboard, because the library is to be told only when that
 * changes, and what the mouse did in frames that took dropped files, which the library is told after them.
 */
class FUiInput
{
public:
	/**
	 * Passes on one frame of input: whether the window has the keyboard, if that changed, the keys and mouse buttons
	 * that are down, where the mouse is, how far the wheel turned and what was typed. A key or button that went down
	 * and came up again within the frame is passed on as both, so that a quick tap is not lost.
	 *
	 * @param TakenDrop The drop of files that the frame takes, or null. The library is told that the mouse is where
	 * they were dropped, where that is known, wherever it went after, and what the mouse buttons and the wheel did in
	 * the frame is told in the first frame after that takes no drop, after where the mouse is then: the files go where
	 * they were dropped, and a click where it was made, all on the picture that the user saw.
	 */
	void Feed(const FInputState& Input, ImGuiIO& Io, const FFileDrop* TakenDrop);

	/**
	 * Returns true if the current Dear ImGui context has taken in all the input that it was given for the frames
	 * before. Where much came in one frame, as the press and the release of a click, or the mouse moving and the wheel
	 * turning, the library takes a part of it in each frame, and what the next frame gives it waits behind the rest:
	 * where the mouse is, among it.
	 */
	static bool IsAllInputTaken();

private:
	/** Whether the library was last told that the window has the keyboard. It begins with it, as the library does. */
	bool bHasToldFocus = true;

	/**
	 * The input of the frames that took drops while the mouse buttons or the wheel did something in them, in their
	 * order, whose mouse the library is yet to be told of.
	 */
	std::vector<FInputState> KeptMouseInputs;
};
