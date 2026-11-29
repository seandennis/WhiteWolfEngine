#pragma once

#include "CoreMinimal.h"

#include <string>
#include <vector>

/**
 * The files that the frame being laid out takes as dropped on the editor's window, one drop of them, which the mouse
 * is told to be where they were dropped for (FEditorUi::Draw): a drop that the operating system said came in the
 * frame (FInputState::GetFileDrops), or in a frame before that could not take it, as one that took another drop,
 * that began with a mouse button held, that began before Dear ImGui had taken in what it was given, or that was not
 * drawn. Also whether a part of the user interface has taken them: a view of the Content Browser that the mouse was
 * over, which imports them or says why it does not. What nothing takes, the user interface says was not imported.
 */
struct FUiDroppedFiles
{
	/** Whole paths in UTF-8, in the order they came; none in a frame that takes none. */
	std::vector<std::string> Files;

	/** True once a part of the user interface has taken the files. */
	bool bIsTaken = false;

	/** Returns true if the frame takes dropped files that nothing has taken yet. */
	bool IsWaiting() const
	{
		return !Files.empty() && !bIsTaken;
	}
};
