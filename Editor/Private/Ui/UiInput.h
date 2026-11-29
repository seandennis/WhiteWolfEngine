#pragma once

#include "CoreMinimal.h"

#include "Input/InputState.h"

#include <deque>

struct FFileDrop;
struct ImGuiIO;

/**
 * Tells Dear ImGui what the keyboard and mouse did, from the engine's input state, frame by frame. It remembers whether
 * the library was last told that the window has the keyboard, because the library is to be told only when that
 * changes, and the input of frames that the library is yet to be told of: what came in the frames that took dropped
 * files, and what came after it, in the order in which it came.
 */
class FUiInput
{
public:
	/**
	 * Passes on one frame of input: whether the window has the keyboard, if that changed, the keys and mouse buttons
	 * that are down, where the mouse is, how far the wheel turned and what was typed. A key or button that went down
	 * and came up again within the frame is passed on as both, so that a quick tap is not lost.
	 *
	 * What waits from frames before is passed on first, in the order it came, and the frame's own input then waits
	 * behind what still waits. A frame in which the window got or lost the keyboard is passed on only once the library
	 * has taken in everything that came before it, and before anything else in the frame that passes it on.
	 *
	 * @param TakenDrop The drop of files that the frame takes, or null. The library is then told that the mouse is
	 * where they were dropped, where that is known, wherever it went after, and nothing else: the frame's input waits
	 * for the first frame that takes no drop. The files go where they were dropped, and what the user did with the
	 * keyboard and the mouse goes where it was done after them, all on the picture that the user saw, which a drop does
	 * not change.
	 */
	void Feed(const FInputState& Input, ImGuiIO& Io, const FFileDrop* TakenDrop);

	/**
	 * Returns true if input of frames before waits to be taken in: in the library, which takes a part of it in each
	 * frame where much came at once, or here, until a frame passes it on. What waits was aimed at what the user saw,
	 * which work that changes the user interface should leave as it is until the input is taken in.
	 */
	bool HasWaitingInput() const;

	/**
	 * Returns true if the current Dear ImGui context has taken in all the input that it was given for the frames
	 * before. Where much came in one frame, as the press and the release of a click, or the mouse moving and the wheel
	 * turning, the library takes a part of it in each frame, and what the next frame gives it waits behind the rest:
	 * where the mouse is, among it.
	 */
	static bool IsAllInputTaken();

private:
	/**
	 * Passes on one frame of input as it came: whether the window has the keyboard, if that changed, where the mouse
	 * is, the keys and the typed characters, the mouse buttons and the wheel.
	 */
	void Give(const FInputState& Input, ImGuiIO& Io);

	/** Whether the library was last told that the window has the keyboard. It begins with it, as the library does. */
	bool bHasToldFocus = true;

	/** The input of frames that the library is yet to be told of, the oldest first. */
	std::deque<FInputState> WaitingInputs;
};
