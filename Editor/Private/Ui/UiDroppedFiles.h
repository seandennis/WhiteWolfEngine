#pragma once

#include "CoreMinimal.h"

#include <string>
#include <vector>

/**
 * The files that were dropped on the editor's window in the frame that is being laid out, as the operating system said
 * (FInputState::GetDroppedFiles), and whether a part of the user interface has taken them: a view of the Content
 * Browser that the mouse was over, which imports them or says why it does not. What nothing takes, the user interface
 * says was not imported.
 */
struct FUiDroppedFiles
{
	/** Whole paths in UTF-8, in the order they came; none in a frame in which nothing was dropped. */
	std::vector<std::string> Files;

	/** True once a part of the user interface has taken the files. */
	bool bIsTaken = false;

	/** Returns true if files were dropped in this frame that nothing has taken yet. */
	bool IsWaiting() const
	{
		return !Files.empty() && !bIsTaken;
	}
};
