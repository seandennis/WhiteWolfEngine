#pragma once

#include "CoreMinimal.h"

/**
 * How much of some of its work the user interface has done since it was made, for whoever measures it: the difference
 * between two readings is what was done in between (FEditorUi::GetStatistics).
 */
struct FUiStatistics
{
	/** How many tiles of the Content Browser were laid out. In each frame only those in sight are. */
	int64 LaidOutTileCount = 0;

	/**
	 * How many times a view of the Content Browser gathered its tiles. It does so only when the content is read again,
	 * its place changes or its filter does, never in every frame.
	 */
	int64 TileGatheringCount = 0;
};
