#pragma once

#include "CoreMinimal.h"

#include <string>
#include <string_view>

/** How far work that the user interface does a part of in each frame has got, as the status bar shows it. */
struct FUiProgress
{
	/** How many of the parts are done. */
	int32 DoneCount = 0;

	/** How many parts there are, those done among them; more than DoneCount while the work goes on. */
	int32 Count = 0;

	/**
	 * Returns what the status bar says of the work: what it does, and which of the parts it does next of all of them,
	 * as "Importing 2 of 5".
	 *
	 * @param Doing What the work does, as "Importing" or "Drawing pictures".
	 */
	EDITOR_API std::string Describe(std::string_view Doing) const;

	bool operator==(const FUiProgress& Other) const = default;
};
