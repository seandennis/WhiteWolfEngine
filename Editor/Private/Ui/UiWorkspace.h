#pragma once

#include "CoreMinimal.h"

/** How the user has arranged the editor's main window: which panels are open. */
struct FUiWorkspace
{
	bool bShowViewport = true;
	bool bShowOutliner = true;
	bool bShowDetails = true;
	bool bShowContentBrowser = true;
	bool bShowOutputLog = true;

	/**
	 * True when the panels are to be put where they are in the default layout, as they are when the editor starts
	 * without a layout that it remembers and when the user asks for it. The layout is built before the panels are next
	 * laid out, which takes this away.
	 */
	bool bWantsDefaultLayout = true;
};
