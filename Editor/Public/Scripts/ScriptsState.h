#pragma once

#include "CoreMinimal.h"

/** How the scripts that are loaded stand to the files of the project's Source directory (D-140). */
struct FScriptsState
{
	/** Whether a project is open that has a script to build. */
	bool bHasSources = false;

	/**
	 * Whether the scripts that are loaded are not those that the Source directory has now: a file was added, removed or
	 * written since the build that they are of began, or nothing says from which files they were built. True as well
	 * where there are files and no scripts are loaded, and false without a project and where there is neither.
	 */
	bool bIsStale = false;

	bool operator==(const FScriptsState& Other) const = default;
};
