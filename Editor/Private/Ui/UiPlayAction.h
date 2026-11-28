#pragma once

#include "CoreMinimal.h"

/** What the user asks of the game with a button of the toolbar (FUiRequests::PlayAction). */
enum class EUiPlayAction : uint8
{
	/** Begin a game in a copy of the scene being edited. */
	Start,

	/** Pause the game that plays. */
	Pause,

	/** Let the paused game go on. */
	Resume,

	/** Play one frame of the paused game. */
	StepFrame,

	/** Stop the game, and show the scene being edited again as it was. */
	Stop,
};
