#pragma once

#include "CoreMinimal.h"

struct FUiFrame;

/**
 * The toolbar below the menu bar of the editor's main window: what is done all the time is one click away.
 *
 * Add opens a list of things to put into the scene, an empty entity, the engine's shapes and the lights, each of
 * which becomes an entity where the viewport's camera looks. Play, Pause, Stop and Step Frame play the game in a copy
 * of the scene; what they ask for, the menu bar carries out at the start of the next frame (FUiRequests::PlayAction).
 */
class FMainToolbar
{
public:
	/** Lays the toolbar out, across the main window, and does what the user asked for in it. */
	void Draw(FUiFrame& Frame);

private:
	/** Lays out the list that the Add button opens. */
	void DrawAddMenu(FUiFrame& Frame);

	/** Lays out the buttons that play the game, each usable as the state of the game allows. */
	void DrawPlayButtons(FUiFrame& Frame);
};
