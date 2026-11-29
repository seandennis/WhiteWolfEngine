#pragma once

#include "CoreMinimal.h"

/** How far work that the user interface does a part of in each frame has got, as the status bar shows it. */
struct FUiProgress
{
	/** How many of the parts are done. */
	int32 DoneCount = 0;

	/** How many parts there are, those done among them; more than DoneCount while the work goes on. */
	int32 Count = 0;

	bool operator==(const FUiProgress& Other) const = default;
};
